//===-- RISCVInlineSFPU.cpp - Inline functions of SFPU code ---------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// There is no calling convention for the vector unit (SFPU) of Tenstorrent's
// Tensix coprocessor. Its values can't be in memory, modifiers of instructions
// have to be constants, and functions start with all lanes enabled. So some
// functions are errors if they aren't inlined. Whether that happens shouldn't
// depend on their size or the optimization level.
//
// This pass finds these functions and marks them as alwaysinline:
// 1. Functions with an SFPU value as an argument or result, also in memory.
//    That is how C++ passes a class.
// 2. Functions with an argument that a modifier depends on.
// 3. Functions with SFPU operations that are called by a function which changes
//    the lane flags, because lanes could be disabled at the call.
//
// noinline is respected. Then the later errors explain what is wrong.
//
// A second pass marks loops that push or pop lane flags for complete unrolling.
// The depth of that stack has to be known at each instruction, and SFPI ends
// nested conditions with a loop, which clang -O1 wouldn't unroll.
//
//===----------------------------------------------------------------------===//

#include "RISCV.h"
#include "RISCVSFPU.h"
#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/SetVector.h"
#include "llvm/ADT/SmallPtrSet.h"
#include "llvm/ADT/Statistic.h"
#include "llvm/Analysis/LoopAnalysisManager.h"
#include "llvm/Analysis/LoopInfo.h"
#include "llvm/Analysis/ValueTracking.h"
#include "llvm/IR/InstIterator.h"
#include "llvm/IR/IntrinsicInst.h"
#include "llvm/IR/IntrinsicsRISCV.h"
#include "llvm/IR/Module.h"

using namespace llvm;

#define DEBUG_TYPE "riscv-inline-sfpu"

STATISTIC(NumMarked, "Number of functions marked as alwaysinline");
STATISTIC(NumLoops, "Number of loops marked for complete unrolling");

namespace {

class InlineSFPU {
  Module &M;

  /// What is known about a function, including those that are inlined into it.
  struct FunctionInfo {
    bool HasSFPU = false;
    bool ChangesFlags = false;
  };
  DenseMap<const Function *, FunctionInfo> Infos;
  /// Arguments that must be visible where the function is called.
  SmallPtrSet<const Argument *, 32> NeededArgs;
  bool Changed = false;

  void need(Value *V);
  void visit(Instruction &I, FunctionInfo &Info);
  bool mark(Function &F);

public:
  InlineSFPU(Module &M) : M(M) {}
  bool run();
};

} // namespace

/// Whether Ty is one or more SFPU values.
static bool isSFPU(const Type *Ty) {
  auto *VT = dyn_cast<FixedVectorType>(Ty);
  return VT && VT->getNumElements() >= 32 && VT->getNumElements() % 32 == 0 &&
         VT->getScalarSizeInBits() == 32;
}

static bool containsSFPU(const Type *Ty) {
  return Ty && (isSFPU(Ty) || any_of(Ty->subtypes(), containsSFPU));
}

/// The value V has to be known. Find the arguments that it depends on.
void InlineSFPU::need(Value *V) {
  SmallSetVector<Value *, 16> Worklist;
  Worklist.insert(V);
  for (unsigned Idx = 0; Idx != Worklist.size(); ++Idx) {
    Value *V = Worklist[Idx];
    if (auto *Arg = dyn_cast<Argument>(V)) {
      Changed |= NeededArgs.insert(Arg).second;
      continue;
    }
    auto *I = dyn_cast<Instruction>(V);
    if (!I)
      continue;
    Worklist.insert(I->op_begin(), I->op_end());
    // Which value it is depends on the branches.
    if (auto *Phi = dyn_cast<PHINode>(I))
      for (BasicBlock *BB : Phi->blocks())
        if (auto *Br = dyn_cast<CondBrInst>(BB->getTerminator()))
          Worklist.insert(Br->getCondition());
    // A variable depends on what is stored there.
    if (isa<AllocaInst>(I)) {
      SmallSetVector<User *, 16> Users(I->user_begin(), I->user_end());
      for (unsigned UserIdx = 0; UserIdx != Users.size(); ++UserIdx) {
        User *U = Users[UserIdx];
        if (isa<GetElementPtrInst, CastInst>(U))
          Users.insert(U->user_begin(), U->user_end());
        else if (auto *Store = dyn_cast<StoreInst>(U))
          Worklist.insert(Store->getValueOperand());
        else if (auto *Copy = dyn_cast<MemTransferInst>(U))
          Worklist.insert(Copy->getRawSource());
      }
    }
  }
}

