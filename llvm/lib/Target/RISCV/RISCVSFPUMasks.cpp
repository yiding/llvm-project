//===-- RISCVSFPUMasks.cpp - From SFPU masks to lane flags ----------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// This turns the intrinsics with explicit masks, llvm.riscv.tt.sfp.mask.*, and
// the operations for all lanes in the same function into llvm.riscv.tt.sfp.cc.*
// ones, which work on the lanes that are enabled by the lane flags. After this,
// RISCVSFPULaneFlags treats such a function like any other.
//
// The function can also have operations that depend on the lane flags already,
// for example because functions in C++ and in Rust were inlined into the same
// one. All lanes are enabled where the program uses an operation for all lanes
// or one with a mask. But most of these only compute a value, so LLVM can have
// moved, merged or hoisted them to a place between changes of the flags by the
// other code. There, the flags are saved and all lanes are enabled around them:
//   sfppushc; sfpencc; ...; sfppopc
// So what follows is only about flags that this pass changes itself, relative
// to all lanes. All other operations that depend on flags or change them need
// those as they would be without this pass.
//
// 1. A mask is seen as a path: a list of conditions that all have to be true,
//    in the order in which they are written. They become nested changes of the
//    lane flags. A mask that isn't made by one of the intrinsics, such as a
//    phi, is a condition too, which compares it with zero.
//
//    Where a mask is used as an ordinary value, for example by a phi, it is
//    computed as -1 or 0 by operations for all lanes. The same is done for
//    exclusive or, and for masks that consist of too many comparisons.
//
// 2. Sets of lanes are Boolean functions of the comparisons in the function, as
//    binary decision diagrams. So it is known for any two of them whether one
//    contains the other or is its complement, no matter how they are written.
//
// 3. For each value, find the lanes in which it is needed. An operation can run
//    with more lanes enabled than that, but not with fewer. The operands of a
//    condition are needed in all lanes where the previous ones on the path are
//    true.
//
// 4. Only a merge, and other instructions with a mask, need particular lanes.
//    Go through the instructions in their order, and change the flags as late
//    as possible, to what is on the stack or its complement if that helps.
//
// 5. At the start of a block, the flags are what all its predecessors agree on.
//    If they don't, the predecessors take elements from the stack until they
//    do, and in the end all lanes are enabled.
//
// The set of lanes for a comparison means the result of the last time that it
// was executed. In a loop, that is a problem if the flags, or what is known
// about needed lanes, are older. This can't happen if all operands of a
// comparison are defined in blocks that strictly dominate the current one, or
// earlier in the same block: to get from such a definition to itself, one has
// to go through the start of its block, where it isn't allowed. The same is
// true for the lanes in which a value is needed, if they only depend on
// comparisons that dominate the value. Others are replaced by all lanes for
// which the result could be either.
//
//===----------------------------------------------------------------------===//

#include "RISCVSFPU.h"
#include "llvm/ADT/PostOrderIterator.h"
#include "llvm/ADT/SmallPtrSet.h"
#include "llvm/ADT/SmallSet.h"
#include "llvm/ADT/Statistic.h"
#include "llvm/IR/DebugInfoMetadata.h"
#include "llvm/IR/DiagnosticInfo.h"
#include "llvm/IR/Dominators.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/InstIterator.h"
#include "llvm/IR/IntrinsicInst.h"
#include "llvm/IR/IntrinsicsRISCV.h"
#include "llvm/Transforms/Utils/Local.h"
#include <deque>
#include <map>

using namespace llvm;
using namespace llvm::RISCVSFPU;

#define DEBUG_TYPE "riscv-sfpu-masks"

STATISTIC(NumMaskValues, "Number of masks computed as SFPU values");
STATISTIC(NumMergesRemoved, "Number of merges that are not needed");

namespace {

/// Sets of lanes, as Boolean functions of numbered conditions. The same
/// function always has the same number.
class LaneSets {
  struct Node {
    unsigned Var, Low, High;
  };
  std::vector<Node> Nodes = {{~0u, 0, 0}, {~0u, 1, 1}};
  DenseMap<std::pair<unsigned, std::pair<unsigned, unsigned>>, unsigned> Unique;
  DenseMap<std::pair<unsigned, std::pair<unsigned, unsigned>>, unsigned> Cache;

  unsigned make(unsigned Var, unsigned Low, unsigned High) {
    if (Low == High)
      return Low;
    auto [It, IsNew] = Unique.try_emplace({Var, {Low, High}}, Nodes.size());
    if (IsNew)
      Nodes.push_back({Var, Low, High});
    return It->second;
  }

  /// If ? Then : Else in each lane.
  unsigned choose(unsigned If, unsigned Then, unsigned Else) {
    if (If == All)
      return Then;
    if (If == None)
      return Else;
    if (Then == Else)
      return Then;
    if (Then == All && Else == None)
      return If;
    auto Key = std::make_pair(If, std::make_pair(Then, Else));
    if (auto It = Cache.find(Key); It != Cache.end())
      return It->second;
    const unsigned Var =
        std::min({Nodes[If].Var, Nodes[Then].Var, Nodes[Else].Var});
    auto Low = [&](unsigned S) {
      return Nodes[S].Var == Var ? Nodes[S].Low : S;
    };
    auto High = [&](unsigned S) {
      return Nodes[S].Var == Var ? Nodes[S].High : S;
    };
    const unsigned L = choose(Low(If), Low(Then), Low(Else));
    const unsigned H = choose(High(If), High(Then), High(Else));
    return Cache[Key] = make(Var, L, H);
  }

public:
  static constexpr unsigned None = 0, All = 1;

  unsigned getVar(unsigned Var) { return make(Var, None, All); }
  unsigned complement(unsigned A) { return choose(A, None, All); }
  unsigned intersect(unsigned A, unsigned B) { return choose(A, B, None); }
  unsigned unite(unsigned A, unsigned B) { return choose(A, All, B); }
  unsigned minus(unsigned A, unsigned B) { return choose(B, None, A); }
  unsigned exclusiveOr(unsigned A, unsigned B) {
    return choose(A, complement(B), B);
  }
  /// Whether A is a subset of B.
  bool contains(unsigned B, unsigned A) { return minus(A, B) == None; }

  /// Add the numbers of all conditions that A depends on to Vars.
  void getVars(unsigned A, SmallSet<unsigned, 16> &Vars) const {
    SmallVector<unsigned> Worklist = {A};
    DenseSet<unsigned> Seen;
    while (!Worklist.empty()) {
      const unsigned S = Worklist.pop_back_val();
      if (S <= 1 || !Seen.insert(S).second)
        continue;
      Vars.insert(Nodes[S].Var);
      Worklist.push_back(Nodes[S].Low);
      Worklist.push_back(Nodes[S].High);
    }
  }

  /// The lanes that are in A for any result of the condition Var.
  unsigned forget(unsigned A, unsigned Var) {
    DenseMap<unsigned, unsigned> Done;
    auto Visit = [&](auto &Self, unsigned S) -> unsigned {
      const Node N = Nodes[S];
      if (S <= 1 || N.Var > Var)
        return S;
      if (N.Var == Var)
        return unite(N.Low, N.High);
      if (auto It = Done.find(S); It != Done.end())
        return It->second;
      const unsigned Low = Self(Self, N.Low), High = Self(Self, N.High);
      return Done[S] = make(N.Var, Low, High);
    };
    return Visit(Visit, A);
  }
};

/// The operand of cc.cmp without its type.
enum Comparison : unsigned { LT, GE, EQ, NE, GT, LE };
enum ComparisonType : unsigned { UInt, Int, SignMagnitude, Float };

/// A condition without negations, except in comparisons.
struct Condition {
  enum KindTy { Compare, And, Or } Kind = Compare;
  /// Where it is true.
  unsigned Lanes = 0;
  Comparison Cmp = LT;
  ComparisonType Type = Int;
  /// B can also be an i32, which is the same value in all lanes.
  Value *A = nullptr, *B = nullptr;
  SmallVector<const Condition *, 2> Children;
};

/// What is known about a value that is used as a mask.
struct MaskInfo {
  unsigned Lanes = 0;
  SmallVector<const Condition *, 4> Path;
  /// The comparison of its value with zero, if there is one anyway.
  const Condition *AsValue = nullptr;
};

/// What the lane flags have to be at an instruction.
struct Requirement {
  Instruction *I;
  /// If this is set, exactly the lanes of the mask have to be enabled, but only
  /// those in Lanes matter. Otherwise, at least Lanes have to be.
  const MaskInfo *Mask;
  unsigned Lanes;
};

/// A change of the lane flags.
struct Action {
  enum KindTy { Push, Pop, Complement, Narrow } Kind;
  const Condition *Cond = nullptr;
};

/// The enabled lanes for each sfppushc that is not yet undone. The stack holds
/// those of the previous ones, and all lanes for the first.
using FlagState = SmallVector<unsigned, 8>;

class Masks {
  Function &F;
  const uint32_t InstrBufAddress;
  const bool IsOptimized, IsSilent;
  bool HasError = false;
  /// Whether there is something else that changes the lane flags, or could.
  bool HasOtherChanges = false;
  /// Whether there are operations of C++ that depend on the lane flags.
  bool HasFlagOps = false;
  /// How many elements the stack can have because of these.
  unsigned OtherDepth = 0;
  DominatorTree DT;

  LaneSets Sets;
  /// The operands of each condition that are instructions.
  SmallVector<SmallVector<Instruction *, 2>> Atoms;
  std::map<std::tuple<unsigned, void *, uint64_t, void *, uint64_t>, unsigned>
      AtomNumbers;
  std::deque<Condition> Conditions;
  /// Values with the result of an instruction that makes a mask.
  DenseMap<Value *, Value *> MaskValues;
  DenseMap<Value *, unsigned> MaskLanes;
  std::map<Value *, MaskInfo> MaskInfos;
  /// The place of each instruction in the function.
  DenseMap<const Value *, unsigned> Order;

  /// The lanes in which a value is needed.
  DenseMap<const Value *, unsigned> Needed;
  DenseMap<const BasicBlock *, SmallVector<Requirement, 0>> Requirements;
  DenseMap<const BasicBlock *, FlagState> Entry;

  void report(const Instruction &I, const Twine &Msg);
  bool findKinds();
  void checkModifiers();
  void checkInstructionWords();
  void removeAll();

  void splitResults();

