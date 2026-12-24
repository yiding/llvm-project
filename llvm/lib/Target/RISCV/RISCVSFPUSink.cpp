//===-- RISCVSFPUSink.cpp - Compute SFPU values where they are used -------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// The operations for all lanes that only compute a value don't depend on where
// they are. So LLVM moves them out of loops, and computes the same value only
// once for several places. That is good within a piece of SFPU code. But a
// kernel usually has several of them, for example in a loop over tiles, with
// something else in between that needs the registers:
// - A function that is not inlined, which can overwrite all of them. Values
//   of the SFPU can't be spilled, so this would be an error.
// - SFPU operations that depend on the lane flags, or are instruction words.
//   These come from C++, which has its own values.
// - Instructions that are recorded for the replay buffer. An operation between
//   them would become a part of the recording, whose length is fixed.
//
// This undoes it for values that are live across such places: each use gets
// the value from an operation after the last of them, and outside of all loops
// that don't contain any. It stays where it is if there is nothing in between.
// This is for values that only depend on numbers. With others, the operands
// would be live there instead, which can be more. So those are only moved if
// they are at a bad place, where lanes may be disabled or within a recording.
//
// If lanes may be disabled at the use, the operation is put before the code
// that disabled them instead, so that this doesn't have to be undone for it.
//
//===----------------------------------------------------------------------===//

#include "RISCVSFPU.h"
#include "llvm/ADT/PostOrderIterator.h"
#include "llvm/ADT/SmallPtrSet.h"
#include "llvm/ADT/Statistic.h"
#include "llvm/Analysis/LoopInfo.h"
#include "llvm/IR/Dominators.h"
#include "llvm/IR/InstIterator.h"
#include "llvm/IR/IntrinsicInst.h"
#include "llvm/IR/IntrinsicsRISCV.h"

using namespace llvm;
using namespace llvm::RISCVSFPU;

#define DEBUG_TYPE "riscv-sfpu-sink"

STATISTIC(NumCopies, "Number of SFPU operations copied or moved to a use");

namespace {
class Sink {
  Function &F;
  const uint32_t InstrBufAddress;
  const DominatorTree DT;
  const LoopInfo LI;
  /// The instructions where other code needs the registers, and their blocks.
  SmallPtrSet<const Instruction *, 32> Barriers;
  SmallPtrSet<const BasicBlock *, 16> BlocksWithBarrier, BlocksWithCall;
  /// The instructions that could be in a recording.
  SmallPtrSet<const Instruction *, 16> Recorded;
  /// The places where it isn't known that all lanes are enabled.
  SmallPtrSet<const Instruction *, 32> NotEnabled;

  static bool isCall(const Instruction &I);
  bool isBarrier(const Instruction &I) const;
  bool isAnyBetween(const SmallPtrSetImpl<const BasicBlock *> &Blocks,
                    const BasicBlock &Dom, const BasicBlock &BB) const;
  bool shouldMove(const Instruction &I) const;
  Instruction *findPlace(Instruction &At, ArrayRef<Instruction *> Defs,
                         Instruction *&Def) const;
  bool visit(Instruction &I);
  bool replacePhis();

public:
  Sink(Function &F, uint32_t InstrBufAddress)
      : F(F), InstrBufAddress(InstrBufAddress), DT(F), LI(DT) {}
  bool run();
};
} // namespace

/// Whether I is an operation of the SFPU or on its values that can be at any
/// place, and more than once.
static bool canCopy(const Instruction &I) {
  if (isa<BitCastInst, ExtractValueInst>(I))
    return isSFPUType(EVT::getEVT(I.getType(), /*HandleUnknown=*/true));
  return isMovableOp(I);
}

/// Whether V can be computed again anywhere without a value in a register.
static bool isFromNumbers(const Value &V, unsigned MaxDepth = 8) {
  // Values, masks, and pairs of values.
  if (!V.getType()->isVectorTy() && !V.getType()->isStructTy())
    return true;
  const auto *I = dyn_cast<Instruction>(&V);
  if (!I)
    return isa<Constant>(V);
  return MaxDepth && canCopy(*I) && all_of(I->operands(), [&](const Use &U) {
           return isFromNumbers(*U, MaxDepth - 1);
         });
}

/// Whether A and B, which are from numbers, are the same computation. They can
/// be different instructions.
static bool isSame(const Value &A, const Value &B) {
  if (&A == &B)
    return true;
  const auto *IA = dyn_cast<Instruction>(&A), *IB = dyn_cast<Instruction>(&B);
  return IA && IB && canCopy(*IA) && IA->isSameOperationAs(IB) &&
         IA->hasSameSpecialState(IB) &&
         all_of(zip_equal(IA->operand_values(), IB->operand_values()),
                [](const auto &Ops) {
                  return isSame(*std::get<0>(Ops), *std::get<1>(Ops));
                });
}