void InlineSFPU::visit(Instruction &I, FunctionInfo &Info) {
  if (isa<LoadInst, StoreInst>(I) && isSFPU(getLoadStoreType(&I))) {
    need(getUnderlyingObject(getLoadStorePointerOperand(&I)));
    return;
  }

  auto *Call = dyn_cast<CallBase>(&I);
  if (!Call)
    return;

  if (auto *II = dyn_cast<IntrinsicInst>(Call)) {
    if (!Intrinsic::getBaseName(II->getIntrinsicID())
             .starts_with("llvm.riscv.tt.sfp."))
      return;
    Info.HasSFPU = true;
    Info.ChangesFlags |= RISCVSFPU::changesLaneFlags(*II);
    SmallVector<unsigned, 4> Args;
    RISCVSFPU::getConstantArgs(*II, Args);
    for (unsigned Arg : Args)
      need(II->getArgOperand(Arg));
    return;
  }

  Function *Callee = Call->getCalledFunction();
  if (!Callee || Callee->isDeclaration() || Callee == I.getFunction())
    return;
  for (auto [Param, Arg] : zip_first(Callee->args(), Call->args())) {
    // This finds arguments that are only copied, without the type.
    if (Arg->getType()->isPointerTy())
      if (auto *Alloca = dyn_cast<AllocaInst>(getUnderlyingObject(Arg)))
        if (containsSFPU(Alloca->getAllocatedType()))
          need(&Param);
    if (NeededArgs.contains(&Param))
      need(Arg);
  }

  const FunctionInfo CalleeInfo = Infos.lookup(Callee);
  Info.HasSFPU |= CalleeInfo.HasSFPU;
  if (Callee->hasFnAttribute(Attribute::AlwaysInline))
    Info.ChangesFlags |= CalleeInfo.ChangesFlags;
  else if (Info.ChangesFlags && CalleeInfo.HasSFPU)
    mark(*Callee);
}

bool InlineSFPU::mark(Function &F) {
  if (F.hasFnAttribute(Attribute::AlwaysInline) ||
      F.hasFnAttribute(Attribute::NoInline) || F.hasOptNone())
    return false;
  F.addFnAttr(Attribute::AlwaysInline);
  ++NumMarked;
  return Changed = true;
}

bool InlineSFPU::run() {
  bool AnyMarked = false;
  do {
    Changed = false;
    for (Function &F : M) {
      if (F.isDeclaration())
        continue;
      FunctionInfo Info = Infos.lookup(&F);
      // A second time, if that is where changes of the flags were found.
      const bool KnewFlags = Info.ChangesFlags;
      for (Instruction &I : instructions(F))
        visit(I, Info);
      FunctionInfo &Old = Infos[&F];
      Changed |= Old.HasSFPU != Info.HasSFPU || KnewFlags != Info.ChangesFlags;
      Old = Info;
      if (containsSFPU(F.getFunctionType()) ||
          any_of(F.args(), [&](const Argument &Arg) {
            return NeededArgs.contains(&Arg);
          }))
        AnyMarked |= mark(F);
    }
  } while (Changed);
  return AnyMarked;
}

PreservedAnalyses RISCVInlineSFPUPass::run(Module &M, ModuleAnalysisManager &) {
  // Most modules have no SFPU code.
  if (none_of(M, [](const Function &F) {
        return F.isIntrinsic() && F.getName().starts_with("llvm.riscv.tt.sfp.");
      }))
    return PreservedAnalyses::all();
  return InlineSFPU(M).run() ? PreservedAnalyses::none()
                             : PreservedAnalyses::all();
}

PreservedAnalyses RISCVUnrollSFPUPass::run(Loop &L, LoopAnalysisManager &,
                                           LoopStandardAnalysisResults &AR,
                                           LPMUpdater &) {
  // Follow one path to each block. The sum over all blocks could be different
  // if there are several with the same change, or if LLVM has merged some.
  auto GetChange = [&](const BasicBlock *BB) {
    int Change = 0;
    if (AR.LI.getLoopFor(BB) == &L)
      for (const Instruction &I : *BB)
        if (const auto *II = dyn_cast<IntrinsicInst>(&I))
          Change += RISCVSFPU::getStackChange(*II);
    return Change;
  };
  bool ChangesStack = false;
  SmallDenseMap<const BasicBlock *, int, 16> AtBegin = {{L.getHeader(), 0}};
  SmallVector<const BasicBlock *, 16> Worklist = {L.getHeader()};
  while (!Worklist.empty()) {
    const BasicBlock *BB = Worklist.pop_back_val();
    const int AtEnd = AtBegin.lookup(BB) + GetChange(BB);
    for (const BasicBlock *Succ : successors(BB)) {
      if (Succ == L.getHeader())
        ChangesStack |= AtEnd != 0;
      else if (L.contains(Succ) && AtBegin.try_emplace(Succ, AtEnd).second)
        Worklist.push_back(Succ);
    }
  }
  if (!ChangesStack)
    return PreservedAnalyses::all();

  // Clang disables unrolling for all loops at -O1.
  LLVMContext &Ctx = L.getHeader()->getContext();
  MDNode *Full = MDNode::get(Ctx, MDString::get(Ctx, "llvm.loop.unroll.full"));
  L.setLoopID(makePostTransformationMetadata(Ctx, L.getLoopID(),
                                             {"llvm.loop.unroll."}, {Full}));
  ++NumLoops;
  return PreservedAnalyses::all();
}