  unsigned getAtom(unsigned Kind, Value *A, Value *B);
  unsigned getComparisonLanes(Comparison Cmp, ComparisonType Type, Value *A,
                              Value *B);
  unsigned getLanes(Value *V);
  unsigned simplifyLanes(unsigned Lanes, Value *V);
  Value *getMaskValue(Value *V);
  Value *getComparisonValue(IntrinsicInst &II, bool IsNegated, IRBuilder<> &B);
  void useMaskValues();
  const Condition *getValueCondition(Value *V, bool IsNegated);
  bool getOperands(Value *V, bool IsNegated, bool IsAnd,
                   SmallVectorImpl<std::pair<Value *, bool>> &Operands,
                   bool IsOperand = false);
  const Condition *getCondition(Value *V, bool IsNegated, unsigned Within,
                                unsigned &Size, unsigned Depth);
  const MaskInfo &getMask(Value *V);

  unsigned getNeededAt(unsigned Lanes, const Instruction &I);
  bool need(Value *V, unsigned Lanes);
  bool needPath(const MaskInfo &Mask);
  bool needOperands(Instruction &I);
  void computeNeeded();
  bool removeMerges();
  void sinkOperations();

  const Condition *simplify(const Condition *C, unsigned Within);
  static unsigned getCost(const Condition &C);
  bool isDone(unsigned Enabled, const Requirement &R);
  bool isNeededLater(unsigned Outer, unsigned Inner,
                     ArrayRef<Requirement> Later);
  struct Transition {
    /// The number of elements to take from the stack.
    unsigned NumPops = 0;
    bool IsComplement = false;
    SmallVector<const Condition *, 4> Conditions;
    unsigned Cost = ~0u;
  };
  Transition getTransition(const FlagState &S, const Requirement &R);
  bool isKnownAt(const MaskInfo &Mask, const Instruction &I);
  void collectRequirements(BasicBlock &BB);
  void popTo(FlagState &S, unsigned Size, SmallVectorImpl<Action> &Out);
  void visit(const Requirement &R, ArrayRef<Requirement> Later, FlagState &S,
             SmallVectorImpl<Action> &Out);
  void computeEntries(ArrayRef<BasicBlock *> Blocks);
  bool isAvailableIn(unsigned Lanes, const BasicBlock &BB);

  /// Operations that were replaced by one that also sets the flags.
  SmallVector<std::pair<Instruction *, Value *>> Combined;

  Value *emitCondition(const Condition &C, IRBuilder<> &B);
  bool combineWithArithmetic(const Condition &C, Instruction *Last,
                             IRBuilder<> &B);
  void emit(Instruction &At, ArrayRef<Action> Actions);
  void replaceOperation(IntrinsicInst &II);

public:
  Masks(Function &F, uint32_t InstrBufAddress, bool IsOptimized, bool IsSilent)
      : F(F), InstrBufAddress(InstrBufAddress), IsOptimized(IsOptimized),
        IsSilent(IsSilent), DT(F) {}
  bool run();
  bool hasError() const { return HasError; }
};
} // namespace

static Intrinsic::ID getIntrinsicID(const Value *V) {
  const auto *II = dyn_cast<IntrinsicInst>(V);
  return II ? II->getIntrinsicID() : Intrinsic::not_intrinsic;
}

static uint64_t getImm(const IntrinsicInst &II, unsigned Arg) {
  return cast<ConstantInt>(II.getArgOperand(Arg))->getZExtValue();
}

static bool isMaskOp(Intrinsic::ID ID) {
  return ID &&
         Intrinsic::getBaseName(ID).starts_with("llvm.riscv.tt.sfp.mask.");
}

/// Whether ID computes a mask and nothing else.
static bool makesMask(Intrinsic::ID ID) {
  switch (ID) {
  case Intrinsic::riscv_tt_sfp_mask_cmp:
  case Intrinsic::riscv_tt_sfp_mask_cmp_i:
  case Intrinsic::riscv_tt_sfp_mask_and:
  case Intrinsic::riscv_tt_sfp_mask_or:
  case Intrinsic::riscv_tt_sfp_mask_xor:
  case Intrinsic::riscv_tt_sfp_mask_not:
  case Intrinsic::riscv_tt_sfp_mask_all:
    return true;
  default:
    return false;
  }
}

/// Whether the first operand of ID says in which lanes it is done.
static bool takesMask(Intrinsic::ID ID) {
  switch (ID) {
  case Intrinsic::riscv_tt_sfp_mask_merge:
  case Intrinsic::riscv_tt_sfp_mask_store:
  case Intrinsic::riscv_tt_sfp_mask_writeconfig:
  case Intrinsic::riscv_tt_sfp_mask_writeconfig_i:
  case Intrinsic::riscv_tt_sfp_mask_cast_rand:
  case Intrinsic::riscv_tt_sfp_mask_stochrnd_rand:
  case Intrinsic::riscv_tt_sfp_mask_stochrnd_descale_rand:
  case Intrinsic::riscv_tt_sfp_mask_stochrnd_descale_i_rand:
  case Intrinsic::riscv_tt_sfp_mask_readconfig:
    return true;
  default:
    return false;
  }
}

/// Whether the operand Arg of II is a mask.
static bool isMaskOperand(const IntrinsicInst &II, unsigned Arg) {
  const Intrinsic::ID ID = II.getIntrinsicID();
  if (takesMask(ID))
    return Arg == 0;
  switch (ID) {
  case Intrinsic::riscv_tt_sfp_mask_and:
  case Intrinsic::riscv_tt_sfp_mask_or:
  case Intrinsic::riscv_tt_sfp_mask_xor:
  case Intrinsic::riscv_tt_sfp_mask_not:
    return true;
  default:
    return false;
  }
}

/// Return the intrinsic that does the same as ID in enabled lanes, if it isn't
/// one of those with the same name.
static Intrinsic::ID getFlagsVersion(Intrinsic::ID ID) {
  switch (ID) {
  case Intrinsic::riscv_tt_sfp_mask_merge:
    return Intrinsic::riscv_tt_sfp_assign_lv;
  case Intrinsic::riscv_tt_sfp_mask_store:
    return Intrinsic::riscv_tt_sfp_store;
  case Intrinsic::riscv_tt_sfp_mask_writeconfig:
    return Intrinsic::riscv_tt_sfp_writeconfig;
  case Intrinsic::riscv_tt_sfp_mask_writeconfig_i:
    return Intrinsic::riscv_tt_sfp_writeconfig_i;
  case Intrinsic::riscv_tt_sfp_mask_cast_rand:
    return Intrinsic::riscv_tt_sfp_cc_cast_rand;
  case Intrinsic::riscv_tt_sfp_mask_stochrnd_rand:
    return Intrinsic::riscv_tt_sfp_cc_stochrnd_rand;
  case Intrinsic::riscv_tt_sfp_mask_stochrnd_descale_rand:
    return Intrinsic::riscv_tt_sfp_cc_stochrnd_descale_rand;
  case Intrinsic::riscv_tt_sfp_mask_stochrnd_descale_i_rand:
    return Intrinsic::riscv_tt_sfp_cc_stochrnd_descale_i_rand;
  case Intrinsic::riscv_tt_sfp_mask_readconfig:
    return Intrinsic::riscv_tt_sfp_cc_readconfig;
  default:
    llvm_unreachable("not an operation with a mask");
  }
}

/// Whether Ty is an SFPU value, or a structure with several.
static bool isSFPUValue(Type *Ty) {
  if (auto *ST = dyn_cast<StructType>(Ty))
    return ST->getNumElements() && isSFPUValue(ST->getElementType(0));
  auto *VT = dyn_cast<FixedVectorType>(Ty);
  return VT && VT->getNumElements() == 32 &&
         (VT->getElementType()->isIntegerTy(32) ||
          VT->getElementType()->isFloatTy());
}

static Value *stripBitCasts(Value *V) {
  while (auto *Cast = dyn_cast<BitCastInst>(V))
    V = Cast->getOperand(0);
  return V;
}

/// How an operation that isn't specific to masks depends on lanes.
enum class LaneUse {
  /// Each lane of the results only depends on the same lane of the operands.
  Lanewise,
  /// The results depend on all lanes of the operands.
  Shuffle,
  /// It has other effects, which need all lanes.
  AllLanes,
  /// It uses all lanes, no matter what the flags are.
  IgnoresFlags,
};

static LaneUse getLaneUse(Intrinsic::ID ID) {
  switch (ID) {
  default:
    return lookupSFPUCCIntrinsicByAllLanes(ID) ? LaneUse::Lanewise
                                               : LaneUse::IgnoresFlags;
  case Intrinsic::riscv_tt_sfp_transp:
  case Intrinsic::riscv_tt_sfp_shft2_copy4:
  case Intrinsic::riscv_tt_sfp_shft2_copy4_ror:
  case Intrinsic::riscv_tt_sfp_shft2_lanes:
    return LaneUse::Shuffle;
  // Each enabled lane takes a random number.
  case Intrinsic::riscv_tt_sfp_cast_rand:
  case Intrinsic::riscv_tt_sfp_stochrnd_rand:
  case Intrinsic::riscv_tt_sfp_stochrnd_descale_rand:
  case Intrinsic::riscv_tt_sfp_stochrnd_descale_i_rand:
  case Intrinsic::riscv_tt_sfp_readconfig:
  case Intrinsic::riscv_tt_sfp_store:
  case Intrinsic::riscv_tt_sfp_writeconfig:
  case Intrinsic::riscv_tt_sfp_writeconfig_i:
    return LaneUse::AllLanes;
  }
}

//===----------------------------------------------------------------------===//
// Errors
//===----------------------------------------------------------------------===//

void Masks::report(const Instruction &I, const Twine &Msg) {
  HasError = true;
  if (!IsSilent)
    F.getContext().diagnose(DiagnosticInfoUnsupported(
        F, Msg + RISCVSFPU::getInlinedAt(I.getDebugLoc()), I.getDebugLoc()));
}

static std::string getPlace(const Instruction &I) {
  const DebugLoc &Loc = I.getDebugLoc();
  if (!Loc)
    return "";
  return (" at " + Loc->getFilename() + ":" + Twine(Loc.getLine()) + ":" +
          Twine(Loc.getCol()))
      .str();
}

/// Find out what else is in the function. Return whether there is anything to
/// do.
bool Masks::findKinds() {
  bool HasMask = false, HasAllLanes = false;
  for (const Instruction &I : instructions(F)) {
    const Intrinsic::ID ID = getIntrinsicID(&I);
    HasMask |= isMaskOp(ID);
    HasAllLanes |= getAllLanesKind(I) != AllLanesKind::None;
    HasFlagOps |= isFlagOp(I);
    if (ID == Intrinsic::riscv_tt_sfp_assign_lv)
      continue;
    const LaneFlagEffect Effect = getLaneFlagEffect(I, InstrBufAddress);
    HasOtherChanges |= isFlagOp(I) || (Effect != LaneFlagEffect::None &&
                                       Effect != LaneFlagEffect::Read);
  }
  if (HasMask)
    return true;
  if (!HasAllLanes || !HasOtherChanges)
    return false;
  // Instruction selection handles functions with only operations for all lanes.
  SmallPtrSet<const Instruction *, 32> NotEnabled;
  findNotEnabled(F, InstrBufAddress, NotEnabled);
  return any_of(instructions(F), [&](const Instruction &I) {
    return (isFlagOp(I) &&
            getIntrinsicID(&I) != Intrinsic::riscv_tt_sfp_assign_lv) ||
           (getAllLanesKind(I) == AllLanesKind::Value &&
            NotEnabled.contains(&I));
  });
}

