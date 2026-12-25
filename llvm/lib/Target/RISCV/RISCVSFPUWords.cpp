//===-- RISCVSFPUWords.cpp - What pushed words do with the SFPU -----------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// A mop or ttreplay stands for instructions that were programmed or recorded
// somewhere else, and so does a call. Most of them have nothing to do with the
// SFPU, but values that a program has put into named registers would have to
// stay there up to the next one if it could be different.
//
// With LTO, the whole program is one module: the kernel, which begins at
// _start, and the library. Then everything that is written to the configuration
// of the MOP expander or pushed after a ttreplay that records can be found.
//
//===----------------------------------------------------------------------===//

#include "RISCVSFPU.h"
#include "llvm/ADT/PostOrderIterator.h"
#include "llvm/Analysis/ValueTracking.h"
#include "llvm/IR/InlineAsm.h"
#include "llvm/IR/InstIterator.h"
#include "llvm/IR/IntrinsicInst.h"
#include "llvm/IR/IntrinsicsRISCV.h"
#include "llvm/IR/Module.h"

using namespace llvm;
using namespace llvm::RISCVSFPU;

bool RISCVSFPU::isPush(Intrinsic::ID ID) {
  return ID == Intrinsic::riscv_tt_push || ID == Intrinsic::riscv_tt_push_const;
}

bool RISCVSFPU::isRuntimeFunction(StringRef Name) {
  if (is_contained({"memcpy", "memmove", "memset", "memcmp", "bcmp"}, Name))
    return true;
  // Arithmetic like __mulsi3 and __floatsisf.
  if (!Name.consume_front("__") ||
      !all_of(Name, [](char C) { return isLower(C) || isDigit(C); }))
    return false;
  Name = Name.rtrim("23");
  return Name.ends_with("si") || Name.ends_with("di") || Name.ends_with("sf") ||
         Name.ends_with("df");
}

bool RISCVSFPU::isMopConfig(const Value *Ptr, const DataLayout &DL,
                            uint64_t Size) {
  // The first two words are the numbers of iterations.
  constexpr uint32_t Config = 0xffb80000, Begin = 8, End = 36;
  // LLVM can merge stores to different addresses.
  SmallVector<const Value *, 4> Objects;
  getUnderlyingObjects(Ptr, Objects);
  return any_of(Objects, [&](const Value *Object) {
    const auto *Op = dyn_cast<Operator>(Object);
    if (!Op || Op->getOpcode() != Instruction::IntToPtr)
      return false;
    const auto *C = dyn_cast<ConstantInt>(Op->getOperand(0));
    if (!C)
      return false;
    int64_t Offset = 0;
    const uint32_t Address = C->getZExtValue() - Config;
    if (GetPointerBaseWithConstantOffset(Ptr, Offset, DL) != Object)
      // The offset isn't constant.
      return Address < End;
    const uint32_t At = Address + static_cast<uint32_t>(Offset);
    return At < End && At + Size > Begin;
  });
}

bool RISCVSFPU::parseInlineAsm(const CallBase &CB, uint32_t InstrBufAddress,
                               SmallVectorImpl<uint32_t> &Words) {
  const auto *Asm = cast<InlineAsm>(CB.getCalledOperand());
  const InlineAsm::ConstraintInfoVector Constraints = Asm->ParseConstraints();
  // Return the argument for an input operand.
  auto GetArg = [&](unsigned Index) -> const Value * {
    unsigned Arg = 0;
    for (const InlineAsm::ConstraintInfo &C : Constraints) {
      if (C.Type == InlineAsm::isClobber || C.Type == InlineAsm::isLabel)
        break;
      const bool HasArg = C.Type == InlineAsm::isInput || C.isIndirect;
      if (Index-- == 0)
        return HasArg && !C.isIndirect ? CB.getArgOperand(Arg) : nullptr;
      Arg += HasArg;
    }
    return nullptr;
  };
  auto GetOperand = [&](unsigned Index) -> std::optional<int64_t> {
    const auto *C = dyn_cast_or_null<ConstantInt>(GetArg(Index));
    return C ? std::optional(C->getSExtValue()) : std::nullopt;
  };
  auto IsOtherAddress = [&](unsigned Index) {
    const Value *Ptr = GetArg(Index);
    return Ptr && Ptr->getType()->isPointerTy() &&
           getStoreTarget(Ptr, InstrBufAddress) == StoreTarget::Other &&
           !isMopConfig(Ptr, CB.getDataLayout());
  };
  return parseInlineAsm(Asm->getAsmString(), GetOperand, IsOtherAddress, Words);
}

