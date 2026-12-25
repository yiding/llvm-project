//===-- RISCVSFPULaneFlags.cpp - Which SFPU lanes are enabled -------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// This prepares functions that use the lane flags of the SFPU for instruction
// selection. See "Lane flags" in IntrinsicsRISCVXTTSFPU.td.
//
// 1. Conditions (cc.cmp, cc.logic and cc.apply) become instructions that change
//    the flags. This is done here because a condition is often passed through
//    functions and variables until it is applied, and those are gone by now.
//
// 2. The flags are followed through the function to report errors. At its start
//    all lanes are enabled and the stack is empty, and other functions rely on
//    the same. So this is also required at a return, and at a call that isn't
//    inlined, except for helper functions of the compiler and functions that
//    don't return. The state at a place is:
//    - Whether lanes may be disabled, now and for each element of the stack.
//      Everything that can disable lanes is assumed to do that. Only what sets
//      all flags enables them, or taking such flags from the stack.
//    - How many elements the stack has. It is an error if that depends on the
//      path, because then no later sfppopc can be right on both.
//    Instruction words of llvm.riscv.tt.push, inline assembly and stores to the
//    instruction buffer are decoded. If that isn't possible, assume that they
//    don't change anything for the purpose of errors. The programmer is
//    responsible for these. They end all knowledge about the flags for the
//    purpose of optimization.
//    In functions that only have operations for all lanes, nothing is checked.
//
//    Operations for all lanes, with or without a mask, can be in the same
//    function, usually because of inlining. Those that access state stay where
//    the program has them, and all lanes have to be enabled there. This is also
//    known then, whatever was before them. The others only compute a value, so
//    LLVM can have moved them to any place, even between changes of the flags.
//    Where lanes may be disabled, RISCVSFPUMasks.cpp saves the flags and
//    enables all lanes around them.
//
// 3. Changes of the flags without an effect are removed, and the outermost
//    condition doesn't use the stack: afterwards all lanes are enabled.
//
// 4. assign.lv is combined with the operation that computes the new value, or
//    becomes a cc.mov. It must not move past changes of the flags, but
//    instruction selection doesn't prevent that.
//
// 5. An instruction that overwrites one of its operands can only keep that one
//    in disabled lanes. If another value was asked for, it is merged into the
//    operand first.
//
//===----------------------------------------------------------------------===//

#include "RISCVSFPU.h"
#include "llvm/ADT/IntEqClasses.h"
#include "llvm/ADT/PostOrderIterator.h"
#include "llvm/ADT/Statistic.h"
#include "llvm/ADT/StringExtras.h"
#include "llvm/Analysis/ValueTracking.h"
#include "llvm/IR/DebugInfoMetadata.h"
#include "llvm/IR/DiagnosticInfo.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/InlineAsm.h"
#include "llvm/IR/InstIterator.h"
#include "llvm/IR/IntrinsicInst.h"
#include "llvm/IR/IntrinsicsRISCV.h"
#include "llvm/IR/PatternMatch.h"
#include "llvm/Support/KnownBits.h"
#include "llvm/Transforms/Utils/Local.h"

using namespace llvm;
using namespace llvm::RISCVSFPU;

#define DEBUG_TYPE "riscv-sfpu-lane-flags"

STATISTIC(NumFlagOpsRemoved, "Number of lane flag instructions removed");
STATISTIC(NumStackRemoved, "Number of sfppushc removed for outer conditions");
STATISTIC(NumSaved, "Number of times the flags are saved for all lanes");
STATISTIC(NumMerged, "Number of merges combined with an operation");
STATISTIC(NumOldValuesRemoved, "Number of unused old values removed");

namespace {
/// Operands of cc.cmp. The comparison has the numbers used by its immediate.
enum Comparison : unsigned { LT, GE, EQ, NE, GT, LE };
enum ComparisonType : unsigned { UInt, Int, SignMagnitude, Float };

/// A condition without negations, except in comparisons.
struct Condition {
  enum KindTy { Compare, And, Or } Kind = Compare;
  Comparison Cmp = LT;
  ComparisonType Type = Int;
  Value *A = nullptr, *B = nullptr;
  /// The comparison is done in more than one place.
  bool IsShared = false;
  std::vector<Condition> Children;
};

/// The lane flags at a place in the function, or an element of their stack.
struct Flags {
  /// Lanes may be disabled.
  bool IsMasked = false;
  /// An unknown instruction might have changed them.
  bool IsUnknown = false;
  /// They are the same as the element of the stack below. If there is none, all
  /// lanes are enabled.
  bool IsSameAsBelow = true;

  bool areAllEnabled() const { return !IsMasked && !IsUnknown; }
  bool operator==(const Flags &O) const {
    return IsMasked == O.IsMasked && IsUnknown == O.IsUnknown &&
           IsSameAsBelow == O.IsSameAsBelow;
  }
  void merge(const Flags &O) {
    IsMasked |= O.IsMasked;
    IsUnknown |= O.IsUnknown;
    IsSameAsBelow &= O.IsSameAsBelow;
  }
};

struct State {
  bool IsReached = false;
  /// Paths with a different number of elements on the stack lead here.
  bool IsInconsistent = false;
  /// An unknown instruction might have changed the stack.
  bool IsStackUnknown = false;
  /// Instructions here could be recorded, and not executed.
  bool IsRecording = false;
  Flags Current;
  SmallVector<Flags, 4> Stack;
  /// For each element, the number of the instruction that pushed it.
  SmallVector<unsigned, 4> PushedBy;

  bool merge(const State &O, IntEqClasses &SamePush);
};

struct EffectOf {
  LaneFlagEffect Kind;
  /// It needs an element on the stack.
  bool NeedsStack = false;
};

class LaneFlags {
  Function &F;
  const DataLayout &DL;
  const uint32_t InstrBufAddress;
  const bool IsOptimized;

  /// The state at the start of each block.
  DenseMap<const BasicBlock *, State> In;
  /// The blocks at whose end all lanes are enabled if the program is correct,
  /// because of what follows on every path. See findExpectedEnabled.
  DenseSet<const BasicBlock *> ExpectedAtEnd;
  /// Every instruction that pushes something on the stack has a number. Those
  /// that push an element for the same sfppopc are in one class.
  DenseMap<const Instruction *, unsigned> PushNumbers;
  IntEqClasses SamePush;
  /// What is recorded and played, if there are recordings.
  std::optional<ReplayedWords> Replayed;
  /// Don't report another error.
  const bool IsSilent;
  bool HasError = IsSilent;

  void report(const Instruction &I, const Twine &Msg);
  bool recordsNoFlags(const Instruction &Replay, uint32_t Word) const;
  void getEffects(const Instruction &I, SmallVectorImpl<EffectOf> &Out,
                  bool FindRecordings = false) const;
  bool changesFlags(const Instruction &I) const;
  bool changesFlagsBetween(const Instruction &From,
                           const Instruction &To) const;
  void advance(const Instruction &I, State &S) const;
  void findExpectedEnabled();
  bool isExpectedBefore(const Instruction &I, bool After) const;
  bool dependsOnFlags(const Instruction &I) const;
  void analyze();
  template <typename Fn> void forEachInst(Fn Visit);

  bool checkKinds();
  bool getCondition(Value *V, bool IsNegated, bool IsShared, Condition &Out,
                    unsigned &Size) const;
  void lowerConditions();
  void checkState();

  bool removeKnownEnabled();
  bool removeDeadChanges();
  bool removeEmptyPairs();
  void simplifyFlags();
  bool avoidStack();

  bool isOldObserved(const IntrinsicInst &Merge) const;
  void removeUnobservedOldValues();
  bool foldMerge(IntrinsicInst &Assign);
  void foldConstants();
  bool foldImmediates();
  void combineArithmetic();
  void lowerMerges();
  void lowerTiedOperands();

public:
  LaneFlags(Function &F, uint32_t InstrBufAddress, bool IsOptimized,
            bool IsSilent)
      : F(F), DL(F.getDataLayout()), InstrBufAddress(InstrBufAddress),
        IsOptimized(IsOptimized), IsSilent(IsSilent) {}
  /// Leave these out, as findMaybeRecorded knows all about them.
  SmallPtrSet<const Instruction *, 16> Ignored;
  void findReplayed();
  LaneFlagEffect getEffect(const Instruction &I,
                           bool FindRecordings = false) const;
  bool run();
  void findAllEnabled(SmallPtrSetImpl<const Instruction *> &Out);
  void findMasked(SmallPtrSetImpl<const Instruction *> &Out);
  void findNotEnabled(SmallPtrSetImpl<const Instruction *> &Out);
  void findMaybeRecorded(SmallPtrSetImpl<const Instruction *> &Out);
  unsigned enableForAllLanes();
};
} // namespace

static bool isMaskedOp(Intrinsic::ID ID) {
  return Intrinsic::getBaseName(ID).starts_with("llvm.riscv.tt.sfp.cc.");
}

/// Whether ID is one of the operations that are only defined for all lanes.
static bool isAllLanesOp(Intrinsic::ID ID) {
  return lookupSFPUCCIntrinsicByAllLanes(ID);
}

static Intrinsic::ID getIntrinsicID(const Value *V) {
  const auto *II = dyn_cast<IntrinsicInst>(V);
  return II ? II->getIntrinsicID() : Intrinsic::not_intrinsic;
}

bool RISCVSFPU::isFlagOp(const Instruction &I) {
  const Intrinsic::ID ID = getIntrinsicID(&I);
  return ID == Intrinsic::riscv_tt_sfp_assign_lv || (ID && isMaskedOp(ID));
}

AllLanesKind RISCVSFPU::getAllLanesKind(const Instruction &I) {
  const auto *II = dyn_cast<IntrinsicInst>(&I);
  if (!II)
    return AllLanesKind::None;
  const Intrinsic::ID ID = II->getIntrinsicID();
  if (const auto *Info = lookupSFPUCCIntrinsicByAllLanes(ID))
    return Info->IsState ? AllLanesKind::State : AllLanesKind::Value;
  if (!Intrinsic::getBaseName(ID).starts_with("llvm.riscv.tt.sfp.mask."))
    return AllLanesKind::None;
  if (!II->doesNotAccessMemory())
    return AllLanesKind::State;
  switch (ID) {
  // Nothing is computed where these are, only where the mask is used.
  case Intrinsic::riscv_tt_sfp_mask_cmp:
  case Intrinsic::riscv_tt_sfp_mask_cmp_i:
  case Intrinsic::riscv_tt_sfp_mask_and:
  case Intrinsic::riscv_tt_sfp_mask_or:
  case Intrinsic::riscv_tt_sfp_mask_xor:
  case Intrinsic::riscv_tt_sfp_mask_not:
  case Intrinsic::riscv_tt_sfp_mask_all:
    return AllLanesKind::None;
  default:
    return AllLanesKind::Value;
  }
}

static uint64_t getImm(const IntrinsicInst &II, unsigned Arg) {
  return cast<ConstantInt>(II.getArgOperand(Arg))->getZExtValue();
}

/// Whether a function might rely on the lane flags when it is called, or change
/// them.
static bool isOtherFunction(const CallBase &CB) {
  if (CB.isInlineAsm() || isa<IntrinsicInst>(CB) || CB.doesNotReturn())
    return false;
  const Function *Callee = CB.getCalledFunction();
  if (!Callee)
    return true;
  StringRef Name = Callee->getName();
  if (is_contained({"memcpy", "memmove", "memset", "memcmp", "bcmp"}, Name))
    return false;
  // Arithmetic like __mulsi3 and __floatsisf.
  if (!Name.consume_front("__") ||
      !all_of(Name, [](char C) { return isLower(C) || isDigit(C); }))
    return true;
  Name = Name.rtrim("23");
  return !(Name.ends_with("si") || Name.ends_with("di") ||
           Name.ends_with("sf") || Name.ends_with("df"));
}