void Masks::checkModifiers() {
  for (const Instruction &I : instructions(F)) {
    const auto *II = dyn_cast<IntrinsicInst>(&I);
    if (!II)
      continue;
    auto Check = [&](unsigned Arg, std::initializer_list<uint64_t> Valid) {
      if (!is_contained(Valid, getImm(*II, Arg)))
        report(I, "invalid modifier of an SFPU intrinsic");
    };
    switch (II->getIntrinsicID()) {
    default:
      break;
    case Intrinsic::riscv_tt_sfp_mask_cmp:
    case Intrinsic::riscv_tt_sfp_mask_cmp_i:
      if ((getImm(*II, 2) & 0xf) > LE)
        report(I, "invalid comparison of SFPU values");
      break;
    case Intrinsic::riscv_tt_sfp_mask_iadd:
      Check(2, {0, 2, 8, 10});
      break;
    case Intrinsic::riscv_tt_sfp_mask_iadd_i:
      Check(2, {1, 9});
      break;
    case Intrinsic::riscv_tt_sfp_mask_lz:
      Check(1, {2, 6, 10, 14});
      break;
    case Intrinsic::riscv_tt_sfp_mask_exexp:
      Check(1, {2, 3, 10, 11});
      break;
    case Intrinsic::riscv_tt_sfp_mask_store:
      if (getImm(*II, 2) == 10)
        report(I, "an SFPU store with modifier 10 can't have a mask, because "
                  "it always stores all lanes");
      break;
    }
  }
}

/// Operations for all lanes that access state, or use a mask for that, stay
/// where the program has them. If lanes can be disabled there, such a function
/// was called where it must not be. Those that only compute a value don't
/// matter, see enableForAllLanes.
///
/// For stores and everything else that also exists under the lane flags, this
/// can only be said if the function has nothing from C++. Then lanes can only
/// be disabled by instruction words.
void Masks::checkInstructionWords() {
  SmallPtrSet<const Instruction *, 32> Masked;
  findMasked(F, InstrBufAddress, Masked);
  if (Masked.empty())
    return;
  for (BasicBlock &BB : F) {
    // The last change of the flags in this block, and whether an error about it
    // was already reported.
    const Instruction *Changed = nullptr;
    bool IsReported = false;
    for (const Instruction &I : BB) {
      const Intrinsic::ID ID = getIntrinsicID(&I);
      const AllLanesKind Kind = getAllLanesKind(I);
      if (Kind == AllLanesKind::State && Masked.contains(&I) && !IsReported &&
          (HasFlagOps || !Changed)) {
        report(I, "an SFPU operation for all lanes (" +
                      Intrinsic::getBaseName(ID) +
                      ") can't be used here, because lanes may be disabled" +
                      (Changed ? " since the change of the lane flags" +
                                     getPlace(*Changed)
                               : ""));
        IsReported = true;
        continue;
      }
      const LaneFlagEffect Effect = getLaneFlagEffect(I, InstrBufAddress);
      if (Effect != LaneFlagEffect::None && Effect != LaneFlagEffect::Read &&
          Effect != LaneFlagEffect::Push &&
          Effect != LaneFlagEffect::EnableAll) {
        Changed = &I;
        IsReported = false;
        continue;
      }
      const bool IsSFPUOp =
          Kind != AllLanesKind::Value && ID &&
          Intrinsic::getBaseName(ID).starts_with("llvm.riscv.tt.sfp.") &&
          !makesMask(ID) && ID != Intrinsic::riscv_tt_sfp_nop;
      const auto *CB = dyn_cast<CallBase>(&I);
      if (HasFlagOps || !Changed || IsReported || !Masked.contains(&I) ||
          !(IsSFPUOp || I.isTerminator() || (CB && dependsOnLaneFlags(*CB))))
        continue;
      report(I, "SFPU lanes may be disabled here, because of an "
                "instruction word" +
                    getPlace(*Changed) +
                    ". In a function with masks, such instructions have to "
                    "enable all lanes again before anything else that uses "
                    "the SFPU");
      IsReported = true;
    }
  }
}

/// After an error, remove everything that is specific to masks.
void Masks::removeAll() {
  for (Instruction &I : make_early_inc_range(instructions(F)))
    if (isMaskOp(getIntrinsicID(&I))) {
      I.replaceAllUsesWith(PoisonValue::get(I.getType()));
      I.eraseFromParent();
    }
}

//===----------------------------------------------------------------------===//
// Preparation
//===----------------------------------------------------------------------===//

/// Make separate operations of those that return a value and a mask. If the
/// flags are changed right after the value is computed, emit combines them
/// again.
void Masks::splitResults() {
  SmallVector<IntrinsicInst *> Intrinsics;
  for (Instruction &I : instructions(F))
    if (auto *II = dyn_cast<IntrinsicInst>(&I))
      Intrinsics.push_back(II);
  for (IntrinsicInst *II : Intrinsics) {
    IRBuilder<> B(II);
    Value *Result, *Tested;
    uint32_t With = 0;
    Comparison Cmp;
    auto Compute = [&](Intrinsic::ID ID, ArrayRef<Value *> Args,
                       unsigned Modifier) {
      SmallVector<Value *, 3> AllArgs(Args);
      AllArgs.push_back(B.getInt32(Modifier));
      return B.CreateIntrinsic(ID, AllArgs);
    };
    Value *X = II->arg_empty() ? nullptr : II->getArgOperand(0);
    switch (II->getIntrinsicID()) {
    default:
      continue;
    case Intrinsic::riscv_tt_sfp_assign_lv:
      if (HasOtherChanges)
        continue;
      // All lanes are enabled.
      II->replaceAllUsesWith(II->getArgOperand(1));
      II->eraseFromParent();
      continue;
    case Intrinsic::riscv_tt_sfp_mask_iadd:
    case Intrinsic::riscv_tt_sfp_mask_iadd_i: {
      const unsigned Mod = getImm(*II, 2);
      Result = Tested =
          Compute(II->getIntrinsicID() == Intrinsic::riscv_tt_sfp_mask_iadd
                      ? Intrinsic::riscv_tt_sfp_iadd
                      : Intrinsic::riscv_tt_sfp_iadd_i,
                  {X, II->getArgOperand(1)}, (Mod & 3) | 4);
      Cmp = Mod & 8 ? GE : LT;
      break;
    }
    case Intrinsic::riscv_tt_sfp_mask_exexp: {
      const unsigned Mod = getImm(*II, 1);
      Result = Tested = Compute(Intrinsic::riscv_tt_sfp_exexp, {X}, Mod & 1);
      Cmp = Mod & 8 ? GE : LT;
      break;
    }
    case Intrinsic::riscv_tt_sfp_mask_lz: {
      const unsigned Mod = getImm(*II, 1);
      Result = Compute(Intrinsic::riscv_tt_sfp_lz, {X}, Mod & 4);
      Tested = Mod & 4 ? Result : X;
      With = Mod & 4 ? 32 : 0;
      Cmp = Mod & 8 ? EQ : NE;
      break;
    }
    }
    Value *Mask = B.CreateIntrinsic(
        Intrinsic::riscv_tt_sfp_mask_cmp_i, Tested->getType(),
        {Tested, B.getInt32(With), B.getInt32(Cmp | Int << 4)});
    for (User *U : make_early_inc_range(II->users()))
      if (auto *Extract = dyn_cast<ExtractValueInst>(U)) {
        Extract->replaceAllUsesWith(Extract->getIndices()[0] ? Mask : Result);
        Extract->eraseFromParent();
      }
    if (!II->use_empty()) {
      Value *Both =
          B.CreateInsertValue(PoisonValue::get(II->getType()), Result, 0);
      II->replaceAllUsesWith(B.CreateInsertValue(Both, Mask, 1));
    }
    II->eraseFromParent();
  }
}

//===----------------------------------------------------------------------===//
// Masks
//===----------------------------------------------------------------------===//

/// If V is the same constant in all lanes, return it.
static std::optional<uint32_t> getSplatConstant(const Value *V) {
  if (const auto *C = dyn_cast<ConstantInt>(V))
    return C->getZExtValue();
  const auto *II = dyn_cast<IntrinsicInst>(V);
  if (!II)
    return std::nullopt;
  if (II->getIntrinsicID() == Intrinsic::riscv_tt_sfp_splat) {
    if (const auto *C = dyn_cast<ConstantInt>(II->getArgOperand(0)))
      return C->getZExtValue();
  } else if (II->getIntrinsicID() == Intrinsic::riscv_tt_sfp_loadi) {
    const auto *C = dyn_cast<ConstantInt>(II->getArgOperand(1));
    uint32_t Result;
    if (C && C->getValue().isIntN(16) &&
        getLoadImmValue(getImm(*II, 0), C->getZExtValue(), Result))
      return Result;
  }
  return std::nullopt;
}

/// Return the number of the condition Kind(A, B).
unsigned Masks::getAtom(unsigned Kind, Value *A, Value *B) {
  auto GetKey = [](Value *V) -> std::pair<void *, uint64_t> {
    if (!V)
      return {nullptr, 0};
    if (std::optional<uint32_t> C = getSplatConstant(stripBitCasts(V)))
      return {nullptr, *C + 1ull};
    return {stripBitCasts(V), 0};
  };
  auto [PtrA, ConstA] = GetKey(A);
  auto [PtrB, ConstB] = GetKey(B);
  auto [It, IsNew] = AtomNumbers.try_emplace(
      std::make_tuple(Kind, PtrA, ConstA, PtrB, ConstB), Atoms.size());
  if (IsNew) {
    Atoms.emplace_back();
    for (void *Ptr : {PtrA, PtrB})
      if (auto *I = dyn_cast_or_null<Instruction>(static_cast<Value *>(Ptr)))
        Atoms.back().push_back(I);
  }
  return Sets.getVar(It->second);
}