/// Whether I calls a function that can overwrite all registers.
bool Sink::isCall(const Instruction &I) {
  const auto *CB = dyn_cast<CallBase>(&I);
  return CB && !isa<IntrinsicInst>(CB) && !CB->isInlineAsm() &&
         !CB->doesNotReturn();
}

bool Sink::isBarrier(const Instruction &I) const {
  if (isCall(I))
    return true;
  if (Recorded.contains(&I))
    switch (getPushedWord(I, InstrBufAddress).Kind) {
    case PushedWord::Word:
    case PushedWord::MaybeWord:
    case PushedWord::Anything:
      return true;
    default:
      break;
    }
  if (const auto *II = dyn_cast<IntrinsicInst>(&I)) {
    const Intrinsic::ID ID = II->getIntrinsicID();
    if (ID == Intrinsic::riscv_tt_sfp_writelreg)
      return true;
    if (ID == Intrinsic::riscv_tt_sfp_readlreg)
      // The others are constants.
      return cast<ConstantInt>(II->getArgOperand(0))->getZExtValue() < 8;
    if (Intrinsic::getBaseName(ID).starts_with("llvm.riscv.tt.sfp."))
      return isFlagOp(I);
  }
  switch (getLaneFlagEffect(I, InstrBufAddress)) {
  case LaneFlagEffect::None:
  // These are mostly instructions of other units.
  case LaneFlagEffect::Expanded:
  case LaneFlagEffect::Unknown:
  case LaneFlagEffect::Record:
    return false;
  default:
    return true;
  }
}

/// Whether one of Blocks is on any path from the end of Dom, which dominates
/// BB, to the start of BB.
bool Sink::isAnyBetween(const SmallPtrSetImpl<const BasicBlock *> &Blocks,
                        const BasicBlock &Dom, const BasicBlock &BB) const {
  SmallPtrSet<const BasicBlock *, 16> Seen;
  SmallVector<const BasicBlock *, 16> Worklist(predecessors(&BB));
  while (!Worklist.empty()) {
    const BasicBlock *Pred = Worklist.pop_back_val();
    if (Pred == &Dom || !DT.isReachableFromEntry(Pred) ||
        !Seen.insert(Pred).second)
      continue;
    // This includes all of BB if it is in a loop.
    if (Blocks.contains(Pred))
      return true;
    append_range(Worklist, predecessors(Pred));
  }
  return false;
}

/// Whether it is better to compute I again than to keep it across barriers.
bool Sink::shouldMove(const Instruction &I) const {
  return isFromNumbers(I) || NotEnabled.contains(&I) || Recorded.contains(&I);
}

/// Go back from At on the way that all paths to it have in common, up to one of
/// Defs or a barrier. In the first case, set Def. Otherwise return the place
/// before which to compute the value.
///
/// This is not in a recording, and where all lanes are enabled if there is such
/// a place, but never on the other side of a call.
Instruction *Sink::findPlace(Instruction &At, ArrayRef<Instruction *> Defs,
                             Instruction *&Def) const {
  auto IsGood = [&](const Instruction &I) {
    return !NotEnabled.contains(&I) && !Recorded.contains(&I);
  };
  // The best place is the first one after a barrier. If that isn't good, then
  // the first good one.
  Instruction *Place = &At, *Good = IsGood(At) ? &At : nullptr;
  Instruction *First = nullptr;
  unsigned Depth = LI.getLoopDepth(At.getParent());
  auto IsEnd = [&](bool HasCall) {
    if (!IsGood(*Place) && Good)
      Place = Good;
    if (!First)
      First = Place;
    return HasCall || IsGood(*Place);
  };
  for (Instruction *I = &At;;) {
    BasicBlock *BB = I->getParent();
    while (Instruction *Prev = I->getPrevNode()) {
      I = Prev;
      if (is_contained(Defs, I)) {
        // The end of this recording isn't known. It could include anything
        // before the use, but that is least likely after all of its words.
        if (Recorded.contains(I) && First)
          return First;
        Def = I;
        return nullptr;
      }
      if (Barriers.contains(I)) {
        if (IsEnd(isCall(*I)))
          return Place;
        Place = I;
      }
      if (!isa<PHINode>(I) && IsGood(*I) &&
          (!Good || LI.getLoopDepth(BB) <= LI.getLoopDepth(Good->getParent())))
        Good = I;
    }
    BasicBlock *Dom = DT.getNode(BB)->getIDom()->getBlock();
    const bool HasBarrier = isAnyBetween(BlocksWithBarrier, *Dom, *BB);
    if (HasBarrier && IsEnd(isAnyBetween(BlocksWithCall, *Dom, *BB)))
      return Place;
    I = Dom->getTerminator();
    // This can be an invoke or callbr.
    if (Barriers.contains(I)) {
      IsEnd(/*HasCall=*/true);
      return Place;
    }
    const unsigned New = LI.getLoopDepth(Dom);
    if (HasBarrier || New < Depth)
      Place = I;
    Depth = std::min(Depth, New);
  }
}

