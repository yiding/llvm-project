//===- RISCVTTAliasAnalysis.cpp - Registers and variables on tt-bh --------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Programs for the baby RISC-V cores of Tenstorrent Blackhole talk to the
// hardware with volatile accesses to constant addresses, often several times in
// each iteration of a loop. Without this analysis, each such store could change
// every global variable, so that variables are loaded again after it. The
// analysis adds one answer, NoAlias, between
//
//  - an access to a register: the address is a constant in RegisterRanges
//    below, or is made from such constants with getelementptr, select and phi,
//    and
//  - an access to a variable: a global variable which the linker puts into the
//    core's local data RAM.
//
// Why this is right:
//
//  - LangRef, "Pointer Aliasing Rules": an address from an integer constant
//    can only belong to memory which is not allocated by LLVM's own
//    mechanisms, and that doesn't overlap with memory which is. "Volatile
//    Memory Accesses": a volatile access doesn't change other memory which the
//    program can access, and may be reordered with accesses which are not
//    volatile.
//  - The hardware can't change these variables behind the program's back as a
//    result of a register write: the local data RAM at 0xFFB00000 is private
//    to the core (TensixTile/BabyRISCV/README.md in tt-isa-documentation). DMA
//    engines and the coprocessor work on L1, for which this analysis says
//    nothing. So an ordinary store to a variable can also be moved over a
//    register write.
//  - Blackhole has the same RAM a second time at 0xFFB14000, where the NoC and
//    other cores can reach it. THIS ANALYSIS ASSUMES THAT NO PROGRAM LETS THE
//    NOC OR ANOTHER CORE WRITE A VARIABLE OF A RUNNING CORE. Tenstorrent
//    advises against such accesses anyway, because of a hardware bug.
//
// What it says nothing about, on purpose:
//
//  - 0xFFB00000 to 0xFFB01FFF and 0xFFB14000 to 0xFFB1DFFF, which are the
//    variables.
//  - The debug and reset registers at 0xFFB12000, because the debug interface
//    can access memory for the core, and because a core can reset itself and
//    go on with its variables. The interrupt controller at 0xFFB13000, because
//    an interrupt handler uses the same variables.
//  - 0xFFB11000 (TDMA), 0xFFB90000 (Ethernet) and 0xFFBD8000 (Dst), only
//    because no program was seen to gain from them.
//  - L1, addresses which are loaded, passed as arguments or computed as
//    integers.
//  - Variables with a section, which can be in L1, variables of unknown size,
//    which linker scripts use as names for arbitrary addresses, such as the
//    instruction buffer (extern uint32_t __instrn_buffer[]), and stack slots.
//
// Where a variable that is only declared ends up can't be seen here. It is an
// error to give the address of a register, or of L1 memory that the hardware
// writes, to a variable with a known size and without a section. The function
// attribute "no-tt-local-variables" (-mno-tt-local-variables in Clang) turns
// the analysis off for programs with such a memory layout. Inlining keeps it.
//
// Volatile accesses keep their number, size and order, as passes don't ask an
// alias analysis about that. Fences, calls and inline assembly which access
// memory are not concerned either, as they have no address.
//
// This is only for passes on LLVM IR. It isn't registered for code generation,
// so instruction selection and the machine passes still assume that a register
// may overlap with a variable.
//
//===----------------------------------------------------------------------===//

#include "RISCVTTAliasAnalysis.h"
#include "RISCVSubtarget.h"
#include "RISCVTargetMachine.h"
#include "llvm/ADT/SmallPtrSet.h"
#include "llvm/ADT/Statistic.h"
#include "llvm/Analysis/ValueTracking.h"
#include "llvm/IR/GlobalVariable.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/Operator.h"
#include "llvm/Support/DebugCounter.h"

using namespace llvm;

#define DEBUG_TYPE "riscv-tt-aa"

STATISTIC(NumNoAlias, "Number of queries for a register and a variable");

// To find a program's problem with this analysis by bisection. Counts queries,
// not pairs of accesses.
DEBUG_COUNTER(NoAliasCounter, "riscv-tt-aa",
              "Controls which queries for a register and a variable are "
              "answered with NoAlias");

AnalysisKey RISCVTTAA::Key;

namespace {

struct AddressRange {
  uint32_t First, Last;
};

/// How many operands of an address are looked at.
constexpr unsigned MaxSteps = 32;

/// Finds out if an address is in RegisterRanges for all paths through selects
/// and phis.
class RegisterAddress {
  static constexpr AddressRange RegisterRanges[] = {
      // NoC 0, NoC 1, NoC overlay (streams), MOP expander configuration.
      {0xFFB20000, 0xFFB8FFFF},
      // GPRs, instruction buffers, PCBufs, TTSync, semaphores, mailboxes,
      // configuration.
      {0xFFE00000, 0xFFEFFFFF},
  };

  const DataLayout &DL;
  SmallPtrSet<const Value *, 8> VisitedPhis;
  unsigned Steps = 0;