unsigned Masks::getComparisonLanes(Comparison Cmp, ComparisonType Type,
                                   Value *A, Value *B) {
  // The kinds of conditions. An integer comparison is only about the sign of
  // the difference.
  enum { IsEqual, IsLess, IsLessOrdered };
  // x > y is y < x, and x <= y is y >= x.
  if (Cmp == GT || Cmp == LE) {
    Cmp = Cmp == GT ? LT : GE;
    std::swap(A, B);
  }
  const std::optional<uint32_t> KA = getSplatConstant(stripBitCasts(A)),
                                KB = getSplatConstant(stripBitCasts(B));
  unsigned Lanes;
  if (stripBitCasts(A) == stripBitCasts(B) || (KA && KB && *KA == *KB)) {
    Lanes = Cmp == EQ || Cmp == NE ? LaneSets::All : LaneSets::None;
  } else if (Cmp == EQ || Cmp == NE) {
    // The order doesn't matter, so take the one of the numbers.
    const bool Swap = KA || (!KB && stripBitCasts(B) < stripBitCasts(A));
    Lanes = Swap ? getAtom(IsEqual, B, A) : getAtom(IsEqual, A, B);
  } else {
    // With 0, both are about the sign bit.
    const bool IsInteger = Type == UInt || Type == Int;
    Lanes =
        getAtom(IsInteger || (KB && *KB == 0) ? IsLess : IsLessOrdered, A, B);
  }
  return Cmp == NE || Cmp == GE ? Sets.complement(Lanes) : Lanes;
}

/// The sets of lanes should not depend on too many conditions, because the time
/// to compute with them can grow exponentially. If that is the case for the
/// mask V, treat it as a condition of its own.
unsigned Masks::simplifyLanes(unsigned Lanes, Value *V) {
  enum { IsMask = 100 };
  SmallSet<unsigned, 16> Vars;
  Sets.getVars(Lanes, Vars);
  return Vars.size() > 12 ? getAtom(IsMask, V, nullptr) : Lanes;
}

/// Return the lanes in which the mask V is true.
unsigned Masks::getLanes(Value *V) {
  if (auto It = MaskLanes.find(V); It != MaskLanes.end())
    return It->second;
  auto *II = dyn_cast<IntrinsicInst>(V);
  auto GetArg = [&](unsigned Arg) { return getLanes(II->getArgOperand(Arg)); };
  unsigned Lanes;
  switch (getIntrinsicID(V)) {
  case Intrinsic::riscv_tt_sfp_mask_cmp:
  case Intrinsic::riscv_tt_sfp_mask_cmp_i: {
    const unsigned Mod = getImm(*II, 2);
    Lanes = getComparisonLanes(static_cast<Comparison>(Mod & 0xf),
                               static_cast<ComparisonType>(Mod >> 4),
                               II->getArgOperand(0), II->getArgOperand(1));
    break;
  }
  case Intrinsic::riscv_tt_sfp_mask_all:
    Lanes = LaneSets::All;
    break;
  case Intrinsic::riscv_tt_sfp_mask_not:
    Lanes = Sets.complement(GetArg(0));
    break;
  case Intrinsic::riscv_tt_sfp_mask_and:
    Lanes = simplifyLanes(Sets.intersect(GetArg(0), GetArg(1)), V);
    break;
  case Intrinsic::riscv_tt_sfp_mask_or:
    Lanes = simplifyLanes(Sets.unite(GetArg(0), GetArg(1)), V);
    break;
  case Intrinsic::riscv_tt_sfp_mask_xor:
    Lanes = simplifyLanes(Sets.exclusiveOr(GetArg(0), GetArg(1)), V);
    break;
  default:
    // Nothing is true in lanes with an undefined value.
    if (isa<UndefValue>(V))
      Lanes = LaneSets::None;
    else
      Lanes = getComparisonLanes(
          NE, Int, V, ConstantInt::get(Type::getInt32Ty(F.getContext()), 0));
    break;
  }
  return MaskLanes[V] = Lanes;
}

/// Compute the result of mask.cmp or mask.cmp.i as -1 or 0.
Value *Masks::getComparisonValue(IntrinsicInst &II, bool IsNegated,
                                 IRBuilder<> &B) {
  static const Comparison Negated[] = {GE, LT, NE, EQ, LE, GT};
  const unsigned Mod = getImm(II, 2);
  Comparison Cmp = static_cast<Comparison>(Mod & 0xf);
  if (IsNegated)
    Cmp = Negated[Cmp];
  const bool IsInteger = Mod >> 4 == UInt || Mod >> 4 == Int;
  Value *X = II.getArgOperand(0), *Y = II.getArgOperand(1);
  Type *IntTy = II.getType();

  auto GetSign = [&](Value *V) {
    return B.CreateIntrinsic(
        Intrinsic::riscv_tt_sfp_shft_i,
        {B.CreateBitCast(V, IntTy), B.getInt32(-31), B.getInt32(7)});
  };
  auto Not = [&](Value *V) {
    return B.CreateIntrinsic(Intrinsic::riscv_tt_sfp_not, {V});
  };
  const std::optional<uint32_t> K = getSplatConstant(stripBitCasts(Y));
  if (K && *K == 0 && (Cmp == LT || Cmp == GE)) {
    Value *Sign = GetSign(X);
    return Cmp == LT ? Sign : Not(Sign);
  }
  if (Y->getType()->isIntegerTy())
    Y = B.CreateIntrinsic(Intrinsic::riscv_tt_sfp_splat, X->getType(), {Y});

  auto Compare = [&](Intrinsic::ID ID, Value *D, Value *C) {
    return B.CreateIntrinsic(ID, D->getType(), {D, C, B.getInt32(8)});
  };
  if (Cmp == EQ)
    return B.CreateIntrinsic(Intrinsic::riscv_tt_sfp_and,
                             {Compare(Intrinsic::riscv_tt_sfp_le, X, Y),
                              Compare(Intrinsic::riscv_tt_sfp_le, Y, X)});
  if (Cmp == NE)
    return B.CreateIntrinsic(Intrinsic::riscv_tt_sfp_or,
                             {Compare(Intrinsic::riscv_tt_sfp_gt, X, Y),
                              Compare(Intrinsic::riscv_tt_sfp_gt, Y, X)});
  // x > y is y < x, and x <= y is y >= x.
  if (Cmp == GT || Cmp == LE) {
    Cmp = Cmp == GT ? LT : GE;
    std::swap(X, Y);
  }
  if (!IsInteger)
    return Compare(Cmp == LT ? Intrinsic::riscv_tt_sfp_gt
                             : Intrinsic::riscv_tt_sfp_le,
                   Y, X);
  Value *Sign = GetSign(B.CreateIntrinsic(
      Intrinsic::riscv_tt_sfp_iadd,
      {B.CreateBitCast(X, IntTy), B.CreateBitCast(Y, IntTy), B.getInt32(6)}));
  return Cmp == LT ? Sign : Not(Sign);
}

/// Whether each lane of V is known to be -1 or 0. Phis in Seen are assumed to
/// be if everything else is.
static bool isZeroOrAllOnes(const Value *V,
                            SmallPtrSetImpl<const Value *> &Seen) {
  if (isa<UndefValue>(V) || !Seen.insert(V).second)
    return true;
  if (std::optional<uint32_t> C = getSplatConstant(V))
    return *C == 0 || *C == ~0u;
  if (const auto *Phi = dyn_cast<PHINode>(V))
    return all_of(Phi->incoming_values(),
                  [&](const Value *In) { return isZeroOrAllOnes(In, Seen); });
  if (const auto *Select = dyn_cast<SelectInst>(V))
    return isZeroOrAllOnes(Select->getTrueValue(), Seen) &&
           isZeroOrAllOnes(Select->getFalseValue(), Seen);
  if (makesMask(getIntrinsicID(V)))
    return true;
  switch (getIntrinsicID(V)) {
  default:
    return false;
  case Intrinsic::riscv_tt_sfp_gt:
  case Intrinsic::riscv_tt_sfp_le:
    return true;
  case Intrinsic::riscv_tt_sfp_mask_merge:
    return isZeroOrAllOnes(cast<User>(V)->getOperand(1), Seen) &&
           isZeroOrAllOnes(cast<User>(V)->getOperand(2), Seen);
  case Intrinsic::riscv_tt_sfp_and:
  case Intrinsic::riscv_tt_sfp_or:
  case Intrinsic::riscv_tt_sfp_xor:
    return isZeroOrAllOnes(cast<User>(V)->getOperand(0), Seen) &&
           isZeroOrAllOnes(cast<User>(V)->getOperand(1), Seen);
  case Intrinsic::riscv_tt_sfp_not:
    return isZeroOrAllOnes(cast<User>(V)->getOperand(0), Seen);
  }
}

/// Return the mask V as a value which is -1 or 0 in each lane, computed where V
/// is defined.
Value *Masks::getMaskValue(Value *V) {
  if (auto It = MaskValues.find(V); It != MaskValues.end())
    return It->second;

  auto *II = dyn_cast<IntrinsicInst>(V);
  const Intrinsic::ID ID = getIntrinsicID(V);
  IRBuilder<> B(&*F.getEntryBlock().getFirstInsertionPt());
  if (auto *Phi = dyn_cast<PHINode>(V)) {
    B.SetInsertPoint(&*Phi->getParent()->getFirstInsertionPt());
  } else if (auto *I = dyn_cast<Instruction>(V)) {
    B.SetInsertPoint(I->getNextNode());
    B.SetCurrentDebugLocation(I->getDebugLoc());
  }

  Value *Result;
  switch (ID) {
  case Intrinsic::riscv_tt_sfp_mask_cmp:
  case Intrinsic::riscv_tt_sfp_mask_cmp_i:
    Result = getComparisonValue(*II, /*IsNegated=*/false, B);
    break;
  case Intrinsic::riscv_tt_sfp_mask_all:
    Result = B.CreateIntrinsic(Intrinsic::riscv_tt_sfp_splat, V->getType(),
                               {B.getInt32(-1)});
    break;
  case Intrinsic::riscv_tt_sfp_mask_not: {
    Value *Arg = II->getArgOperand(0);
    const Intrinsic::ID ArgID = getIntrinsicID(Arg);
    if (ArgID == Intrinsic::riscv_tt_sfp_mask_all)
      Result = B.CreateIntrinsic(Intrinsic::riscv_tt_sfp_splat, V->getType(),
                                 {B.getInt32(0)});
    else if (ArgID == Intrinsic::riscv_tt_sfp_mask_cmp ||
             ArgID == Intrinsic::riscv_tt_sfp_mask_cmp_i)
      Result = getComparisonValue(*cast<IntrinsicInst>(Arg),
                                  /*IsNegated=*/true, B);
    else
      Result =
          B.CreateIntrinsic(Intrinsic::riscv_tt_sfp_not, {getMaskValue(Arg)});
    break;
  }
  case Intrinsic::riscv_tt_sfp_mask_and:
  case Intrinsic::riscv_tt_sfp_mask_or:
  case Intrinsic::riscv_tt_sfp_mask_xor: {
    const Intrinsic::ID Op =
        ID == Intrinsic::riscv_tt_sfp_mask_and  ? Intrinsic::riscv_tt_sfp_and
        : ID == Intrinsic::riscv_tt_sfp_mask_or ? Intrinsic::riscv_tt_sfp_or
                                                : Intrinsic::riscv_tt_sfp_xor;
    Result = B.CreateIntrinsic(Op, {getMaskValue(II->getArgOperand(0)),
                                    getMaskValue(II->getArgOperand(1))});
    break;
  }
  default: {
    if (isa<UndefValue>(V)) {
      // See getLanes.
      Result = B.CreateIntrinsic(Intrinsic::riscv_tt_sfp_splat, V->getType(),
                                 {B.getInt32(0)});
      break;
    }
    SmallPtrSet<const Value *, 8> Seen;
    if (isZeroOrAllOnes(V, Seen)) {
      Result = V;
      break;
    }
    Value *Zero = B.CreateIntrinsic(Intrinsic::riscv_tt_sfp_splat, V->getType(),
                                    {B.getInt32(0)});
    auto IsGreater = [&](Value *X, Value *Y) {
      return B.CreateIntrinsic(Intrinsic::riscv_tt_sfp_gt, V->getType(),
                               {X, Y, B.getInt32(8)});
    };
    Result = B.CreateIntrinsic(Intrinsic::riscv_tt_sfp_or,
                               {IsGreater(V, Zero), IsGreater(Zero, V)});
    break;
  }
  }
  if (makesMask(ID))
    ++NumMaskValues;
  return MaskValues[V] = Result;
}