bool Sink::visit(Instruction &I) {
  SmallVector<std::pair<Instruction *, Use *>> Uses;
  for (Use &U : I.uses()) {
    auto *User = cast<Instruction>(U.getUser());
    if (auto *Phi = dyn_cast<PHINode>(User))
      User = Phi->getIncomingBlock(U)->getTerminator();
    if (DT.isReachableFromEntry(User->getParent()))
      Uses.push_back({User, &U});
  }
  // A use can take the value from another one that dominates it.
  llvm::stable_sort(Uses, [&](const auto &A, const auto &B) {
    const BasicBlock *BlockA = A.first->getParent(),
                     *BlockB = B.first->getParent();
    if (BlockA == BlockB)
      return A.first != B.first && A.first->comesBefore(B.first);
    return DT.getNode(BlockA)->getDFSNumIn() <
           DT.getNode(BlockB)->getDFSNumIn();
  });

  SmallVector<Instruction *> Defs = {&I};
  for (auto [User, U] : Uses) {
    Instruction *Def = nullptr;
    if (Instruction *Place = findPlace(*User, Defs, Def)) {
      Def = I.clone();
      Def->insertBefore(Place->getIterator());
      if (NotEnabled.contains(Place))
        NotEnabled.insert(Def);
      Defs.push_back(Def);
      ++NumCopies;
    }
    U->set(Def);
  }
  if (I.use_empty()) {
    NotEnabled.erase(&I);
    I.eraseFromParent();
  }
  return Defs.size() > 1;
}

/// Replace phis of values that are computed from the same numbers on all ways
/// to them. LLVM makes these if it needs the value there for something else.
bool Sink::replacePhis() {
  bool Changed = false;
  for (BasicBlock &BB : F) {
    if (!DT.isReachableFromEntry(&BB))
      continue;
    for (PHINode &Phi : make_early_inc_range(BB.phis())) {
      if (!isSFPUType(EVT::getEVT(Phi.getType(), /*HandleUnknown=*/true)))
        continue;
      auto *Value = dyn_cast<Instruction>(Phi.getIncomingValue(0));
      if (!Value || !isFromNumbers(*Value) ||
          !all_of(Phi.incoming_values(),
                  [&](const Use &U) { return isSame(*Value, *U); }))
        continue;
      // Copy what it is computed from, too. The numbers are available on all
      // ways, and so they are here.
      Instruction &Place = *BB.getFirstInsertionPt();
      SmallVector<Instruction *> Worklist;
      auto Copy = [&](Instruction &I, Instruction &Before) {
        Instruction *New = I.clone();
        New->insertBefore(Before.getIterator());
        if (Recorded.contains(&Place))
          Recorded.insert(New);
        Worklist.push_back(New);
        return New;
      };
      Phi.replaceAllUsesWith(Copy(*Value, Place));
      Phi.eraseFromParent();
      while (!Worklist.empty()) {
        Instruction *I = Worklist.pop_back_val();
        for (Use &U : I->operands())
          if (auto *Op = dyn_cast<Instruction>(U); Op && canCopy(*Op))
            U.set(Copy(*Op, *I));
      }
      Changed = true;
    }
  }
  return Changed;
}

bool Sink::run() {
  SmallVector<Instruction *> ToVisit;
  if (none_of(instructions(F), canCopy))
    return false;
  findMaybeRecorded(F, InstrBufAddress, Recorded);
  for (BasicBlock &BB : F) {
    if (!DT.isReachableFromEntry(&BB))
      continue;
    for (Instruction &I : BB)
      if (isBarrier(I)) {
        Barriers.insert(&I);
        BlocksWithBarrier.insert(&BB);
        if (isCall(I))
          BlocksWithCall.insert(&BB);
      }
  }
  if (Barriers.empty())
    return false;
  DT.updateDFSNumbers();
  bool Changed = replacePhis();
  findNotEnabled(F, InstrBufAddress, NotEnabled);
  // Users first, so that the operands of what is moved can follow.
  for (BasicBlock *BB : post_order(&F))
    for (Instruction &I : reverse(*BB))
      if (canCopy(I))
        ToVisit.push_back(&I);
  for (Instruction *I : ToVisit)
    Changed |= shouldMove(*I) && visit(*I);
  return Changed;
}

bool RISCVSFPU::sinkAllLanesOps(Function &F, uint32_t InstrBufAddress) {
  return Sink(F, InstrBufAddress).run();
}
