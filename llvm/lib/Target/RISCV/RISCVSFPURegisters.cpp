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
// Every operation in a kernel puts its own values into the registers, and what
// one of them has left there must not take registers away from the others. So
// this takes into account
//  - which registers a word overwrites, also if two words load a constant in
//    halves,
//  - that a word which is recorded is executed later, or never,
//  - which words a ttreplay plays,
//  - which registers the words between two operations use: only these are
//    reserved there, and those with a value that is still needed,
//  - whether a mop or a function can use the SFPU at all, and which registers
//    the templates of sfploadmacro can read. If the module is the whole
//    program, that is known, see RISCVSFPUWords.cpp.
//
// What still isn't known could read any register. It is only expected to read
// those with a writelreg, and only if a known word hasn't read it since then. A
// mop or an sfploadmacro isn't expected to read a register that got back the
// value that it had before, but a function or the caller is. The same is true
// for the words after an sfploadmacro if L7 says where the result of a template
// is, as this could be any register.
//
//===----------------------------------------------------------------------===//

#include "RISCVSFPU.h"
#include "llvm/IR/Dominators.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/InlineAsm.h"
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

/// The same for the lower and upper 16 bits. Words often load a constant into
/// them one after the other.
struct HalfMask {
  RegMask Low = 0, High = 0;

  bool operator!=(const HalfMask &O) const {
    return Low != O.Low || High != O.High;
  }
  HalfMask operator|(HalfMask O) const {
    return {RegMask(Low | O.Low), RegMask(High | O.High)};
  }
  HalfMask operator|(RegMask Regs) const {
    return *this | HalfMask{Regs, Regs};
  }
  HalfMask without(RegMask Regs) const {
    return {RegMask(Low & ~Regs), RegMask(High & ~Regs)};
  }
  RegMask any() const { return Low | High; }
};

/// The registers with a writelreg that nothing known has read since then.
struct UnreadMask {
  RegMask Regs = 0;
  /// Those of them for which the writelreg doesn't only restore the value that
  /// was there before.
  RegMask New = 0;
  /// The registers for which this is so whether or not something has read them.
  RegMask NewOrRead = 0;

  bool operator!=(const UnreadMask &O) const {
    return Regs != O.Regs || New != O.New || NewOrRead != O.NewOrRead;
  }
  UnreadMask operator|(UnreadMask O) const {
    return {RegMask(Regs | O.Regs), RegMask(New | O.New),
            RegMask(NewOrRead | O.NewOrRead)};
  }
  UnreadMask without(RegMask Read) const {
    return {RegMask(Regs & ~Read), RegMask(New & ~Read), NewOrRead};
  }
};

enum class Effect {
  None,
  /// readlreg or writelreg.
  Read,
  Write,
  /// Is or could be an SFPU instruction that isn't an intrinsic.
  Unknown,
  /// A function that isn't inlined.
  Call,
  /// One that is known not to use the SFPU.
  OtherCall,
  Return,
};

class NamedRegisters {
  Function &F;
  const uint32_t InstrBufAddress;
  /// Instructions before which all lanes are enabled.
  SmallPtrSet<const Instruction *, 32> AllEnabled;
  const ProgramWords Program;
  const ReplayedWords Replayed;
  /// Whether something can read registers after F has returned.
  const bool IsUsedAfter;
  DenseMap<const BasicBlock *, RegMask> LiveIn, WrittenOut;
  DenseMap<const BasicBlock *, UnreadMask> UnreadOut;
  DenseMap<const BasicBlock *, HalfMask> NeededIn;
  /// Words after an sfploadmacro whose templates can write any register, with
  /// no SFPU operation between them.
  SmallPtrSet<const Instruction *, 8> AfterMacro;
  /// The registers that instructions could read of which that isn't known.
  DenseMap<const Instruction *, UnreadMask> UnreadAt;
  AllocaInst *Slots[8] = {};
  /// What each lreg.get after a call returns.
  SmallVector<Instruction *> Results;

