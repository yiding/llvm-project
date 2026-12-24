//===-- RISCVSFPURecordings.cpp - Keep recorded words together ------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// A ttreplay can record the next instructions, and has their number. If a
// program pushes them as words, no other instruction may get between them: it
// would be recorded, and the last word would not.
//
// Operations that only compute a value, such as the constant of an SFPU
// operation somewhere else in the block, have no order with the words in the
// DAG for instruction selection. So the words of a recording get a basic block
// of their own just before that. Later passes keep the order.
//
// The same is true for these operations in the IR: they can be anywhere, so
// also between the words. They are moved out before anything looks at
// recordings.
//
// Without optimization, a value that is live across a recording is an error
// after this, as it can't be kept in a register between blocks. That is better
// than a recording with other words.
//
//===----------------------------------------------------------------------===//

#include "RISCV.h"
#include "RISCVSFPU.h"
#include "RISCVTargetMachine.h"
#include "llvm/ADT/STLExtras.h"
#include "llvm/ADT/SetVector.h"
#include "llvm/ADT/Statistic.h"
#include "llvm/CodeGen/TargetPassConfig.h"
#include "llvm/IR/IntrinsicInst.h"
#include "llvm/IR/IntrinsicsRISCV.h"
#include "llvm/InitializePasses.h"
#include "llvm/Transforms/Utils/BasicBlockUtils.h"

using namespace llvm;
using namespace llvm::RISCVSFPU;

#define DEBUG_TYPE "riscv-sfpu-recordings"
#define PASS_NAME "RISC-V Tensix Recordings"

STATISTIC(NumSplit, "Number of recordings that got their own basic block");
STATISTIC(NumMoved, "Number of operations moved out of recordings");

namespace {
class RISCVSFPURecordingsLegacy : public FunctionPass {
public:
  static char ID;

  RISCVSFPURecordingsLegacy() : FunctionPass(ID) {}

  StringRef getPassName() const override { return PASS_NAME; }

  void getAnalysisUsage(AnalysisUsage &AU) const override {
    AU.addRequired<TargetPassConfig>();
  }

  bool runOnFunction(Function &F) override;
};
} // namespace

bool RISCVSFPU::isMovableOp(const Instruction &I) {
  const auto *II = dyn_cast<IntrinsicInst>(&I);
  return II && II->doesNotAccessMemory() &&
         Intrinsic::getBaseName(II->getIntrinsicID())
             .starts_with("llvm.riscv.tt.sfp.");
}

WordRecording RISCVSFPU::getWordRecording(Instruction &Begin,
                                          uint32_t InstrBufAddress) {
  const PushedWord First = getPushedWord(Begin, InstrBufAddress);
  const KnownBits &Known = First.Known;
  // The last bit is set for a recording.
  if (First.Kind != PushedWord::Word || Known.One.lshr(24) != OP_REPLAY ||
      Known.Zero[0])
    return {};
  // 0 stands for 64.
  const KnownBits Length = Known.extractBits(6, 4);
  unsigned Left = 64;
  if (Length.isConstant() && !Length.isZero())
    Left = Length.getConstant().getZExtValue();

  WordRecording R;
  for (Instruction &I :
       make_range(std::next(Begin.getIterator()), Begin.getParent()->end())) {
    if (isMovableOp(I))
      continue;
    const PushedWord::KindTy Kind = getPushedWord(I, InstrBufAddress).Kind;
    if (Kind == PushedWord::Nothing)
      continue;
    if (Kind != PushedWord::Word)
      break;
    R.End = &I;
    if (--Left == 0) {
      R.IsComplete = Known.One[0] && Length.isConstant();
      break;
    }
  }
  return R;
}

bool RISCVSFPU::moveOutOfRecordings(Function &F, uint32_t InstrBufAddress) {
  bool Changed = false;
  for (BasicBlock &BB : F) {
    if (none_of(BB, isMovableOp))
      continue;
    for (Instruction &I : BB) {
      const WordRecording R = getWordRecording(I, InstrBufAddress);
      // If it could have fewer or more instructions, the program may count
      // these operations.
      if (!R.IsComplete)
        continue;
      // What uses the values there has to follow, for example a bitcast.
      SetVector<Instruction *> ToMove;
      bool CanMove = true;
      for (Instruction &J : make_range(I.getIterator(), R.End->getIterator())) {
        const bool IsUser = any_of(J.operand_values(), [&](Value *V) {
          auto *Op = dyn_cast<Instruction>(V);
          return Op && ToMove.contains(Op);
        });
        if (!IsUser && !isMovableOp(J))
          continue;
        CanMove &= !J.mayReadOrWriteMemory() && !J.mayHaveSideEffects();
        ToMove.insert(&J);
      }
      if (!CanMove)
        continue;
      Instruction *After = R.End;
      for (Instruction *J : ToMove) {
        J->moveAfter(After);
        After = J;
        ++NumMoved;
        Changed = true;
      }
    }
  }
  return Changed;
}

static bool splitRecordings(Function &F, const RISCVTargetMachine &TM) {
  const auto &STI = TM.getSubtarget<RISCVSubtarget>(F);
  if (!STI.hasVendorXTTTensixBH())
    return false;
  const uint32_t InstrBufAddress = STI.getTensixInstrBufAddress();
  bool Changed = moveOutOfRecordings(F, InstrBufAddress);
  // The new blocks are visited, too.
  for (BasicBlock &BB : F) {
    if (none_of(BB, isMovableOp))
      continue;
    for (Instruction &I : BB) {
      Instruction *End = getWordRecording(I, InstrBufAddress).End;
      if (!End)
        continue;
      SplitBlock(&BB, std::next(End->getIterator()));
      if (&I != &BB.front())
        SplitBlock(&BB, I.getIterator());
      ++NumSplit;
      Changed = true;
      break;
    }
  }
  return Changed;
}

bool RISCVSFPURecordingsLegacy::runOnFunction(Function &F) {
  // Not subject to skipFunction: the program would be wrong without this.
  return splitRecordings(
      F, getAnalysis<TargetPassConfig>().getTM<RISCVTargetMachine>());
}

PreservedAnalyses RISCVSFPURecordingsPass::run(Function &F,
                                               FunctionAnalysisManager &) {
  return splitRecordings(F, *TM) ? PreservedAnalyses::none()
                                 : PreservedAnalyses::all();
}

char RISCVSFPURecordingsLegacy::ID = 0;

INITIALIZE_PASS_BEGIN(RISCVSFPURecordingsLegacy, DEBUG_TYPE, PASS_NAME, false,
                      false)
INITIALIZE_PASS_DEPENDENCY(TargetPassConfig)
INITIALIZE_PASS_END(RISCVSFPURecordingsLegacy, DEBUG_TYPE, PASS_NAME, false,
                    false)

FunctionPass *llvm::createRISCVSFPURecordingsLegacyPass() {
  return new RISCVSFPURecordingsLegacy();
}