  static bool isRegister(uint32_t Address) {
    return any_of(RegisterRanges, [&](const AddressRange &R) {
      return Address >= R.First && Address <= R.Last;
    });
  }

  /// Offset is what is added to V, if that is a constant.
  ///
  /// If it isn't, only the lowest address is known. All additions must have nuw
  /// then: without unsigned wrap the address isn't below the constant that it
  /// starts from, and the variables are below all RegisterRanges. inbounds
  /// isn't enough, as this allows negative offsets, and nothing is known about
  /// the size of the object at a constant address.
  bool check(const Value *V, std::optional<uint32_t> Offset, bool AllNUW) {
    if (++Steps > MaxSteps)
      return false;

    if (Operator::getOpcode(V) == Instruction::IntToPtr) {
      const auto *C = dyn_cast<ConstantInt>(cast<Operator>(V)->getOperand(0));
      if (!C || C->getBitWidth() != 32)
        return false;
      return isRegister(uint32_t(C->getZExtValue()) + Offset.value_or(0));
    }

    if (const auto *GEP = dyn_cast<GEPOperator>(V)) {
      AllNUW &= GEP->hasNoUnsignedWrap();
      APInt GEPOffset(32, 0);
      if (Offset && GEP->accumulateConstantOffset(DL, GEPOffset))
        *Offset += uint32_t(GEPOffset.getZExtValue());
      else
        Offset = std::nullopt;
      return (Offset || AllNUW) &&
             check(GEP->getPointerOperand(), Offset, AllNUW);
    }

    if (const auto *Sel = dyn_cast<SelectInst>(V))
      return check(Sel->getTrueValue(), Offset, AllNUW) &&
             check(Sel->getFalseValue(), Offset, AllNUW);

    if (const auto *Phi = dyn_cast<PHINode>(V)) {
      // The path can go through the additions of a loop any number of times.
      if (!AllNUW)
        return false;
      if (!VisitedPhis.insert(Phi).second)
        return true;
      return all_of(Phi->incoming_values(), [&](const Value *In) {
        return check(In, std::nullopt, /*AllNUW=*/true);
      });
    }

    return false;
  }

public:
  explicit RegisterAddress(const DataLayout &DL) : DL(DL) {}

  bool matches(const MemoryLocation &Loc) {
    // The location can begin at a lower address than the pointer.
    if (Loc.Size.mayBeBeforePointer() ||
        Loc.Ptr->getType()->getPointerAddressSpace() != 0)
      return false;
    return check(Loc.Ptr, 0, /*AllNUW=*/true);
  }
};

bool isLocalVariable(const Value *V) {
  const auto *GV = dyn_cast<GlobalVariable>(V);
  if (!GV || GV->isThreadLocal() || GV->hasSection() ||
      GV->hasImplicitSection() || GV->hasExternalWeakLinkage() ||
      GV->getAbsoluteSymbolRange())
    return false;
  // The linker script may give any address to a name without a size.
  Type *Ty = GV->getValueType();
  return !GV->isDeclaration() ||
         (Ty->isSized() && !GV->getDataLayout().getTypeAllocSize(Ty).isZero());
}

/// True if the pointer is based on variables only.
bool isInLocalVariables(const Value *Ptr) {
  SmallVector<const Value *, 4> Objects;
  getUnderlyingObjects(Ptr, Objects);
  return all_of(Objects, isLocalVariable);
}

} // namespace

AliasResult RISCVTTAAResult::alias(const MemoryLocation &LocA,
                                   const MemoryLocation &LocB,
                                   AAQueryInfo &AAQI, const Instruction *CtxI) {
  if (!HasTTMemoryMap)
    return AliasResult::MayAlias;

  const DataLayout &DL = F.getDataLayout();
  if (!(isInLocalVariables(LocB.Ptr) && RegisterAddress(DL).matches(LocA)) &&
      !(isInLocalVariables(LocA.Ptr) && RegisterAddress(DL).matches(LocB)))
    return AliasResult::MayAlias;

  // Not cached in the result, as inlining can add the attribute.
  if (F.getFnAttribute("no-tt-local-variables").getValueAsBool())
    return AliasResult::MayAlias;

  if (!DebugCounter::shouldExecute(NoAliasCounter))
    return AliasResult::MayAlias;

  ++NumNoAlias;
  return AliasResult::NoAlias;
}

RISCVTTAAResult RISCVTTAA::run(Function &F, FunctionAnalysisManager &AM) {
  // The features don't tell: other processors could have the same instructions.
  // This isn't a feature of its own either, because a function without it, for
  // example from another compiler, couldn't be inlined into one with it.
  const RISCVSubtarget *ST = TM->getSubtargetImpl(F);
  return RISCVTTAAResult(F, ST->getCPU().starts_with("tt-bh") &&
                                F.getDataLayout().getIndexSizeInBits(0) == 32);
}