  void findUses(const Instruction &I, SmallVectorImpl<RegisterUse> &Uses) const;
  void getUses(const Instruction &I, SmallVectorImpl<RegisterUse> &Uses) const;
  void findAfterMacro();
  Effect getEffect(const Instruction &I, unsigned &Reg) const;
  const Instruction *getWrittenBack(const Instruction &I) const;
  bool isRestored(const Instruction &I) const;
  RegMask getLiveBefore(const Instruction &I, RegMask Live) const;
  HalfMask getNeededBefore(const Instruction &I, HalfMask Needed) const;
  RegMask getWrittenAfter(const Instruction &I, RegMask Written) const;
  UnreadMask getUnreadAfter(const Instruction &I, UnreadMask Unread) const;
  RegMask getLiveOut(const BasicBlock &BB) const;
  HalfMask getNeededOut(const BasicBlock &BB) const;
  RegMask getWrittenIn(const BasicBlock &BB) const;
  void computeUnread();
  void computeLiveness();
  void rewrite(BasicBlock &BB);
  void store(IRBuilder<> &B, Intrinsic::ID ID, unsigned Reg);
  void storePoison(IRBuilder<> &B, unsigned Reg);

public:
  NamedRegisters(Function &F, uint32_t InstrBufAddress)
      : F(F), InstrBufAddress(InstrBufAddress),
        Program(*F.getParent(), InstrBufAddress),
        Replayed(F, Program, InstrBufAddress),
        IsUsedAfter(Program.isSFPUUsedAfter(F)) {}
  void run();
};
} // namespace

/// Append what the unknown instruction I does with the registers to Uses.
void NamedRegisters::getUses(const Instruction &I,
                             SmallVectorImpl<RegisterUse> &Uses) const {
  findUses(I, Uses);
  bool IsAfterMacro = AfterMacro.contains(&I);
  for (RegisterUse &Use : Uses) {
    if (IsAfterMacro && !Use.IsUnknown)
      Use.ReadsResults = Use.Reads;
    IsAfterMacro |= Use.HasIndirectResult;
  }
}

/// Find the words for AfterMacro.
void NamedRegisters::findAfterMacro() {
  for (const BasicBlock &BB : F) {
    bool IsAfterMacro = false;
    for (const Instruction &I : BB) {
      unsigned Reg;
      if (getEffect(I, Reg) == Effect::Unknown) {
        if (IsAfterMacro)
          AfterMacro.insert(&I);
        SmallVector<RegisterUse, 1> Uses;
        findUses(I, Uses);
        for (const RegisterUse &Use : Uses)
          IsAfterMacro |= Use.HasIndirectResult;
      } else if (isa<CallBase>(I)) {
        IsAfterMacro = false;
      }
    }
  }
}