/// Use a value wherever a mask isn't used as a mask.
void Masks::useMaskValues() {
  SmallVector<Instruction *> MaskInsts;
  for (Instruction &I : instructions(F))
    if (makesMask(getIntrinsicID(&I)))
      MaskInsts.push_back(&I);
  for (Instruction *I : MaskInsts)
    for (Use &U : make_early_inc_range(I->uses())) {
      const auto *User = dyn_cast<IntrinsicInst>(U.getUser());
      if (!User || !isMaskOperand(*User, U.getOperandNo()))
        U.set(getMaskValue(I));
    }
}

/// Return the condition that the value of the mask V isn't zero.
const Condition *Masks::getValueCondition(Value *V, bool IsNegated) {
  Condition C;
  C.Lanes = IsNegated ? Sets.complement(getLanes(V)) : getLanes(V);
  C.Cmp = IsNegated ? EQ : NE;
  C.A =
      makesMask(getIntrinsicID(V)) || isa<UndefValue>(V) ? getMaskValue(V) : V;
  C.B = ConstantInt::get(Type::getInt32Ty(F.getContext()), 0);
  return &Conditions.emplace_back(std::move(C));
}

/// Take the conjunction, or disjunction, V apart as far as possible, but not
/// where the value of an operand exists anyway. The second part of an operand
/// is whether it is negated.
bool Masks::getOperands(Value *V, bool IsNegated, bool IsAnd,
                        SmallVectorImpl<std::pair<Value *, bool>> &Operands,
                        bool IsOperand) {
  const Intrinsic::ID ID = getIntrinsicID(V);
  if (ID == Intrinsic::riscv_tt_sfp_mask_not)
    return getOperands(cast<User>(V)->getOperand(0), !IsNegated, IsAnd,
                       Operands, IsOperand);
  if (ID != (IsNegated != IsAnd ? Intrinsic::riscv_tt_sfp_mask_and
                                : Intrinsic::riscv_tt_sfp_mask_or) ||
      (IsOperand && MaskValues.contains(V))) {
    Operands.push_back({V, IsNegated});
    // This also limits the time if many masks are used twice.
    return Operands.size() <= 32;
  }
  return all_of(cast<CallBase>(V)->args(), [&](Value *Arg) {
    return getOperands(Arg, IsNegated, IsAnd, Operands, /*IsOperand=*/true);
  });
}

/// Return the mask V as a tree of comparisons, which is right in the lanes
/// Within. It must not be the same in all of them. Size is the number of
/// comparisons so far, and Depth that of disjunctions around this. Each of
/// these may need an element of the stack.
const Condition *Masks::getCondition(Value *V, bool IsNegated, unsigned Within,
                                     unsigned &Size, unsigned Depth) {
  while (getIntrinsicID(V) == Intrinsic::riscv_tt_sfp_mask_not) {
    V = cast<User>(V)->getOperand(0);
    IsNegated = !IsNegated;
  }
  auto GetLanes = [&](Value *V, bool IsNegated) {
    return IsNegated ? Sets.complement(getLanes(V)) : getLanes(V);
  };
  // This limits the time if many masks are used twice.
  if (++Size > 32)
    return getValueCondition(V, IsNegated);

  const Intrinsic::ID ID = getIntrinsicID(V);
  if (ID == Intrinsic::riscv_tt_sfp_mask_cmp ||
      ID == Intrinsic::riscv_tt_sfp_mask_cmp_i) {
    auto *II = cast<IntrinsicInst>(V);
    static const Comparison Negated[] = {GE, LT, NE, EQ, LE, GT};
    Condition C;
    C.Lanes = GetLanes(V, IsNegated);
    const unsigned Mod = getImm(*II, 2);
    C.Cmp = static_cast<Comparison>(Mod & 0xf);
    if (IsNegated)
      C.Cmp = Negated[C.Cmp];
    C.Type = static_cast<ComparisonType>(Mod >> 4);
    C.A = II->getArgOperand(0);
    C.B = II->getArgOperand(1);
    return &Conditions.emplace_back(std::move(C));
  }
  if (MaskValues.contains(V))
    return getValueCondition(V, IsNegated);
  // The others include mask.all and mask.xor.
  if (ID != Intrinsic::riscv_tt_sfp_mask_and &&
      ID != Intrinsic::riscv_tt_sfp_mask_or)
    return getValueCondition(V, IsNegated);

  const bool IsAnd = (ID == Intrinsic::riscv_tt_sfp_mask_and) != IsNegated;
  SmallVector<std::pair<Value *, bool>> Operands;
  if ((!IsAnd && Depth == 2) || !getOperands(V, IsNegated, IsAnd, Operands))
    return getValueCondition(V, IsNegated);
  Condition C;
  C.Kind = IsAnd ? Condition::And : Condition::Or;
  C.Lanes = IsAnd ? LaneSets::All : LaneSets::None;
  unsigned Rest = Within;
  for (auto [Operand, IsOperandNegated] : Operands) {
    // Leave out what doesn't change anything. The next operands only matter
    // where this one doesn't decide.
    const unsigned Lanes = GetLanes(Operand, IsOperandNegated);
    if (IsAnd ? Sets.contains(Lanes, Rest)
              : Sets.intersect(Lanes, Rest) == LaneSets::None)
      continue;
    // This is only possible if the lanes of V are too complicated.
    if (IsAnd ? Sets.intersect(Lanes, Rest) == LaneSets::None
              : Sets.contains(Lanes, Rest))
      return getValueCondition(V, IsNegated);
    const Condition *Child =
        getCondition(Operand, IsOperandNegated, Rest, Size, Depth + !IsAnd);
    C.Children.push_back(Child);
    C.Lanes = IsAnd ? Sets.intersect(C.Lanes, Child->Lanes)
                    : Sets.unite(C.Lanes, Child->Lanes);
    Rest = IsAnd ? Sets.intersect(Rest, Lanes) : Sets.minus(Rest, Lanes);
  }
  if (C.Children.empty() ||
      Sets.intersect(Within,
                     Sets.exclusiveOr(C.Lanes, GetLanes(V, IsNegated))) !=
          LaneSets::None)
    return getValueCondition(V, IsNegated);
  if (C.Children.size() == 1)
    return C.Children[0];
  return &Conditions.emplace_back(std::move(C));
}

const MaskInfo &Masks::getMask(Value *V) {
  auto [It, IsNew] = MaskInfos.try_emplace(V);
  MaskInfo &Mask = It->second;
  if (!IsNew)
    return Mask;
  Mask.Lanes = getLanes(V);
  SmallVector<std::pair<Value *, bool>> Operands;
  unsigned Lanes = LaneSets::All;
  if (getOperands(V, /*IsNegated=*/false, /*IsAnd=*/true, Operands)) {
    // The outer conditions usually come first in the function, no matter how
    // the masks are combined.
    llvm::stable_sort(Operands, [&](const auto &A, const auto &B) {
      return Order.lookup(A.first) < Order.lookup(B.first);
    });
    for (auto [Operand, IsNegated] : Operands) {
      const unsigned New =
          IsNegated ? Sets.complement(getLanes(Operand)) : getLanes(Operand);
      if (Sets.contains(New, Lanes))
        continue;
      unsigned Size = 0;
      Mask.Path.push_back(Sets.intersect(Lanes, New) == LaneSets::None
                              ? getValueCondition(Operand, IsNegated)
                              : getCondition(Operand, IsNegated, Lanes, Size,
                                             /*Depth=*/0));
      Lanes = Sets.intersect(Lanes, Mask.Path.back()->Lanes);
    }
  }
  if (Lanes != Mask.Lanes)
    Mask.Path.assign(1, getValueCondition(V, /*IsNegated=*/false));
  return Mask;
}

//===----------------------------------------------------------------------===//
// Needed lanes
//===----------------------------------------------------------------------===//

/// Extend Lanes to a set that only depends on conditions that are known at I,
/// or before its block if it is a phi.
unsigned Masks::getNeededAt(unsigned Lanes, const Instruction &I) {
  SmallSet<unsigned, 16> Vars;
  Sets.getVars(Lanes, Vars);
  unsigned NumVars = 0;
  for (unsigned Var : Vars) {
    const bool IsKnown = all_of(Atoms[Var], [&](Instruction *Def) {
      return isa<PHINode>(I)
                 ? DT.properlyDominates(Def->getParent(), I.getParent())
                 : DT.dominates(Def, &I);
    });
    if (IsKnown)
      ++NumVars;
    else
      Lanes = Sets.forget(Lanes, Var);
  }
  return NumVars > 16 ? LaneSets::All : Lanes;
}

/// Note that V is needed in Lanes. Return whether that is new.
bool Masks::need(Value *V, unsigned Lanes) {
  const auto *I = dyn_cast<Instruction>(V);
  if (!I || !isSFPUValue(V->getType()))
    return false;
  unsigned &Old = Needed[V];
  const unsigned New = getNeededAt(Sets.unite(Old, Lanes), *I);
  return std::exchange(Old, New) != New;
}

