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
// A register can be reserved although its content isn't needed: SFPI's in_use()
// after some unknown instructions is a readlreg and writelreg, and in a loop
// the register would keep that value until the next iteration. Where the words
// that are pushed show that the content is overwritten before anything can read
// it, it is poison instead, and the register is free up to the next lreg.hold.
//
// What isn't known, like a mop or another function, could read any register. It
// is only expected to read those with a writelreg, and only if a known word
// hasn't read it since then. Otherwise a register that was used once would stay
// reserved up to the next mop, which is usually for something else.
//
//===----------------------------------------------------------------------===//

#include "RISCVSFPU.h"
#include "llvm/IR/Dominators.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/InstIterator.h"
#include "llvm/IR/IntrinsicInst.h"
#include "llvm/IR/IntrinsicsRISCV.h"
#include "llvm/Support/KnownBits.h"
#include "llvm/Transforms/Utils/PromoteMemToReg.h"

using namespace llvm;
using namespace llvm::RISCVSFPU;

namespace {
/// One bit for each of L0 to L7.
using RegMask = uint8_t;

enum class Effect {
  None,
  /// readlreg or writelreg.
  Read,
  Write,
  /// Is or could be an SFPU instruction that isn't an intrinsic.
  Unknown,
  /// A function that isn't inlined.
  Call,
  Return,
};

class NamedRegisters {
  Function &F;
  const uint32_t InstrBufAddress;
  /// Instructions before which all lanes are enabled.
  SmallPtrSet<const Instruction *, 32> AllEnabled;
  DenseMap<const BasicBlock *, RegMask> LiveIn, NeededIn, WrittenOut, UnreadOut;
  /// The registers that instructions could read of which that isn't known.
  DenseMap<const Instruction *, RegMask> UnreadAt;
  AllocaInst *Slots[8] = {};
  /// What each lreg.get after a call returns.
  SmallVector<Instruction *> Results;

  RegisterUse getUse(const Instruction &I) const;
  Effect getEffect(const Instruction &I, unsigned &Reg) const;
  RegMask getLiveBefore(const Instruction &I, RegMask Live) const;
  RegMask getNeededBefore(const Instruction &I, RegMask Needed) const;
  RegMask getWrittenAfter(const Instruction &I, RegMask Written) const;
  RegMask getUnreadAfter(const Instruction &I, RegMask Unread) const;
  RegMask getLiveOut(const BasicBlock &BB) const;
  RegMask getNeededOut(const BasicBlock &BB) const;
  RegMask getWrittenIn(const BasicBlock &BB) const;
  void computeUnread();
  void computeLiveness();
  void rewrite(BasicBlock &BB);
  void store(IRBuilder<> &B, Intrinsic::ID ID, unsigned Reg);
  void storePoison(IRBuilder<> &B, unsigned Reg);

public:
  NamedRegisters(Function &F, uint32_t InstrBufAddress)
      : F(F), InstrBufAddress(InstrBufAddress) {}
  bool run();
};
} // namespace

/// What an unknown instruction does with the registers.
RegisterUse NamedRegisters::getUse(const Instruction &I) const {
  const Value *Word;
  if (const auto *Store = dyn_cast<StoreInst>(&I)) {
    Word = Store->getValueOperand();
    switch (getStoreTarget(Store->getPointerOperand(), InstrBufAddress)) {
    case StoreTarget::InstrBuf:
      break;
    case StoreTarget::Other:
      return RegisterUse();
    case StoreTarget::Unknown:
      return getRegisterUse(0, 0);
    }
  } else if (const auto *II = dyn_cast<IntrinsicInst>(&I);
             II && II->getIntrinsicID() == Intrinsic::riscv_tt_push) {
    Word = II->getArgOperand(0);
  } else {
    return getRegisterUse(0, 0);
  }
  if (!Word->getType()->isIntegerTy(32))
    return getRegisterUse(0, 0);
  const KnownBits Known = getKnownWord(Word, F.getDataLayout());
  RegisterUse Use = getRegisterUse(Known.One.getZExtValue(),
                                   (Known.One | Known.Zero).getZExtValue());
  if (!AllEnabled.contains(&I))
    Use.Overwrites = 0;
  return Use;
}