/// The same without ReadsResults.
void NamedRegisters::findUses(const Instruction &I,
                              SmallVectorImpl<RegisterUse> &Uses) const {
  // Inline assembly can name the registers that it uses.
  if (const auto *CB = dyn_cast<CallBase>(&I); CB && CB->isInlineAsm())
    for (const InlineAsm::ConstraintInfo &C :
         cast<InlineAsm>(CB->getCalledOperand())->ParseConstraints())
      if (any_of(C.Codes, [](StringRef Code) {
            return Code.size() == 4 && Code.starts_with("{L") &&
                   isDigit(Code[2]);
          })) {
        Uses.push_back(getRegisterUse(0, 0));
        return;
      }
  const PushedWord P = getPushedWord(I, InstrBufAddress);
  switch (P.Kind) {
  case PushedWord::Nothing:
    return;
  case PushedWord::Word:
  case PushedWord::MaybeWord:
    if (Program.canUseSFPU(P.Known))
      break;
    return;
  default:
    Uses.push_back(getRegisterUse(0, 0));
    return;
  }
  if (const auto It = Replayed.Played.find(&I); It != Replayed.Played.end()) {
    bool IsAllEnabled = AllEnabled.contains(&I);
    for (const KnownBits &Word : It->second) {
      const uint32_t One = Word.One.getZExtValue();
      const uint32_t Known = One | Word.Zero.getZExtValue();
      RegisterUse Use = Program.getRegisterUse(Word);
      if (!IsAllEnabled)
        Use.Overwrites = Use.OverwritesLow = Use.OverwritesHigh = 0;
      if (Use.MayAccess)
        Uses.push_back(Use);
      const LaneFlagEffect Effect = getLaneFlagEffect(One, Known);
      if (Effect != LaneFlagEffect::None && Effect != LaneFlagEffect::Read &&
          Effect != LaneFlagEffect::Expanded)
        IsAllEnabled = Effect == LaneFlagEffect::EnableAll;
    }
    return;
  }
  // What is only recorded can't read anything here.
  if (Replayed.Recorded.contains(&I))
    return;
  if (const auto It = Replayed.PlayedReads.find(&I);
      It != Replayed.PlayedReads.end()) {
    RegisterUse &Use = Uses.emplace_back();
    Use.MayAccess = true;
    Use.Reads = It->second;
    // The registers for operations aren't known yet.
    Use.Writes = 0xff;
    return;
  }
  RegisterUse Use = Program.getRegisterUse(P.Known);
  if (P.Kind == PushedWord::MaybeWord)
    Use = getRegisterUse(0, 0);
  const bool IsMaybeRecorded =
      Replayed.HasUnknownRecording || Replayed.MaybeRecorded.contains(&I);
  if (!AllEnabled.contains(&I) || IsMaybeRecorded)
    Use.Overwrites = Use.OverwritesLow = Use.OverwritesHigh = 0;
  if (!Use.MayAccess)
    return;
  Uses.push_back(Use);
  if (IsMaybeRecorded && !Use.IsUnknown)
    Uses.push_back(getRegisterUse(0, 0));
}