PushedWord RISCVSFPU::getPushedWord(const Instruction &I,
                                    uint32_t InstrBufAddress) {
  using Kind = PushedWord::KindTy;
  auto GetWord = [&](Kind K, const Value *V) -> PushedWord {
    if (!V->getType()->isIntegerTy(32))
      return {Kind::Anything};
    return {K, getKnownWord(V, I.getDataLayout())};
  };

  if (const auto *Store = dyn_cast<StoreInst>(&I)) {
    if (!Store->isVolatile())
      return {};
    const Value *V = Store->getValueOperand();
    switch (getStoreTarget(Store->getPointerOperand(), InstrBufAddress)) {
    case StoreTarget::InstrBuf:
      return GetWord(Kind::Word, V);
    case StoreTarget::Other:
      return {};
    case StoreTarget::Unknown:
      if (I.getDataLayout().getTypeStoreSize(V->getType()) < 4)
        return {};
      return GetWord(Kind::MaybeWord, V);
    }
  }
  const auto *CB = dyn_cast<CallBase>(&I);
  if (!CB)
    return {};
  if (CB->isInlineAsm()) {
    SmallVector<uint32_t, 4> Words;
    if (!parseInlineAsm(*CB, InstrBufAddress, Words))
      return {Kind::Anything};
    if (Words.empty())
      return {};
    // Nothing in programs has several.
    if (Words.size() > 1)
      return {Kind::Anything};
    return {Kind::Word, KnownBits::makeConstant(APInt(32, Words.front()))};
  }
  const auto *II = dyn_cast<IntrinsicInst>(CB);
  if (!II) {
    const Function *Callee = CB->getCalledFunction();
    return {Callee && isRuntimeFunction(Callee->getName()) ? Kind::Nothing
                                                           : Kind::Call};
  }
  if (isPush(II->getIntrinsicID()))
    return GetWord(Kind::Word, II->getArgOperand(0));
  if (Intrinsic::getBaseName(II->getIntrinsicID())
          .starts_with("llvm.riscv.tt."))
    return {Kind::Operation};
  return {};
}

namespace {
/// The fields of a ttreplay of which all bits are known.
struct Replay {
  unsigned Start, Length;
  bool IsLoad, IsExec;

  explicit Replay(uint32_t Word)
      : Start(Word >> 14 & 0x1f), Length(Word >> 4 & 0x3f), IsLoad(Word & 1),
        IsExec(Word & 2) {
    if (Length == 0)
      Length = 64;
  }
  uint32_t getSlots() const {
    // After the last slot comes the first one.
    if (Start + Length > NumReplaySlots)
      return ~0u;
    return maskTrailingOnes<uint32_t>(Length) << Start;
  }
};
} // namespace

bool ProgramWords::canUseSFPU(const KnownBits &Word) const {
  if ((Word.One | Word.Zero).countl_one() < 8)
    return true;
  const TensixWord W = {static_cast<uint32_t>(Word.One.getZExtValue())};
  switch (W.getOpcode()) {
  case OP_MOP:
    return CanMopUseSFPU;
  case OP_REPLAY:
    // One that records does nothing by itself.
    if (Word.One[0])
      return false;
    return !Word.isConstant() || (Replay(W.Bits).getSlots() & SFPUSlots);
  case OP_SFPCONFIG:
  case OP_SFPLOADMACRO:
    return true;
  case OP_SFPLOAD:
  case OP_SFPLOADI:
  case OP_SFPSTORE:
  case OP_SFPLUT:
    return CanExecuteTemplates || !Word.One.extractBits(4, 20).uge(12);
  default:
    return W.isSFPU() &&
           (CanExecuteTemplates || !Word.One.extractBits(4, 4).uge(12));
  }
}

