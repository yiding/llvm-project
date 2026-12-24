//===-- RISCVCheckAtomics.cpp - Reject atomics which need a library -------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Some multi-core processors have Zaamo but neither Zalrsc nor Zacas. AMOs
// cannot implement compare-and-swap for more than two cores without a lock, and
// a lock only works if everything that writes the memory takes it, which plain
// stores, AMOs and other hardware do not. So there is no correct implementation
// of the __sync_* and __atomic_* functions that would usually be called.
//
// For subtargets with no-atomic-libcalls, this pass reports an error for atomic
// operations that would call these functions, with the location in the source.
// Bytes and halfwords have no AMOs of their own, but and, or and xor can be
// done with those for words, so they are widened here.
//
// The baby cores of Tenstorrent also have a small local data memory, where
// their linker scripts put the stack and all global variables, and where an AMO
// never completes. Other cores can't access it at these addresses. For
// subtargets with no-amo-on-local-data, operations on an object that is known
// to be there are done with plain loads and stores, which includes those that
// would otherwise be errors. Two assumptions are checked as far as possible:
//  - Nothing else runs on the core during the operation. It is an error if
//    there is an interrupt handler in the module.
//  - The object is in local memory. One with an explicit section other than the
//    usual ones for data is not, and one that is defined elsewhere is an error.
// If the object is not known, as with a pointer from a function argument, the
// address has to be in L1, and there is no diagnostic.
//
//===----------------------------------------------------------------------===//

#include "RISCV.h"
#include "RISCVTargetMachine.h"
#include "llvm/ADT/SmallSet.h"
#include "llvm/ADT/Statistic.h"
#include "llvm/Analysis/ValueTracking.h"
#include "llvm/CodeGen/TargetPassConfig.h"
#include "llvm/IR/DebugInfoMetadata.h"
#include "llvm/IR/DiagnosticInfo.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/InstIterator.h"
#include "llvm/IR/PatternMatch.h"
#include "llvm/InitializePasses.h"
#include "llvm/Pass.h"
#include "llvm/Transforms/Utils/LowerAtomic.h"

using namespace llvm;

#define DEBUG_TYPE "riscv-check-atomics"
#define PASS_NAME "RISC-V check atomics"

STATISTIC(NumWidened, "Number of atomic operations widened to words");
STATISTIC(NumLocal, "Number of atomic operations on local data");

namespace {

class RISCVCheckAtomicsLegacy : public FunctionPass {
public:
  static char ID;

  RISCVCheckAtomicsLegacy() : FunctionPass(ID) {}

  StringRef getPassName() const override { return PASS_NAME; }

  void getAnalysisUsage(AnalysisUsage &AU) const override {
    AU.setPreservesCFG();
    AU.addRequired<TargetPassConfig>();
  }

  bool runOnFunction(Function &F) override;
};

} // namespace