/// An operand of a condition only matters in lanes where the previous ones
/// don't decide: they are all true in a conjunction, or all false in a
/// disjunction. This is so no matter in which order they are evaluated.
bool Masks::needPath(const MaskInfo &Mask) {
  bool Changed = false;
  auto Visit = [&](auto &Self, const Condition &C, unsigned Lanes) -> void {
    for (const Condition *Child : C.Children) {
      Self(Self, *Child, Lanes);
      Lanes = C.Kind == Condition::And ? Sets.intersect(Lanes, Child->Lanes)
                                       : Sets.minus(Lanes, Child->Lanes);
    }
    for (Value *V : {C.A, C.B})
      if (V)
        Changed |= need(V, Lanes);
  };
  unsigned Lanes = LaneSets::All;
  for (const Condition *C : Mask.Path) {
    Visit(Visit, *C, Lanes);
    Lanes = Sets.intersect(Lanes, C->Lanes);
  }
  if (Mask.AsValue)
    Changed |= need(Mask.AsValue->A, LaneSets::All);
  return Changed;
}

bool Masks::needOperands(Instruction &I) {
  bool Changed = false;
  auto NeedAll = [&](unsigned First, unsigned Lanes) {
    const unsigned End =
        isa<CallBase>(I) ? cast<CallBase>(I).arg_size() : I.getNumOperands();
    for (unsigned Op = First; Op < End; ++Op)
      Changed |= need(I.getOperand(Op), Lanes);
  };
  const Intrinsic::ID ID = getIntrinsicID(&I);
  const unsigned Lanes = Needed.lookup(&I);
  if (makesMask(ID))
    return false;
  if (takesMask(ID)) {
    const MaskInfo &Mask = getMask(I.getOperand(0));
    if (ID == Intrinsic::riscv_tt_sfp_mask_merge) {
      if (Lanes == LaneSets::None)
        return false;
      Changed |= need(I.getOperand(1), Sets.intersect(Lanes, Mask.Lanes));
      Changed |= need(I.getOperand(2), Sets.minus(Lanes, Mask.Lanes));
    } else if (ID == Intrinsic::riscv_tt_sfp_mask_store) {
      Changed |= need(I.getOperand(1), Mask.Lanes);
    } else if (ID == Intrinsic::riscv_tt_sfp_mask_writeconfig) {
      // This moves values between lanes.
      Changed |= need(I.getOperand(1), LaneSets::All);
    } else if (ID != Intrinsic::riscv_tt_sfp_mask_writeconfig_i) {
      Changed |= need(I.getOperand(1), Sets.minus(Lanes, Mask.Lanes));
      NeedAll(2, Mask.Lanes);
    }
    return needPath(Mask) || Changed;
  }
  if (isa<PHINode, SelectInst, FreezeInst, BitCastInst, ExtractValueInst,
          InsertValueInst>(I)) {
    NeedAll(0, Lanes);
    return Changed;
  }
  const LaneUse Use = getLaneUse(ID);
  if (Use == LaneUse::Lanewise)
    NeedAll(0, Lanes);
  else if (Use != LaneUse::Shuffle || Lanes != LaneSets::None)
    NeedAll(0, LaneSets::All);
  return Changed;
}

void Masks::computeNeeded() {
  Needed.clear();
  bool Changed;
  do {
    Changed = false;
    for (BasicBlock *BB : post_order(&F))
      for (Instruction &I : reverse(*BB))
        Changed |= needOperands(I);
  } while (Changed);
}

/// Remove merges and other operations with a mask that is known to be true or
/// false in all lanes that matter. Return whether there were any.
bool Masks::removeMerges() {
  bool Changed = false;
  for (Instruction &I : make_early_inc_range(instructions(F))) {
    const Intrinsic::ID ID = getIntrinsicID(&I);
    if (!takesMask(ID) || !DT.isReachableFromEntry(I.getParent()))
      continue;
    const bool IsMerge = ID == Intrinsic::riscv_tt_sfp_mask_merge;
    const unsigned Lanes = IsMerge ? Needed.lookup(&I) : LaneSets::All;
    const unsigned Mask = getMask(I.getOperand(0)).Lanes;
    if (Sets.intersect(Lanes, Mask) == LaneSets::None ||
        (IsMerge && I.getOperand(1) == I.getOperand(2))) {
      if (!I.getType()->isVoidTy())
        I.replaceAllUsesWith(I.getOperand(IsMerge ? 2 : 1));
    } else if (IsMerge && Sets.contains(Mask, Lanes)) {
      I.replaceAllUsesWith(I.getOperand(1));
    } else {
      continue;
    }
    MaskValues.erase(&I);
    I.eraseFromParent();
    ++NumMergesRemoved;
    Changed = true;
  }
  return Changed;
}

/// Compute each value just before it is used, unless that needs more registers.
/// Most operations are then in the lanes of the merge that uses them, so that
/// one instruction can do both, and the operands of a condition don't need
/// registers while the previous ones are evaluated.
void Masks::sinkOperations() {
  // The instructions that evaluate a condition about each value.
  DenseMap<Value *, SmallVector<Instruction *, 2>> Evaluated;
  for (Instruction &I : instructions(F)) {
    if (!takesMask(getIntrinsicID(&I)))
      continue;
    auto Visit = [&](auto &Self, const Condition &C) -> void {
      for (const Condition *Child : C.Children)
        Self(Self, *Child);
      for (Value *V : {C.A, C.B})
        if (V)
          Evaluated[V].push_back(&I);
    };
    const MaskInfo &Mask = getMask(I.getOperand(0));
    for (const Condition *C : Mask.Path)
      Visit(Visit, *C);
    if (Mask.AsValue)
      Visit(Visit, *Mask.AsValue);
  }

  auto IsCopy = [](const Value *V) {
    return isa<BitCastInst, ExtractValueInst>(V);
  };
  // Whether V isn't needed anymore after At, which uses it.
  auto EndsAt = [&](Value *V, Instruction &At) {
    SmallVector<Value *> Worklist = {V};
    while (!Worklist.empty()) {
      Value *Next = Worklist.pop_back_val();
      SmallVector<Instruction *> Users;
      if (auto It = Evaluated.find(Next); It != Evaluated.end())
        Users.append(It->second.begin(), It->second.end());
      for (User *U : Next->users())
        if (!makesMask(getIntrinsicID(U)))
          Users.push_back(cast<Instruction>(U));
      for (Instruction *U : Users) {
        if (U->getParent() != At.getParent() || isa<PHINode>(U))
          return false;
        if (U == &At)
          continue;
        if (IsCopy(U))
          Worklist.push_back(U);
        else if (!U->comesBefore(&At))
          return false;
      }
    }
    return true;
  };

  SmallPtrSet<const Instruction *, 32> NotEnabled;
  if (HasOtherChanges)
    findNotEnabled(F, InstrBufAddress, NotEnabled);

  for (BasicBlock &BB : F)
    for (Instruction &I : make_early_inc_range(reverse(BB))) {
      const Intrinsic::ID ID = getIntrinsicID(&I);
      const bool IsFree = makesMask(ID) || IsCopy(&I);
      if (!IsFree &&
          (!lookupSFPUCCIntrinsicByAllLanes(ID) ||
           getLaneUse(ID) == LaneUse::AllLanes || I.mayWriteToMemory()))
        continue;

      Instruction *First = nullptr;
      auto AddUser = [&](Instruction *U) {
        if (U->getParent() == &BB && !isa<PHINode>(U) &&
            (!First || U->comesBefore(First)))
          First = U;
      };
      for (User *U : I.users())
        AddUser(cast<Instruction>(U));
      if (auto It = Evaluated.find(&I); It != Evaluated.end())
        for_each(It->second, AddUser);
      if (!First)
        continue;
      // The flags can be changed before the operations that only this needs.
      if (makesMask(ID) && takesMask(getIntrinsicID(First))) {
        const unsigned Lanes = getMask(First->getOperand(0)).Lanes;
        for (Instruction *P = First->getPrevNode(); P && P != &I;
             P = P->getPrevNode()) {
          const Intrinsic::ID PID = getIntrinsicID(P);
          if (!IsCopy(P) && !makesMask(PID) &&
              (!lookupSFPUCCIntrinsicByAllLanes(PID) ||
               getLaneUse(PID) == LaneUse::AllLanes ||
               !Sets.contains(Lanes, Needed.lookup(P))))
            break;
          First = P;
        }
      }
      if (First == I.getNextNode())
        continue;
      // This would be correct, but the flags have to be saved there.
      if (!IsFree && NotEnabled.contains(First) && !NotEnabled.contains(&I))
        continue;

      if (!IsFree) {
        unsigned NumResults = 0;
        for (User *U : I.users())
          NumResults += isa<ExtractValueInst>(U);
        SmallPtrSet<Value *, 8> Longer;
        for (Value *Arg : I.operands())
          if (isa<Instruction>(Arg) && isSFPUValue(Arg->getType()) &&
              !getSplatConstant(stripBitCasts(Arg)) && EndsAt(Arg, I))
            Longer.insert(stripBitCasts(Arg));
        if (Longer.size() > std::max(NumResults, 1u))
          continue;
        if (I.mayReadFromMemory() &&
            any_of(make_range(I.getIterator(), First->getIterator()),
                   [](const Instruction &I) { return I.mayWriteToMemory(); }))
          continue;
        // Don't move it to where this needs other lanes.
        const Intrinsic::ID UserID = getIntrinsicID(First);
        const unsigned Lanes = Needed.lookup(&I);
        if (takesMask(UserID)
                ? !Sets.contains(getMask(First->getOperand(0)).Lanes, Lanes)
                : isSFPUValue(First->getType()) && !makesMask(UserID) &&
                      !Sets.contains(Needed.lookup(First), Lanes) &&
                      getLaneUse(UserID) == LaneUse::Lanewise)
          continue;
      }
      I.moveBefore(First->getIterator());
      if (!NotEnabled.contains(First))
        NotEnabled.erase(&I);
    }
}

//===----------------------------------------------------------------------===//
// Changes of the flags
//===----------------------------------------------------------------------===//

/// Return what is left of C if only the lanes Within matter. The result is null
/// if it is true in all of them, and C itself if it can't be simplified. That
/// includes a condition that is false in all of them, which is only possible
/// for a mask without any lanes.
const Condition *Masks::simplify(const Condition *C, unsigned Within) {
  if (Sets.contains(C->Lanes, Within))
    return nullptr;
  if (C->Kind == Condition::Compare)
    return C;
  Condition Result;
  Result.Kind = C->Kind;
  Result.Lanes = C->Lanes;
  const bool IsAnd = C->Kind == Condition::And;
  bool Changed = false;
  for (const Condition *Child : C->Children) {
    // A child of a disjunction without any lanes can be left out.
    const Condition *New = nullptr;
    if (IsAnd || Sets.intersect(Within, Child->Lanes) != LaneSets::None)
      New = simplify(Child, Within);
    // The others only matter where this one doesn't decide.
    Within = IsAnd ? Sets.intersect(Within, Child->Lanes)
                   : Sets.minus(Within, Child->Lanes);
    Changed |= New != Child;
    if (New)
      Result.Children.push_back(New);
  }
  if (!Changed || Result.Children.empty())
    return C;
  if (Result.Children.size() == 1)
    return Result.Children[0];
  return &Conditions.emplace_back(std::move(Result));
}