/// Return the effect of an intrinsic that is only defined under the lane flags.
static LaneFlagEffect getMaskedEffect(const IntrinsicInst &II) {
  auto Word = [&](TensixOpcode Opcode, unsigned ModArg) {
    return getLaneFlagEffect(Opcode << 24 | getImm(II, ModArg));
  };
  switch (II.getIntrinsicID()) {
  default:
    return LaneFlagEffect::Read;
  case Intrinsic::riscv_tt_sfp_cc_cmp:
  case Intrinsic::riscv_tt_sfp_cc_logic:
    return LaneFlagEffect::None;
  case Intrinsic::riscv_tt_sfp_cc_apply:
  case Intrinsic::riscv_tt_sfp_cc_setcc:
  case Intrinsic::riscv_tt_sfp_cc_setcc_i:
  case Intrinsic::riscv_tt_sfp_cc_iadd_setcc:
  case Intrinsic::riscv_tt_sfp_cc_iadd_i_setcc:
  case Intrinsic::riscv_tt_sfp_cc_lz_setcc:
  case Intrinsic::riscv_tt_sfp_cc_exexp_setcc:
    return LaneFlagEffect::Narrow;
  case Intrinsic::riscv_tt_sfp_cc_gt_setcc:
  case Intrinsic::riscv_tt_sfp_cc_le_setcc:
    return getImm(II, 3) & 2 ? LaneFlagEffect::Other : LaneFlagEffect::Narrow;
  case Intrinsic::riscv_tt_sfp_cc_gt_test:
  case Intrinsic::riscv_tt_sfp_cc_le_test:
    return getImm(II, 2) & 2 ? LaneFlagEffect::Other : LaneFlagEffect::Narrow;
  case Intrinsic::riscv_tt_sfp_cc_compc:
    return LaneFlagEffect::Complement;
  case Intrinsic::riscv_tt_sfp_cc_pushc:
    return Word(OP_SFPPUSHC, 0);
  case Intrinsic::riscv_tt_sfp_cc_popc:
    return Word(OP_SFPPOPC, 0);
  case Intrinsic::riscv_tt_sfp_cc_encc:
    return getLaneFlagEffect(OP_SFPENCC << 24 | getImm(II, 0) << 12 |
                             getImm(II, 1));
  }
}

/// Whether Replay, which pushes the ttreplay Word, begins a recording that ends
/// in the same block and has only instructions that don't change the flags.
/// This is common for instructions of other units.
bool LaneFlags::recordsNoFlags(const Instruction &Replay, uint32_t Word) const {
  unsigned Left = Word >> 4 & 0x3f;
  if (!Left)
    Left = 64;
  for (const Instruction &I :
       make_range(std::next(Replay.getIterator()), Replay.getParent()->end())) {
    if (!Left)
      return true;
    const Value *Pushed = nullptr;
    if (const auto *Store = dyn_cast<StoreInst>(&I)) {
      if (!Store->isVolatile())
        continue;
      switch (getStoreTarget(Store->getPointerOperand(), InstrBufAddress)) {
      case StoreTarget::Other:
        continue;
      case StoreTarget::Unknown:
        return false;
      case StoreTarget::InstrBuf:
        Pushed = Store->getValueOperand();
      }
      if (!Pushed->getType()->isIntegerTy(32))
        return false;
    } else if (isPush(getIntrinsicID(&I))) {
      Pushed = I.getOperand(0);
    } else if (const auto *CB = dyn_cast<CallBase>(&I);
               CB && (!isa<IntrinsicInst>(CB) || !CB->onlyReadsMemory() ||
                      Intrinsic::getBaseName(getIntrinsicID(CB))
                          .starts_with("llvm.riscv.tt."))) {
      return false;
    }
    if (!Pushed)
      continue;
    const KnownBits Known = getKnownWord(Pushed, DL);
    const LaneFlagEffect Effect = getLaneFlagEffect(
        Known.One.getZExtValue(), (Known.One | Known.Zero).getZExtValue());
    if (Effect != LaneFlagEffect::None && Effect != LaneFlagEffect::Read)
      return false;
    --Left;
  }
  return false;
}

/// Find out what is recorded, if there is anything.
void LaneFlags::findReplayed() {
  if (any_of(instructions(F), [&](const Instruction &I) {
        const PushedWord P = getPushedWord(I, InstrBufAddress);
        return P.Kind == PushedWord::Word &&
               P.Known.One.lshr(24) == OP_REPLAY && P.Known.One[0];
      }))
    Replayed.emplace(F, ProgramWords(*F.getParent(), InstrBufAddress),
                     InstrBufAddress);
}