RegisterUse ProgramWords::getRegisterUse(const KnownBits &Word) const {
  if (!canUseSFPU(Word))
    return RegisterUse();
  const uint32_t One = Word.One.getZExtValue();
  RegisterUse Use =
      RISCVSFPU::getRegisterUse(One, One | Word.Zero.getZExtValue());
  // One of its store instructions reads L0 without a template.
  if (Use.IsUnknown && One >> 24 == OP_SFPLOADMACRO) {
    Use.Reads = TemplateRegs | 1;
    Use.HasIndirectResult = HasIndirectTemplate;
  }
  return Use;
}

bool ProgramWords::canCallUseSFPU(const CallBase &CB) const {
  if (const Function *Callee = CB.getCalledFunction())
    return !isRuntimeFunction(Callee->getName()) &&
           (!IsWholeProgram || UsesSFPU.contains(Callee));
  return true;
}

bool ProgramWords::canCallRecord(const CallBase &CB) const {
  if (const Function *Callee = CB.getCalledFunction())
    return !isRuntimeFunction(Callee->getName()) &&
           (!IsWholeProgram || Records.contains(Callee));
  return true;
}

bool ProgramWords::isSFPUUsedAfter(const Function &F) const {
  if (!IsWholeProgram)
    return true;
  auto CanUse = [&](const Instruction &I) {
    const PushedWord P = getPushedWord(I, InstrBufAddress);
    switch (P.Kind) {
    case PushedWord::Nothing:
      return false;
    case PushedWord::Word:
    case PushedWord::MaybeWord:
      return canUseSFPU(P.Known);
    case PushedWord::Call:
      return canCallUseSFPU(cast<CallBase>(I));
    case PushedWord::Operation:
    case PushedWord::Anything:
      return true;
    }
    llvm_unreachable("Unknown kind of word");
  };

  SmallPtrSet<const Function *, 4> Visited = {&F};
  SmallVector<const Function *, 4> Worklist = {&F};
  while (!Worklist.empty()) {
    const Function *Callee = Worklist.pop_back_val();
    if (Callee->getName() == "_start")
      continue;
    for (const User *U : Callee->users()) {
      const auto *CB = dyn_cast<CallBase>(U);
      if (!CB || CB->getCalledFunction() != Callee)
        return true;
      // Look at what comes after the call.
      if (any_of(
              make_range(std::next(CB->getIterator()), CB->getParent()->end()),
              CanUse))
        return true;
      SmallPtrSet<const BasicBlock *, 16> Seen;
      SmallVector<const BasicBlock *> Blocks(successors(CB->getParent()));
      while (!Blocks.empty()) {
        const BasicBlock *BB = Blocks.pop_back_val();
        if (!Seen.insert(BB).second)
          continue;
        if (any_of(*BB, CanUse))
          return true;
        append_range(Blocks, successors(BB));
      }
      if (Visited.insert(CB->getFunction()).second)
        Worklist.push_back(CB->getFunction());
    }
  }
  return false;
}

/// V is stored to the configuration of the MOP expander.
void ProgramWords::visitMopConfig(const Value *V, uint32_t &PlayedSlots) {
  SmallVector<const Value *, 8> Worklist(1, V);
  SmallPtrSet<const Value *, 8> Visited;
  while (!Worklist.empty()) {
    V = Worklist.pop_back_val();
    if (!Visited.insert(V).second || isa<UndefValue>(V))
      continue;
    if (isa<PHINode, FreezeInst>(V)) {
      append_range(Worklist, cast<User>(V)->operands());
      continue;
    }
    if (const auto *Select = dyn_cast<SelectInst>(V)) {
      Worklist.push_back(Select->getTrueValue());
      Worklist.push_back(Select->getFalseValue());
      continue;
    }
    if (!V->getType()->isIntegerTy(32)) {
      IsWholeProgram = false;
      return;
    }
    const KnownBits Word = getKnownWord(V, M.getDataLayout());
    const uint32_t Bits = Word.One.getZExtValue();
    // Templates in a mop would be unusual.
    if ((Word.One | Word.Zero).countl_one() < 8 || TensixWord{Bits}.isSFPU())
      TemplateRegs = 0xff;
    if ((Word.One | Word.Zero).countl_one() < 8) {
      CanMopUseSFPU = CanMopRecord = true;
    } else if (Bits >> 24 != OP_REPLAY) {
      CanMopUseSFPU |= canUseSFPU(Word);
    } else if (!Word.isConstant() || (Bits & 1)) {
      CanMopRecord |= !Word.Zero[0];
      PlayedSlots = ~0u;
    } else {
      PlayedSlots |= Replay(Bits).getSlots();
    }
  }
}