Effect NamedRegisters::getEffect(const Instruction &I, unsigned &Reg) const {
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
RegMask NamedRegisters::getLiveBefore(const Instruction &I,
                                      RegMask Live) const {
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

/// The registers with a value that something after I might read, not only a
/// readlreg.
RegMask NamedRegisters::getNeededBefore(const Instruction &I,
                                        RegMask Needed) const {
  unsigned Reg;
  switch (getEffect(I, Reg)) {
  case Effect::None:
    return Needed;
  case Effect::Read:
    return Needed | (1 << Reg);
  case Effect::Write:
    return Needed & ~(1 << Reg);
  case Effect::Unknown: {
    const RegisterUse Use = getUse(I);
    if (Use.IsUnknown)
      return Needed | UnreadAt.lookup(&I);
    return (Needed & ~Use.Overwrites) | Use.Reads;
  }
  case Effect::Call:
  case Effect::Return:
    return UnreadAt.lookup(&I);
  }
  llvm_unreachable("Unknown effect");
}

/// The registers with a writelreg but no readlreg since then, given those
/// before I. They are for something else that reads the register.
RegMask NamedRegisters::getWrittenAfter(const Instruction &I,
                                        RegMask Written) const {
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

/// The registers with a writelreg that nothing known has read since then, given
/// those before I.
RegMask NamedRegisters::getUnreadAfter(const Instruction &I,
                                       RegMask Unread) const {
  unsigned Reg;
  switch (getEffect(I, Reg)) {
  default:
    return Unread;
  case Effect::Read:
    return Unread & ~(1 << Reg);
  case Effect::Write: {
    // SFPI's in_use() writes back what it has just read.
    const Value *V = I.getOperand(0);
    const Instruction *Prev = I.getPrevNode();
    if (const auto *Cast = dyn_cast<BitCastInst>(V); Cast && Cast == Prev) {
      V = Cast->getOperand(0);
      Prev = Cast->getPrevNode();
    }
    unsigned ReadReg;
    if (Prev && V == Prev && getEffect(*Prev, ReadReg) == Effect::Read &&
        ReadReg == Reg)
      return Unread;
    return Unread | (1 << Reg);
  }
  case Effect::Unknown: {
    const RegisterUse Use = getUse(I);
    return Use.IsUnknown ? Unread : Unread & ~Use.Reads;
  }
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

RegMask NamedRegisters::getNeededOut(const BasicBlock &BB) const {
  RegMask Needed = 0;
  for (const BasicBlock *Succ : successors(&BB))
    Needed |= NeededIn.lookup(Succ);
  return Needed;
}

RegMask NamedRegisters::getWrittenIn(const BasicBlock &BB) const {
  RegMask Written = 0;
  for (const BasicBlock *Pred : predecessors(&BB))
    Written |= WrittenOut.lookup(Pred);
  return Written;
}

void NamedRegisters::computeUnread() {
  bool Changed;
  do {
    Changed = false;
    for (const BasicBlock &BB : F) {
      RegMask Unread = 0;
      for (const BasicBlock *Pred : predecessors(&BB))
        Unread |= UnreadOut.lookup(Pred);
      for (const Instruction &I : BB) {
        unsigned Reg;
        const Effect E = getEffect(I, Reg);
        if (E == Effect::Unknown || E == Effect::Call || E == Effect::Return)
          UnreadAt[&I] = Unread;
        Unread = getUnreadAfter(I, Unread);
      }
      Changed |= std::exchange(UnreadOut[&BB], Unread) != Unread;
    }
  } while (Changed);
}

void NamedRegisters::computeLiveness() {
  bool Changed;
  do {
    Changed = false;
    for (const BasicBlock &BB : F) {
      RegMask Live = getLiveOut(BB), Needed = getNeededOut(BB),
              Written = getWrittenIn(BB);
      for (const Instruction &I : reverse(BB)) {
        Live = getLiveBefore(I, Live);
        Needed = getNeededBefore(I, Needed);
      }
      for (const Instruction &I : BB)
        Written = getWrittenAfter(I, Written);
      Changed |= std::exchange(LiveIn[&BB], Live) != Live;
      Changed |= std::exchange(NeededIn[&BB], Needed) != Needed;
      Changed |= std::exchange(WrittenOut[&BB], Written) != Written;
    }
  } while (Changed);
}

/// Replace the content of Reg by the result of ID, for lreg.hold or lreg.take.
void NamedRegisters::store(IRBuilder<> &B, Intrinsic::ID ID, unsigned Reg) {
  Value *Old = B.CreateLoad(Slots[Reg]->getAllocatedType(), Slots[Reg]);
  B.CreateStore(B.CreateIntrinsic(ID, {Old, B.getInt32(Reg)}), Slots[Reg]);
}

void NamedRegisters::storePoison(IRBuilder<> &B, unsigned Reg) {
  B.CreateStore(PoisonValue::get(Slots[Reg]->getAllocatedType()), Slots[Reg]);
}

void NamedRegisters::rewrite(BasicBlock &BB) {
  struct InstInfo {
    Instruction *I;
    RegMask LiveAfter, NeededBefore, NeededAfter;
  };
  SmallVector<InstInfo> Insts;
  RegMask Live = getLiveOut(BB), Needed = getNeededOut(BB);
  for (Instruction &I : reverse(BB)) {
    const RegMask NeededBefore = getNeededBefore(I, Needed);
    Insts.push_back({&I, Live, NeededBefore, Needed});
    Live = getLiveBefore(I, Live);
    Needed = NeededBefore;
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

  for (auto [I, Live, NeededBefore, NeededAfter] : reverse(Insts)) {
    IRBuilder<> B(I);
    unsigned Reg;
    Effect E = getEffect(*I, Reg);
    if (E == Effect::Unknown && !I->isTerminator()) {
      // Most words are not for the SFPU.
      const RegisterUse Use = getUse(*I);
      if (!Use.MayAccess)
        continue;
      if (!Unknown) {
        Reserved = Live | Written;
        ForEach(Reserved, [&, Needed = NeededBefore](unsigned Reg) {
          if (!(Needed & (1 << Reg)))
            storePoison(B, Reg);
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
      if (!(NeededAfter & (1 << Reg))) {
        storePoison(B, Reg);
        break;
      }
      B.CreateStore(
          B.CreateBitCast(I->getOperand(0), Slots[Reg]->getAllocatedType()),
          Slots[Reg]);
      store(B, Intrinsic::riscv_tt_sfp_lreg_hold, Reg);
      break;
    case Effect::Call:
    case Effect::Return:
      ForEach(Written & NeededBefore, [&](unsigned Reg) {
        Value *V = B.CreateLoad(Slots[Reg]->getAllocatedType(), Slots[Reg]);
        B.CreateIntrinsic(Intrinsic::riscv_tt_sfp_lreg_keep,
                          {V, B.getInt32(Reg)});
      });
      if (I->isTerminator())
        break;
      B.SetInsertPoint(I->getNextNode());
      B.SetCurrentDebugLocation(I->getDebugLoc());
      // A value from before must not stay in the slot, even if nothing needs
      // it. It can't be poison, because a phi of that and another value would
      // be replaced by the other one, which then is live across the call.
      for (unsigned Reg = 0; Reg != 8; ++Reg)
        if (Slots[Reg]) {
          Results.push_back(cast<Instruction>(B.CreateIntrinsic(
              Intrinsic::riscv_tt_sfp_lreg_get, {B.getInt32(Reg)})));
          B.CreateStore(Results.back(), Slots[Reg]);
        }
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

  findAllLanesEnabled(F, InstrBufAddress, AllEnabled);
  computeUnread();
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
  for (Instruction *Result : Results)
    if (Result->use_empty())
      Result->eraseFromParent();
  return true;
}

bool RISCVSFPU::lowerNamedRegisters(Function &F, uint32_t InstrBufAddress) {
  return NamedRegisters(F, InstrBufAddress).run();
}