/// Append the effects of all that I pushes to the coprocessor to Out. The start
/// of a recording that doesn't matter for the flags is left out, unless
/// FindRecordings is set.
void LaneFlags::getEffects(const Instruction &I, SmallVectorImpl<EffectOf> &Out,
                           bool FindRecordings) const {
  // What is only recorded has no effect until it is played.
  if (Replayed && !FindRecordings && Replayed->isOnlyRecorded(I))
    return;
  if (Ignored.contains(&I))
    return;
  auto Add = [&](LaneFlagEffect Effect, bool IsStackOp) {
    if (Effect != LaneFlagEffect::None)
      Out.push_back({Effect, IsStackOp && Effect != LaneFlagEffect::Push});
  };
  auto AddWord = [&](uint32_t Word, uint32_t Known) {
    const uint8_t Opcode = Word >> 24;
    const LaneFlagEffect Effect = getLaneFlagEffect(Word, Known);
    if (Effect == LaneFlagEffect::Record && !FindRecordings && Known == ~0u &&
        recordsNoFlags(I, Word))
      return;
    Add(Effect, Opcode == OP_SFPPUSHC || Opcode == OP_SFPPOPC);
  };
  auto AddKnown = [&](const KnownBits &Known) {
    AddWord(Known.One.getZExtValue(), (Known.One | Known.Zero).getZExtValue());
  };
  if (Replayed && !FindRecordings)
    if (const auto It = Replayed->Played.find(&I);
        It != Replayed->Played.end()) {
      for (const KnownBits &Word : It->second)
        AddKnown(Word);
      return;
    }
  auto AddValue = [&](const Value *V) { AddKnown(getKnownWord(V, DL)); };

  if (const auto *Store = dyn_cast<StoreInst>(&I)) {
    const Value *V = Store->getValueOperand();
    if (!Store->isVolatile() || !V->getType()->isIntegerTy(32))
      return;
    switch (getStoreTarget(Store->getPointerOperand(), InstrBufAddress)) {
    case StoreTarget::Other:
      return;
    case StoreTarget::InstrBuf:
      return AddValue(V);
    case StoreTarget::Unknown:
      // It is only known what this does if it does nothing.
      AddValue(V);
      if (!Out.empty() && Out.back().Kind != LaneFlagEffect::Read)
        Out.back() = {LaneFlagEffect::Unknown};
      return;
    }
  }

  const auto *CB = dyn_cast<CallBase>(&I);
  if (!CB)
    return;
  if (CB->isInlineAsm()) {
    const auto *Asm = cast<InlineAsm>(CB->getCalledOperand());
    const InlineAsm::ConstraintInfoVector Constraints = Asm->ParseConstraints();
    // Return the argument for an input operand.
    auto GetArg = [&](unsigned Index) -> const Value * {
      unsigned Arg = 0;
      for (const InlineAsm::ConstraintInfo &Info : Constraints) {
        if (Info.Type == InlineAsm::isClobber ||
            Info.Type == InlineAsm::isLabel)
          break;
        const bool HasArg = Info.Type == InlineAsm::isInput || Info.isIndirect;
        if (Index-- == 0)
          return HasArg && !Info.isIndirect ? CB->getArgOperand(Arg) : nullptr;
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
             getStoreTarget(Ptr, InstrBufAddress) == StoreTarget::Other;
    };
    SmallVector<uint32_t, 4> Words;
    if (!parseInlineAsm(Asm->getAsmString(), GetOperand, IsOtherAddress, Words))
      return Add(LaneFlagEffect::Unknown, /*IsStackOp=*/false);
    for (uint32_t Word : Words)
      AddWord(Word, ~0u);
    return;
  }

  const auto *II = dyn_cast<IntrinsicInst>(CB);
  if (!II)
    return;
  const Intrinsic::ID ID = II->getIntrinsicID();
  switch (ID) {
  case Intrinsic::riscv_tt_push:
  case Intrinsic::riscv_tt_push_const:
    return AddValue(II->getArgOperand(0));
  case Intrinsic::riscv_tt_sfp_assign_lv:
  case Intrinsic::riscv_tt_sfp_store:
  case Intrinsic::riscv_tt_sfp_writeconfig:
  case Intrinsic::riscv_tt_sfp_writeconfig_i:
    return Add(LaneFlagEffect::Read, /*IsStackOp=*/false);
  }
  if (isMaskedOp(ID))
    Add(getMaskedEffect(*II), ID == Intrinsic::riscv_tt_sfp_cc_pushc ||
                                  ID == Intrinsic::riscv_tt_sfp_cc_popc);
  else if (isAllLanesOp(ID))
    Add(LaneFlagEffect::Read, /*IsStackOp=*/false);
}

/// Return the effect of I if it is only one, or Unknown.
LaneFlagEffect LaneFlags::getEffect(const Instruction &I,
                                    bool FindRecordings) const {
  SmallVector<EffectOf, 2> Effects;
  getEffects(I, Effects, FindRecordings);
  if (Effects.empty())
    return LaneFlagEffect::None;
  return Effects.size() == 1 ? Effects[0].Kind : LaneFlagEffect::Unknown;
}

/// Whether different lanes can be enabled after I than before it.
bool LaneFlags::changesFlags(const Instruction &I) const {
  if (const auto *CB = dyn_cast<CallBase>(&I); CB && isOtherFunction(*CB))
    return true;
  SmallVector<EffectOf, 2> Effects;
  getEffects(I, Effects);
  return any_of(Effects, [](const EffectOf &E) {
    return E.Kind != LaneFlagEffect::Read && E.Kind != LaneFlagEffect::Push;
  });
}

/// The same for From and all instructions after it before To, which has to be
/// in the same block.
bool LaneFlags::changesFlagsBetween(const Instruction &From,
                                    const Instruction &To) const {
  return any_of(make_range(From.getIterator(), To.getIterator()),
                [&](const Instruction &I) { return changesFlags(I); });
}

void LaneFlags::report(const Instruction &I, const Twine &Msg) {
  HasError = true;
  if (IsSilent)
    return;
  F.getContext().diagnose(DiagnosticInfoUnsupported(
      F, Msg + RISCVSFPU::getInlinedAt(I.getDebugLoc()), I.getDebugLoc()));
}

//===----------------------------------------------------------------------===//
// The state of the flags
//===----------------------------------------------------------------------===//

/// Add what is possible on another path. Return whether anything changed.
bool State::merge(const State &O, IntEqClasses &SamePush) {
  if (!O.IsReached || IsInconsistent)
    return false;
  if (!IsReached || O.IsInconsistent) {
    *this = O;
    return true;
  }
  const State Old = *this;
  IsStackUnknown |= O.IsStackUnknown;
  IsRecording |= O.IsRecording;
  if (Stack.size() != O.Stack.size()) {
    if (!IsStackUnknown) {
      IsInconsistent = true;
      return true;
    }
    // Unknown instructions could be the reason, so don't expect anything.
    const size_t Size = std::min(Stack.size(), O.Stack.size());
    Stack.truncate(Size);
    PushedBy.truncate(Size);
  }
  Current.merge(O.Current);
  for (auto [Element, Other] : zip(Stack, O.Stack))
    Element.merge(Other);
  for (auto [Number, Other] : zip(PushedBy, O.PushedBy))
    SamePush.join(Number, Other);
  return !(Current == Old.Current) || IsStackUnknown != Old.IsStackUnknown ||
         IsRecording != Old.IsRecording || Stack != Old.Stack;
}

void LaneFlags::advance(const Instruction &I, State &S) const {
  if (S.IsInconsistent)
    return;
  SmallVector<EffectOf, 2> Effects;
  getEffects(I, Effects);
  Flags &Current = S.Current;
  for (const EffectOf &E : Effects) {
    LaneFlagEffect Kind = E.Kind;
    // How many instructions follow is not known here. So don't expect anything
    // of the flags from now on, for example that a recorded sfplz disables
    // lanes at the end of the function.
    S.IsRecording |= Kind == LaneFlagEffect::Record;
    if (S.IsRecording && Kind != LaneFlagEffect::None &&
        Kind != LaneFlagEffect::Read)
      Kind = LaneFlagEffect::Record;
    switch (Kind) {
    case LaneFlagEffect::None:
    case LaneFlagEffect::Read:
      break;
    case LaneFlagEffect::Narrow:
      Current.IsMasked = true;
      Current.IsSameAsBelow = false;
      break;
    case LaneFlagEffect::EnableAll:
      Current = Flags();
      Current.IsSameAsBelow = S.Stack.empty() && !S.IsStackUnknown;
      break;
    case LaneFlagEffect::Complement:
      Current.IsMasked = true;
      Current.IsSameAsBelow = false;
      break;
    case LaneFlagEffect::Push:
      S.Stack.push_back(Current);
      S.PushedBy.push_back(PushNumbers.lookup(&I));
      Current.IsSameAsBelow = true;
      break;
    case LaneFlagEffect::Pop:
      if (S.Stack.empty()) {
        // An error, unless an unknown instruction pushed something.
        Current.IsUnknown = true;
        Current.IsSameAsBelow = false;
        break;
      }
      Current = S.Stack.pop_back_val();
      S.PushedBy.pop_back();
      break;
    case LaneFlagEffect::Other:
      // This can change the current flags or the top of the stack.
      Current.IsMasked = true;
      Current.IsSameAsBelow = false;
      if (!S.Stack.empty()) {
        S.Stack.back().IsMasked = true;
        S.Stack.back().IsSameAsBelow = false;
      }
      break;
    case LaneFlagEffect::Expanded:
      if (Current.areAllEnabled() && S.Stack.empty() && !S.IsStackUnknown)
        break;
      [[fallthrough]];
    case LaneFlagEffect::Unknown:
    case LaneFlagEffect::Record:
      Current.IsUnknown = true;
      Current.IsSameAsBelow = false;
      S.IsStackUnknown = true;
      for (Flags &Element : S.Stack) {
        Element.IsUnknown = true;
        Element.IsSameAsBelow = false;
      }
      break;
    }
  }
  // Without this, one unknown instruction would end all knowledge. A place
  // where lanes are known to be disabled is an error.
  if ((Current.IsUnknown || S.IsStackUnknown || S.IsRecording) &&
      !Current.IsMasked && getAllLanesKind(I) == AllLanesKind::State) {
    Current = Flags();
    Current.IsSameAsBelow = S.Stack.empty();
    S.IsStackUnknown = S.IsRecording = false;
  }
}

/// Compute the state at the start of each block that can be reached.
void LaneFlags::analyze() {
  In.clear();
  PushNumbers.clear();
  for (const Instruction &I : instructions(F))
    if (getEffect(I) == LaneFlagEffect::Push ||
        (isa<CallBase>(I) && cast<CallBase>(I).isInlineAsm()))
      PushNumbers.try_emplace(&I, PushNumbers.size());
  SamePush.clear();
  SamePush.grow(PushNumbers.size());

  In[&F.getEntryBlock()].IsReached = true;
  ReversePostOrderTraversal<Function *> RPOT(&F);
  bool Changed;
  do {
    Changed = false;
    for (const BasicBlock *BB : RPOT) {
      State S = In.lookup(BB);
      if (!S.IsReached)
        continue;
      for (const Instruction &I : *BB)
        advance(I, S);
      for (const BasicBlock *Succ : successors(BB))
        Changed |= In[Succ].merge(S, SamePush);
    }
  } while (Changed);
}

/// Call Visit for each instruction that can be reached with the state before
/// it. Visit can remove the instruction or insert others before it.
template <typename Fn> void LaneFlags::forEachInst(Fn Visit) {
  for (BasicBlock &BB : F) {
    State S = In.lookup(&BB);
    if (!S.IsReached)
      continue;
    for (Instruction &I : make_early_inc_range(BB)) {
      const State Before = S;
      advance(I, S);
      Visit(I, Before);
    }
  }
}

//===----------------------------------------------------------------------===//
// Conditions
//===----------------------------------------------------------------------===//

static Value *stripBitCasts(Value *V) {
  while (auto *Cast = dyn_cast<BitCastInst>(V))
    V = Cast->getOperand(0);
  return V;
}

/// Convert V to the other type of SFPU values if necessary.
static Value *castTo(IRBuilderBase &B, Value *V, Type *Ty) {
  if (V->getType() == Ty)
    return V;
  if (isa<UndefValue>(V))
    return PoisonValue::get(Ty);
  Value *Stripped = stripBitCasts(V);
  return Stripped->getType() == Ty ? Stripped : B.CreateBitCast(V, Ty);
}

/// If V is the same constant in all lanes where it is defined, return it.
static std::optional<uint32_t> getSplatConstant(Value *V) {
  const auto *II = dyn_cast<IntrinsicInst>(stripBitCasts(V));
  if (!II)
    return std::nullopt;
  auto GetInt = [&](unsigned Arg) -> std::optional<uint32_t> {
    if (const auto *C = dyn_cast<ConstantInt>(II->getArgOperand(Arg)))
      return C->getZExtValue();
    return std::nullopt;
  };
  switch (II->getIntrinsicID()) {
  default:
    return std::nullopt;
  case Intrinsic::riscv_tt_sfp_splat:
    return GetInt(0);
  case Intrinsic::riscv_tt_sfp_loadi: {
    std::optional<uint32_t> Imm = GetInt(1);
    uint32_t Result;
    if (!Imm || !isUInt<16>(*Imm) ||
        !getLoadImmValue(getImm(*II, 0), *Imm, Result))
      return std::nullopt;
    return Result;
  }
  case Intrinsic::riscv_tt_sfp_cc_splat:
    if (!isa<UndefValue>(II->getArgOperand(0)))
      return std::nullopt;
    return GetInt(1);
  case Intrinsic::riscv_tt_sfp_cc_loadi: {
    std::optional<uint32_t> Imm = GetInt(2);
    uint32_t Result;
    if (!isa<UndefValue>(II->getArgOperand(0)) || !Imm || !isUInt<16>(*Imm) ||
        !getLoadImmValue(getImm(*II, 1), *Imm, Result))
      return std::nullopt;
    return Result;
  }
  case Intrinsic::riscv_tt_sfp_cc_loadi_half: {
    std::optional<uint32_t> Old = getSplatConstant(II->getArgOperand(0));
    std::optional<uint32_t> Imm = GetInt(2);
    if (!Old || !Imm || !isUInt<16>(*Imm))
      return std::nullopt;
    switch (getImm(*II, 1)) {
    case 8:
      return (*Old & 0xffff) | *Imm << 16;
    case 10:
      return (*Old & 0xffff0000) | *Imm;
    }
    return std::nullopt;
  }
  case Intrinsic::riscv_tt_sfp_readlreg:
    // Not L11, which the user could have changed.
    for (uint32_t Value : {0x3f56594bu, 0u, 0x3f800000u})
      if (getConstantReg(Value).id() == RISCV::LReg0 + getImm(*II, 0))
        return Value;
    return std::nullopt;
  }
}

/// Take V, the result of cc.cmp or cc.logic, apart. Return false if it is
/// something else.
bool LaneFlags::getCondition(Value *V, bool IsNegated, bool IsShared,
                             Condition &Out, unsigned &Size) const {
  auto *II = dyn_cast<IntrinsicInst>(V);
  // This also limits the time if many operands are used twice.
  if (!II || ++Size > 256)
    return false;
  if (II->getIntrinsicID() == Intrinsic::riscv_tt_sfp_cc_cmp) {
    const unsigned Mod = getImm(*II, 2);
    if ((Mod & 0xf) > LE)
      return false;
    static const Comparison Negated[] = {GE, LT, NE, EQ, LE, GT};
    Out.Kind = Condition::Compare;
    Out.Cmp = static_cast<Comparison>(Mod & 0xf);
    if (IsNegated)
      Out.Cmp = Negated[Out.Cmp];
    Out.Type = static_cast<ComparisonType>(Mod >> 4);
    Out.A = II->getArgOperand(0);
    Out.B = II->getArgOperand(1);
    Out.IsShared = IsShared || !II->hasOneUser();
    return true;
  }
  if (II->getIntrinsicID() != Intrinsic::riscv_tt_sfp_cc_logic)
    return false;
  const unsigned Operation = getImm(*II, 2);
  IsShared |= !II->hasOneUser();
  if (Operation >= 2)
    return getCondition(II->getArgOperand(0), IsNegated != (Operation == 2),
                        IsShared, Out, Size);
  IsShared |= II->getArgOperand(0) == II->getArgOperand(1);

  Out.Kind = (Operation == 0) != IsNegated ? Condition::And : Condition::Or;
  for (Value *Arg : {II->getArgOperand(0), II->getArgOperand(1)}) {
    Condition Child;
    if (!getCondition(Arg, IsNegated, IsShared, Child, Size))
      return false;
    if (Child.Kind == Out.Kind)
      append_range(Out.Children, Child.Children);
    else
      Out.Children.push_back(std::move(Child));
  }
  return true;
}

static Condition negate(const Condition &C) {
  static const Comparison Negated[] = {GE, LT, NE, EQ, LE, GT};
  Condition Result = C;
  if (C.Kind == Condition::Compare) {
    Result.Cmp = Negated[C.Cmp];
    return Result;
  }
  Result.Kind = C.Kind == Condition::And ? Condition::Or : Condition::And;
  for (Condition &Child : Result.Children)
    Child = negate(Child);
  return Result;
}

namespace {
/// Makes the instructions that disable the lanes where a condition is false.
class ConditionEmitter {
  IRBuilder<> B;
  Instruction &At;
  /// The last instruction before this condition that changes the flags in the
  /// same block, if any.
  Instruction *LastChange;

  bool canSink(Value *V, SmallVectorImpl<Instruction *> &ToMove,
               SmallPtrSetImpl<Value *> &Ended) const;
  void sinkOperand(Value *V);
  void call(Intrinsic::ID ID, ArrayRef<unsigned> Imms) {
    SmallVector<Value *, 2> Args;
    for (unsigned Imm : Imms)
      Args.push_back(B.getInt32(Imm));
    B.CreateIntrinsic(ID, Args);
  }
  void setcc(Value *V, unsigned Mod) {
    B.CreateIntrinsic(Intrinsic::riscv_tt_sfp_cc_setcc, V->getType(),
                      {V, B.getInt32(Mod)});
  }
  void test(Intrinsic::ID ID, Value *D, Value *C) {
    B.CreateIntrinsic(ID, D->getType(), {D, C, B.getInt32(1)});
  }
  /// Disable lanes unless C - D is negative, or not negative.
  void subtract(Value *C, Value *D, bool IsNegative) {
    B.CreateIntrinsic(Intrinsic::riscv_tt_sfp_cc_iadd_setcc,
                      {PoisonValue::get(C->getType()), C, D,
                       B.getInt32(IsNegative ? 2 : 10)});
  }
  void compare(const Condition &C);
  bool compareConstant(Comparison Cmp, ComparisonType Type, Value *V,
                       uint32_t K);

public:
  ConditionEmitter(Instruction &At, Instruction *LastChange)
      : B(&At), At(At), LastChange(LastChange) {}
  void apply(const Condition &C, bool &IsSameAsBelow);
};
} // namespace

/// Find the instructions that compute V, an operand of a comparison, if they
/// can be moved down to it: they are only used there, so it doesn't matter that
/// some lanes are disabled by then. Add the values that aren't needed anymore
/// after these instructions to Ended.
bool ConditionEmitter::canSink(Value *V, SmallVectorImpl<Instruction *> &ToMove,
                               SmallPtrSetImpl<Value *> &Ended) const {
  auto *I = dyn_cast<Instruction>(V);
  if (!I || I->getParent() != At.getParent())
    return false;
  // At this point the condition itself is still there.
  const bool IsEnd = I->hasOneUse();
  const bool IsCast = isa<BitCastInst>(I);
  const auto *Info = getSFPUCCIntrinsicInfo(getIntrinsicID(I));
  if (!IsEnd || ToMove.size() == 8 ||
      !(IsCast || (Info && Info->HasOld && !Info->IsState &&
                   isa<UndefValue>(I->getOperand(0)) &&
                   (!LastChange || LastChange->comesBefore(I))))) {
    if (IsEnd)
      Ended.insert(I);
    return false;
  }
  ToMove.push_back(I);
  // This reads lanes that are disabled at the comparison.
  const bool ReadsOthers =
      getIntrinsicID(I) == Intrinsic::riscv_tt_sfp_cc_shft2_lanes;
  const unsigned NumOperands = IsCast ? 1 : cast<CallBase>(I)->arg_size();
  for (unsigned Arg = IsCast ? 0 : 1; Arg != NumOperands; ++Arg) {
    Value *Operand = I->getOperand(Arg);
    if (!Operand->getType()->isVectorTy())
      continue;
    if (!ReadsOthers)
      canSink(Operand, ToMove, Ended);
    else if (Operand->hasOneUse())
      Ended.insert(Operand);
  }
  return true;
}

/// Compute V just before it is compared, if that doesn't need more registers.
/// The operands of a condition are often computed long before that, because
/// they all come before the first comparison.
void ConditionEmitter::sinkOperand(Value *V) {
  SmallVector<Instruction *, 8> ToMove;
  SmallPtrSet<Value *, 8> Ended;
  if (!canSink(V, ToMove, Ended) || Ended.size() > 1)
    return;
  Instruction *Before = &*B.GetInsertPoint();
  for (Instruction *I : ToMove) {
    I->moveBefore(Before->getIterator());
    Before = I;
  }
}

/// Compare V with the constant K, if there are instructions for that. V is an
/// integer vector.
bool ConditionEmitter::compareConstant(Comparison Cmp, ComparisonType Type,
                                       Value *V, uint32_t K) {
  enum : unsigned {
    IfNegative = 0,
    IfNotZero = 2,
    IfNotNegative = 4,
    IfZero = 6
  };
  const bool IsInteger = Type == UInt || Type == Int;
  // V - K has the opposite sign of K - (V + 1), without exceptions.
  if (IsInteger && (Cmp == GT || Cmp == LE)) {
    Cmp = Cmp == GT ? GE : LT;
    ++K;
  }
  if (K == 0) {
    // The order of floats has -0 before 0, so this is about the sign bit too.
    switch (Cmp) {
    case LT:
      setcc(V, IfNegative);
      return true;
    case GE:
      setcc(V, IfNotNegative);
      return true;
    case EQ:
      setcc(V, IfZero);
      return true;
    case NE:
      setcc(V, IfNotZero);
      return true;
    default:
      return false;
    }
  }

  const int64_t Imm = static_cast<int32_t>(0 - K);
  if (!IsInteger || !isInt<12>(Imm))
    return false;
  Value *Poison = PoisonValue::get(V->getType()), *ImmV = B.getInt32(Imm);
  if (Cmp == LT || Cmp == GE) {
    B.CreateIntrinsic(Intrinsic::riscv_tt_sfp_cc_iadd_i_setcc,
                      {Poison, V, ImmV, B.getInt32(Cmp == LT ? 1 : 9)});
    return true;
  }
  setcc(B.CreateIntrinsic(Intrinsic::riscv_tt_sfp_cc_iadd_i,
                          {Poison, V, ImmV, B.getInt32(5)}),
        Cmp == EQ ? IfZero : IfNotZero);
  return true;
}

void ConditionEmitter::compare(const Condition &C) {
  Type *IntTy = FixedVectorType::get(B.getInt32Ty(), 32);
  Comparison Cmp = C.Cmp;
  Value *X = C.A, *Y = C.B;
  // Another place where this is compared may be earlier, or enable more lanes.
  if (!C.IsShared) {
    sinkOperand(X);
    if (Y != X)
      sinkOperand(Y);
  }
  if (getSplatConstant(X) && !getSplatConstant(Y)) {
    static const Comparison Swapped[] = {GT, LE, EQ, NE, LT, GE};
    Cmp = Swapped[Cmp];
    std::swap(X, Y);
  }
  if (std::optional<uint32_t> K = getSplatConstant(Y))
    if (compareConstant(Cmp, C.Type, castTo(B, X, IntTy), *K))
      return;

  if (Cmp == EQ) {
    test(Intrinsic::riscv_tt_sfp_cc_le_test, X, Y);
    test(Intrinsic::riscv_tt_sfp_cc_le_test, Y, X);
    return;
  }
  const bool IsInteger = C.Type == UInt || C.Type == Int;
  if (IsInteger || Cmp == NE) {
    X = castTo(B, X, IntTy);
    Y = castTo(B, Y, IntTy);
  }
  if (Cmp == NE) {
    // The difference has a bit set if the operands are not the same.
    setcc(B.CreateIntrinsic(Intrinsic::riscv_tt_sfp_cc_iadd,
                            {PoisonValue::get(IntTy), X, Y, B.getInt32(6)}),
          2);
    return;
  }
  // x > y is y < x, and x <= y is y >= x.
  if (Cmp == GT || Cmp == LE) {
    Cmp = Cmp == GT ? LT : GE;
    std::swap(X, Y);
  }
  if (IsInteger)
    subtract(X, Y, /*IsNegative=*/Cmp == LT);
  else if (Cmp == LT)
    test(Intrinsic::riscv_tt_sfp_cc_gt_test, Y, X);
  else
    test(Intrinsic::riscv_tt_sfp_cc_le_test, Y, X);
}

/// Instructions can only disable more lanes, which is what a conjunction needs.
/// For a disjunction, disable those where one of its operands is true, and then
/// enable the opposite with sfpcompc. That depends on the top of the stack to
/// know which lanes were enabled before.
void ConditionEmitter::apply(const Condition &C, bool &IsSameAsBelow) {
  switch (C.Kind) {
  case Condition::Compare:
    compare(C);
    IsSameAsBelow = false;
    return;
  case Condition::And: {
    // Only the first operand can use what is on the stack already, so choose a
    // disjunction.
    const Condition *First = nullptr;
    for (const Condition &Child : C.Children)
      if (!First ||
          (First->Kind != Condition::Or && Child.Kind == Condition::Or))
        First = &Child;
    apply(*First, IsSameAsBelow);
    for (const Condition &Child : C.Children)
      if (&Child != First)
        apply(Child, IsSameAsBelow);
    return;
  }
  case Condition::Or: {
    const bool UseStack = !IsSameAsBelow;
    if (UseStack)
      call(Intrinsic::riscv_tt_sfp_cc_pushc, {0});
    IsSameAsBelow = true;
    apply(negate(C), IsSameAsBelow);
    if (UseStack) {
      // Top = top and not current, then take that from the stack.
      call(Intrinsic::riscv_tt_sfp_cc_pushc, {5});
      call(Intrinsic::riscv_tt_sfp_cc_popc, {0});
    } else {
      call(Intrinsic::riscv_tt_sfp_cc_compc, {});
    }
    IsSameAsBelow = false;
    return;
  }
  }
}

/// Replace cc.apply and the conditions.
void LaneFlags::lowerConditions() {
  SmallVector<Instruction *> Conditions;
  bool HasApply = false;
  for (Instruction &I : instructions(F)) {
    const Intrinsic::ID ID = getIntrinsicID(&I);
    if (ID == Intrinsic::riscv_tt_sfp_cc_cmp ||
        ID == Intrinsic::riscv_tt_sfp_cc_logic)
      Conditions.push_back(&I);
    HasApply |= ID == Intrinsic::riscv_tt_sfp_cc_apply;
  }

  if (HasApply) {
    analyze();
    SmallVector<std::pair<Instruction *, bool>> Applied;
    DenseSet<Instruction *> Reached;
    forEachInst([&](Instruction &I, const State &S) {
      if (getIntrinsicID(&I) != Intrinsic::riscv_tt_sfp_cc_apply)
        return;
      Applied.push_back({&I, !S.IsInconsistent && S.Current.IsSameAsBelow});
      Reached.insert(&I);
    });
    for (Instruction &I : instructions(F))
      if (getIntrinsicID(&I) == Intrinsic::riscv_tt_sfp_cc_apply &&
          !Reached.contains(&I))
        Applied.push_back({&I, false});

    for (auto [I, IsSameAsBelow] : Applied) {
      Condition C;
      unsigned Size = 0;
      if (getCondition(I->getOperand(0), /*IsNegated=*/false,
                       /*IsShared=*/false, C, Size)) {
        Instruction *LastChange = I->getPrevNode();
        while (LastChange && !changesFlags(*LastChange))
          LastChange = LastChange->getPrevNode();
        ConditionEmitter(*I, LastChange).apply(C, IsSameAsBelow);
      } else if (IsOptimized)
        report(*I, "this SFPU condition can't be used, because it isn't known "
                   "which comparisons it consists of. It has to be written in "
                   "one place, and not depend on a branch");
      else
        report(*I, "SFPU conditions can't be used without optimization");
      I->eraseFromParent();
    }
  }

  // What still uses these is also part of an error, or dead.
  for (Instruction *I : Conditions) {
    I->replaceAllUsesWith(PoisonValue::get(I->getType()));
    I->eraseFromParent();
  }
}

//===----------------------------------------------------------------------===//
// Errors
//===----------------------------------------------------------------------===//

/// Report an error if operations for all lanes are used together with those
/// that depend on the flags. Return whether there are any of the latter.
bool LaneFlags::checkKinds() {
  const Instruction *Masked = nullptr, *AllLanes = nullptr;
  for (const Instruction &I : instructions(F)) {
    const Intrinsic::ID ID = getIntrinsicID(&I);
    if (!ID)
      continue;
    if (!Masked && isMaskedOp(ID))
      Masked = &I;
    if (!AllLanes && isAllLanesOp(ID))
      AllLanes = &I;
  }
  if (Masked && AllLanes) {
    std::string Where;
    if (const DebugLoc &Loc = Masked->getDebugLoc())
      Where = (" at " + Loc->getFilename() + ":" + Twine(Loc.getLine()) + ":" +
               Twine(Loc.getCol()))
                  .str();
    report(*AllLanes,
           "an SFPU operation for all lanes (" +
               Intrinsic::getBaseName(getIntrinsicID(AllLanes)) +
               ") can't be in the same function as one that depends on the "
               "lane flags (" +
               Intrinsic::getBaseName(getIntrinsicID(Masked)) + Where + ")");
  }
  return Masked;
}

/// Check the rules for the start and the end of functions.
void LaneFlags::checkState() {
  // One mistake often leads to others, so only report the first in each block.
  const BasicBlock *Reported = nullptr;
  bool HasStackError = false;
  forEachInst([&](Instruction &I, const State &S) {
    if (Reported == I.getParent() || HasStackError)
      return;
    auto Report = [&](const Twine &Msg) {
      Reported = I.getParent();
      report(I, Msg);
    };

    const auto *CB = dyn_cast<CallBase>(&I);
    const bool IsCall = CB && isOtherFunction(*CB);
    const bool IsReturn = isa<ReturnInst>(I);
    SmallVector<EffectOf, 2> Effects;
    getEffects(I, Effects);
    if (S.IsInconsistent) {
      if (IsCall || IsReturn || any_of(Effects, [](const EffectOf &E) {
            return E.Kind != LaneFlagEffect::Read;
          })) {
        HasStackError = true;
        Report("the number of lane flags on the stack (sfppushc without "
               "sfppopc) depends on the path to this place");
      }
      return;
    }

    if (IsCall || IsReturn) {
      const StringRef Where =
          IsCall ? "here, where a function is called that isn't inlined"
                 : "at the end of the function";
      if (!S.Stack.empty())
        Report("there are lane flags on the stack (sfppushc without sfppopc) " +
               Where);
      else if (S.Current.IsMasked)
        Report("SFPU lanes may be disabled " + Where);
      return;
    }

    // Only look at the first one. Inline assembly can have more, but these are
    // not checked as long as the stack isn't wrong at the end.
    if (Effects.size() != 1)
      return;
    if (Effects[0].NeedsStack && S.Stack.empty() && !S.IsStackUnknown) {
      HasStackError = true;
      Report("there are no lane flags on the stack for this (sfppopc without "
             "sfppushc)");
    } else if (Effects[0].Kind == LaneFlagEffect::Push && S.Stack.size() == 8) {
      // Unknown instructions don't matter here: they would have to remove
      // elements without restoring the stack.
      HasStackError = true;
      Report("too many SFPU conditions are nested here, as the stack for lane "
             "flags has 8 elements");
    }
  });
}

//===----------------------------------------------------------------------===//
// Simplification
//===----------------------------------------------------------------------===//

/// Remove sfpencc if all lanes are enabled already.
bool LaneFlags::removeKnownEnabled() {
  bool Changed = false;
  forEachInst([&](Instruction &I, const State &S) {
    if (getIntrinsicID(&I) != Intrinsic::riscv_tt_sfp_cc_encc ||
        getEffect(I) != LaneFlagEffect::EnableAll || S.IsInconsistent ||
        !S.Current.areAllEnabled())
      return;
    I.eraseFromParent();
    ++NumFlagOpsRemoved;
    Changed = true;
  });
  return Changed;
}

/// Remove changes of the flags if nothing depends on them until they are set
/// again.
bool LaneFlags::removeDeadChanges() {
  // Whether the flags matter before I, given whether they do after it.
  auto GetLiveBefore = [&](const Instruction &I, bool Live) {
    if (isa<ReturnInst>(I))
      return true;
    if (const auto *CB = dyn_cast<CallBase>(&I); CB && isOtherFunction(*CB))
      return true;
    SmallVector<EffectOf, 2> Effects;
    getEffects(I, Effects);
    for (const EffectOf &E : reverse(Effects)) {
      switch (E.Kind) {
      case LaneFlagEffect::EnableAll:
      case LaneFlagEffect::Pop:
        Live = false;
        break;
      case LaneFlagEffect::Narrow:
        Live |= !I.use_empty();
        break;
      case LaneFlagEffect::None:
        break;
      default:
        Live = true;
        break;
      }
    }
    return Live;
  };

  DenseMap<const BasicBlock *, bool> LiveIn;
  auto GetLiveOut = [&](const BasicBlock &BB) {
    return any_of(successors(&BB),
                  [&](const BasicBlock *Succ) { return LiveIn.lookup(Succ); });
  };
  bool Changed;
  do {
    Changed = false;
    for (const BasicBlock *BB : post_order(&F)) {
      bool Live = GetLiveOut(*BB);
      for (const Instruction &I : reverse(*BB))
        Live = GetLiveBefore(I, Live);
      Changed |= std::exchange(LiveIn[BB], Live) != Live;
    }
  } while (Changed);

  for (BasicBlock &BB : F) {
    bool Live = GetLiveOut(BB);
    for (Instruction &I : make_early_inc_range(reverse(BB))) {
      if (!Live && I.use_empty() && isMaskedOp(getIntrinsicID(&I))) {
        const LaneFlagEffect Effect = getEffect(I);
        if (Effect == LaneFlagEffect::Narrow ||
            Effect == LaneFlagEffect::Complement ||
            Effect == LaneFlagEffect::EnableAll) {
          I.eraseFromParent();
          ++NumFlagOpsRemoved;
          Changed = true;
          continue;
        }
      }
      Live = GetLiveBefore(I, Live);
    }
  }
  return Changed;
}

/// Remove sfppushc and sfppopc if there is no change of the flags in between.
bool LaneFlags::removeEmptyPairs() {
  bool Changed = false;
  for (BasicBlock &BB : F) {
    Instruction *Push = nullptr;
    for (Instruction &I : make_early_inc_range(BB)) {
      const Intrinsic::ID ID = getIntrinsicID(&I);
      const LaneFlagEffect Effect = getEffect(I);
      if (ID == Intrinsic::riscv_tt_sfp_cc_pushc &&
          Effect == LaneFlagEffect::Push) {
        Push = &I;
      } else if (Push && ID == Intrinsic::riscv_tt_sfp_cc_popc &&
                 Effect == LaneFlagEffect::Pop) {
        Push->eraseFromParent();
        I.eraseFromParent();
        Push = nullptr;
        NumFlagOpsRemoved += 2;
        Changed = true;
      } else if (Effect == LaneFlagEffect::Push || changesFlags(I)) {
        Push = nullptr;
      }
    }
  }
  return Changed;
}

void LaneFlags::simplifyFlags() {
  bool Changed;
  do {
    analyze();
    Changed = removeKnownEnabled();
    Changed |= removeDeadChanges();
    Changed |= removeEmptyPairs();
  } while (Changed);
}

/// If all lanes are enabled when the first flags are put on an empty stack,
/// they don't have to be saved: replace the sfppopc by an sfpencc. In between,
/// sfpcompc uses the top of the stack, but all lanes are also enabled there if
/// the stack is empty.
bool LaneFlags::avoidStack() {
  analyze();
  SamePush.compress();
  BitVector IsUsed(SamePush.getNumClasses());
  SmallVector<std::pair<Instruction *, unsigned>> Pushes, Pops;
  bool IsKnown = true;
  forEachInst([&](Instruction &I, const State &S) {
    IsKnown &= !S.IsInconsistent;
    const Intrinsic::ID ID = getIntrinsicID(&I);
    const LaneFlagEffect Effect = getEffect(I);
    if (Effect == LaneFlagEffect::None || Effect == LaneFlagEffect::Read ||
        !IsKnown)
      return;
    if (S.Stack.empty()) {
      if (!PushNumbers.contains(&I))
        return;
      const unsigned Class = SamePush[PushNumbers.lookup(&I)];
      Pushes.push_back({&I, Class});
      if (ID != Intrinsic::riscv_tt_sfp_cc_pushc || S.IsStackUnknown ||
          !S.Current.areAllEnabled())
        IsUsed.set(Class);
      return;
    }

    const unsigned Class = SamePush[S.PushedBy.front()];
    switch (Effect) {
    case LaneFlagEffect::Expanded:
    case LaneFlagEffect::Unknown:
    case LaneFlagEffect::Record:
      IsUsed.set(Class);
      break;
    case LaneFlagEffect::Other:
      if (S.Stack.size() == 1)
        IsUsed.set(Class);
      break;
    case LaneFlagEffect::Pop:
      if (S.Stack.size() != 1)
        break;
      Pops.push_back({&I, Class});
      if (ID != Intrinsic::riscv_tt_sfp_cc_popc)
        IsUsed.set(Class);
      break;
    default:
      break;
    }
  });
  if (!IsKnown)
    return false;

  bool Changed = false;
  for (auto [I, Class] : Pops) {
    if (IsUsed[Class])
      continue;
    IRBuilder<> B(I);
    B.CreateIntrinsic(Intrinsic::riscv_tt_sfp_cc_encc,
                      {B.getInt32(3), B.getInt32(10)});
    I->eraseFromParent();
    Changed = true;
  }
  for (auto [I, Class] : Pushes) {
    if (IsUsed[Class])
      continue;
    I->eraseFromParent();
    ++NumStackRemoved;
    Changed = true;
  }
  return Changed;
}

//===----------------------------------------------------------------------===//
// Values of disabled lanes
//===----------------------------------------------------------------------===//

/// Return the operand that the result Index of an operation keeps in disabled
/// lanes, if there is always one.
static Value *getKeptOperand(const IntrinsicInst &II, unsigned Index) {
  switch (II.getIntrinsicID()) {
  case Intrinsic::riscv_tt_sfp_cc_load_half:
  case Intrinsic::riscv_tt_sfp_cc_loadi_half:
  case Intrinsic::riscv_tt_sfp_cc_swap:
  case Intrinsic::riscv_tt_sfp_cc_transp:
  case Intrinsic::riscv_tt_sfp_cc_shft2_copy4:
    return II.getArgOperand(Index);
  case Intrinsic::riscv_tt_sfp_cc_shft2_copy4_ror:
    return Index ? II.getArgOperand(Index - 1) : nullptr;
  }
  return nullptr;
}

/// Whether To can be moved up to From, which is in the same block and accesses
/// no memory that it depends on.
static bool canMoveDown(const Instruction &From, const Instruction &To) {
  return all_of(make_range(std::next(From.getIterator()), To.getIterator()),
                [&](const Instruction &I) {
                  return !I.mayWriteToMemory() &&
                         (!From.mayWriteToMemory() || !I.mayReadFromMemory());
                });
}

/// Combine an assign.lv with the operation that computes its new value.
bool LaneFlags::foldMerge(IntrinsicInst &Assign) {
  Value *Old = Assign.getArgOperand(0), *Merged = Assign.getArgOperand(1);
  Value *New = stripBitCasts(Merged);

  // One result of several.
  unsigned Index = 0;
  Value *Source = New;
  if (auto *Extract = dyn_cast<ExtractValueInst>(New)) {
    if (Extract->getNumIndices() != 1)
      return false;
    Index = Extract->getIndices()[0];
    Source = Extract->getAggregateOperand();
  }
  auto *Op = dyn_cast<IntrinsicInst>(Source);
  if (!Op || Op->getParent() != Assign.getParent())
    return false;

  // The operation could do the merge already.
  if (Value *Kept = getKeptOperand(*Op, Index)) {
    if (stripBitCasts(Kept) != stripBitCasts(Old) ||
        changesFlagsBetween(*Op, Assign))
      return false;
    Assign.replaceAllUsesWith(Merged);
    Assign.eraseFromParent();
    return true;
  }

  const SFPUCCIntrinsicInfo *Info =
      getSFPUCCIntrinsicInfo(Op->getIntrinsicID());
  const bool IsAllLanes = !Info;
  if (IsAllLanes)
    Info = lookupSFPUCCIntrinsicByAllLanes(Op->getIntrinsicID());
  if (!Info || !Info->HasOld || Source != New)
    return false;
  // The result must have no other use, not even as another type.
  for (Value *V = Merged;; V = cast<BitCastInst>(V)->getOperand(0)) {
    if (!V->hasOneUse())
      return false;
    if (V == New)
      break;
  }
  // The operation for all lanes doesn't depend on the flags, so it can be moved
  // past their changes.
  if ((!IsAllLanes || Info->IsState) && changesFlagsBetween(*Op, Assign))
    return false;

  // Leave it where it is if the old value exists there already. This never
  // needs more registers.
  Instruction *At = Op;
  if (auto *OldInst = dyn_cast<Instruction>(Old);
      IsAllLanes || (OldInst && OldInst->getParent() == Op->getParent() &&
                     Op->comesBefore(OldInst))) {
    // Otherwise its inputs have to be kept until the merge. This rarely saves
    // an instruction if that is far away, but needs more registers.
    const unsigned MaxDistance = 2;
    unsigned Distance = 0;
    for (const Instruction &I :
         make_range(Op->getIterator(), Assign.getIterator()))
      Distance += !isa<DbgInfoIntrinsic, PseudoProbeInst>(I);
    if (Distance > MaxDistance || !canMoveDown(*Op, Assign))
      return false;
    At = &Assign;
  }

  IRBuilder<> B(At);
  B.SetCurrentDebugLocation(Op->getDebugLoc());
  SmallVector<Value *, 8> Args(Op->args());
  if (!IsAllLanes)
    Args.erase(Args.begin());
  Args.insert(Args.begin(), castTo(B, Old, Op->getType()));
  Value *Result = B.CreateIntrinsic(Op->getType(), Info->CC, Args);
  B.SetInsertPoint(&Assign);
  Assign.replaceAllUsesWith(castTo(B, Result, Assign.getType()));
  Assign.eraseFromParent();
  RecursivelyDeleteTriviallyDeadInstructions(Merged);
  // Not deleted if it accesses state.
  if (Op->getParent() && Info->IsState)
    Op->eraseFromParent();
  ++NumMerged;
  return true;
}

/// Whether something uses the lanes of the result of Merge that are disabled
/// where it is. They are the only ones that come from its operand 0.
///
/// This follows the flags on all paths from Merge to the uses. It only has to
/// know for the current flags and each element that was pushed since then
/// whether they are a subset of those at Merge.
bool LaneFlags::isOldObserved(const IntrinsicInst &Merge) const {
  // The top of the stack is at the end, and the current flags follow it.
  using Subsets = SmallVector<bool, 4>;
  auto Advance = [&](const Instruction &I, Subsets &S) {
    SmallVector<EffectOf, 2> Effects;
    getEffects(I, Effects);
    if (const auto *CB = dyn_cast<CallBase>(&I); CB && isOtherFunction(*CB))
      Effects.push_back({LaneFlagEffect::Unknown});
    for (const EffectOf &E : Effects)
      switch (E.Kind) {
      case LaneFlagEffect::None:
      case LaneFlagEffect::Read:
      case LaneFlagEffect::Narrow:
        break;
      case LaneFlagEffect::Push:
        S.push_back(S.back());
        break;
      case LaneFlagEffect::Pop:
        S.pop_back();
        if (S.empty())
          S.push_back(false);
        break;
      case LaneFlagEffect::Complement:
        // Of the lanes that are enabled at the top of the stack.
        S.back() = S.size() > 1 && S[S.size() - 2];
        break;
      case LaneFlagEffect::EnableAll:
        S.back() = false;
        break;
      case LaneFlagEffect::Other:
      case LaneFlagEffect::Expanded:
      case LaneFlagEffect::Unknown:
      case LaneFlagEffect::Record:
        S.assign(1, false);
        break;
      }
  };

  // The instructions that must only be reached with a subset enabled.
  SmallPtrSet<const Instruction *, 8> Readers;
  SmallPtrSet<const Value *, 8> Visited;
  SmallVector<const Value *, 8> Worklist = {&Merge};
  bool HasPhi = false;
  while (!Worklist.empty()) {
    const Value *V = Worklist.pop_back_val();
    if (!Visited.insert(V).second)
      continue;
    HasPhi |= isa<PHINode>(V);
    for (const Use &U : V->uses()) {
      const auto *I = cast<Instruction>(U.getUser());
      if (isa<BitCastInst, PHINode>(I)) {
        Worklist.push_back(I);
        continue;
      }
      const auto *II = dyn_cast<IntrinsicInst>(I);
      if (!II)
        return true;
      const bool IsOld = U.getOperandNo() == 0;
      switch (II->getIntrinsicID()) {
      case Intrinsic::riscv_tt_sfp_assign_lv:
        if (IsOld)
          Worklist.push_back(II);
        else
          Readers.insert(II);
        continue;
      case Intrinsic::riscv_tt_sfp_store:
      case Intrinsic::riscv_tt_sfp_cc_setcc:
        Readers.insert(II);
        continue;
      case Intrinsic::riscv_tt_sfp_cc_loadi_half:
        Readers.insert(II);
        Worklist.push_back(II);
        continue;
      case Intrinsic::riscv_tt_sfp_cc_gt_test:
      case Intrinsic::riscv_tt_sfp_cc_le_test:
        break;
      default: {
        const auto *Info = getSFPUCCIntrinsicInfo(II->getIntrinsicID());
        if (!Info || !Info->HasOld || !II->getType()->isVectorTy() ||
            // This one moves values to other lanes.
            Info->AllLanes == Intrinsic::riscv_tt_sfp_shft2_lanes)
          return true;
        if (IsOld) {
          Worklist.push_back(II);
          continue;
        }
        break;
      }
      }
      // An instruction that changes the top of the stack also depends on the
      // disabled lanes.
      const LaneFlagEffect Effect = getEffect(*II);
      if (Effect != LaneFlagEffect::Read && Effect != LaneFlagEffect::Narrow)
        return true;
      Readers.insert(II);
    }
  }
  if (Readers.empty())
    return false;

  DenseMap<const BasicBlock *, Subsets> SubsetsIn;
  SmallSetVector<const BasicBlock *, 8> Blocks;
  // Return whether a reader was reached with other lanes.
  auto Visit = [&](BasicBlock::const_iterator Begin, Subsets S) {
    const BasicBlock *BB = Begin->getParent();
    for (const Instruction &I : make_range(Begin, BB->end())) {
      // The next iteration of a loop makes a new value. Only a phi can still
      // have the one before.
      if (&I == &Merge && !HasPhi)
        return false;
      if (!S.back() && Readers.contains(&I))
        return true;
      Advance(I, S);
    }
    for (const BasicBlock *Succ : successors(BB)) {
      auto [It, IsNew] = SubsetsIn.try_emplace(Succ, S);
      Subsets &Known = It->second;
      const Subsets Before = Known;
      if (Known.size() != S.size())
        Known.assign(1, false);
      else
        for (auto [Element, Other] : zip(Known, S))
          Element = Element && Other;
      if (IsNew || Known != Before)
        Blocks.insert(Succ);
    }
    return false;
  };
  if (Visit(std::next(Merge.getIterator()), {true}))
    return true;
  while (!Blocks.empty()) {
    const BasicBlock *BB = Blocks.pop_back_val();
    if (Visit(BB->begin(), SubsetsIn.lookup(BB)))
      return true;
  }
  return false;
}

/// A variable that is declared in a v_if and assigned in it more than once has
/// an old value in the disabled lanes that nothing uses. Without it, less has
/// to be copied and kept.
void LaneFlags::removeUnobservedOldValues() {
  SmallVector<IntrinsicInst *> Merges;
  forEachInst([&](Instruction &I, const State &S) {
    auto *II = dyn_cast<IntrinsicInst>(&I);
    if (!II || S.IsInconsistent || S.IsRecording)
      return;
    const auto *Info = getSFPUCCIntrinsicInfo(II->getIntrinsicID());
    if ((II->getIntrinsicID() == Intrinsic::riscv_tt_sfp_assign_lv ||
         (Info && Info->HasOld && II->getType()->isVectorTy())) &&
        !isa<UndefValue>(II->getArgOperand(0)))
      Merges.push_back(II);
  });
  // An old value that is removed doesn't use the ones before it.
  for (IntrinsicInst *II : reverse(Merges)) {
    if (isOldObserved(*II))
      continue;
    Value *Old = II->getArgOperand(0);
    if (II->getIntrinsicID() == Intrinsic::riscv_tt_sfp_assign_lv) {
      II->replaceAllUsesWith(II->getArgOperand(1));
      II->eraseFromParent();
    } else {
      II->setArgOperand(0, PoisonValue::get(Old->getType()));
    }
    ++NumOldValuesRemoved;
  }
}

/// Replace every assign.lv.
void LaneFlags::lowerMerges() {
  if (IsOptimized && !In.empty())
    forEachInst([&](Instruction &I, const State &S) {
      if (S.IsInconsistent || !S.Current.areAllEnabled())
        return;
      // The old value isn't needed. Unlike with disabled lanes, that is also
      // true if the flags were changed since the new one was computed.
      auto *II = dyn_cast<IntrinsicInst>(&I);
      if (!II)
        return;
      if (II->getIntrinsicID() == Intrinsic::riscv_tt_sfp_assign_lv) {
        II->replaceAllUsesWith(II->getArgOperand(1));
        II->eraseFromParent();
        return;
      }
      const auto *Info = getSFPUCCIntrinsicInfo(II->getIntrinsicID());
      if (Info && Info->HasOld)
        II->setArgOperand(0, PoisonValue::get(II->getArgOperand(0)->getType()));
    });

  for (BasicBlock &BB : F)
    for (Instruction &I : make_early_inc_range(BB)) {
      if (getIntrinsicID(&I) != Intrinsic::riscv_tt_sfp_assign_lv)
        continue;
      auto &Assign = cast<IntrinsicInst>(I);
      if (IsOptimized && foldMerge(Assign))
        continue;
      IRBuilder<> B(&I);
      Value *Move = B.CreateIntrinsic(
          Intrinsic::riscv_tt_sfp_cc_mov, I.getType(),
          {Assign.getArgOperand(0), Assign.getArgOperand(1), B.getInt32(0)});
      I.replaceAllUsesWith(Move);
      I.eraseFromParent();
    }
}

/// Make a constant that is loaded in two halves one operation, which is easier
/// to load again.
void LaneFlags::foldConstants() {
  for (BasicBlock &BB : F)
    for (Instruction &I : make_early_inc_range(BB)) {
      if (getIntrinsicID(&I) != Intrinsic::riscv_tt_sfp_cc_loadi_half)
        continue;
      Value *Operand = I.getOperand(0);
      auto *Low = dyn_cast<Instruction>(stripBitCasts(Operand));
      std::optional<uint32_t> Value = getSplatConstant(&I);
      if (!Value || !Low || Low->getParent() != &BB ||
          changesFlagsBetween(*Low, I))
        continue;
      IRBuilder<> B(&I);
      I.replaceAllUsesWith(B.CreateIntrinsic(
          Intrinsic::riscv_tt_sfp_cc_splat, I.getType(),
          {PoisonValue::get(I.getType()), B.getInt32(*Value)}));
      I.eraseFromParent();
      RecursivelyDeleteTriviallyDeadInstructions(Operand);
    }
}

/// Whether V has only one use, not counting casts to the other type.
static bool hasOneUse(const Value *V) {
  while (V->hasOneUse()) {
    const User *U = *V->user_begin();
    if (!isa<BitCastInst>(U))
      return true;
    V = U;
  }
  return false;
}

/// Combine an sfpadd, sfpmul or sfpmad with the operations that compute its
/// operands: negations, which are exact, and an sfpmul if both allow that, as
/// the result is only rounded once. Return the new operation, or null.
Value *RISCVSFPU::combineMultiplyAdd(IntrinsicInst &II, IRBuilderBase &B) {
  const Intrinsic::ID ID = II.getIntrinsicID();
  // Return the operation that computes only V, in the lanes that are enabled
  // there.
  auto GetOperation = [](Value *V, Intrinsic::ID ID) -> IntrinsicInst * {
    auto *Op = dyn_cast<IntrinsicInst>(stripBitCasts(V));
    return Op && Op->getIntrinsicID() == ID &&
                   isa<UndefValue>(Op->getArgOperand(0)) && hasOneUse(Op)
               ? Op
               : nullptr;
  };
  auto Cast = [&](Value *V) { return castTo(B, V, II.getType()); };

  if (ID == Intrinsic::riscv_tt_sfp_cc_mov && getImm(II, 2) == 1 &&
      isa<UndefValue>(II.getArgOperand(0))) {
    IntrinsicInst *Neg = GetOperation(II.getArgOperand(1), ID);
    return Neg && getImm(*Neg, 2) == 1 ? Cast(Neg->getArgOperand(1)) : nullptr;
  }

  if (ID != Intrinsic::riscv_tt_sfp_cc_add &&
      ID != Intrinsic::riscv_tt_sfp_cc_mul &&
      ID != Intrinsic::riscv_tt_sfp_cc_mad)
    return nullptr;
  const bool IsMul = ID == Intrinsic::riscv_tt_sfp_cc_mul;
  const unsigned ModArg = ID == Intrinsic::riscv_tt_sfp_cc_mad ? 4 : 3;
  SmallVector<Value *, 5> Args(II.args());
  unsigned Mod = getImm(II, ModArg);
  bool Changed = false;

  for (unsigned Arg = 1; Arg != ModArg; ++Arg) {
    IntrinsicInst *Neg =
        GetOperation(Args[Arg], Intrinsic::riscv_tt_sfp_cc_mov);
    if (!Neg || getImm(*Neg, 2) != 1)
      continue;
    // Bit 0 is for the product or the first summand, bit 1 for the second one.
    Mod ^= Arg == ModArg - 1 && !IsMul ? 2 : 1;
    Args[Arg] = Neg->getArgOperand(1);
    Changed = true;
  }

  if (ID == Intrinsic::riscv_tt_sfp_cc_add && II.hasAllowContract() &&
      !(Mod & ~3))
    for (unsigned Arg : {1, 2}) {
      IntrinsicInst *Mul =
          GetOperation(Args[Arg], Intrinsic::riscv_tt_sfp_cc_mul);
      if (!Mul || !Mul->hasAllowContract() || (getImm(*Mul, 3) & ~1) ||
          Mul->getParent() != II.getParent())
        continue;
      const unsigned NegProduct = (Mod >> (Arg - 1) ^ getImm(*Mul, 3)) & 1;
      const unsigned NegSummand = Mod >> (2 - Arg) & 1;
      auto *Mad = cast<Instruction>(B.CreateIntrinsic(
          Intrinsic::riscv_tt_sfp_cc_mad, {},
          {Cast(Args[0]), Mul->getArgOperand(1), Mul->getArgOperand(2),
           Cast(Args[3 - Arg]), B.getInt32(NegProduct | NegSummand << 1)}));
      Mad->copyFastMathFlags(&II);
      return Mad;
    }

  // Multiplying by one changes NaNs and denormals, but a program that allows
  // contraction doesn't expect that intermediate results are. Like for all of
  // the above, only look at one block, as GCC does.
  if (IsMul && II.hasAllowContract() && !(Mod & ~1))
    for (unsigned Arg : {1, 2}) {
      std::optional<uint32_t> Factor = getSplatConstant(Args[Arg]);
      if (!Factor || (*Factor & 0x7fffffff) != 0x3f800000 ||
          cast<Instruction>(stripBitCasts(Args[Arg]))->getParent() !=
              II.getParent())
        continue;
      const unsigned IsNeg = (Mod ^ *Factor >> 31) & 1;
      Value *Other = Cast(Args[3 - Arg]);
      if (!IsNeg && isa<UndefValue>(Args[0]))
        return Other;
      return B.CreateIntrinsic(Intrinsic::riscv_tt_sfp_cc_mov, II.getType(),
                               {Cast(Args[0]), Other, B.getInt32(IsNeg)});
    }

  if (!Changed)
    return nullptr;
  for (unsigned Arg = 1; Arg != ModArg; ++Arg)
    Args[Arg] = Cast(Args[Arg]);
  Args[ModArg] = B.getInt32(Mod);
  auto *New = cast<Instruction>(B.CreateIntrinsic(ID, {}, Args));
  New->copyFastMathFlags(&II);
  return New;
}

/// Return the number of the first operand after the old value, which only the
/// operations that depend on the lane flags have.
static unsigned getFirstOperand(Intrinsic::ID ID) {
  return getSFPUCCIntrinsicInfo(ID) ||
         ID == Intrinsic::riscv_tt_sfp_cc_iadd_setcc;
}

/// Replace II by the intrinsic ID, or by the one that is the same but depends
/// on the lane flags if II does, with other operands after the old value. The
/// constant isn't needed any more.
static void replaceByImmediate(IntrinsicInst &II, Intrinsic::ID ID,
                               ArrayRef<Value *> Operands, Value *Constant) {
  SmallVector<Value *, 5> Args;
  if (getFirstOperand(II.getIntrinsicID())) {
    Args.push_back(II.getArgOperand(0));
    if (II.getIntrinsicID() == Intrinsic::riscv_tt_sfp_cc_iadd_setcc)
      ID = Intrinsic::riscv_tt_sfp_cc_iadd_i_setcc;
    else
      ID = lookupSFPUCCIntrinsicByAllLanes(ID)->CC;
  }
  Args.append(Operands.begin(), Operands.end());
  IRBuilder<> B(&II);
  II.replaceAllUsesWith(B.CreateIntrinsic(ID, {}, Args));
  II.eraseFromParent();
  RecursivelyDeleteTriviallyDeadInstructions(Constant);
}

/// Replace an sfpadd or sfpmul of a constant by an sfpaddi or sfpmuli. These
/// compute the same, but the constant doesn't need a register.
static bool foldFloatImmediate(IntrinsicInst &II) {
  const Intrinsic::ID ID = II.getIntrinsicID();
  const bool IsMul =
      ID == Intrinsic::riscv_tt_sfp_cc_mul || ID == Intrinsic::riscv_tt_sfp_mul;
  const unsigned First = getFirstOperand(ID);
  const unsigned Mod = getImm(II, First + 2);
  if (Mod & ~3)
    return false;
  for (unsigned Arg : {1, 0}) {
    Value *Constant = II.getArgOperand(First + Arg);
    Value *Other = II.getArgOperand(First + 1 - Arg);
    std::optional<uint32_t> Value = getSplatConstant(Constant);
    if (!Value || (*Value & 0xffff) || getConstantReg(*Value) ||
        getSplatConstant(Other))
      continue;
    // The other operand is overwritten. If it's still needed, that costs a
    // copy, which is as good as loading the constant, but not better, and worse
    // if the constant is only loaded once before a loop.
    const auto *Load = cast<Instruction>(stripBitCasts(Constant));
    if (!hasOneUse(stripBitCasts(Other)) &&
        (!hasOneUse(Load) ||
         (First == 0 && Load->getParent() != II.getParent())))
      continue;
    // An sfpmul can only negate the product.
    const unsigned NegConstant = Mod >> (IsMul ? 0 : Arg) & 1;
    const unsigned NegOther = IsMul ? 0 : Mod >> (1 - Arg) & 1;
    // An sfpaddi could negate Other, but the simulators don't all have that.
    if (NegOther || (IsMul && (Mod & 2)))
      continue;
    IRBuilder<> B(&II);
    replaceByImmediate(
        II, IsMul ? Intrinsic::riscv_tt_sfp_muli : Intrinsic::riscv_tt_sfp_addi,
        {Other, B.getInt32((*Value ^ NegConstant << 31) >> 16), B.getInt32(0)},
        Constant);
    return true;
  }
  return false;
}

/// Use a constant as the immediate of II if there is such a form, which doesn't
/// need a register for it. Unlike the forms with two registers, those for
/// integers and fields don't overwrite an operand.
static bool foldImmediate(IntrinsicInst &II) {
  const unsigned First = getFirstOperand(II.getIntrinsicID());
  IRBuilder<> B(&II);
  std::optional<uint32_t> K;
  auto Replace = [&](Intrinsic::ID ID, unsigned ConstantArg, int64_t Imm,
                     ArrayRef<Value *> Modifiers) {
    SmallVector<Value *, 4> Operands = {
        II.getArgOperand(First + 1 - ConstantArg), B.getInt32(Imm)};
    Operands.append(Modifiers.begin(), Modifiers.end());
    replaceByImmediate(II, ID, Operands, II.getArgOperand(First + ConstantArg));
    return true;
  };
  auto GetConstant = [&](unsigned Arg) {
    K = getSplatConstant(II.getArgOperand(First + Arg));
    return K.has_value();
  };

  switch (II.getIntrinsicID()) {
  default:
    return false;
  case Intrinsic::riscv_tt_sfp_add:
  case Intrinsic::riscv_tt_sfp_cc_add:
  case Intrinsic::riscv_tt_sfp_mul:
  case Intrinsic::riscv_tt_sfp_cc_mul:
    return foldFloatImmediate(II);
  case Intrinsic::riscv_tt_sfp_iadd:
  case Intrinsic::riscv_tt_sfp_cc_iadd:
  case Intrinsic::riscv_tt_sfp_cc_iadd_setcc: {
    const unsigned Mod = getImm(II, First + 2);
    const bool IsSub = Mod & 2;
    for (unsigned Arg : {1, 0}) {
      // Only an addition can swap its operands.
      if ((Arg == 0 && IsSub) || !GetConstant(Arg))
        continue;
      const int64_t Imm = SignExtend64<32>(*K) * (IsSub ? -1 : 1);
      if (isInt<12>(Imm))
        return Replace(Intrinsic::riscv_tt_sfp_iadd_i, Arg, Imm,
                       B.getInt32((Mod & ~2) | 1));
    }
    return false;
  }
  case Intrinsic::riscv_tt_sfp_shft:
  case Intrinsic::riscv_tt_sfp_cc_shft:
    return GetConstant(1) && isInt<12>(SignExtend64<32>(*K)) &&
           Replace(Intrinsic::riscv_tt_sfp_shft_i, 1, SignExtend64<32>(*K),
                   B.getInt32(getImm(II, First + 2) | 5));
  case Intrinsic::riscv_tt_sfp_setexp:
  case Intrinsic::riscv_tt_sfp_cc_setexp:
    // Modifier 2 takes the exponent field of the operand.
    return GetConstant(1) &&
           Replace(Intrinsic::riscv_tt_sfp_setexp_i, 1,
                   (getImm(II, First + 2) == 2 ? *K >> 23 : *K) & 0xff,
                   B.getInt32(1));
  case Intrinsic::riscv_tt_sfp_setman:
  case Intrinsic::riscv_tt_sfp_cc_setman:
    // The immediate is the upper 12 of 23 bits.
    return GetConstant(1) && !(*K & 0x7ff) &&
           Replace(Intrinsic::riscv_tt_sfp_setman_i, 1, *K >> 11 & 0xfff,
                   B.getInt32(1));
  case Intrinsic::riscv_tt_sfp_setsgn:
  case Intrinsic::riscv_tt_sfp_cc_setsgn:
    return GetConstant(1) && Replace(Intrinsic::riscv_tt_sfp_setsgn_i, 1,
                                     *K >> 31, B.getInt32(1));
  case Intrinsic::riscv_tt_sfp_stochrnd_descale:
  case Intrinsic::riscv_tt_sfp_cc_stochrnd_descale:
  case Intrinsic::riscv_tt_sfp_stochrnd_descale_rand:
  case Intrinsic::riscv_tt_sfp_cc_stochrnd_descale_rand: {
    const Intrinsic::ID ID = II.getIntrinsicID();
    const bool IsRand = ID == Intrinsic::riscv_tt_sfp_stochrnd_descale_rand ||
                        ID == Intrinsic::riscv_tt_sfp_cc_stochrnd_descale_rand;
    return GetConstant(1) && *K < 32 &&
           Replace(IsRand ? Intrinsic::riscv_tt_sfp_stochrnd_descale_i_rand
                          : Intrinsic::riscv_tt_sfp_stochrnd_descale_i,
                   1, *K,
                   {B.getInt32(getImm(II, First + 2) | 8),
                    II.getArgOperand(First + 3)});
  }
  }
}

/// Use the forms of instructions that do more or have an immediate. That saves
/// registers for constants and intermediate results.
void LaneFlags::combineArithmetic() {
  auto Replace = [](Instruction &I, Value *New) {
    I.replaceAllUsesWith(New);
    SmallVector<WeakTrackingVH, 4> Operands(I.operands());
    I.eraseFromParent();
    RecursivelyDeleteTriviallyDeadInstructionsPermissive(Operands);
  };
  for (BasicBlock &BB : F)
    for (Instruction &I : make_early_inc_range(BB)) {
      auto *II = dyn_cast<IntrinsicInst>(&I);
      if (!II)
        continue;
      IRBuilder<> B(II);
      if (Value *New = RISCVSFPU::combineMultiplyAdd(*II, B))
        Replace(I, New);
    }

  // An sfpmad with a constant is better than an sfpmul and an sfpaddi, so do
  // this only with what is left.
  foldImmediates();
}

bool LaneFlags::foldImmediates() {
  bool Changed = false;
  for (BasicBlock &BB : F)
    for (Instruction &I : make_early_inc_range(BB))
      if (auto *II = dyn_cast<IntrinsicInst>(&I))
        Changed |= foldImmediate(*II);
  return Changed;
}

/// Make sure that the old value of an operation that overwrites an operand is
/// the same as this operand, by merging the operand into it first if necessary.
///
/// Then it doesn't have to be mentioned, because the instruction keeps it. But
/// where the instruction could have its operands swapped, leave it as an
/// operand for instruction selection to prevent that.
void LaneFlags::lowerTiedOperands() {
  for (BasicBlock &BB : F)
    for (Instruction &I : make_early_inc_range(BB)) {
      auto *II = dyn_cast<IntrinsicInst>(&I);
      if (!II)
        continue;
      unsigned Tied, Other = 0;
      switch (II->getIntrinsicID()) {
      default:
        continue;
      case Intrinsic::riscv_tt_sfp_cc_iadd:
        Tied = 2;
        // Only an addition can also overwrite the other operand.
        if (getImm(*II, 3) == 4)
          Other = 1;
        break;
      case Intrinsic::riscv_tt_sfp_cc_xor:
        Tied = 2;
        Other = 1;
        break;
      case Intrinsic::riscv_tt_sfp_cc_iadd_setcc:
      case Intrinsic::riscv_tt_sfp_cc_setexp:
      case Intrinsic::riscv_tt_sfp_cc_setman:
      case Intrinsic::riscv_tt_sfp_cc_setsgn:
        Tied = 2;
        break;
      case Intrinsic::riscv_tt_sfp_cc_shft:
      case Intrinsic::riscv_tt_sfp_cc_gt:
      case Intrinsic::riscv_tt_sfp_cc_le:
      case Intrinsic::riscv_tt_sfp_cc_gt_setcc:
      case Intrinsic::riscv_tt_sfp_cc_le_setcc:
      case Intrinsic::riscv_tt_sfp_cc_muli:
      case Intrinsic::riscv_tt_sfp_cc_addi:
        Tied = 1;
        break;
      }
      Value *Old = II->getArgOperand(0);
      if (isa<UndefValue>(Old)) {
        II->setArgOperand(0, PoisonValue::get(Old->getType()));
        continue;
      }

      auto IsOld = [&](unsigned Arg) {
        return stripBitCasts(II->getArgOperand(Arg)) == stripBitCasts(Old);
      };
      if (!IsOld(Tied) && Other && IsOld(Other)) {
        Value *V = II->getArgOperand(Tied);
        II->setArgOperand(Tied, II->getArgOperand(Other));
        II->setArgOperand(Other, V);
      }
      if (!IsOld(Tied) && getEffect(*II) == LaneFlagEffect::Other) {
        // This compares disabled lanes too, to change the top of the stack, so
        // their operand must stay. Compute the result separately.
        const bool IsGreater =
            II->getIntrinsicID() == Intrinsic::riscv_tt_sfp_cc_gt_setcc;
        IRBuilder<> B(II);
        Value *D = II->getArgOperand(1), *C = II->getArgOperand(2);
        Value *Move =
            B.CreateIntrinsic(Intrinsic::riscv_tt_sfp_cc_mov, D->getType(),
                              {castTo(B, Old, D->getType()), D, B.getInt32(0)});
        Value *Result = B.CreateIntrinsic(
            IsGreater ? Intrinsic::riscv_tt_sfp_cc_gt
                      : Intrinsic::riscv_tt_sfp_cc_le,
            D->getType(),
            {PoisonValue::get(Old->getType()), Move, C, B.getInt32(8)});
        B.CreateIntrinsic(IsGreater ? Intrinsic::riscv_tt_sfp_cc_gt_test
                                    : Intrinsic::riscv_tt_sfp_cc_le_test,
                          D->getType(), {D, C, B.getInt32(getImm(*II, 3) & 7)});
        II->replaceAllUsesWith(Result);
        II->eraseFromParent();
        continue;
      }

      Value *Operand = II->getArgOperand(Tied);
      if (!IsOld(Tied)) {
        IRBuilder<> B(II);
        Operand = B.CreateIntrinsic(
            Intrinsic::riscv_tt_sfp_cc_mov, Operand->getType(),
            {castTo(B, Old, Operand->getType()), Operand, B.getInt32(0)});
        II->setArgOperand(Tied, Operand);
      }
      II->setArgOperand(0, Other ? Operand : PoisonValue::get(Old->getType()));
    }
}

bool LaneFlags::run() {
  findReplayed();
  bool HasMerge = false;
  for (const Instruction &I : instructions(F))
    HasMerge |= getIntrinsicID(&I) == Intrinsic::riscv_tt_sfp_assign_lv;
  auto CanChange = [&](const Instruction &I) {
    SmallVector<EffectOf, 2> Effects;
    getEffects(I, Effects);
    return any_of(Effects, [](const EffectOf &E) {
      return E.Kind != LaneFlagEffect::Read;
    });
  };

  if (!checkKinds()) {
    const bool Changed = IsOptimized && !HasError && foldImmediates();
    // Without any change of the flags, instruction selection can handle merges
    // by itself, and has more freedom to do so.
    if (!HasMerge || none_of(instructions(F), CanChange))
      return Changed;
    lowerMerges();
    lowerTiedOperands();
    F.addFnAttr(LaneFlagsAttr, "all-lanes");
    return true;
  }

  lowerConditions();
  if (!HasError) {
    analyze();
    checkState();
  }
  if (IsOptimized && !HasError) {
    // The length of a recording is a part of the program.
    const bool HasRecording = any_of(instructions(F), [&](const auto &I) {
      SmallVector<EffectOf, 2> Effects;
      getEffects(I, Effects);
      return any_of(Effects, [](const EffectOf &E) {
        return E.Kind == LaneFlagEffect::Record;
      });
    });
    if (!HasRecording) {
      simplifyFlags();
      if (avoidStack())
        simplifyFlags();
    }
    analyze();
    removeUnobservedOldValues();
    foldConstants();
    combineArithmetic();
    analyze();
  }
  lowerMerges();
  lowerTiedOperands();
  if (any_of(instructions(F), CanChange))
    F.addFnAttr(LaneFlagsAttr, "masked");
  return true;
}

void LaneFlags::findAllEnabled(SmallPtrSetImpl<const Instruction *> &Out) {
  findReplayed();
  analyze();
  forEachInst([&](const Instruction &I, const State &S) {
    if (!S.IsInconsistent && S.Current.areAllEnabled())
      Out.insert(&I);
  });
}

void LaneFlags::findMasked(SmallPtrSetImpl<const Instruction *> &Out) {
  findReplayed();
  analyze();
  forEachInst([&](const Instruction &I, const State &S) {
    if (!S.IsInconsistent && S.Current.IsMasked)
      Out.insert(&I);
  });
}

/// Find the places after which the flags aren't changed on any path until all
/// lanes have to be enabled: at an operation for all lanes that accesses state,
/// at a return, or at a call of a function that relies on them. So they must be
/// enabled there already, even if it isn't known what came before.
void LaneFlags::findExpectedEnabled() {
  // Whether this is so at the start of BB, given its end.
  auto GetStart = [&](const BasicBlock &BB, bool Expected) {
    for (const Instruction &I : reverse(BB))
      Expected = isExpectedBefore(I, Expected);
    return Expected;
  };
  DenseSet<const BasicBlock *> NotAtStart;
  bool Changed;
  do {
    Changed = false;
    for (const BasicBlock *BB : post_order(&F)) {
      const bool AtEnd = none_of(successors(BB), [&](const BasicBlock *Succ) {
        return NotAtStart.contains(Succ);
      });
      if (!GetStart(*BB, AtEnd))
        Changed |= NotAtStart.insert(BB).second;
    }
  } while (Changed);
  ExpectedAtEnd.clear();
  for (const BasicBlock &BB : F)
    if (none_of(successors(&BB), [&](const BasicBlock *Succ) {
          return NotAtStart.contains(Succ);
        }))
      ExpectedAtEnd.insert(&BB);
}

bool LaneFlags::isExpectedBefore(const Instruction &I, bool After) const {
  const auto *CB = dyn_cast<CallBase>(&I);
  if (isa<ReturnInst>(I) || (CB && isOtherFunction(*CB)) ||
      getAllLanesKind(I) == AllLanesKind::State)
    return true;
  if (isa<UnreachableInst>(I))
    return false;
  SmallVector<EffectOf, 2> Effects;
  getEffects(I, Effects);
  return After && all_of(Effects, [](const EffectOf &E) {
           return E.Kind == LaneFlagEffect::Read;
         });
}

/// Find the instructions before which it isn't known that all lanes are
/// enabled.
void LaneFlags::findNotEnabled(SmallPtrSetImpl<const Instruction *> &Out) {
  findReplayed();
  analyze();
  findExpectedEnabled();
  for (const BasicBlock &BB : F) {
    State S = In.lookup(&BB);
    if (!S.IsReached)
      continue;
    SmallVector<const Instruction *> Unknown;
    for (const Instruction &I : BB) {
      if (S.IsInconsistent || S.Current.IsMasked)
        Out.insert(&I);
      else if (!S.Current.areAllEnabled())
        Unknown.push_back(&I);
      advance(I, S);
    }
    if (Unknown.empty())
      continue;
    SmallPtrSet<const Instruction *, 16> IsUnknown(llvm::from_range, Unknown);
    bool Expected = ExpectedAtEnd.contains(&BB);
    for (const Instruction &I : reverse(BB)) {
      Expected = isExpectedBefore(I, Expected);
      if (!Expected && IsUnknown.contains(&I))
        Out.insert(&I);
    }
  }
}

/// Find the instructions that could be in a recording, also in one that is
/// executed at the same time. This is wider than ReplayedWords::isOnlyRecorded,
/// which is for what certainly has no effect yet.
void LaneFlags::findMaybeRecorded(SmallPtrSetImpl<const Instruction *> &Out) {
  // Without findReplayed, which leaves out recordings that don't matter for the
  // flags. They matter here if something for all lanes is in them.
  for (Instruction &I : instructions(F)) {
    const WordRecording R = getWordRecording(I, InstrBufAddress);
    if (!R.IsComplete)
      continue;
    Ignored.insert(&I);
    for (const Instruction *J = &I; J != R.End;) {
      J = J->getNextNode();
      Ignored.insert(J);
      Out.insert(J);
    }
  }
  analyze();
  forEachInst([&](const Instruction &I, const State &S) {
    if (S.IsRecording && getAllLanesKind(I) != AllLanesKind::State)
      Out.insert(&I);
  });
}

/// Enable all lanes around the operations for all lanes that only compute a
/// value, wherever that isn't known to be so already. The flags are saved on
/// the stack for that. This is always correct, no matter which lanes are
/// enabled there or why, as long as the stack has room, which checkState finds
/// out. Return how many elements the stack can have at any of these operations.
unsigned LaneFlags::enableForAllLanes() {
  SmallPtrSet<const Instruction *, 32> NotEnabled;
  findNotEnabled(NotEnabled);
  auto Insert = [](Instruction &Before, Intrinsic::ID ID,
                   ArrayRef<unsigned> Imms) {
    IRBuilder<> B(&Before);
    SmallVector<Value *, 2> Args;
    for (unsigned Imm : Imms)
      Args.push_back(B.getInt32(Imm));
    B.CreateIntrinsic(ID, Args);
  };
  for (BasicBlock &BB : F) {
    bool IsSaved = false;
    for (Instruction &I : make_early_inc_range(BB)) {
      const bool IsValue = getAllLanesKind(I) == AllLanesKind::Value;
      if (IsValue && !IsSaved && NotEnabled.contains(&I)) {
        Insert(I, Intrinsic::riscv_tt_sfp_cc_pushc, {0});
        Insert(I, Intrinsic::riscv_tt_sfp_cc_encc, {3, 10});
        IsSaved = true;
        ++NumSaved;
        continue;
      }
      // Everything else that could depend on the flags needs the old ones.
      if (IsSaved && !IsValue && (I.isTerminator() || dependsOnFlags(I))) {
        Insert(I, Intrinsic::riscv_tt_sfp_cc_popc, {0});
        IsSaved = false;
      }
    }
  }

  unsigned Depth = 0;
  analyze();
  forEachInst([&](const Instruction &I, const State &S) {
    if (getAllLanesKind(I) != AllLanesKind::None)
      Depth = std::max<unsigned>(Depth, S.Stack.size());
  });
  return Depth;
}

bool LaneFlags::dependsOnFlags(const Instruction &I) const {
  const auto *CB = dyn_cast<CallBase>(&I);
  if ((CB && isOtherFunction(*CB)) || getAllLanesKind(I) != AllLanesKind::None)
    return true;
  SmallVector<EffectOf, 2> Effects;
  getEffects(I, Effects, /*FindRecordings=*/true);
  return !Effects.empty();
}

void RISCVSFPU::findNotEnabled(Function &F, uint32_t InstrBufAddress,
                               SmallPtrSetImpl<const Instruction *> &Out) {
  LaneFlags(F, InstrBufAddress, /*IsOptimized=*/false, /*IsSilent=*/true)
      .findNotEnabled(Out);
}

void RISCVSFPU::findMaybeRecorded(Function &F, uint32_t InstrBufAddress,
                                  SmallPtrSetImpl<const Instruction *> &Out) {
  LaneFlags(F, InstrBufAddress, /*IsOptimized=*/false, /*IsSilent=*/true)
      .findMaybeRecorded(Out);
}

unsigned RISCVSFPU::enableForAllLanes(Function &F, uint32_t InstrBufAddress) {
  return LaneFlags(F, InstrBufAddress, /*IsOptimized=*/false, /*IsSilent=*/true)
      .enableForAllLanes();
}

void RISCVSFPU::findMasked(Function &F, uint32_t InstrBufAddress,
                           SmallPtrSetImpl<const Instruction *> &Out) {
  LaneFlags(F, InstrBufAddress, /*IsOptimized=*/false, /*IsSilent=*/true)
      .findMasked(Out);
}

void RISCVSFPU::findAllLanesEnabled(Function &F, uint32_t InstrBufAddress,
                                    SmallPtrSetImpl<const Instruction *> &Out) {
  LaneFlags(F, InstrBufAddress, /*IsOptimized=*/false, /*IsSilent=*/true)
      .findAllEnabled(Out);
}

bool RISCVSFPU::lowerLaneFlags(Function &F, uint32_t InstrBufAddress,
                               bool IsOptimized, bool HasError) {
  return LaneFlags(F, InstrBufAddress, IsOptimized, HasError).run();
}

LaneFlagEffect RISCVSFPU::getLaneFlagEffect(const Instruction &I,
                                            uint32_t InstrBufAddress) {
  Function &F = const_cast<Function &>(*I.getFunction());
  return LaneFlags(F, InstrBufAddress, /*IsOptimized=*/false, /*IsSilent=*/true)
      .getEffect(I, /*FindRecordings=*/true);
}

bool RISCVSFPU::dependsOnLaneFlags(const CallBase &CB) {
  return isOtherFunction(CB);
}