/// An SFPU instruction that could be stored as a template.
void ProgramWords::visitTemplate(const KnownBits &Word) {
  const uint32_t Bits = Word.One.getZExtValue();
  const uint8_t Opcode = Bits >> 24;
  const bool IsLoad = Opcode == OP_SFPLOAD || Opcode == OP_SFPLOADI ||
                      Opcode == OP_SFPSTORE || Opcode == OP_SFPLUT;
  const unsigned VDShift = IsLoad ? 20 : 4;
  if (Word.extractBits(4, VDShift).getMaxValue().ult(12))
    return;
  // The number in the VD field will be one of those that sfploadmacro loads.
  const uint32_t Known = Bits | Word.Zero.getZExtValue();
  TemplateRegs |= RISCVSFPU::getRegisterUse(Bits & ~(0xfu << VDShift),
                                            Known | 0xfu << VDShift)
                      .Reads;
  HasIndirectTemplate |=
      (Opcode == OP_SFPMAD || Opcode == OP_SFPADD || Opcode == OP_SFPMUL) &&
      (Bits & 8);
}

/// An sfpconfig, of which these are the fields.
void ProgramWords::visitConfig(const KnownBits &Dest, const KnownBits &Mod,
                               const KnownBits &Imm, bool &SetsLaneConfig) {
  constexpr unsigned NumTemplates = 4, LaneConfig = 15;
  // A template that comes from L0.
  if (Dest.getMinValue().ult(NumTemplates))
    TemplateRegs = 0xff;
  // DISABLE_BACKDOOR_LOAD is bit 1. Without bit 0 of the modifier, the value
  // comes from L0. Whatever the operation is, it doesn't set bits that the
  // immediate doesn't have.
  if (Dest.getMaxValue() == LaneConfig)
    SetsLaneConfig |= !Mod.One[0] || !Imm.Zero[1];
}

/// Find out what BB records and writes to the configuration of the MOP
/// expander, and whether something leaves the program.
void ProgramWords::visit(const BasicBlock &BB, uint32_t &PlayedSlots,
                         bool &SetsLaneConfig) {
  const DataLayout &DL = M.getDataLayout();
  auto IsSpecial = [&](const Value *Ptr) {
    return Ptr->getType()->isPointerTy() &&
           (isMopConfig(Ptr, DL) ||
            getStoreTarget(Ptr, InstrBufAddress) == StoreTarget::InstrBuf);
  };
  // What is still to be recorded, and where.
  unsigned Left = 0, Slot = 0;
  auto EndRecording = [&] {
    if (Left > 0)
      SFPUSlots |= maskTrailingOnes<uint32_t>(Left) << Slot;
    Left = 0;
  };

  for (const Instruction &I : BB) {
    if (const auto *Store = dyn_cast<StoreInst>(&I)) {
      const Value *V = Store->getValueOperand();
      if (IsSpecial(V))
        IsWholeProgram = false;
      if (isMopConfig(Store->getPointerOperand(), DL,
                      DL.getTypeStoreSize(V->getType())))
        visitMopConfig(V, PlayedSlots);
    } else if (const auto *CB = dyn_cast<CallBase>(&I);
               CB && !CB->isInlineAsm()) {
      if (!CB->onlyReadsMemory() && any_of(CB->args(), IsSpecial))
        IsWholeProgram = false;
    }

    const PushedWord P = getPushedWord(I, InstrBufAddress);
    switch (P.Kind) {
    case PushedWord::Nothing:
      continue;
    case PushedWord::Operation: {
      EndRecording();
      const auto &II = cast<IntrinsicInst>(I);
      auto GetArg = [&](unsigned Arg) {
        return computeKnownBits(II.getArgOperand(Arg), DL);
      };
      if (II.getIntrinsicID() == Intrinsic::riscv_tt_sfp_writeconfig)
        visitConfig(GetArg(1), GetArg(2), KnownBits(32), SetsLaneConfig);
      if (II.getIntrinsicID() == Intrinsic::riscv_tt_sfp_writeconfig_i)
        visitConfig(GetArg(1), GetArg(2), GetArg(0), SetsLaneConfig);
      continue;
    }
    case PushedWord::Call: {
      EndRecording();
      const auto &CB = cast<CallBase>(I);
      const Function *Callee = CB.getCalledFunction();
      // One that doesn't return has no effect on what comes later.
      if ((!Callee || Callee->isDeclaration() || Callee->isInterposable()) &&
          !CB.doesNotReturn())
        IsWholeProgram = false;
      continue;
    }
    case PushedWord::Anything:
      IsWholeProgram = false;
      return;
    case PushedWord::Word:
    case PushedWord::MaybeWord:
      break;
    }

    if ((P.Known.One | P.Known.Zero).countl_one() < 8) {
      IsWholeProgram = false;
      return;
    }
    const TensixWord W = {static_cast<uint32_t>(P.Known.One.getZExtValue())};
    const uint8_t Opcode = W.getOpcode();
    if (Opcode == OP_SFPCONFIG)
      visitConfig(P.Known.extractBits(4, 4), P.Known.extractBits(4, 0),
                  P.Known.extractBits(16, 8), SetsLaneConfig);
    else if (W.isSFPU() && Opcode != OP_SFPLOADMACRO)
      visitTemplate(P.Known);
    if (Opcode == OP_REPLAY || Opcode == OP_MOP ||
        P.Kind == PushedWord::MaybeWord)
      EndRecording();
    if (Left > 0) {
      if (W.isSFPU())
        SFPUSlots |= 1u << Slot;
      ++Slot;
      --Left;
      continue;
    }
    if (Opcode != OP_REPLAY || P.Known.Zero[0])
      continue;
    const Replay R(W.Bits);
    if (!P.Known.isConstant() || P.Kind != PushedWord::Word ||
        R.Start + R.Length > NumReplaySlots) {
      SFPUSlots = ~0u;
      continue;
    }
    Slot = R.Start;
    Left = R.Length;
  }
  // The caller's instructions would be recorded.
  if (Left > 0 && isa<ReturnInst>(BB.getTerminator()))
    IsWholeProgram = false;
  EndRecording();
}

