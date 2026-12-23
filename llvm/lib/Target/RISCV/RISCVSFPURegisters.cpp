//===-- RISCVSFPURegisters.cpp - SFPU registers with a name ---------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// llvm.riscv.tt.sfp.readlreg and writelreg connect values with instructions
// that use SFPU registers without the compiler knowing it: those that are
// pushed as a word or written in inline assembly, and those of other functions.
//
// LLVM has no physical registers in IR, and none that are live between basic
// blocks before register allocation. So the content of each named register
// becomes an ordinary value here, in SSA form. It is live for as long as the
// register is reserved, and thus keeps other values out of it. That the value
// really is in this register only matters where something else can see it.
// These places get one of the intrinsics llvm.riscv.tt.sfp.lreg.*, which allow
// only this register for their operand and result:
//
//   writelreg(%v, 1)                     %a = lreg.hold(%v, 1)
//   call void @llvm.riscv.tt.push(...)   %b = lreg.hold(%a, 1)
//                                        call void @llvm.riscv.tt.push(...)
//                                        %c = lreg.take(%b, 1)
//   %r = readlreg(1)                     ; %r is %c
//
// %b has no other use, so nothing but the unknown instruction is between its
// definition and its use, and it can stay in the register. If the register
// allocator moves it anyway, RISCVSFPU::checkRegisterMarkers reports an error.
//
//===----------------------------------------------------------------------===//

#include "RISCVSFPU.h"
#include "llvm/ADT/PostOrderIterator.h"
#include "llvm/IR/Dominators.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/InstIterator.h"
#include "llvm/IR/IntrinsicInst.h"
#include "llvm/IR/IntrinsicsRISCV.h"
#include "llvm/Transforms/Utils/PromoteMemToReg.h"

using namespace llvm;

namespace {
/// One bit for each of L0 to L7.
using RegMask = uint8_t;

enum class Effect {
  None,
  /// readlreg or writelreg.
  Read,
  Write,
  /// Might be or contain SFPU instructions that use registers.
  Unknown,
  /// A function that isn't inlined.
  Call,
  Return,
};

class NamedRegisters {
  Function &F;
  DenseMap<const BasicBlock *, RegMask> LiveIn, WrittenOut;
  AllocaInst *Slots[8] = {};

  RegMask getLiveOut(const BasicBlock &BB) const;
  RegMask getWrittenIn(const BasicBlock &BB) const;
  void computeLiveness();
  void rewrite(BasicBlock &BB);
  void store(IRBuilder<> &B, Intrinsic::ID ID, unsigned Reg);

public:
  NamedRegisters(Function &F) : F(F) {}
  bool run();
};
} // namespace

static Effect getEffect(const Instruction &I, unsigned &Reg) {
  if (isa<ReturnInst>(I))
    return Effect::Return;
  if (const auto *Store = dyn_cast<StoreInst>(&I))
    return Store->isVolatile() ? Effect::Unknown : Effect::None;
  const auto *CB = dyn_cast<CallBase>(&I);
  if (!CB)
    return Effect::None;
  if (CB->isInlineAsm())
    return Effect::Unknown;
  const auto *II = dyn_cast<IntrinsicInst>(CB);
  if (!II)
    return Effect::Call;

  switch (II->getIntrinsicID()) {
  case Intrinsic::riscv_tt_sfp_readlreg:
    Reg = cast<ConstantInt>(II->getArgOperand(0))->getZExtValue();
    return Reg < 8 ? Effect::Read : Effect::None;
  case Intrinsic::riscv_tt_sfp_writelreg:
    Reg = cast<ConstantInt>(II->getArgOperand(1))->getZExtValue();
    return Reg < 8 ? Effect::Write : Effect::None;
  }
  StringRef Name = Intrinsic::getBaseName(II->getIntrinsicID());
  return Name.starts_with("llvm.riscv.tt.") &&
                 !Name.starts_with("llvm.riscv.tt.sfp.") &&
                 II->mayHaveSideEffects()
             ? Effect::Unknown
             : Effect::None;
}

/// The registers that a readlreg after I can still read, given those after I.
static RegMask getLiveBefore(const Instruction &I, RegMask Live) {
  unsigned Reg;
  switch (getEffect(I, Reg)) {
  default:
    return Live;
  case Effect::Read:
    return Live | (1 << Reg);
  case Effect::Write:
    return Live & ~(1 << Reg);
  case Effect::Call:
    return 0;
  }
}

/// The registers with a writelreg but no readlreg since then, given those
/// before I. They are for something else that reads the register.
static RegMask getWrittenAfter(const Instruction &I, RegMask Written) {
  unsigned Reg;
  switch (getEffect(I, Reg)) {
  default:
    return Written;
  case Effect::Read:
    return Written & ~(1 << Reg);
  case Effect::Write:
    return Written | (1 << Reg);
  case Effect::Call:
    return 0;
  }
}

RegMask NamedRegisters::getLiveOut(const BasicBlock &BB) const {
  RegMask Live = 0;
  for (const BasicBlock *Succ : successors(&BB))
    Live |= LiveIn.lookup(Succ);
  return Live;
}

RegMask NamedRegisters::getWrittenIn(const BasicBlock &BB) const {
  RegMask Written = 0;
  for (const BasicBlock *Pred : predecessors(&BB))
    Written |= WrittenOut.lookup(Pred);
  return Written;
}

void NamedRegisters::computeLiveness() {
  bool Changed;
  do {
    Changed = false;
    for (const BasicBlock &BB : F) {
      RegMask Live = getLiveOut(BB), Written = getWrittenIn(BB);
      for (const Instruction &I : reverse(BB))
        Live = getLiveBefore(I, Live);
      for (const Instruction &I : BB)
        Written = getWrittenAfter(I, Written);
      Changed |= std::exchange(LiveIn[&BB], Live) != Live;
      Changed |= std::exchange(WrittenOut[&BB], Written) != Written;
    }
  } while (Changed);
}