Effect NamedRegisters::getEffect(const Instruction &I, unsigned &Reg) const {
  if (isa<ReturnInst>(I))
    return IsUsedAfter ? Effect::Return : Effect::None;
  if (const auto *Store = dyn_cast<StoreInst>(&I))
    return Store->isVolatile() ? Effect::Unknown : Effect::None;
  const auto *CB = dyn_cast<CallBase>(&I);
  if (!CB)
    return Effect::None;
  if (CB->isInlineAsm())
    return Effect::Unknown;
  const auto *II = dyn_cast<IntrinsicInst>(CB);
  if (!II)
    return Program.canCallUseSFPU(*CB) ? Effect::Call : Effect::OtherCall;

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

/// If I is a writelreg that writes back what the instruction before it has read
/// from the same register, like in_use() of SFPI, return the latter.
const Instruction *NamedRegisters::getWrittenBack(const Instruction &I) const {
  unsigned Reg, ReadReg;
  if (getEffect(I, Reg) != Effect::Write)
    return nullptr;
  const Value *V = I.getOperand(0);
  const Instruction *Prev = I.getPrevNode();
  if (const auto *Cast = dyn_cast<BitCastInst>(V); Cast && Cast == Prev) {
    V = Cast->getOperand(0);
    Prev = Cast->getPrevNode();
  }
  return Prev && V == Prev && getEffect(*Prev, ReadReg) == Effect::Read &&
                 ReadReg == Reg
             ? Prev
             : nullptr;
}

/// Whether the writelreg I writes a value that was read from the same register
/// before. SFPI does this after a loop that uses the register.
bool NamedRegisters::isRestored(const Instruction &I) const {
  unsigned Reg, ReadReg;
  if (getEffect(I, Reg) != Effect::Write)
    return false;
  SmallPtrSet<const Value *, 4> Visited;
  SmallVector<const Value *, 4> Worklist = {I.getOperand(0)};
  while (!Worklist.empty()) {
    const auto *V = dyn_cast<Instruction>(Worklist.pop_back_val());
    if (!V)
      return false;
    if (!Visited.insert(V).second)
      continue;
    if (isa<BitCastInst, PHINode>(V))
      append_range(Worklist, V->operands());
    else if (getEffect(*V, ReadReg) != Effect::Read || ReadReg != Reg)
      return false;
  }
  return true;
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
HalfMask NamedRegisters::getNeededBefore(const Instruction &I,
                                         HalfMask Needed) const {
  unsigned Reg;
  switch (getEffect(I, Reg)) {
  case Effect::None:
  case Effect::OtherCall:
    return Needed;
  case Effect::Read: {
    const User *U = I.hasOneUse() ? *I.user_begin() : nullptr;
    if (isa_and_nonnull<BitCastInst>(U) && U->hasOneUse())
      U = *U->user_begin();
    const auto *Write = dyn_cast_or_null<Instruction>(U);
    return Write && getWrittenBack(*Write) == &I ? Needed : Needed | (1 << Reg);
  }
  case Effect::Write:
    // The register keeps its value.
    return getWrittenBack(I) ? Needed : Needed.without(1 << Reg);
  case Effect::Unknown: {
    SmallVector<RegisterUse, 1> Uses;
    getUses(I, Uses);
    // A sequence with sfploadmacro is a pipeline: if it reads a register before
    // it loads it, this is what it has loaded when it was played before. So
    // only expect that it reads a value by name there if this is the only
    // reader.
    const RegMask Unread = UnreadAt.lookup(&I).New;
    // After an sfploadmacro, a register could have the result of one of its
    // templates. A value by name is only expected if nothing has restored it.
    const RegMask NotNew = ~UnreadAt.lookup(&I).NewOrRead;
    RegMask Loaded = 0;
    for (const RegisterUse &Use : reverse(Uses)) {
      if (Use.IsUnknown) {
        Loaded |= Use.Overwrites;
        Needed = (Needed | RegMask(Unread & Use.Reads)).without(Use.Overwrites);
      } else if (Use.OverwritesLow || Use.OverwritesHigh) {
        Needed = {RegMask(Needed.Low & ~Use.OverwritesLow),
                  RegMask(Needed.High & ~Use.OverwritesHigh)};
      } else {
        Needed = Needed.without(Use.Overwrites) |
                 RegMask(Use.Reads & (Unread | ~Loaded) &
                         ~(Use.ReadsResults & NotNew));
      }
    }
    return Needed;
  }
  case Effect::Call:
  case Effect::Return:
    return HalfMask() | UnreadAt.lookup(&I).Regs;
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

/// The same for those that nothing known has read since the writelreg.
UnreadMask NamedRegisters::getUnreadAfter(const Instruction &I,
                                          UnreadMask Unread) const {
  unsigned Reg;
  switch (getEffect(I, Reg)) {
  default:
    return Unread;
  case Effect::Read:
    return Unread.without(1 << Reg);
  case Effect::Write: {
    if (getWrittenBack(I))
      return Unread;
    const RegMask Written = 1 << Reg;
    const bool IsNew = !isRestored(I);
    Unread.Regs |= Written;
    Unread.New |= IsNew ? Written : 0;
    Unread.NewOrRead = (Unread.NewOrRead & ~Written) | (IsNew ? Written : 0);
    return Unread;
  }
  case Effect::Unknown: {
    SmallVector<RegisterUse, 1> Uses;
    getUses(I, Uses);
    if (any_of(Uses, [](const RegisterUse &Use) { return Use.IsUnknown; }))
      return Unread;
    for (const RegisterUse &Use : Uses)
      Unread = Unread.without(Use.Reads);
    return Unread;
  }
  case Effect::Call:
    return UnreadMask();
  }
}

RegMask NamedRegisters::getLiveOut(const BasicBlock &BB) const {
  RegMask Live = 0;
  for (const BasicBlock *Succ : successors(&BB))
    Live |= LiveIn.lookup(Succ);
  return Live;
}

HalfMask NamedRegisters::getNeededOut(const BasicBlock &BB) const {
  HalfMask Needed;
  for (const BasicBlock *Succ : successors(&BB))
    Needed = Needed | NeededIn.lookup(Succ);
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
      UnreadMask Unread;
      for (const BasicBlock *Pred : predecessors(&BB))
        Unread = Unread | UnreadOut.lookup(Pred);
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
      RegMask Live = getLiveOut(BB), Written = getWrittenIn(BB);
      HalfMask Needed = getNeededOut(BB);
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
  RegMask Live = getLiveOut(BB);
  HalfMask Needed = getNeededOut(BB);
  for (Instruction &I : reverse(BB)) {
    const HalfMask NeededBefore = getNeededBefore(I, Needed);
    Insts.push_back({&I, Live, NeededBefore.any(), Needed.any()});
    Live = getLiveBefore(I, Live);
    Needed = NeededBefore;
  }

  RegMask Written = getWrittenIn(BB);
  auto ForEach = [](RegMask Regs, auto Fn) {
    for (unsigned Reg = 0; Reg != 8; ++Reg)
      if (Regs & (1 << Reg))
        Fn(Reg);
  };
  // For the first of several unknown instructions without SFPU operations
  // between them, the registers that they can use.
  DenseMap<const Instruction *, RegMask> UsedFrom;
  const Instruction *First = nullptr;
  for (const Instruction &I : BB) {
    unsigned Reg;
    if (getEffect(I, Reg) == Effect::Unknown && !I.isTerminator()) {
      SmallVector<RegisterUse, 1> Uses;
      getUses(I, Uses);
      if (!Uses.empty() && !First)
        First = &I;
      for (const RegisterUse &Use : Uses)
        UsedFrom[First] |= Use.Reads | Use.Writes;
    } else if (isa<CallBase>(I)) {
      First = nullptr;
    }
  }

  // The last of them, and the registers reserved there.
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
      SmallVector<RegisterUse, 1> Uses;
      getUses(*I, Uses);
      if (Uses.empty())
        continue;
      if (!Unknown) {
        // Values that are needed later are live in any case. The allocator
        // finds a solution more often if they stay where they are.
        Reserved = (Live | Written) & (UsedFrom.lookup(I) | NeededBefore);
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
    case Effect::OtherCall:
    case Effect::Return:
      // The value stays in the register, but LLVM expects that a call changes
      // all of them.
      ForEach(NeededBefore, [&](unsigned Reg) {
        if (!Slots[Reg] || (E != Effect::OtherCall && !(Written & (1 << Reg))))
          return;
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

void NamedRegisters::run() {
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
  assert(Used && "There are no named registers");

  findAllLanesEnabled(F, InstrBufAddress, AllEnabled);
  findAfterMacro();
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
}

bool RISCVSFPU::lowerNamedRegisters(Function &F, uint32_t InstrBufAddress) {
  auto IsNamed = [](const Instruction &I) {
    const auto *II = dyn_cast<IntrinsicInst>(&I);
    if (!II)
      return false;
    unsigned Operand;
    switch (II->getIntrinsicID()) {
    default:
      return false;
    case Intrinsic::riscv_tt_sfp_readlreg:
      Operand = 0;
      break;
    case Intrinsic::riscv_tt_sfp_writelreg:
      Operand = 1;
      break;
    }
    return cast<ConstantInt>(II->getArgOperand(Operand))->getZExtValue() < 8;
  };
  if (none_of(instructions(F), IsNamed))
    return false;
  NamedRegisters(F, InstrBufAddress).run();
  return true;
}