ProgramWords::ProgramWords(const Module &M, uint32_t InstrBufAddress)
    : M(M), InstrBufAddress(InstrBufAddress) {
  const Function *Start = M.getFunction("_start");
  IsWholeProgram = Start && !Start->isDeclaration();
  uint32_t PlayedSlots = 0;
  bool SetsLaneConfig = false;
  for (const Function &F : M)
    for (const BasicBlock &BB : F)
      if (IsWholeProgram)
        visit(BB, PlayedSlots, SetsLaneConfig);
  if (!IsWholeProgram) {
    CanMopUseSFPU = CanMopRecord = true;
    SFPUSlots = ~0u;
    TemplateRegs = 0xff;
    return;
  }
  CanMopUseSFPU |= (PlayedSlots & SFPUSlots) != 0;
  // An sfpconfig in a mop would be unusual.
  CanExecuteTemplates = SetsLaneConfig || CanMopUseSFPU;

  // Find the functions that use the SFPU or the replay buffer, and then those
  // that call them.
  for (const Function &F : M)
    for (const Instruction &I : instructions(F)) {
      const PushedWord P = getPushedWord(I, InstrBufAddress);
      if (P.Kind == PushedWord::Operation)
        UsesSFPU.insert(&F);
      if (P.Kind != PushedWord::Word && P.Kind != PushedWord::MaybeWord)
        continue;
      if (canUseSFPU(P.Known))
        UsesSFPU.insert(&F);
      const uint8_t Opcode = P.Known.One.lshr(24).getZExtValue();
      if (Opcode == OP_MOP ? CanMopRecord
                           : Opcode == OP_REPLAY && !P.Known.Zero[0])
        Records.insert(&F);
    }
  auto AddCallers = [&](SmallPtrSetImpl<const Function *> &Functions) {
    SmallVector<const Function *> Worklist(Functions.begin(), Functions.end());
    while (!Worklist.empty())
      for (const User *U : Worklist.pop_back_val()->users()) {
        const auto *CB = dyn_cast<CallBase>(U);
        if (CB && Functions.insert(CB->getFunction()).second)
          Worklist.push_back(CB->getFunction());
      }
  };
  // An unknown function is handled at the call, but not in what contains it.
  for (const Function &F : M)
    for (const Instruction &I : instructions(F))
      if (const auto *CB = dyn_cast<CallBase>(&I);
          CB && !CB->isInlineAsm() && !CB->getCalledFunction()) {
        UsesSFPU.insert(&F);
        Records.insert(&F);
      }
  AddCallers(UsesSFPU);
  AddCallers(Records);
}