/// Replace the content of Reg by the result of ID, for lreg.hold or lreg.take.
void NamedRegisters::store(IRBuilder<> &B, Intrinsic::ID ID, unsigned Reg) {
  Value *Old = B.CreateLoad(Slots[Reg]->getAllocatedType(), Slots[Reg]);
  B.CreateStore(B.CreateIntrinsic(ID, {Old, B.getInt32(Reg)}), Slots[Reg]);
}

void NamedRegisters::rewrite(BasicBlock &BB) {
  SmallVector<std::pair<Instruction *, RegMask>> LiveAfter;
  RegMask Live = getLiveOut(BB);
  for (Instruction &I : reverse(BB)) {
    LiveAfter.push_back({&I, Live});
    Live = getLiveBefore(I, Live);
  }

  RegMask Written = getWrittenIn(BB);
  auto ForEach = [](RegMask Regs, auto Fn) {
    for (unsigned Reg = 0; Reg != 8; ++Reg)
      if (Regs & (1 << Reg))
        Fn(Reg);
  };
  // The last of several unknown instructions without SFPU operations between
  // them, and the registers reserved there.
  Instruction *Unknown = nullptr;
  RegMask Reserved = 0;
  auto EndUnknown = [&] {
    if (Unknown) {
      IRBuilder<> B(Unknown->getNextNode());
      B.SetCurrentDebugLocation(Unknown->getDebugLoc());
      ForEach(Reserved, [&](unsigned Reg) {
        store(B, Intrinsic::riscv_tt_sfp_lreg_take, Reg);
      });
    }
    Unknown = nullptr;
  };

  for (auto [I, Live] : reverse(LiveAfter)) {
    IRBuilder<> B(I);
    unsigned Reg;
    Effect E = getEffect(*I, Reg);
    if (E == Effect::Unknown && !I->isTerminator()) {
      if (!Unknown) {
        Reserved = Live | Written;
        ForEach(Reserved, [&](unsigned Reg) {
          store(B, Intrinsic::riscv_tt_sfp_lreg_hold, Reg);
        });
      }
      Unknown = I;
      continue;
    }
    if (I->isTerminator() || isa<CallBase>(I))
      EndUnknown();

    switch (E) {
    case Effect::None:
    case Effect::Unknown:
      break;
    case Effect::Read: {
      Value *V = B.CreateLoad(Slots[Reg]->getAllocatedType(), Slots[Reg]);
      I->replaceAllUsesWith(B.CreateBitCast(V, I->getType()));
      break;
    }
    case Effect::Write:
      B.CreateStore(
          B.CreateBitCast(I->getOperand(0), Slots[Reg]->getAllocatedType()),
          Slots[Reg]);
      store(B, Intrinsic::riscv_tt_sfp_lreg_hold, Reg);
      break;
    case Effect::Call:
    case Effect::Return:
      ForEach(Written, [&](unsigned Reg) {
        Value *V = B.CreateLoad(Slots[Reg]->getAllocatedType(), Slots[Reg]);
        B.CreateIntrinsic(Intrinsic::riscv_tt_sfp_lreg_keep,
                          {V, B.getInt32(Reg)});
      });
      if (I->isTerminator())
        break;
      B.SetInsertPoint(I->getNextNode());
      B.SetCurrentDebugLocation(I->getDebugLoc());
      ForEach(Live, [&](unsigned Reg) {
        B.CreateStore(B.CreateIntrinsic(Intrinsic::riscv_tt_sfp_lreg_get,
                                        {B.getInt32(Reg)}),
                      Slots[Reg]);
      });
      break;
    }
    Written = getWrittenAfter(*I, Written);
    if (E == Effect::Read || E == Effect::Write)
      I->eraseFromParent();
  }
}

bool NamedRegisters::run() {
  RegMask Used = 0;
  DebugLoc FirstLoc;
  for (const Instruction &I : instructions(F)) {
    unsigned Reg;
    Effect E = getEffect(I, Reg);
    if (E != Effect::Read && E != Effect::Write)
      continue;
    if (!Used)
      FirstLoc = I.getDebugLoc();
    Used |= 1 << Reg;
  }
  if (!Used)
    return false;

  computeLiveness();

  BasicBlock &Entry = F.getEntryBlock();
  IRBuilder<> B(Entry.begin());
  auto *Ty = FixedVectorType::get(B.getInt32Ty(), 32);
  SmallVector<Instruction *, 8> Allocas;
  for (unsigned Reg = 0; Reg != 8; ++Reg)
    if (Used & (1 << Reg))
      Allocas.push_back(Slots[Reg] = B.CreateAlloca(Ty));
  RegMask LiveAtEntry = LiveIn.lookup(&Entry);

  for (BasicBlock &BB : F)
    rewrite(BB);

  // Take registers that are read first from where the caller left them.
  B.SetInsertPoint(Allocas.back()->getNextNode());
  B.SetCurrentDebugLocation(FirstLoc);
  for (unsigned Reg = 0; Reg != 8; ++Reg)
    if (LiveAtEntry & (1 << Reg))
      B.CreateStore(B.CreateIntrinsic(Intrinsic::riscv_tt_sfp_lreg_get,
                                      {B.getInt32(Reg)}),
                    Slots[Reg]);

  DominatorTree DT(F);
  PromoteMemToReg(Allocas, DT);
  return true;
}

bool RISCVSFPU::lowerNamedRegisters(Function &F) {
  return NamedRegisters(F).run();
}