/// About how many instructions C needs.
unsigned Masks::getCost(const Condition &C) {
  if (C.Kind != Condition::Compare) {
    unsigned Cost = C.Kind == Condition::Or ? 3 : 0;
    for (const Condition *Child : C.Children)
      Cost += getCost(*Child);
    return Cost;
  }
  const std::optional<uint32_t> K = getSplatConstant(stripBitCasts(C.B));
  if (K && *K == 0 && C.Cmp <= NE)
    return 1;
  if (K && !isInt<11>(static_cast<int32_t>(*K)))
    return 3;
  return C.Cmp == EQ || C.Cmp == NE ? 2 : 1;
}

/// Whether R is satisfied if exactly the lanes Enabled are.
bool Masks::isDone(unsigned Enabled, const Requirement &R) {
  if (!R.Mask)
    return Sets.contains(Enabled, R.Lanes);
  return Enabled == R.Mask->Lanes ||
         Sets.intersect(Sets.exclusiveOr(Enabled, R.Mask->Lanes), R.Lanes) ==
             LaneSets::None;
}

/// Find the cheapest way to enable the lanes for R, which has a mask.
Masks::Transition Masks::getTransition(const FlagState &S,
                                       const Requirement &R) {
  Transition Best;
  auto Try = [&](unsigned Size, bool IsComplement) {
    unsigned Enabled = Size ? S[Size - 1] : LaneSets::All;
    if (IsComplement)
      Enabled = Sets.minus(Size > 1 ? S[Size - 2] : LaneSets::All, Enabled);
    Transition T;
    T.NumPops = S.size() - Size;
    T.IsComplement = IsComplement;
    T.Cost = T.NumPops + IsComplement;
    if (!isDone(Enabled, R)) {
      if (!Sets.contains(Enabled, R.Mask->Lanes))
        return;
      ++T.Cost;
      unsigned Cost = 0;
      for (const Condition *C : R.Mask->Path) {
        const Condition *Rest = simplify(C, Enabled);
        Enabled = Sets.intersect(Enabled, C->Lanes);
        if (!Rest)
          continue;
        T.Conditions.push_back(Rest);
        Cost += getCost(*Rest);
      }
      if (R.Mask->AsValue && Cost > 1) {
        T.Conditions.assign(1, R.Mask->AsValue);
        Cost = 1;
      }
      T.Cost += Cost;
    }
    if (T.Cost < Best.Cost)
      Best = std::move(T);
  };
  for (unsigned Size = S.size();; --Size) {
    if (Size)
      Try(Size, /*IsComplement=*/true);
    Try(Size, /*IsComplement=*/false);
    if (Size == 0)
      return Best;
  }
}

/// Whether the enabled lanes should be saved before they are narrowed from
/// Outer to Inner. Later is what follows in the block.
bool Masks::isNeededLater(unsigned Outer, unsigned Inner,
                          ArrayRef<Requirement> Later) {
  for (const Requirement &R : Later) {
    const unsigned Lanes = R.Mask ? R.Mask->Lanes : R.Lanes;
    if (isDone(Inner, R) || Sets.contains(Inner, Lanes))
      continue;
    return Sets.contains(Outer, Lanes);
  }
  // Perhaps in another block. If this is the end of the function, the last
  // requirement is for all lanes.
  return true;
}

void Masks::popTo(FlagState &S, unsigned Size, SmallVectorImpl<Action> &Out) {
  for (; S.size() > Size; S.pop_back())
    Out.push_back({Action::Pop});
}

/// Change the state S so that it satisfies R.
void Masks::visit(const Requirement &R, ArrayRef<Requirement> Later,
                  FlagState &S, SmallVectorImpl<Action> &Out) {
  auto GetEnabled = [&](unsigned Size) {
    return Size ? S[Size - 1] : LaneSets::All;
  };
  auto Complement = [&](unsigned NumPops) {
    popTo(S, S.size() - NumPops, Out);
    S.back() = Sets.minus(GetEnabled(S.size() - 1), S.back());
    Out.push_back({Action::Complement});
  };
  // A return and a call also need an empty stack. After the complement of a
  // mask without any lanes, there can be more on it although all are enabled.
  if (!R.Mask && R.Lanes == LaneSets::All)
    return popTo(S, 0, Out);
  if (isDone(GetEnabled(S.size()), R))
    return;

  if (!R.Mask) {
    // If the next mask is the complement of this one, that could be enough.
    for (const Requirement &Next : Later) {
      if (!Next.Mask)
        continue;
      Transition T = getTransition(S, Next);
      const unsigned Size = S.size() - T.NumPops;
      if (T.IsComplement &&
          Sets.contains(Sets.minus(GetEnabled(Size - 1), GetEnabled(Size)),
                        R.Lanes))
        return Complement(T.NumPops);
      break;
    }
    unsigned Size = S.size();
    while (!isDone(GetEnabled(Size), R))
      --Size;
    return popTo(S, Size, Out);
  }

  const Transition T = getTransition(S, R);
  if (T.IsComplement)
    Complement(T.NumPops);
  else
    popTo(S, S.size() - T.NumPops, Out);
  // There are 8 elements, and a disjunction can need two more.
  const unsigned MaxDepth = OtherDepth < 5 ? std::min(6 - OtherDepth, 5u) : 1;
  for (const Condition *C : T.Conditions) {
    const unsigned Outer = GetEnabled(S.size());
    if (S.empty() ||
        (S.size() < MaxDepth && isNeededLater(Outer, R.Mask->Lanes, Later))) {
      Out.push_back({Action::Push});
      S.push_back(Outer);
    }
    S.back() = Sets.intersect(Outer, C->Lanes);
    Out.push_back({Action::Narrow, C});
  }
}

/// Whether the conditions of Mask can be evaluated before I.
bool Masks::isKnownAt(const MaskInfo &Mask, const Instruction &I) {
  auto Visit = [&](auto &Self, const Condition &C) -> bool {
    return all_of(C.Children,
                  [&](const Condition *Child) { return Self(Self, *Child); }) &&
           all_of(ArrayRef<Value *>{C.A, C.B}, [&](Value *V) {
             auto *Def =
                 dyn_cast_or_null<Instruction>(V ? stripBitCasts(V) : V);
             return !Def || getSplatConstant(Def) || DT.dominates(Def, &I);
           });
  };
  return all_of(Mask.Path,
                [&](const Condition *C) { return Visit(Visit, *C); }) &&
         (!Mask.AsValue || Visit(Visit, *Mask.AsValue));
}

/// Find out what the lane flags have to be at each instruction in BB.
void Masks::collectRequirements(BasicBlock &BB) {
  auto &Out = Requirements[&BB];
  for (Instruction &I : BB) {
    const Intrinsic::ID ID = getIntrinsicID(&I);
    if (makesMask(ID))
      continue;
    // These need the flags that they would have without this pass.
    if (isFlagOp(I)) {
      Out.push_back({&I, nullptr, LaneSets::All});
      continue;
    }
    if (takesMask(ID)) {
      const bool IsMerge = ID == Intrinsic::riscv_tt_sfp_mask_merge;
      Out.push_back({&I, &getMask(I.getOperand(0)),
                     IsMerge ? Needed.lookup(&I) : LaneSets::All});
      continue;
    }
    if (ID && Intrinsic::getBaseName(ID).starts_with("llvm.riscv.tt.sfp.")) {
      const LaneUse Use = getLaneUse(ID);
      if (Use != LaneUse::IgnoresFlags)
        Out.push_back(
            {&I, nullptr,
             Use == LaneUse::AllLanes ? LaneSets::All : Needed.lookup(&I)});
      continue;
    }
    const auto *CB = dyn_cast<CallBase>(&I);
    if (isa<ReturnInst>(I) || (CB && dependsOnLaneFlags(*CB)) ||
        getLaneFlagEffect(I, InstrBufAddress) != LaneFlagEffect::None)
      Out.push_back({&I, nullptr, LaneSets::All});
  }

  if (!IsOptimized)
    return;
  // Set the flags for a mask already where only its lanes are needed. Then the
  // operation can also do the merge, and the operands of the conditions are
  // needed for a shorter time.
  for (unsigned Next = Out.size(); Next-- > 1;) {
    const MaskInfo *Mask = Out[Next].Mask;
    Requirement &R = Out[Next - 1];
    if (!Mask || R.Mask || !Sets.contains(Mask->Lanes, R.Lanes) ||
        !isKnownAt(*Mask, *R.I))
      continue;
    R.Mask = Mask;
    R.Lanes = Sets.unite(R.Lanes, Out[Next].Lanes);
  }
}

/// Whether all conditions that Lanes depends on are known at the start of BB,
/// and were not executed again since the flags were set.
bool Masks::isAvailableIn(unsigned Lanes, const BasicBlock &BB) {
  SmallSet<unsigned, 16> Vars;
  Sets.getVars(Lanes, Vars);
  return all_of(Vars, [&](unsigned Var) {
    return all_of(Atoms[Var], [&](Instruction *Def) {
      return DT.properlyDominates(Def->getParent(), &BB);
    });
  });
}

/// Find out which lanes are enabled at the start of each block.
void Masks::computeEntries(ArrayRef<BasicBlock *> Blocks) {
  Entry[&F.getEntryBlock()] = {};
  bool Changed;
  do {
    Changed = false;
    for (BasicBlock *BB : Blocks) {
      if (succ_empty(BB))
        continue;
      FlagState S = Entry.lookup(BB);
      SmallVector<Action> Ignored;
      ArrayRef<Requirement> Later = Requirements[BB];
      while (!Later.empty()) {
        const Requirement &R = Later.front();
        Later = Later.drop_front();
        visit(R, Later, S, Ignored);
      }
      // All successors have to be entered with the same flags.
      unsigned Size = S.size();
      for (BasicBlock *Succ : successors(BB)) {
        for (unsigned I = 0; I < Size; ++I)
          if (!isAvailableIn(S[I], *Succ))
            Size = I;
        if (auto It = Entry.find(Succ); It != Entry.end())
          Size = std::min<unsigned>(
              Size, std::mismatch(S.begin(), S.begin() + Size,
                                  It->second.begin(), It->second.end())
                            .first -
                        S.begin());
      }
      S.truncate(Size);
      for (BasicBlock *Succ : successors(BB)) {
        auto [It, IsNew] = Entry.try_emplace(Succ, S);
        Changed |= IsNew || It->second != S;
        It->second = S;
      }
    }
  } while (Changed);
}

//===----------------------------------------------------------------------===//
// Output
//===----------------------------------------------------------------------===//