namespace {
/// What is known about the word in each slot.
struct ReplayBuffer {
  static constexpr uint8_t AnyRegister = 0xff;

  SmallVector<KnownBits, 0> Words =
      SmallVector<KnownBits, 0>(NumReplaySlots, KnownBits(32));
  /// The named registers that it can read.
  std::array<uint8_t, NumReplaySlots> Reads;
  bool IsReached = false;

  ReplayBuffer() { forget(); }
  void forget() { forget(0, NumReplaySlots); }
  void forget(unsigned Slot, unsigned Length, uint8_t Read = AnyRegister) {
    std::fill_n(Words.begin() + Slot, Length, KnownBits(32));
    std::fill_n(Reads.begin() + Slot, Length, Read);
  }
  bool merge(const ReplayBuffer &O) {
    if (!std::exchange(IsReached, true)) {
      Words = O.Words;
      Reads = O.Reads;
      return true;
    }
    bool Changed = false;
    for (auto [Word, Other] : zip_equal(Words, O.Words)) {
      const KnownBits Both = Word.intersectWith(Other);
      Changed |= Both != Word;
      Word = Both;
    }
    for (auto [Read, Other] : zip_equal(Reads, O.Reads)) {
      Changed |= (Other & ~Read) != 0;
      Read |= Other;
    }
    return Changed;
  }
};
} // namespace

static uint8_t getRead(const KnownBits &Word, const ProgramWords &Program) {
  const RegisterUse Use = Program.getRegisterUse(Word);
  return Use.IsUnknown ? ReplayBuffer::AnyRegister : Use.Reads;
}

/// The named registers that the next Length instructions can read, beginning
/// with operations at I. These could be of any length, but the user expects
/// that the last of them is in this block.
static uint8_t getRead(const Instruction &I, unsigned Length,
                       const ProgramWords &Program, uint32_t InstrBufAddress) {
  uint8_t Read = 0;
  for (const Instruction &J :
       make_range(I.getIterator(), I.getParent()->end())) {
    const PushedWord P = getPushedWord(J, InstrBufAddress);
    switch (P.Kind) {
    case PushedWord::Nothing:
      continue;
    case PushedWord::Operation: {
      const auto &II = cast<IntrinsicInst>(J);
      if (II.getIntrinsicID() == Intrinsic::riscv_tt_sfp_readlreg) {
        const uint64_t Reg =
            cast<ConstantInt>(II.getArgOperand(0))->getZExtValue();
        Read |= Reg < 8 ? 1u << Reg : 0;
      } else if (!Intrinsic::getBaseName(II.getIntrinsicID())
                      .starts_with("llvm.riscv.tt.sfp.")) {
        return ReplayBuffer::AnyRegister;
      }
      continue;
    }
    case PushedWord::Word:
      Read |= getRead(P.Known, Program);
      if (--Length == 0)
        return Read;
      continue;
    default:
      return ReplayBuffer::AnyRegister;
    }
  }
  return Read;
}