/// Do an and, or or xor of a byte or halfword as one of the containing word,
/// with an operand that does not change the other bits. Other cores may write
/// those at the same time, so this is only possible with a single AMO. Returns
/// false if there is none.
static bool widenAtomicRMW(AtomicRMWInst &RMW, const DataLayout &DL) {
  AtomicRMWInst::BinOp Op = RMW.getOperation();
  Value *Operand = RMW.getValOperand();
  if (Op == AtomicRMWInst::Xchg) {
    // Storing zero or all ones is an and or an or, as when a flag is cleared.
    if (!Operand->getType()->isIntegerTy())
      return false;
    if (match(Operand, PatternMatch::m_Zero()))
      Op = AtomicRMWInst::And;
    else if (match(Operand, PatternMatch::m_AllOnes()))
      Op = AtomicRMWInst::Or;
  }
  if (Op != AtomicRMWInst::And && Op != AtomicRMWInst::Or &&
      Op != AtomicRMWInst::Xor)
    return false;

  IRBuilder<> B(&RMW);
  Type *WordTy = B.getInt32Ty();
  Value *Ptr = RMW.getPointerOperand();
  Type *IntPtrTy = DL.getIndexType(Ptr->getType());
  Value *WordPtr = B.CreateIntrinsic(
      Intrinsic::ptrmask, {Ptr->getType(), IntPtrTy},
      {Ptr, ConstantInt::getSigned(IntPtrTy, -4)}, nullptr, "word.ptr");
  Value *Shift = B.CreateShl(
      B.CreateAnd(B.CreateZExtOrTrunc(B.CreatePtrToAddr(Ptr), WordTy), 3), 3,
      "shift");
  Value *WordOperand = B.CreateShl(B.CreateZExt(Operand, WordTy), Shift);
  if (Op == AtomicRMWInst::And) {
    Value *Mask = B.CreateShl(B.getInt32(maskTrailingOnes<uint32_t>(
                                  DL.getTypeSizeInBits(Operand->getType()))),
                              Shift);
    WordOperand = B.CreateOr(WordOperand, B.CreateNot(Mask));
  }
  AtomicRMWInst *Word =
      B.CreateAtomicRMW(Op, WordPtr, WordOperand, Align(4), RMW.getOrdering(),
                        RMW.getSyncScopeID());
  Word->setVolatile(RMW.isVolatile());
  RMW.replaceAllUsesWith(
      B.CreateTrunc(B.CreateLShr(Word, Shift), RMW.getType()));
  RMW.eraseFromParent();
  ++NumWidened;
  return true;
}

namespace {
/// Where the memory of an atomic operation is.
struct MemoryKind {
  enum {
    Unknown,     ///< Not known, or not in local memory.
    Local,       ///< In the memory that is private to the core.
    MaybeLocal,  ///< Local or something else, depending on control flow.
    LocalExtern, ///< A global that is defined elsewhere, probably local.
  } Kind = Unknown;
  /// An object that is not Unknown.
  const Value *Object = nullptr;
};
} // namespace

/// Whether the linker scripts put this into the memory for data.
static bool isDataSection(StringRef Section) {
  for (StringRef Prefix : {".data", ".bss", ".sdata", ".sbss", ".rodata",
                           ".srodata", ".tdata", ".tbss"}) {
    StringRef Rest = Section;
    if (Rest.consume_front(Prefix) && (Rest.empty() || Rest.front() == '.'))
      return true;
  }
  return Section.empty();
}

static MemoryKind getMemoryKind(const Value *Ptr) {
  SmallVector<const Value *, 4> Objects;
  getUnderlyingObjects(Ptr, Objects, /*LI=*/nullptr, /*MaxLookup=*/0);
  MemoryKind Result;
  unsigned NumLocal = 0;
  for (const Value *V : Objects) {
    if (const auto *Arg = dyn_cast<Argument>(V);
        isa<AllocaInst>(V) || (Arg && Arg->hasPassPointeeByValueCopyAttr())) {
      Result.Object = V;
      ++NumLocal;
      continue;
    }
    const auto *GV = dyn_cast<GlobalValue>(V);
    if (!GV)
      continue;
    const auto *Var = dyn_cast_or_null<GlobalVariable>(GV->getAliaseeObject());
    if (!Var || Var->hasImplicitSection() || !isDataSection(Var->getSection()))
      continue;
    if (Var->isDeclaration())
      return {MemoryKind::LocalExtern, Var};
    Result.Object = Var;
    ++NumLocal;
  }
  if (NumLocal != 0)
    Result.Kind =
        NumLocal == Objects.size() ? MemoryKind::Local : MemoryKind::MaybeLocal;
  return Result;
}