/// Describe C with cc.cmp and cc.logic.
Value *Masks::emitCondition(const Condition &C, IRBuilder<> &B) {
  if (C.Kind == Condition::Compare) {
    Type *Ty = C.A->getType();
    auto GetValue = [&](Value *V) -> Value * {
      if (V->getType()->isVectorTy()) {
        auto *Def = dyn_cast<Instruction>(V);
        if (!Def || DT.dominates(Def, &*B.GetInsertPoint()))
          return V;
        // See isKnownAt.
        std::optional<uint32_t> K = getSplatConstant(stripBitCasts(V));
        if (!K)
          return B.CreateBitCast(stripBitCasts(V), Ty);
        V = B.getInt32(*K);
      }
      return B.CreateIntrinsic(Intrinsic::riscv_tt_sfp_cc_splat, Ty,
                               {PoisonValue::get(Ty), V});
    };
    return B.CreateIntrinsic(
        Intrinsic::riscv_tt_sfp_cc_cmp, Ty,
        {GetValue(C.A), GetValue(C.B), B.getInt32(C.Cmp | C.Type << 4)});
  }
  Value *Result = nullptr;
  for (const Condition *Child : C.Children) {
    Value *V = emitCondition(*Child, B);
    Result = Result ? B.CreateIntrinsic(
                          Intrinsic::riscv_tt_sfp_cc_logic,
                          {Result, V, B.getInt32(C.Kind == Condition::Or)})
                    : V;
  }
  return Result;
}

/// If C is about the result of an operation just before this place, use an
/// instruction that does both. Last is the last instruction before it, not
/// counting changes of the flags.
bool Masks::combineWithArithmetic(const Condition &C, Instruction *Last,
                                  IRBuilder<> &B) {
  if (C.Kind != Condition::Compare)
    return false;
  const std::optional<uint32_t> K = getSplatConstant(stripBitCasts(C.B));
  if (!K)
    return false;

  // The flags are the same there if nothing in between depends on them.
  IntrinsicInst *Op = nullptr;
  for (Instruction *I = Last; I && !Op; I = I->getPrevNode()) {
    const Intrinsic::ID ID = getIntrinsicID(I);
    if (lookupSFPUCCIntrinsicByAllLanes(ID))
      Op = cast<IntrinsicInst>(I);
    else if (!makesMask(ID) && (I->mayReadOrWriteMemory() || isa<PHINode>(I) ||
                                isSFPUValue(I->getType())))
      return false;
  }
  if (!Op || any_of(Combined, [&](const auto &P) { return P.first == Op; }))
    return false;

  const Value *Tested = stripBitCasts(C.A);
  const bool IsSign = *K == 0 && (C.Cmp == LT || C.Cmp == GE) && Tested == Op;
  const bool IsNot = C.Cmp == GE || C.Cmp == EQ;
  Intrinsic::ID ID;
  unsigned Mod;
  switch (Op->getIntrinsicID()) {
  default:
    return false;
  case Intrinsic::riscv_tt_sfp_iadd:
  case Intrinsic::riscv_tt_sfp_iadd_i:
    if (!IsSign)
      return false;
    ID = Op->getIntrinsicID() == Intrinsic::riscv_tt_sfp_iadd
             ? Intrinsic::riscv_tt_sfp_cc_iadd_setcc
             : Intrinsic::riscv_tt_sfp_cc_iadd_i_setcc;
    // Without 4, it sets the flags.
    Mod = getImm(*Op, 2) & 3;
    break;
  case Intrinsic::riscv_tt_sfp_exexp:
    if (!IsSign)
      return false;
    ID = Intrinsic::riscv_tt_sfp_cc_exexp_setcc;
    Mod = getImm(*Op, 1) | 2;
    break;
  case Intrinsic::riscv_tt_sfp_lz:
    // There are 32 zeros only for zero.
    ID = Intrinsic::riscv_tt_sfp_cc_lz_setcc;
    Mod = getImm(*Op, 1) | 2;
    if (!(C.Cmp == EQ || C.Cmp == NE) ||
        !((Tested == Op && *K == 32) ||
          (Mod == 2 && *K == 0 &&
           Tested == stripBitCasts(Op->getArgOperand(0)))))
      return false;
    break;
  }
  SmallVector<Value *, 4> Args(Op->args());
  Args.back() = B.getInt32(Mod | IsNot << 3);
  Args.insert(Args.begin(), PoisonValue::get(Op->getType()));
  Combined.push_back({Op, B.CreateIntrinsic(ID, Args)});
  return true;
}

/// Change the flags before At.
void Masks::emit(Instruction &At, ArrayRef<Action> Actions) {
  IRBuilder<> B(&At);
  Instruction *Last = At.getPrevNode();
  bool IsFirst = true;
  for (unsigned I = 0; I != Actions.size(); ++I) {
    const Action &A = Actions[I];
    if (A.Kind != Action::Push && std::exchange(IsFirst, false) &&
        A.Kind == Action::Narrow && IsOptimized &&
        combineWithArithmetic(*A.Cond, Last, B))
      continue;
    switch (A.Kind) {
    case Action::Push:
      B.CreateIntrinsic(Intrinsic::riscv_tt_sfp_cc_pushc, {B.getInt32(0)});
      break;
    case Action::Pop:
      B.CreateIntrinsic(Intrinsic::riscv_tt_sfp_cc_popc, {B.getInt32(0)});
      break;
    case Action::Complement:
      B.CreateIntrinsic(Intrinsic::riscv_tt_sfp_cc_compc, {});
      break;
    case Action::Narrow: {
      Value *V = emitCondition(*A.Cond, B);
      // If these are one condition, its operands can be computed as late as
      // possible.
      for (; I + 1 != Actions.size() && Actions[I + 1].Kind == Action::Narrow;
           ++I)
        V = B.CreateIntrinsic(
            Intrinsic::riscv_tt_sfp_cc_logic,
            {V, emitCondition(*Actions[I + 1].Cond, B), B.getInt32(0)});
      B.CreateIntrinsic(Intrinsic::riscv_tt_sfp_cc_apply, {V});
      break;
    }
    }
  }
}

/// Replace an operation by the one that depends on the lane flags.
void Masks::replaceOperation(IntrinsicInst &II) {
  const Intrinsic::ID ID = II.getIntrinsicID();
  IRBuilder<> B(&II);
  SmallVector<Value *, 8> Args(II.args());
  Value *Result;
  if (takesMask(ID)) {
    Args.erase(Args.begin());
    if (ID == Intrinsic::riscv_tt_sfp_mask_merge)
      std::swap(Args[0], Args[1]);
    const Intrinsic::ID New = getFlagsVersion(ID);
    SmallVector<Type *, 1> Overloads;
    if (Intrinsic::isOverloaded(New))
      Overloads.push_back(Args[0]->getType());
    Result = B.CreateIntrinsic(New, Overloads, Args);
  } else {
    const auto *Info = lookupSFPUCCIntrinsicByAllLanes(ID);
    if (!Info)
      return;
    if (Info->HasOld)
      Args.insert(Args.begin(), PoisonValue::get(II.getType()));
    Result = B.CreateIntrinsic(II.getType(), Info->CC, Args);
  }
  if (isa<FPMathOperator>(II) && isa<FPMathOperator>(Result))
    cast<Instruction>(Result)->copyFastMathFlags(&II);
  if (!II.getType()->isVoidTy())
    II.replaceAllUsesWith(Result);
  II.eraseFromParent();
}

bool Masks::run() {
  if (!findKinds())
    return false;

  checkModifiers();
  checkInstructionWords();
  // These have no dominators, and don't matter.
  for (BasicBlock &BB : F)
    if (!DT.isReachableFromEntry(&BB))
      for (Instruction &I : make_early_inc_range(BB))
        if (isMaskOp(getIntrinsicID(&I))) {
          I.replaceAllUsesWith(PoisonValue::get(I.getType()));
          I.eraseFromParent();
        }
  if (HasError) {
    removeAll();
    return true;
  }

  splitResults();
  useMaskValues();

  ReversePostOrderTraversal<Function *> RPOT(&F);
  for (BasicBlock *BB : RPOT)
    for (Instruction &I : *BB)
      Order[&I] = Order.size();

  do {
    // Find all masks before looking at the needed lanes, as this can add values
    // for them.
    Sets = LaneSets();
    Atoms.clear();
    AtomNumbers.clear();
    MaskLanes.clear();
    MaskInfos.clear();
    Conditions.clear();
    for (Instruction &I : make_early_inc_range(instructions(F)))
      if (takesMask(getIntrinsicID(&I)))
        getMask(I.getOperand(0));
    for (auto &[V, Mask] : MaskInfos)
      if (Mask.Path.size() && makesMask(getIntrinsicID(V)) &&
          MaskValues.contains(V))
        Mask.AsValue = getValueCondition(V, /*IsNegated=*/false);
    computeNeeded();
  } while (IsOptimized && removeMerges());
  if (IsOptimized) {
    sinkOperations();
    computeNeeded();
  }

  if (HasOtherChanges)
    OtherDepth = enableForAllLanes(F, InstrBufAddress);

  SmallVector<BasicBlock *> Blocks(RPOT.begin(), RPOT.end());
  for (BasicBlock *BB : Blocks)
    collectRequirements(*BB);
  computeEntries(Blocks);

  for (BasicBlock *BB : Blocks) {
    FlagState S = Entry.lookup(BB);
    ArrayRef<Requirement> Later = Requirements[BB];
    while (!Later.empty()) {
      const Requirement &R = Later.front();
      Later = Later.drop_front();
      SmallVector<Action> Actions;
      visit(R, Later, S, Actions);
      emit(*R.I, Actions);
    }
    if (!succ_empty(BB)) {
      SmallVector<Action> Actions;
      popTo(S, Entry.lookup(*succ_begin(BB)).size(), Actions);
      emit(*BB->getTerminator(), Actions);
    }
  }

  for (auto [Old, New] : Combined) {
    Old->replaceAllUsesWith(New);
    Old->eraseFromParent();
  }
  SmallVector<Instruction *> ToErase;
  for (Instruction &I : make_early_inc_range(instructions(F))) {
    if (makesMask(getIntrinsicID(&I)))
      ToErase.push_back(&I);
    else if (auto *II = dyn_cast<IntrinsicInst>(&I))
      replaceOperation(*II);
  }
  for (Instruction *I : reverse(ToErase))
    I->replaceAllUsesWith(PoisonValue::get(I->getType()));
  for (Instruction *I : ToErase)
    I->eraseFromParent();
  return true;
}

bool RISCVSFPU::lowerMasks(Function &F, uint32_t InstrBufAddress,
                           bool IsOptimized, bool &HasError) {
  Masks M(F, InstrBufAddress, IsOptimized, HasError);
  const bool Changed = M.run();
  HasError |= M.hasError();
  return Changed;
}