ReplayedWords::ReplayedWords(const Function &F, const ProgramWords &Program,
                             uint32_t InstrBufAddress) {
  auto IsInstructionKnown = [](const KnownBits &Word) {
    return (Word.One | Word.Zero).countl_one() >= 8;
  };
  auto Visit = [&](const BasicBlock &BB, ReplayBuffer &Buffer, bool IsLast) {
    // How many of the next words are recorded, or can be if IsCertain is false.
    unsigned Left = 0, Slot = 0;
    bool IsCertain = false, IsExec = false;
    const Instruction *Begin = nullptr;
    auto LoseCount = [&](uint8_t Read = ReplayBuffer::AnyRegister) {
      if (Left > 0 && IsCertain)
        Buffer.forget(Slot, Left, Read);
      IsCertain = false;
    };
    for (const Instruction &I : BB) {
      const PushedWord P = getPushedWord(I, InstrBufAddress);
      switch (P.Kind) {
      case PushedWord::Nothing:
        continue;
      case PushedWord::Operation:
        if (Left > 0 && IsCertain)
          LoseCount(getRead(I, Left, Program, InstrBufAddress));
        continue;
      case PushedWord::Call:
        LoseCount();
        if (Program.canCallRecord(cast<CallBase>(I)))
          Buffer.forget();
        continue;
      case PushedWord::Anything:
        LoseCount();
        Buffer.forget();
        HasUnknownRecording = true;
        continue;
      case PushedWord::Word:
      case PushedWord::MaybeWord:
        break;
      }

      const bool IsKnown = IsInstructionKnown(P.Known);
      const uint32_t Bits = P.Known.One.getZExtValue();
      const uint8_t Opcode = Bits >> 24;
      if (Opcode == OP_REPLAY || Opcode == OP_MOP ||
          P.Kind == PushedWord::MaybeWord || !IsKnown)
        LoseCount();
      if (!IsKnown) {
        Buffer.forget();
        HasUnknownRecording = true;
        continue;
      }
      if (Left > 0 && IsCertain) {
        Buffer.Words[Slot] = P.Known;
        Buffer.Reads[Slot] = getRead(P.Known, Program);
        if (IsLast && !IsExec)
          Recorded.insert(&I);
        ++Slot;
        if (--Left == 0 && IsLast)
          Recordings[Begin] = true;
        continue;
      }
      if (Left > 0 && IsLast && !IsExec)
        MaybeRecorded.insert(&I);
      if (Opcode == OP_MOP && Program.canMopRecord())
        Buffer.forget();
      if (Opcode != OP_REPLAY) {
        if (Left > 0 && Opcode != OP_MOP && P.Kind == PushedWord::Word)
          --Left;
        continue;
      }
      const Replay R(Bits);
      if (!P.Known.isConstant() || P.Kind != PushedWord::Word ||
          R.Start + R.Length > NumReplaySlots) {
        if (!P.Known.Zero[0]) {
          Buffer.forget();
          HasUnknownRecording = true;
        }
        continue;
      }
      if (R.IsLoad) {
        Slot = R.Start;
        Left = R.Length;
        IsCertain = true;
        IsExec = R.IsExec;
        Begin = &I;
        if (IsLast)
          Recordings[Begin] = false;
        continue;
      }
      const auto Words = ArrayRef(Buffer.Words).slice(R.Start, R.Length);
      if (IsLast && all_of(Words, IsInstructionKnown))
        Played[&I].assign(Words.begin(), Words.end());
      uint8_t Read = 0;
      for (uint8_t Slot : ArrayRef(Buffer.Reads).slice(R.Start, R.Length))
        Read |= Slot;
      if (IsLast && Read != ReplayBuffer::AnyRegister)
        PlayedReads[&I] = Read;
    }
    // The words that are missing would be in the next block.
    if (Left > 0 && IsCertain)
      HasUnknownRecording = true;
    LoseCount();
    if (!IsLast || !Begin || Recordings.lookup(Begin))
      return;
    // Assume that the recording ends in this block. It doesn't matter where if
    // nothing after its begin changes the flags.
    Recordings[Begin] =
        all_of(make_range(std::next(Begin->getIterator()), BB.end()),
               [&](const Instruction &I) {
                 const LaneFlagEffect Effect =
                     getLaneFlagEffect(I, InstrBufAddress);
                 return Effect == LaneFlagEffect::None ||
                        Effect == LaneFlagEffect::Read;
               });
  };

  DenseMap<const BasicBlock *, ReplayBuffer> AtBegin;
  ReplayBuffer &Entry = AtBegin[&F.getEntryBlock()];
  Entry.IsReached = true;
  Entry.forget();
  ReversePostOrderTraversal<const Function *> RPOT(&F);
  bool Changed;
  do {
    Changed = false;
    for (const BasicBlock *BB : RPOT) {
      ReplayBuffer Buffer = AtBegin[BB];
      Visit(*BB, Buffer, /*IsLast=*/false);
      for (const BasicBlock *Succ : successors(BB))
        Changed |= AtBegin[Succ].merge(Buffer);
    }
  } while (Changed);
  for (const BasicBlock *BB : RPOT) {
    ReplayBuffer Buffer = AtBegin[BB];
    Visit(*BB, Buffer, /*IsLast=*/true);
  }
}