/// Do an atomic operation on memory that nothing else accesses with plain loads
/// and stores.
static void lowerLocalAtomic(Instruction &I) {
  ++NumLocal;
  if (auto *Load = dyn_cast<LoadInst>(&I))
    return Load->setAtomic(AtomicOrdering::NotAtomic);
  if (auto *Store = dyn_cast<StoreInst>(&I))
    return Store->setAtomic(AtomicOrdering::NotAtomic);

  // No other core can synchronize with this operation, so it needs no fence
  // instructions. Still keep the compiler from moving other accesses across.
  auto *RMW = dyn_cast<AtomicRMWInst>(&I);
  auto *CmpXchg = dyn_cast<AtomicCmpXchgInst>(&I);
  AtomicOrdering Ordering =
      RMW ? RMW->getOrdering() : CmpXchg->getMergedOrdering();
  if (isStrongerThanMonotonic(Ordering)) {
    LLVMContext &Ctx = I.getContext();
    new FenceInst(Ctx, Ordering, SyncScope::SingleThread, I.getIterator());
    new FenceInst(Ctx, Ordering, SyncScope::SingleThread,
                  std::next(I.getIterator()));
  }
  if (RMW)
    lowerAtomicRMWInst(RMW);
  else
    lowerAtomicCmpXchgInst(CmpXchg);
}

static bool checkAtomics(Function &F, const RISCVSubtarget &ST) {
  // Without forced-atomics, atomics are only used if the CPU has them all.
  if (!ST.hasNoAtomicLibcalls() || !ST.hasForcedAtomics())
    return false;

  const DataLayout &DL = F.getDataLayout();
  bool Changed = false;
  // One operation in the source can be several here, for example in Rust, where
  // compare_exchange has a branch for each memory ordering.
  SmallSet<std::pair<const DILocation *, std::string>, 4> Reported;
  auto RejectWith = [&](Instruction &I, const Twine &Message) {
    if (Reported.insert({I.getDebugLoc().get(), Message.str()}).second)
      F.getContext().diagnose(
          DiagnosticInfoUnsupported(F, Message, I.getDebugLoc()));
    I.replaceAllUsesWith(PoisonValue::get(I.getType()));
    I.eraseFromParent();
    Changed = true;
  };
  auto Reject = [&](Instruction &I, const Twine &Operation) {
    RejectWith(I, Operation +
                      " is not supported: this CPU has no instruction for it, "
                      "and it cannot be emulated correctly while other cores "
                      "use the same memory");
  };

  auto HasInterruptHandler = [&] {
    return any_of(*F.getParent(), [](const Function &G) {
      return G.hasFnAttribute("interrupt");
    });
  };
  // Returns true if there is nothing left to do for I.
  auto HandleLocalData = [&](Instruction &I) {
    // Plain loads and stores of up to a word are fine everywhere.
    const Value *Ptr = getLoadStorePointerOperand(&I);
    if (Ptr) {
      uint64_t Size = DL.getTypeStoreSize(getLoadStoreType(&I));
      if (Size <= ST.getXLen() / 8 && Size <= getLoadStoreAlignment(&I).value())
        return true;
    }
    if (auto *RMW = dyn_cast<AtomicRMWInst>(&I))
      Ptr = RMW->getPointerOperand();
    else if (auto *CmpXchg = dyn_cast<AtomicCmpXchgInst>(&I))
      Ptr = CmpXchg->getPointerOperand();
    MemoryKind Memory = getMemoryKind(Ptr);
    if (Memory.Kind == MemoryKind::Unknown)
      return false;

    std::string Name = Memory.Object->hasName()
                           ? ("'" + Memory.Object->getName() + "'").str()
                           : "an object";
    if (Memory.Kind == MemoryKind::LocalExtern)
      RejectWith(I,
                 "atomic operation on " + Name +
                     " is not supported: it is not defined here, and "
                     "probably in the core's local data memory, where atomic "
                     "instructions hang the core. If it isn't, give the "
                     "declaration a section");
    else if (Memory.Kind == MemoryKind::MaybeLocal)
      RejectWith(I,
                 "atomic operation on either " + Name +
                     " or an unknown address is not supported: the former is "
                     "in the core's local data memory, where atomic "
                     "instructions hang the core");
    else if (HasInterruptHandler())
      RejectWith(I,
                 "atomic operation on " + Name +
                     " is not supported in a program with interrupt "
                     "handlers: it is in the core's local data memory, where "
                     "atomic instructions hang the core");
    else
      lowerLocalAtomic(I);
    Changed = true;
    return true;
  };

  for (Instruction &I : make_early_inc_range(instructions(F))) {
    if (!I.isAtomic() || isa<FenceInst>(I))
      continue;
    if (ST.hasNoAMOOnLocalData() && HandleLocalData(I))
      continue;

    if (isa<AtomicCmpXchgInst>(I)) {
      Reject(I, "atomic compare-and-swap");
      continue;
    }

    auto *RMW = dyn_cast<AtomicRMWInst>(&I);
    Type *Ty = isa<StoreInst>(I) ? I.getOperand(0)->getType() : I.getType();
    StringRef Kind = isa<LoadInst>(I)    ? "load"
                     : isa<StoreInst>(I) ? "store"
                                         : "operation";
    uint64_t Size = DL.getTypeStoreSize(Ty);
    if (Size > ST.getXLen() / 8) {
      Reject(I, "atomic " + Kind + " of " + Twine(Size) + " bytes");
      continue;
    }
    Align Alignment = RMW ? RMW->getAlign() : getLoadStoreAlignment(&I);
    if (Alignment.value() < Size) {
      Reject(I, "misaligned atomic " + Kind);
      continue;
    }
    if (!RMW)
      continue;

    switch (RMW->getOperation()) {
    case AtomicRMWInst::Xchg:
    case AtomicRMWInst::Add:
    case AtomicRMWInst::Sub:
    case AtomicRMWInst::And:
    case AtomicRMWInst::Or:
    case AtomicRMWInst::Xor:
    case AtomicRMWInst::Max:
    case AtomicRMWInst::Min:
    case AtomicRMWInst::UMax:
    case AtomicRMWInst::UMin:
      if (ST.hasStdExtZaamo() && !ST.hasStdExtZalrsc() &&
          (Size >= 4 || ST.hasStdExtZabha()))
        continue;
      if (ST.hasStdExtZaamo() && Size < 4 && widenAtomicRMW(*RMW, DL)) {
        Changed = true;
        continue;
      }
      break;
    default:
      break;
    }
    Reject(I, "atomic " + AtomicRMWInst::getOperationName(RMW->getOperation()) +
                  " of " + Twine(Size) + (Size == 1 ? " byte" : " bytes"));
  }
  return Changed;
}

bool RISCVCheckAtomicsLegacy::runOnFunction(Function &F) {
  // Not subject to skipFunction: this is needed for correct diagnostics.
  auto &TM = getAnalysis<TargetPassConfig>().getTM<RISCVTargetMachine>();
  return checkAtomics(F, TM.getSubtarget<RISCVSubtarget>(F));
}

PreservedAnalyses RISCVCheckAtomicsPass::run(Function &F,
                                             FunctionAnalysisManager &) {
  return checkAtomics(F, TM->getSubtarget<RISCVSubtarget>(F))
             ? PreservedAnalyses::allInSet<CFGAnalyses>()
             : PreservedAnalyses::all();
}

char RISCVCheckAtomicsLegacy::ID = 0;

INITIALIZE_PASS_BEGIN(RISCVCheckAtomicsLegacy, DEBUG_TYPE, PASS_NAME, false,
                      false)
INITIALIZE_PASS_DEPENDENCY(TargetPassConfig)
INITIALIZE_PASS_END(RISCVCheckAtomicsLegacy, DEBUG_TYPE, PASS_NAME, false,
                    false)

FunctionPass *llvm::createRISCVCheckAtomicsLegacyPass() {
  return new RISCVCheckAtomicsLegacy();
}
