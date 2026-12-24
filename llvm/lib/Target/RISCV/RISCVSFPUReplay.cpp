//===-- RISCVSFPUReplay.cpp - Replay repeated SFPU instructions -----------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Each thread of Tenstorrent's Tensix coprocessor has a replay buffer for 32
// instructions. A ttreplay either stores the next instructions there, and here
// always also executes them, or executes some that were stored before. The
// buffer comes after the queue that the core pushes to, so the rest of the
// coprocessor sees the same instructions as without it:
// https://github.com/tenstorrent/tt-isa-documentation/blob/main/TensixTile/TensixCoprocessor/REPLAY.md
//
// There are two passes. The first decides which slots of the buffer may be
// used, the second uses them.
//
// 1. RISCVReplaySlotsPass looks at the whole module, before instruction
//    selection. Programs also use the buffer themselves: a function records
//    something that another one plays, or that a mop plays. So a slot is only
//    free if nothing in the module records or plays it. All slots are taken if
//    that can't be decided:
//    - an instruction word is pushed that could be any ttreplay, or inline
//      assembly isn't understood;
//    - a word that isn't known is written to the configuration of the MOP
//      expander, or a mop could start a recording;
//    - a function outside of the module is called, or an unknown one;
//    - a recording could still go on at a call or return. The other function
//      doesn't know that its instructions are recorded.
//
//    A mop is often made in another function than where it is configured, and
//    its words go through structures, copies, arguments and tables until then.
//    So each constant in the module that looks like a ttreplay counts,
//    whatever its type is and whatever is done with it.
//
//    What calls the functions of this module isn't known. tt-metal divides the
//    buffer: slots 0 to 15 are for the SFPU and the others for the FPU, and any
//    SFPU operation invalidates what another one has recorded. So only the
//    first 16 are used by default, and a caller in another module can't expect
//    that something in them survives. The function attribute
//    "tt-tensix-replay-buffer-size" changes the number.
//
//    A function gets the attribute "riscv-tt-replay-slots" with a mask of the
//    slots. Without it, the second pass does nothing. The value of
//    "riscv-tt-replay-recording" is the largest number of instructions that the
//    function itself records at once.
//
// 2. RISCVSFPUReplayPass runs after RISCVSFPUHazards, when all instruction
//    words are final. It searches each block for sequences that are repeated,
//    records the first occurrence while it is executed, and replaces the
//    others. What earlier blocks have left in the buffer is used, too. Nothing
//    in the buffer survives a call, because the callee can use the same slots.
//
//    Before that, it changes loops of one block, which most SFPU functions are.
//    The core needs a few cycles for the loop itself, in which it can't push
//    anything. If the first iteration is recorded, the core only pushes one
//    ttreplay for many instructions after that, and is always ahead of the
//    SFPU. This is done here, and not by unrolling loops of LLVM IR, because
//    here all iterations have the same instructions with the same registers, no
//    register is live for longer, and the number of instructions is known.
//    - Short loops with few iterations are unrolled. The search in the block
//      then finds the iterations.
//    - Otherwise, a copy of the start of the loop is put before it, up to the
//      end of the recording. The loop plays it, and does the rest as before.
//      That is only a few words larger.
//
//    The coprocessor executes exactly the same instructions in the same order
//    as before, so RISCVSFPUHazards remains right, and nothing has to be known
//    about their effect. That isn't enough for an instruction if
//    - it is expanded before the replay buffer, or must not be recorded (mop,
//      ttreplay);
//    - the core looks at it when it is pushed (ttsetc16 of some registers);
//    - its timing matters (sfploadmacro, and what follows it);
//    - it is for another unit than the SFPU. Many of these depend on what the
//      core does at the same time, so leave them to the user.
//    Instructions of the core between those of a sequence can stay where they
//    are if they have no effect on other units.
//
//    A recording is always executed at the same time. It costs one word, and a
//    cycle in which the coprocessor gets no instruction. It is also necessary:
//    Blackhole loses count of the pushed instructions if some that are only
//    recorded were pushed by several .ttinsn at once ("fusion").
//
//===----------------------------------------------------------------------===//

#include "RISCV.h"
#include "RISCVInstrInfo.h"
#include "RISCVSFPU.h"
#include "RISCVTargetMachine.h"
#include "llvm/ADT/PostOrderIterator.h"
#include "llvm/ADT/Statistic.h"
#include "llvm/Analysis/ConstantFolding.h"
#include "llvm/Analysis/LoopInfo.h"
#include "llvm/Analysis/OptimizationRemarkEmitter.h"
#include "llvm/Analysis/ValueTracking.h"
#include "llvm/CodeGen/LivePhysRegs.h"
#include "llvm/CodeGen/MachineFunctionPass.h"
#include "llvm/CodeGen/MachineInstrBuilder.h"
#include "llvm/CodeGen/TargetPassConfig.h"
#include "llvm/IR/InlineAsm.h"
#include "llvm/IR/InstIterator.h"
#include "llvm/IR/IntrinsicsRISCV.h"
#include "llvm/IR/Module.h"
#include "llvm/IR/PatternMatch.h"
#include "llvm/InitializePasses.h"
#include <queue>

using namespace llvm;
using namespace llvm::RISCVSFPU;

#define DEBUG_TYPE "riscv-sfpu-replay"
#define SLOTS_DEBUG_TYPE "riscv-replay-slots"

STATISTIC(NumRecorded, "Number of sequences recorded into the replay buffer");
STATISTIC(NumPlayed, "Number of sequences played from the replay buffer");
STATISTIC(NumRemoved, "Number of instructions replaced by ttreplay");
STATISTIC(NumUnrolled, "Number of loops unrolled to be replayed");
STATISTIC(NumLoops, "Number of loops that play their first iteration");

static cl::opt<unsigned> MaxSlots(
    "riscv-sfpu-replay-slots", cl::Hidden,
    cl::desc("How many slots of the replay buffer the compiler can use, from "
             "the first one. 0 turns its use off. This overrides the function "
             "attribute tt-tensix-replay-buffer-size"));

static cl::opt<bool>
    ReplayLoops("riscv-sfpu-replay-loops", cl::Hidden, cl::init(true),
                cl::desc("Record the first iteration of loops with SFPU code"));

/// The attribute with the free slots, for the second pass.
static constexpr StringLiteral SlotsAttr = "riscv-tt-replay-slots";
/// The attribute with the longest recording of the user, for the second pass.
static constexpr StringLiteral RecordingAttr = "riscv-tt-replay-recording";
/// The attribute with the number of slots that can be used if they are free.
static constexpr StringLiteral SizeAttr = "tt-tensix-replay-buffer-size";

namespace {
constexpr unsigned NumSlots = 32;
/// The slots that tt-metal has reserved for the SFPU.
constexpr unsigned DefaultNumSlots = 16;
/// The largest number of instructions that one ttreplay can record.
constexpr unsigned MaxRecording = 64;

/// The fields of a ttreplay. Of some, only the minimum and maximum are known.
struct ReplayFields {
  unsigned MinStart, MaxStart, MaxLength;
  bool CanLoad;

  ReplayFields(uint32_t One, uint32_t Zero) {
    MinStart = One >> 14 & 0x1f;
    MaxStart = ~Zero >> 14 & 0x1f;
    MaxLength = ~Zero >> 4 & 0x3f;
    // That is what 0 means for Blackhole.
    if (MaxLength == 0)
      MaxLength = MaxRecording;
    CanLoad = !(Zero & 1);
  }
  /// All slots that it can use.
  uint32_t getSlots() const {
    // After the last slot comes the first one.
    if (MaxLength > NumSlots || MinStart + MaxLength > NumSlots)
      return ~0u;
    const unsigned End = std::min(MaxStart + MaxLength, NumSlots);
    return maskTrailingOnes<uint32_t>(End) &
           ~maskTrailingOnes<uint32_t>(MinStart);
  }
};
} // namespace

//===----------------------------------------------------------------------===//
// Which slots are free
//===----------------------------------------------------------------------===//

namespace {
class ReplaySlots {
  Module &M;
  const RISCVTargetMachine &TM;
  /// The slots that the user's code records or plays.
  uint32_t Used = 0;
  /// Where it can't be decided which slots are free, and why.
  const Instruction *UnknownAt = nullptr;
  const char *UnknownReason = nullptr;

  uint32_t InstrBufAddress = 0;
  SmallPtrSet<const Constant *, 32> SeenConstants;

  struct FunctionInfo {
    bool HasPush = false;
    /// Has a recording for which it isn't known what it records.
    bool HasUnknownRecording = false;
    /// The largest number of instructions in one of the other recordings.
    unsigned MaxLength = 0;
  };

  void setUnknown(const Instruction &I, const char *Reason) {
    if (UnknownAt)
      return;
    UnknownAt = &I;
    UnknownReason = Reason;
  }
  void visitWord(const Instruction &I, const KnownBits &Known,
                 FunctionInfo &Info, unsigned &NumOpen);
  void addPossibleWord(const KnownBits &Known);
  void findWords(const Constant *C);
  void findWords(const Instruction &I);
  void findStoredBytes(const Function &F);
  void visitMopConfig(const Instruction &I, const Value *V);
  void visitAsm(const CallBase &CB, FunctionInfo &Info, unsigned &NumOpen);
  void visitCall(const CallBase &CB, FunctionInfo &Info, unsigned &NumOpen);
  void visit(const Instruction &I, FunctionInfo &Info, unsigned &NumOpen);
  FunctionInfo analyze(const Function &F);

public:
  ReplaySlots(Module &M, const RISCVTargetMachine &TM) : M(M), TM(TM) {}
  bool run();
};

class RISCVReplaySlotsLegacy : public ModulePass {
public:
  static char ID;

  RISCVReplaySlotsLegacy() : ModulePass(ID) {}

  bool runOnModule(Module &M) override {
    if (skipModule(M))
      return false;
    return ReplaySlots(
               M, getAnalysis<TargetPassConfig>().getTM<RISCVTargetMachine>())
        .run();
  }

  void getAnalysisUsage(AnalysisUsage &AU) const override {
    AU.addRequired<TargetPassConfig>();
    AU.setPreservesAll();
  }

  StringRef getPassName() const override {
    return "RISC-V Tensix Replay Buffer Slots";
  }
};
} // namespace

char RISCVReplaySlotsLegacy::ID = 0;

INITIALIZE_PASS_BEGIN(RISCVReplaySlotsLegacy, SLOTS_DEBUG_TYPE,
                      "RISC-V Tensix Replay Buffer Slots", false, false)
INITIALIZE_PASS_DEPENDENCY(TargetPassConfig)
INITIALIZE_PASS_END(RISCVReplaySlotsLegacy, SLOTS_DEBUG_TYPE,
                    "RISC-V Tensix Replay Buffer Slots", false, false)

ModulePass *llvm::createRISCVReplaySlotsLegacyPass() {
  return new RISCVReplaySlotsLegacy();
}

PreservedAnalyses RISCVReplaySlotsPass::run(Module &M,
                                            ModuleAnalysisManager &) {
  // Only attributes that nothing else uses are changed.
  ReplaySlots(M, *TM).run();
  return PreservedAnalyses::all();
}

/// A word is pushed of which Known is known. NumOpen is how many of the next
/// ones can be recorded by the user.
void ReplaySlots::visitWord(const Instruction &I, const KnownBits &Known,
                            FunctionInfo &Info, unsigned &NumOpen) {
  Info.HasPush = true;
  const uint32_t One = Known.One.getZExtValue(),
                 Zero = Known.Zero.getZExtValue();
  auto CanBe = [&](TensixOpcode Opcode) {
    const uint32_t Bits = uint32_t(Opcode) << 24;
    return ((One & ~Bits) | (Zero & Bits)) >> 24 == 0;
  };
  if (!CanBe(OP_REPLAY)) {
    // What a mop expands to is recorded, which could be nothing.
    if (NumOpen > 0 && !CanBe(OP_MOP))
      --NumOpen;
    return;
  }
  if ((One | Zero) >> 24 != 0xff) {
    setUnknown(I, "this could push any instruction");
    return;
  }

  const ReplayFields Fields(One, Zero);
  Used |= Fields.getSlots();
  if (!Fields.CanLoad)
    return;
  NumOpen = Fields.MaxLength;
  Info.HasUnknownRecording |= (One | Zero) != ~0u;
  Info.MaxLength = std::max(Info.MaxLength, Fields.MaxLength);
}

/// The program has a value of which Known is known. If it is a ttreplay, the
/// program could make a mop with it.
void ReplaySlots::addPossibleWord(const KnownBits &Known) {
  const uint32_t One = Known.One.getZExtValue(),
                 Zero = Known.Zero.getZExtValue();
  if (One >> 24 == OP_REPLAY && (One | Zero) >> 24 == 0xff)
    Used |= ReplayFields(One, Zero).getSlots();
}

/// Look for ttreplays in C, which can have any type. A word doesn't have to be
/// an i32: it could be a part of an i64 that copies a structure, or four bytes
/// of an array.
void ReplaySlots::findWords(const Constant *C) {
  const DataLayout &DL = M.getDataLayout();
  Type *Ty = C->getType();
  if (isa<ConstantAggregateZero, UndefValue, GlobalValue>(C) ||
      !Ty->isSized() || Ty->isScalableTy() || !SeenConstants.insert(C).second)
    return;
  const uint64_t Size = DL.getTypeStoreSize(Ty);
  Type *Int32Ty = Type::getInt32Ty(M.getContext());
  // A word can start at any element of an array of bytes.
  uint64_t Step = 4;
  if (const auto *Data = dyn_cast<ConstantDataSequential>(C))
    Step = std::min<uint64_t>(Data->getElementByteSize(), 4);
  for (uint64_t Offset = 0; Offset + 4 <= Size; Offset += Step) {
    const Constant *Word = ConstantFoldLoadFromConst(
        const_cast<Constant *>(C), Int32Ty, APInt(32, Offset), DL);
    if (Word && !isa<UndefValue>(Word))
      addPossibleWord(getKnownWord(Word, DL));
  }
  // A member of a packed structure can start anywhere.
  if (isa<ConstantAggregate>(C))
    for (const Use &Member : C->operands())
      findWords(cast<Constant>(Member));
}

/// Look for ttreplays in the operands of I and its result.
void ReplaySlots::findWords(const Instruction &I) {
  // These have no operand that is an instruction word. What is pushed directly
  // is handled by visitWord.
  if (isa<CmpInst, SwitchInst, GetElementPtrInst, AllocaInst>(I))
    return;
  if (const auto *Call = dyn_cast<IntrinsicInst>(&I))
    if (Call->isAssumeLikeIntrinsic() ||
        Intrinsic::getBaseName(Call->getIntrinsicID())
            .starts_with("llvm.riscv.tt."))
      return;

  const DataLayout &DL = M.getDataLayout();
  const auto *Op = dyn_cast<BinaryOperator>(&I);
  if (!Op || !I.getType()->isIntegerTy())
    for (const Use &U : I.operands())
      if (const auto *C = dyn_cast<Constant>(U))
        findWords(C);
  const auto *Ty = dyn_cast<IntegerType>(I.getType());
  if (!Ty || Ty->getBitWidth() < 32)
    return;
  KnownBits Known = computeKnownBits(&I, DL);
  // This can tell the opcode in more cases, but not always the fields.
  if (Ty->getBitWidth() == 32)
    Known.insertBits(getKnownWord(&I, DL).extractBits(8, 24), 24);
  // What is combined with a constant ttreplay is one of its fields, or in an
  // i64 also the next word.
  using namespace PatternMatch;
  const APInt *C = nullptr;
  if (Op && !match(Op, m_c_Add(m_APInt(C), m_Value())) &&
      !match(Op, m_c_Or(m_APInt(C), m_Value())) &&
      !match(Op, m_c_Xor(m_APInt(C), m_Value())) &&
      !match(Op, m_Sub(m_APInt(C), m_Value())))
    C = nullptr;
  for (unsigned Bit = 0; Bit + 32 <= Ty->getBitWidth(); Bit += 32) {
    KnownBits Word = Known.extractBits(32, Bit);
    if (C && C->extractBitsAsZExtValue(8, Bit + 24) == OP_REPLAY)
      Word.insertBits(KnownBits::makeConstant(APInt(8, OP_REPLAY)), 24);
    addPossibleWord(Word);
  }
}

/// Look for ttreplays that are written in parts of less than 32 bits.
void ReplaySlots::findStoredBytes(const Function &F) {
  const DataLayout &DL = M.getDataLayout();
  // The bytes that are written at an offset to an address, in any order.
  DenseMap<std::pair<const Value *, int64_t>, SmallVector<uint8_t, 1>> Bytes;
  for (const Instruction &I : instructions(F)) {
    const auto *Store = dyn_cast<StoreInst>(&I);
    if (!Store)
      continue;
    const auto *C = dyn_cast<ConstantInt>(Store->getValueOperand());
    if (!C || (C->getBitWidth() != 8 && C->getBitWidth() != 16))
      continue;
    int64_t Offset = 0;
    const Value *Base = GetPointerBaseWithConstantOffset(
        Store->getPointerOperand(), Offset, DL);
    for (unsigned Byte = 0; Byte < C->getBitWidth() / 8; ++Byte) {
      auto &Values = Bytes[{Base, Offset + Byte}];
      const uint8_t Value = C->getZExtValue() >> (8 * Byte);
      if (!is_contained(Values, Value))
        Values.push_back(Value);
    }
  }
  for (const auto &[Key, Values] : Bytes) {
    const auto [Base, Offset] = Key;
    if ((Offset & 3) != 3 || !is_contained(Values, OP_REPLAY))
      continue;
    // Bits that aren't the same in all possible bytes aren't known.
    KnownBits Known(32);
    Known.insertBits(KnownBits::makeConstant(APInt(8, OP_REPLAY)), 24);
    for (unsigned Byte = 0; Byte < 3; ++Byte) {
      const auto It = Bytes.find({Base, Offset - 3 + Byte});
      if (It == Bytes.end())
        continue;
      KnownBits KnownByte = KnownBits::makeConstant(APInt(8, It->second[0]));
      for (uint8_t Value : drop_begin(It->second))
        KnownByte =
            KnownByte.intersectWith(KnownBits::makeConstant(APInt(8, Value)));
      Known.insertBits(KnownByte, 8 * Byte);
    }
    addPossibleWord(Known);
  }
}

/// V is stored to the configuration of the MOP expander. If it is or could be
/// a ttreplay, findWords has already seen the slots, unless nothing is known
/// about V.
void ReplaySlots::visitMopConfig(const Instruction &I, const Value *V) {
  SmallVector<const Value *, 8> Worklist(1, V);
  SmallPtrSet<const Value *, 8> Visited;
  const DataLayout &DL = M.getDataLayout();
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
    if (V->getType()->isIntegerTy(32)) {
      const KnownBits Known = getKnownWord(V, DL);
      if ((Known.One | Known.Zero).countl_one() >= 8) {
        addPossibleWord(Known);
        if (Known.One.lshr(24) == OP_REPLAY && !Known.Zero[0])
          setUnknown(I, "a mop could record the instructions after it");
        continue;
      }
    }
    return setUnknown(I, "this could put any instruction into a mop");
  }
}

void ReplaySlots::visitAsm(const CallBase &CB, FunctionInfo &Info,
                           unsigned &NumOpen) {
  SmallVector<uint32_t, 4> Words;
  if (!parseInlineAsm(CB, InstrBufAddress, Words))
    return setUnknown(CB, "this inline assembly isn't understood");
  for (uint32_t Word : Words)
    visitWord(CB, KnownBits::makeConstant(APInt(32, Word)), Info, NumOpen);
}

void ReplaySlots::visitCall(const CallBase &CB, FunctionInfo &Info,
                            unsigned &NumOpen) {
  if (CB.isInlineAsm())
    return visitAsm(CB, Info, NumOpen);

  if (isa<IntrinsicInst>(CB) ||
      (CB.getCalledFunction() &&
       isRuntimeFunction(CB.getCalledFunction()->getName()))) {
    if (CB.getIntrinsicID() == Intrinsic::riscv_tt_push)
      return visitWord(CB, getKnownWord(CB.getArgOperand(0), M.getDataLayout()),
                       Info, NumOpen);
    if (CB.getIntrinsicID() != Intrinsic::not_intrinsic &&
        Intrinsic::getBaseName(CB.getIntrinsicID())
            .starts_with("llvm.riscv.tt.sfp."))
      Info.HasPush = true;
    // For example, memcpy or a vector store.
    if (!CB.onlyReadsMemory() && any_of(CB.args(), [&](const Value *Arg) {
          return Arg->getType()->isPointerTy() &&
                 isMopConfig(Arg, M.getDataLayout());
        }))
      setUnknown(CB, "this could put any instruction into a mop");
    if (!CB.onlyReadsMemory() && any_of(CB.args(), [&](const Value *Arg) {
          return Arg->getType()->isPointerTy() &&
                 getStoreTarget(Arg, InstrBufAddress) == StoreTarget::InstrBuf;
        }))
      setUnknown(CB, "this could push any instruction");
    return;
  }

  if (any_of(CB.args(), [&](const Value *Arg) {
        return Arg->getType()->isPointerTy() &&
               getStoreTarget(Arg, InstrBufAddress) == StoreTarget::InstrBuf;
      }))
    return setUnknown(CB, "the address of the instruction buffer is passed to "
                          "a function");
  if (any_of(CB.args(), [&](const Value *Arg) {
        return Arg->getType()->isPointerTy() &&
               isMopConfig(Arg, M.getDataLayout());
      }))
    return setUnknown(CB, "the address of the configuration of mops is passed "
                          "to a function");
  if (NumOpen > 0)
    return setUnknown(CB, "the instructions of this function could be recorded "
                          "by the program");
  const auto *Callee =
      dyn_cast<Function>(CB.getCalledOperand()->stripPointerCastsAndAliases());
  // One that doesn't return can't use something that is recorded later.
  if ((!Callee || Callee->isDeclaration() || Callee->isInterposable()) &&
      !CB.doesNotReturn())
    setUnknown(CB, "this function could use the replay buffer");
}

void ReplaySlots::visit(const Instruction &I, FunctionInfo &Info,
                        unsigned &NumOpen) {
  if (const auto *CB = dyn_cast<CallBase>(&I))
    return visitCall(*CB, Info, NumOpen);
  if (isa<ReturnInst>(I) && NumOpen > 0)
    return setUnknown(I, "the caller's instructions could be recorded by the "
                         "program");
  const auto *Store = dyn_cast<StoreInst>(&I);
  if (!Store)
    return;

  const Value *V = Store->getValueOperand();
  const bool IsWord = V->getType()->isIntegerTy(32);
  const StoreTarget Target =
      getStoreTarget(Store->getPointerOperand(), InstrBufAddress);
  if (Target == StoreTarget::InstrBuf) {
    if (IsWord)
      visitWord(I, getKnownWord(V, M.getDataLayout()), Info, NumOpen);
    else
      setUnknown(I, "this could push any instruction");
    return;
  }
  if (V->getType()->isPointerTy() &&
      getStoreTarget(V, InstrBufAddress) == StoreTarget::InstrBuf)
    return setUnknown(I, "the address of the instruction buffer is stored");
  if (V->getType()->isPointerTy() && isMopConfig(V, M.getDataLayout()))
    return setUnknown(I, "the address of the configuration of mops is stored");
  if (isMopConfig(Store->getPointerOperand(), M.getDataLayout(),
                  M.getDataLayout().getTypeStoreSize(V->getType())))
    return visitMopConfig(I, V);
  // This could be the instruction buffer after all.
  if (Target != StoreTarget::Unknown || Store->isSimple())
    return;
  if (IsWord)
    visitWord(I, getKnownWord(V, M.getDataLayout()), Info, NumOpen);
  else if (M.getDataLayout().getTypeStoreSize(V->getType()) > 4)
    setUnknown(I, "this could push any instruction");
}

ReplaySlots::FunctionInfo ReplaySlots::analyze(const Function &F) {
  FunctionInfo Info;
  for (const Instruction &I : instructions(F))
    findWords(I);
  findStoredBytes(F);

  // How many instructions can still be recorded at the start of each block.
  DenseMap<const BasicBlock *, unsigned> OpenAt;
  ReversePostOrderTraversal<const Function *> RPOT(&F);
  bool IsNew;
  do {
    IsNew = false;
    for (const BasicBlock *BB : RPOT) {
      unsigned NumOpen = OpenAt.lookup(BB);
      for (const Instruction &I : *BB)
        visit(I, Info, NumOpen);
      for (const BasicBlock *Succ : successors(BB)) {
        unsigned &AtSucc = OpenAt[Succ];
        IsNew |= NumOpen > AtSucc;
        AtSucc = std::max(AtSucc, NumOpen);
      }
    }
  } while (IsNew);
  return Info;
}

bool ReplaySlots::run() {
  auto GetSubtarget = [&](const Function &F) -> const RISCVSubtarget & {
    return TM.getSubtarget<RISCVSubtarget>(F);
  };
  // With LTO, there can also be functions for cores without the coprocessor.
  const auto Tensix = find_if(M, [&](const Function &F) {
    return !F.isDeclaration() && GetSubtarget(F).hasVendorXTTTensixBH();
  });
  if (Tensix == M.end())
    return false;
  InstrBufAddress = GetSubtarget(*Tensix).getTensixInstrBufAddress();

  for (const GlobalVariable &GV : M.globals())
    if (GV.hasInitializer())
      findWords(GV.getInitializer());

  SmallVector<std::pair<Function *, unsigned>> Candidates;
  for (Function &F : M) {
    if (F.isDeclaration())
      continue;
    const FunctionInfo Info = analyze(F);
    // An interrupt could come in the middle of a recording of another function,
    // so don't make it worse.
    if (Info.HasPush && !Info.HasUnknownRecording &&
        GetSubtarget(F).hasVendorXTTTensixBH() && !F.hasOptNone() &&
        !F.hasFnAttribute("interrupt") && !F.hasFnAttribute(Attribute::Naked))
      Candidates.push_back({&F, Info.MaxLength});
  }

  if (UnknownAt) {
    const Function &F = *UnknownAt->getFunction();
    if (!Candidates.empty())
      OptimizationRemarkEmitter(&F).emit([&] {
        return OptimizationRemarkMissed(SLOTS_DEBUG_TYPE, "NoFreeSlots",
                                        UnknownAt)
               << "the replay buffer isn't used for repeated instructions: "
               << UnknownReason;
      });
    return false;
  }

  bool Changed = false;
  for (auto [F, MaxLength] : Candidates) {
    unsigned Size = F->getFnAttributeAsParsedInteger(SizeAttr, DefaultNumSlots);
    if (MaxSlots.getNumOccurrences())
      Size = MaxSlots;
    const uint32_t Free =
        maskTrailingOnes<uint32_t>(std::min(Size, NumSlots)) & ~Used;
    if (!Free) {
      OptimizationRemarkEmitter(F).emit([&] {
        return OptimizationRemarkMissed(SLOTS_DEBUG_TYPE, "NoFreeSlots",
                                        F->getSubprogram(), &F->getEntryBlock())
               << "the replay buffer isn't used for repeated instructions: the "
                  "program uses all slots that the compiler could use";
      });
      continue;
    }
    F->addFnAttr(SlotsAttr, utostr(Free));
    if (MaxLength)
      F->addFnAttr(RecordingAttr, utostr(MaxLength));
    Changed = true;
  }
  return Changed;
}

//===----------------------------------------------------------------------===//
// Using the free slots
//===----------------------------------------------------------------------===//

namespace {
/// Something in the sequence of what a block pushes.
struct Item {
  /// Equal words have equal numbers. Everything that can't be recorded has a
  /// number of its own, so it is never part of a sequence that is repeated.
  unsigned ID;
  /// The instruction, or null if this can't be recorded.
  MachineInstr *MI = nullptr;
};

/// What is known to be in each slot: the ID of a word, or NoWord.
constexpr unsigned NoWord = ~0u;
struct Contents {
  std::array<unsigned, NumSlots> IDs;
  Contents() { IDs.fill(NoWord); }
};

/// A sequence of Length instructions that occurs several times.
struct Candidate {
  unsigned Length;
  /// The largest number of words that it can save.
  unsigned Benefit;
  /// All places, which can overlap.
  SmallVector<unsigned, 8> Starts;
};

/// Places with the same instructions that use the same slots.
struct Group {
  unsigned Length;
  unsigned Slot;
  /// If this is false, they are in the buffer at the start of the block.
  /// Otherwise they are recorded at the first place.
  bool IsRecorded;
  SmallVector<unsigned, 8> Starts;

  uint32_t getSlots() const {
    return maskTrailingOnes<uint32_t>(Length) << Slot;
  }
  unsigned getBegin() const { return IsRecorded ? Starts.front() : 0; }
  unsigned getEnd() const { return Starts.back() + Length; }
};

/// Finds what to record and play in one block.
class BlockReplay {
  const uint32_t FreeSlots;
  const unsigned MinSaved;
  ArrayRef<Item> Items;
  /// Places after which nothing in the buffer is known, in order.
  ArrayRef<unsigned> Calls;
  const Contents &Before;

  /// Before is also searched for sequences, as if it were part of the block.
  /// These are the first NumBefore elements of IDs, and SlotOf has their slots.
  SmallVector<unsigned> IDs;
  SmallVector<unsigned, NumSlots> SlotOf;
  unsigned NumBefore = 0;

  /// Whether an item is recorded or replaced already.
  BitVector IsTaken;

  void addBefore();
  std::vector<Candidate> findCandidates() const;
  bool isFree(unsigned Start, unsigned Length) const;
  bool hasCall(unsigned Begin, unsigned End) const;
  std::optional<unsigned> findSlot(unsigned Begin, unsigned End,
                                   unsigned Length) const;
  unsigned countPlayable(ArrayRef<unsigned> Starts, unsigned Slot,
                         unsigned Length) const;
  unsigned split(const Candidate &C, SmallVectorImpl<Group> &Out) const;

public:
  SmallVector<Group, 4> Groups;
  Contents After;

  BlockReplay(uint32_t FreeSlots, unsigned MinSaved, ArrayRef<Item> Items,
              ArrayRef<unsigned> Calls, const Contents &Before)
      : FreeSlots(FreeSlots), MinSaved(MinSaved), Items(Items), Calls(Calls),
        Before(Before), IsTaken(Items.size()) {}
  void run();
  void playRest();
};

/// The instruction that counts the iterations of a loop, and how many there
/// are, or 0 if that isn't known.
struct LoopCounter {
  MachineInstr *Update = nullptr;
  uint32_t TripCount = 0;
};

class RISCVSFPUReplay {
  const RISCVInstrInfo *TII = nullptr;
  uint32_t FreeSlots = 0;
  unsigned MinSaved = 1;
  unsigned MaxUserRecording = 0;
  DenseMap<uint32_t, unsigned> IDOfWord;
  unsigned NextID = 0;

  /// What the user's code does at a place.
  struct UserState {
    /// How many of the next instructions the user's ttreplay can record.
    unsigned NumOpen = 0;
    /// How many of the next SFPU instructions could coincide with one that an
    /// sfploadmacro has scheduled.
    unsigned NumInMacro = 0;

    bool merge(const UserState &O) {
      const bool Changed = O.NumOpen > NumOpen || O.NumInMacro > NumInMacro;
      NumOpen = std::max(NumOpen, O.NumOpen);
      NumInMacro = std::max(NumInMacro, O.NumInMacro);
      return Changed;
    }
    bool advance(const Push &P, unsigned MaxUserRecording);
  };

  void getItems(MachineBasicBlock &MBB, const PushDecoder &Decoder,
                UserState &S, SmallVectorImpl<Item> *Items,
                SmallVectorImpl<unsigned> *Calls);
  void rewrite(MachineBasicBlock &MBB, ArrayRef<Item> Items,
               ArrayRef<Group> Groups) const;

  /// What a loop has recorded, for the blocks where it has to stay in the
  /// buffer. The slots are as many as there are IDs.
  struct LoopRecording {
    unsigned Slot;
    SmallVector<unsigned, NumSlots> IDs;
  };
  DenseMap<const MachineBasicBlock *, LoopRecording> LoopRecordings;

  DenseMap<const MachineBasicBlock *, UserState>
  findUserStates(MachineFunction &MF, const PushDecoder &Decoder);
  std::pair<unsigned, unsigned> findLongestFree() const;
  std::optional<Group> chooseWindow(const MachineBasicBlock &MBB,
                                    ArrayRef<Item> Items, unsigned NumIdle,
                                    unsigned NumSaved, unsigned Slot,
                                    unsigned MaxLength) const;
  void unroll(MachineBasicBlock &MBB, const LoopCounter &Counter);
  void replayLoop(MachineBasicBlock &MBB, ArrayRef<Item> Items,
                  const Group &Window, bool IsRepeated);
  bool runOnLoop(MachineBasicBlock &MBB, const PushDecoder &Decoder,
                 UserState S);

public:
  bool run(MachineFunction &MF);
};

class RISCVSFPUReplayLegacy : public MachineFunctionPass {
public:
  static char ID;

  RISCVSFPUReplayLegacy() : MachineFunctionPass(ID) {}

  bool runOnMachineFunction(MachineFunction &MF) override {
    if (skipFunction(MF.getFunction()))
      return false;
    return RISCVSFPUReplay().run(MF);
  }

  MachineFunctionProperties getRequiredProperties() const override {
    return MachineFunctionProperties().setNoVRegs();
  }

  StringRef getPassName() const override { return "RISC-V SFPU Replay"; }
};
} // namespace

char RISCVSFPUReplayLegacy::ID = 0;

INITIALIZE_PASS(RISCVSFPUReplayLegacy, DEBUG_TYPE, "RISC-V SFPU Replay", false,
                false)

FunctionPass *llvm::createRISCVSFPUReplayLegacyPass() {
  return new RISCVSFPUReplayLegacy();
}

PreservedAnalyses RISCVSFPUReplayPass::run(MachineFunction &MF,
                                           MachineFunctionAnalysisManager &) {
  if (!RISCVSFPUReplay().run(MF))
    return PreservedAnalyses::all();
  return getMachineFunctionPassPreservedAnalyses();
}

/// Whether it makes no difference if W comes from the replay buffer. See the
/// top of this file.
static bool isReplayable(const TensixWord &W) {
  if (!W.IsImmKnown)
    return false;
  if (W.isSFPU())
    return W.getOpcode() != OP_SFPLOADMACRO;
  switch (W.getOpcode()) {
  case OP_NOP:
  case OP_SETRWC:
  case OP_INCRWC:
    return true;
  case OP_SETC16: {
    // Auto TTSync, by which the core waits for the coprocessor, looks at writes
    // of CFG_STATE_ID and has its own settings in TENSIX_TRISC_SYNC.
    const unsigned Reg = W.getField(16, 8);
    return Reg != 0 && Reg != 56;
  }
  default:
    return false;
  }
}

/// P is pushed. Return whether it could be recorded by the user, or its timing
/// could matter.
bool RISCVSFPUReplay::UserState::advance(const Push &P,
                                         unsigned MaxUserRecording) {
  constexpr unsigned MaxMacroDelay = 8;
  const bool IsSpecial = NumOpen > 0 || NumInMacro > 0;
  const bool IsKnown = P.Word && P.Word->IsImmKnown;
  if (P.Word && P.Word->isSFPU() && NumInMacro > 0)
    --NumInMacro;
  if (P.Word && P.Word->getOpcode() == OP_SFPLOADMACRO)
    NumInMacro = MaxMacroDelay;

  if (!P.Word || P.Word->getOpcode() == OP_REPLAY) {
    // A constant word can look like one that isn't known here, for example if
    // it is stored to the instruction buffer. The first pass has seen what it
    // is.
    const unsigned Length =
        !IsKnown           ? MaxUserRecording
        : P.Word->Bits & 1 ? ReplayFields(P.Word->Bits, ~P.Word->Bits).MaxLength
                           : 0;
    // An unknown word could be recorded or not, so keep the larger number.
    NumOpen = IsKnown && Length ? Length : std::max(NumOpen, Length);
  } else if (NumOpen > 0 && P.Word->getOpcode() != OP_MOP) {
    --NumOpen;
  }
  return IsSpecial;
}

/// Follow MBB from its start, where the state is S, to its end. Append what it
/// pushes to Items, unless that is null.
void RISCVSFPUReplay::getItems(MachineBasicBlock &MBB,
                               const PushDecoder &Decoder, UserState &S,
                               SmallVectorImpl<Item> *Items,
                               SmallVectorImpl<unsigned> *Calls) {
  auto AddOther = [&] {
    if (Items)
      Items->push_back({NextID++});
  };
  SmallVector<Push, 4> Pushes;
  for (MachineInstr &MI : MBB.instrs()) {
    if (MI.isMetaInstruction())
      continue;
    Pushes.clear();
    Decoder.getPushes(MI, Pushes);
    bool IsSpecial = MI.isInlineAsm() || MI.isBundled();
    for (const Push &P : Pushes)
      IsSpecial |= S.advance(P, MaxUserRecording);
    if (Pushes.size() == 1 && Pushes[0].Word && !IsSpecial &&
        isReplayable(*Pushes[0].Word)) {
      if (!Items)
        continue;
      auto [It, IsNew] = IDOfWord.try_emplace(Pushes[0].Word->Bits, NextID);
      NextID += IsNew;
      Items->push_back({It->second, &MI});
      continue;
    }
    if (MI.isCall() && Calls)
      Calls->push_back(Items->size());
    // Other instructions of the core stay between the same instructions of the
    // coprocessor if that could matter. For example, the coprocessor could read
    // memory that the core writes.
    if (!Pushes.empty() || MI.isCall() || MI.isInlineAsm() ||
        MI.hasUnmodeledSideEffects() || MI.mayStore() ||
        MI.hasOrderedMemoryRef())
      AddOther();
  }
}

/// Add what is in the buffer at the start, in pieces that are in consecutive
/// slots.
void BlockReplay::addBefore() {
  // These numbers can't be in the block.
  unsigned Separator = NoWord;
  for (unsigned Slot = 0; Slot < NumSlots; ++Slot) {
    if (Before.IDs[Slot] == NoWord) {
      if (!IDs.empty() && SlotOf.back() != NumSlots) {
        IDs.push_back(--Separator);
        SlotOf.push_back(NumSlots);
      }
      continue;
    }
    IDs.push_back(Before.IDs[Slot]);
    SlotOf.push_back(Slot);
  }
  if (!IDs.empty()) {
    IDs.push_back(--Separator);
    SlotOf.push_back(NumSlots);
  }
  NumBefore = IDs.size();
}

/// Find all sequences that are not longer than the buffer and occur more than
/// once, by making them longer one by one.
std::vector<Candidate> BlockReplay::findCandidates() const {
  std::vector<Candidate> Result;
  const unsigned Size = IDs.size();
  // Two sequences have the same class if they are equal. One that occurs only
  // once has NoClass, as longer ones with it can't occur again either.
  constexpr unsigned NoClass = ~0u;
  SmallVector<unsigned> Class(IDs.begin(), IDs.end());

  unsigned MaxLength = 0;
  for (unsigned Slot = 0, Length = 0; Slot < NumSlots; ++Slot) {
    Length = FreeSlots >> Slot & 1 ? Length + 1 : 0;
    MaxLength = std::max(MaxLength, Length);
  }
  for (unsigned Length = 2; Length <= MaxLength; ++Length) {
    DenseMap<std::pair<unsigned, unsigned>, unsigned> ClassOf;
    std::vector<Candidate> Found;
    const unsigned NumStarts = Size < Length ? 0 : Size - Length + 1;
    for (unsigned I = 0; I < NumStarts; ++I) {
      if (Class[I] == NoClass || IDs[I + Length - 1] == NoWord)
        continue;
      auto [It, IsNew] =
          ClassOf.try_emplace({Class[I], IDs[I + Length - 1]}, Found.size());
      if (IsNew)
        Found.push_back({Length, 0, {}});
      Class[I] = It->second;
      Found[It->second].Starts.push_back(I);
    }
    for (unsigned I = NumStarts; I < Size; ++I)
      Class[I] = NoClass;

    bool IsAny = false;
    for (Candidate &C : Found) {
      if (C.Starts.size() == 1) {
        Class[C.Starts[0]] = NoClass;
        continue;
      }
      IsAny = true;
      unsigned Num = 0, End = 0;
      bool IsBefore = false;
      for (unsigned Start : C.Starts) {
        if (Start < NumBefore) {
          IsBefore = true;
        } else if (Start >= End) {
          ++Num;
          End = Start + Length;
        }
      }
      C.Benefit = (Num - !IsBefore) * (Length - 1);
      if (Num > 0 && C.Benefit > !IsBefore)
        Result.push_back(std::move(C));
    }
    if (!IsAny)
      break;
  }
  return Result;
}

/// Whether nothing was done yet with the items from Start.
bool BlockReplay::isFree(unsigned Start, unsigned Length) const {
  return IsTaken.find_first_in(Start, Start + Length) == -1;
}

/// Whether there is a call from Begin to before End.
bool BlockReplay::hasCall(unsigned Begin, unsigned End) const {
  const unsigned *It = lower_bound(Calls, Begin);
  return It != Calls.end() && *It < End;
}

/// Find slots for Length instructions that nobody needs between two places.
std::optional<unsigned> BlockReplay::findSlot(unsigned Begin, unsigned End,
                                              unsigned Length) const {
  if (hasCall(Begin, End))
    return std::nullopt;
  uint32_t Free = FreeSlots;
  for (const Group &G : Groups)
    if (G.getBegin() < End && Begin < G.getEnd())
      Free &= ~G.getSlots();
  const uint32_t Mask = maskTrailingOnes<uint32_t>(Length);
  for (unsigned Slot = 0; Slot + Length <= NumSlots; ++Slot)
    if ((Free >> Slot & Mask) == Mask)
      return Slot;
  return std::nullopt;
}

/// Return at how many of the places, from the first one, the slots still have
/// what was in them at the start of the block.
unsigned BlockReplay::countPlayable(ArrayRef<unsigned> Starts, unsigned Slot,
                                    unsigned Length) const {
  const uint32_t Slots = maskTrailingOnes<uint32_t>(Length) << Slot;
  unsigned End = Calls.empty() ? Items.size() : Calls.front();
  for (const Group &G : Groups)
    if (G.IsRecorded && (G.getSlots() & Slots))
      End = std::min(End, G.getBegin());
  return count_if(Starts, [&](unsigned Start) { return Start < End; });
}

/// Find out where C can be recorded and played, and append that to Out. Return
/// the number of words that it saves.
unsigned BlockReplay::split(const Candidate &C,
                            SmallVectorImpl<Group> &Out) const {
  SmallVector<unsigned, 8> Starts;
  for (unsigned Start : C.Starts) {
    if (Start < NumBefore)
      continue;
    Start -= NumBefore;
    if ((Starts.empty() || Start >= Starts.back() + C.Length) &&
        isFree(Start, C.Length))
      Starts.push_back(Start);
  }

  unsigned Saved = 0;
  ArrayRef<unsigned> Rest = Starts;
  // Play what is in the buffer already, as long as possible.
  unsigned Num = 0, BestSlot = 0;
  for (unsigned Start : C.Starts) {
    if (Start >= NumBefore)
      break;
    const unsigned NumHere = countPlayable(Rest, SlotOf[Start], C.Length);
    if (NumHere > Num) {
      Num = NumHere;
      BestSlot = SlotOf[Start];
    }
  }
  if (Num > 0) {
    Out.push_back({C.Length, BestSlot, /*IsRecorded=*/false,
                   SmallVector<unsigned, 8>(Rest.take_front(Num))});
    Saved += Num * (C.Length - 1);
    Rest = Rest.drop_front(Num);
  }

  // Record the others, again if the slots are needed in between.
  while (Rest.size() >= 2) {
    std::optional<unsigned> Slot;
    unsigned Num = 1;
    for (; Num < Rest.size(); ++Num) {
      std::optional<unsigned> Longer =
          findSlot(Rest[0], Rest[Num] + C.Length, C.Length);
      if (!Longer)
        break;
      Slot = Longer;
    }
    const unsigned SavedHere = (Num - 1) * (C.Length - 1);
    if (Num >= 2 && SavedHere >= MinSaved + 1) {
      Out.push_back({C.Length, *Slot, /*IsRecorded=*/true,
                     SmallVector<unsigned, 8>(Rest.take_front(Num))});
      Saved += SavedHere - 1;
    }
    Rest = Rest.drop_front(Num);
  }
  return Saved;
}

void BlockReplay::run() {
  addBefore();
  for (const Item &I : Items)
    IDs.push_back(I.ID);

  // Take the best sequence first. That can only make others worse, so it is
  // enough to look at one again when it seems to be the best.
  std::vector<Candidate> Candidates = findCandidates();
  auto IsWorse = [&](unsigned A, unsigned B) {
    const Candidate &CA = Candidates[A], &CB = Candidates[B];
    return std::tie(CA.Benefit, CA.Length, B) <
           std::tie(CB.Benefit, CB.Length, A);
  };
  std::priority_queue<unsigned, std::vector<unsigned>, decltype(IsWorse)> Queue(
      IsWorse);
  for (unsigned I = 0, E = Candidates.size(); I < E; ++I)
    Queue.push(I);
  while (!Queue.empty()) {
    const unsigned Best = Queue.top();
    Queue.pop();
    Candidate &C = Candidates[Best];
    SmallVector<Group, 2> New;
    const unsigned Saved = split(C, New);
    if (Saved == 0)
      continue;
    if (Saved < C.Benefit) {
      C.Benefit = Saved;
      if (!Queue.empty() && IsWorse(Best, Queue.top())) {
        Queue.push(Best);
        continue;
      }
    }
    for (Group &G : New) {
      for (unsigned Start : G.Starts)
        IsTaken.set(Start, Start + C.Length);
      Groups.push_back(std::move(G));
    }
  }
  playRest();
}

/// Play parts of what is in the buffer where nothing was done yet, and find out
/// what is there at the end of the block.
void BlockReplay::playRest() {
  After = Before;
  const unsigned NumGroups = Groups.size();
  SmallVector<const Group *> RecordedAt(Items.size(), nullptr);
  for (const Group &G : Groups)
    if (G.IsRecorded)
      RecordedAt[G.Starts[0]] = &G;

  SmallVector<Group, 4> Parts;
  for (unsigned I = 0, E = Items.size(); I < E;) {
    if (is_contained(Calls, I))
      After = Contents();
    if (const Group *G = RecordedAt[I]) {
      for (unsigned J = 0; J < G->Length; ++J)
        After.IDs[G->Slot + J] = Items[I + J].ID;
      I += G->Length;
      continue;
    }
    if (IsTaken[I]) {
      ++I;
      continue;
    }
    unsigned Length = 1, Slot = 0;
    for (unsigned S = 0; S < NumSlots; ++S) {
      unsigned L = 0;
      while (S + L < NumSlots && I + L < E && !IsTaken[I + L] &&
             After.IDs[S + L] == Items[I + L].ID)
        ++L;
      if (L > Length) {
        Length = L;
        Slot = S;
      }
    }
    if (Length > 1)
      Parts.push_back({Length, Slot, /*IsRecorded=*/false, {I}});
    I += Length;
  }
  assert(NumGroups == Groups.size() && "Pointers to groups must stay valid");
  Groups.append(Parts);
}

/// Replace instructions as described by Groups.
void RISCVSFPUReplay::rewrite(MachineBasicBlock &MBB, ArrayRef<Item> Items,
                              ArrayRef<Group> Groups) const {
  auto Insert = [&](const Group &G, unsigned Start, bool IsLoad) {
    MachineInstr &Before = *Items[Start].MI;
    const uint32_t Word = uint32_t(OP_REPLAY) << 24 | G.Slot << 14 |
                          G.Length << 4 | (IsLoad ? 3 : 0);
    return BuildMI(MBB, Before.getIterator(), Before.getDebugLoc(),
                   TII->get(RISCV::TT_TTINSN))
        .addImm(Word);
  };
  for (const Group &G : Groups) {
    ArrayRef<unsigned> Played = G.Starts;
    if (G.IsRecorded) {
      Insert(G, Played[0], /*IsLoad=*/true);
      Played = Played.drop_front();
      ++NumRecorded;
    }
    for (unsigned Start : Played) {
      MachineInstrBuilder MIB = Insert(G, Start, /*IsLoad=*/false);
      // Say which registers it uses, instead of the instructions.
      SmallSetVector<Register, 8> Uses, Defs;
      for (const Item &I : Items.slice(Start, G.Length)) {
        for (const MachineOperand &MO : I.MI->operands())
          if (MO.isReg() && MO.getReg() && MO.readsReg() && MO.isUse() &&
              !Defs.contains(MO.getReg()))
            Uses.insert(MO.getReg());
        for (const MachineOperand &MO : I.MI->all_defs())
          Defs.insert(MO.getReg());
        I.MI->eraseFromParent();
      }
      for (Register Reg : Uses)
        MIB.addReg(Reg, RegState::Implicit);
      for (Register Reg : Defs)
        MIB.addReg(Reg, RegState::ImplicitDefine);
      ++NumPlayed;
      NumRemoved += G.Length;
    }
  }
}

//===----------------------------------------------------------------------===//
// Loops
//===----------------------------------------------------------------------===//

/// How many cycles the core loses at a branch that is taken.
static constexpr unsigned BranchPenalty = 2;

/// Return the constant that is in Reg at the start of MBB if it isn't entered
/// from itself, or nothing if that isn't known.
static std::optional<int64_t>
getConstantAtEntry(const MachineBasicBlock &MBB, Register Reg,
                   const TargetRegisterInfo &TRI) {
  if (Reg == RISCV::X0)
    return 0;
  std::optional<int64_t> Value;
  SmallPtrSet<const MachineBasicBlock *, 8> Seen;
  SmallVector<const MachineBasicBlock *, 8> Worklist;
  copy_if(MBB.predecessors(), std::back_inserter(Worklist),
          [&](const MachineBasicBlock *Pred) { return Pred != &MBB; });
  while (!Worklist.empty()) {
    // This can be MBB again if that is in another loop.
    const MachineBasicBlock *Pred = Worklist.pop_back_val();
    if (!Seen.insert(Pred).second)
      continue;
    auto Def = find_if(reverse(*Pred), [&](const MachineInstr &MI) {
      return MI.modifiesRegister(Reg, &TRI);
    });
    if (Def == Pred->rend()) {
      if (Pred->pred_empty())
        return std::nullopt;
      append_range(Worklist, Pred->predecessors());
      continue;
    }
    if (Def->getOpcode() != RISCV::ADDI || !Def->getOperand(1).isReg() ||
        Def->getOperand(1).getReg() != RISCV::X0 || !Def->getOperand(2).isImm())
      return std::nullopt;
    const int64_t Imm = Def->getOperand(2).getImm();
    if (Value && *Value != Imm)
      return std::nullopt;
    Value = Imm;
  }
  return Value;
}

/// MBB branches to itself if Cond is true.
static LoopCounter findCounter(MachineBasicBlock &MBB,
                               ArrayRef<MachineOperand> Cond,
                               const TargetRegisterInfo &TRI) {
  if (Cond[0].getImm() != RISCV::BNE || !Cond[1].isReg() || !Cond[2].isReg())
    return {};
  for (const auto &[Reg, Limit] :
       {std::pair(Cond[1].getReg(), Cond[2].getReg()),
        std::pair(Cond[2].getReg(), Cond[1].getReg())}) {
    LoopCounter Counter;
    bool IsSimple = Reg != RISCV::X0;
    for (MachineInstr &MI : MBB) {
      if (MI.modifiesRegister(Limit, &TRI) && Limit != RISCV::X0)
        IsSimple = false;
      if (!MI.modifiesRegister(Reg, &TRI))
        continue;
      if (Counter.Update || MI.getOpcode() != RISCV::ADDI ||
          !MI.getOperand(1).isReg() || MI.getOperand(1).getReg() != Reg ||
          !MI.getOperand(2).isImm() || MI.getOperand(2).getImm() == 0)
        IsSimple = false;
      Counter.Update = &MI;
    }
    if (!IsSimple || !Counter.Update)
      continue;
    const auto Start = getConstantAtEntry(MBB, Reg, TRI),
               End = getConstantAtEntry(MBB, Limit, TRI);
    const int64_t Step = Counter.Update->getOperand(2).getImm();
    if (Start && End && (*End - *Start) % Step == 0 &&
        (*End - *Start) / Step > 0)
      Counter.TripCount = (*End - *Start) / Step;
    return Counter;
  }
  return {};
}

/// Whether there can be another copy of MI.
static bool canDuplicate(const MachineInstr &MI) {
  return !MI.isNotDuplicable() && !MI.isPosition() && !MI.isInlineAsm() &&
         !MI.isCall() && !MI.isBundled() && !MI.getPreInstrSymbol() &&
         !MI.getPostInstrSymbol();
}

/// Whether the program says that a loop must not be unrolled.
static bool isUnrollDisabled(const MachineBasicBlock &MBB) {
  const BasicBlock *BB = MBB.getBasicBlock();
  const Instruction *Term = BB ? BB->getTerminatorOrNull() : nullptr;
  MDNode *LoopID = Term ? Term->getMetadata(LLVMContext::MD_loop) : nullptr;
  return LoopID && findOptionMDForLoopID(LoopID, "llvm.loop.unroll.disable");
}

/// Whether nothing reads the result of Update after the loop MBB.
static bool isDeadAfterLoop(const MachineBasicBlock &MBB,
                            const MachineInstr &Update) {
  const MachineRegisterInfo &MRI = MBB.getParent()->getRegInfo();
  return MRI.tracksLiveness() &&
         none_of(MBB.successors(), [&](const MachineBasicBlock *Succ) {
           return Succ != &MBB && Succ->isLiveIn(Update.getOperand(0).getReg());
         });
}

/// Return the longest sequence of free slots, and its length.
std::pair<unsigned, unsigned> RISCVSFPUReplay::findLongestFree() const {
  unsigned Slot = 0, MaxLength = 0;
  for (unsigned S = 0, Length = 0; S < NumSlots; ++S) {
    Length = FreeSlots >> S & 1 ? Length + 1 : 0;
    if (Length > MaxLength) {
      MaxLength = Length;
      Slot = S + 1 - Length;
    }
  }
  return {Slot, MaxLength};
}

/// Choose which part of the loop MBB to record in at most MaxLength slots, so
/// that the core saves NumIdle cycles, and as little as possible has to be
/// copied. Return nothing if it isn't worth it. That would save NumSaved words
/// without a window.
std::optional<Group> RISCVSFPUReplay::chooseWindow(
    const MachineBasicBlock &MBB, ArrayRef<Item> Items, unsigned NumIdle,
    unsigned NumSaved, unsigned Slot, unsigned MaxLength) const {
  // The number of words before each item.
  unsigned NumWords = 0;
  SmallVector<unsigned> WordsBefore;
  auto IsNext = [&](const MachineInstr *MI) {
    return WordsBefore.size() < Items.size() &&
           Items[WordsBefore.size()].MI == MI;
  };
  for (const MachineInstr &MI : MBB) {
    while (IsNext(nullptr))
      WordsBefore.push_back(NumWords);
    if (IsNext(&MI))
      WordsBefore.push_back(NumWords);
    if (!MI.isMetaInstruction())
      NumWords += TII->getInstSizeInBytes(MI) / 4;
  }

  constexpr unsigned MinGain = 2, MaxCopied = 8;
  unsigned BestGain = 0, BestCopied = 0;
  Group Best{0, Slot, /*IsRecorded=*/true, {0}};
  auto MI = MBB.begin();
  bool CanCopy = true;
  for (unsigned Start = 0, E = WordsBefore.size(); Start < E && CanCopy;
       ++Start) {
    unsigned End = Start;
    while (End < E && End - Start < MaxLength && Items[End].MI)
      ++End;
    const unsigned Length = End - Start;
    if (Length < 2)
      continue;
    // All up to the end is copied, but the instructions that are played.
    const unsigned Copied = WordsBefore[End - 1] + 1 - Length;
    const unsigned Gain = std::min(Length - 1, NumIdle);
    if (Gain < NumSaved + MinGain || Copied > MaxCopied)
      continue;
    for (; &*MI != Items[End - 1].MI && CanCopy; ++MI)
      CanCopy = canDuplicate(*MI);
    if (CanCopy &&
        (Gain > BestGain || (Gain == BestGain && Copied < BestCopied))) {
      BestGain = Gain;
      BestCopied = Copied;
      Best.Length = Length;
      Best.Starts[0] = Start;
    }
  }
  if (!BestGain)
    return std::nullopt;
  return Best;
}

/// Replace the loop MBB by all its iterations. Only the loop uses the counter.
void RISCVSFPUReplay::unroll(MachineBasicBlock &MBB,
                             const LoopCounter &Counter) {
  MachineFunction &MF = *MBB.getParent();
  const Register Reg = Counter.Update->getOperand(0).getReg();
  MachineBasicBlock *TBB = nullptr, *FBB = nullptr;
  SmallVector<MachineOperand, 3> Cond;
  TII->analyzeBranch(MBB, TBB, FBB, Cond, /*AllowModify=*/false);
  const DebugLoc DL = MBB.findBranchDebugLoc();
  TII->removeBranch(MBB);
  Counter.Update->eraseFromParent();

  SmallVector<MachineInstr *> Body;
  for (MachineInstr &MI : MBB)
    if (!MI.isMetaInstruction())
      Body.push_back(&MI);
  for (unsigned I = 1; I < Counter.TripCount; ++I)
    for (const MachineInstr *MI : Body)
      TII->duplicate(MBB, MBB.end(), *MI);
  if (FBB)
    TII->insertUnconditionalBranch(MBB, FBB, DL);
  MBB.removeSuccessor(&MBB, /*NormalizeSuccProbs=*/true);
  fullyRecomputeLiveIns({&MBB});
  ++NumUnrolled;

  // The start value isn't needed anymore if nothing else uses it.
  if (MBB.pred_size() != 1 || MBB.isLiveIn(Reg))
    return;
  MachineBasicBlock &Pred = **MBB.pred_begin();
  if (Pred.succ_size() != 1)
    return;
  const TargetRegisterInfo &TRI = *MF.getSubtarget().getRegisterInfo();
  for (MachineInstr &MI : reverse(Pred)) {
    if (MI.isDebugInstr())
      continue;
    if (MI.readsRegister(Reg, &TRI))
      return;
    if (MI.modifiesRegister(Reg, &TRI)) {
      if (MI.getOpcode() == RISCV::ADDI)
        MI.eraseFromParent();
      return;
    }
  }
}

/// Record Window in the first iteration of the loop MBB, and play it in the
/// others. MBB becomes the first iteration, up to the end of Window, and there
/// are new blocks for the loop. IsRepeated: there is more than one iteration.
void RISCVSFPUReplay::replayLoop(MachineBasicBlock &MBB, ArrayRef<Item> Items,
                                 const Group &Window, bool IsRepeated) {
  MachineFunction &MF = *MBB.getParent();
  const unsigned Start = Window.Starts[0], Last = Start + Window.Length - 1;
  const DebugLoc DL = MBB.findBranchDebugLoc();

  // The rest of the loop is also in Loop if it isn't a target of a jump.
  MachineBasicBlock *Loop = MF.CreateMachineBasicBlock(MBB.getBasicBlock());
  MachineBasicBlock *Rest = MF.CreateMachineBasicBlock(MBB.getBasicBlock());
  MF.insert(std::next(MBB.getIterator()), Rest);
  MF.insert(Rest->getIterator(), Loop);
  for (MachineBasicBlock *New : {Loop, Rest})
    New->setSectionID(MBB.getSectionID());
  Loop->setAlignment(MBB.getAlignment());

  Rest->splice(Rest->end(), &MBB, std::next(Items[Last].MI->getIterator()),
               MBB.end());
  SmallVector<Item> LoopItems;
  for (const MachineInstr &MI : MBB) {
    if (MI.isMetaInstruction())
      continue;
    MachineInstr &New = TII->duplicate(*Loop, Loop->end(), MI);
    while (!Items[LoopItems.size()].MI)
      LoopItems.push_back(Items[LoopItems.size()]);
    if (Items[LoopItems.size()].MI == &MI)
      LoopItems.push_back({Items[LoopItems.size()].ID, &New});
    if (LoopItems.size() == Items.size())
      break;
  }
  for (MachineInstr &MI : Rest->terminators())
    for (MachineOperand &MO : MI.operands())
      if (MO.isMBB() && MO.getMBB() == &MBB)
        MO.setMBB(Loop);
  Rest->transferSuccessors(&MBB);
  Rest->replaceSuccessor(&MBB, Loop);
  Loop->addSuccessor(Rest);

  // Copy what is left if this isn't more than the jump over the loop.
  unsigned NumRest = 0;
  for (const MachineInstr &MI :
       make_range(Rest->begin(), Rest->getFirstTerminator()))
    if (!MI.isMetaInstruction())
      NumRest += canDuplicate(MI) ? TII->getInstSizeInBytes(MI) / 4 : 2;
  if (IsRepeated && NumRest <= 1) {
    for (const MachineInstr &MI :
         make_range(Rest->begin(), Rest->getFirstTerminator()))
      if (!MI.isMetaInstruction())
        TII->duplicate(MBB, MBB.end(), MI);
    MBB.addSuccessor(Loop);
  } else {
    TII->insertUnconditionalBranch(MBB, Rest, DL);
    MBB.addSuccessor(Rest);
  }

  LoopRecording R{Window.Slot, {}};
  for (const Item &I : Items.slice(Start, Window.Length))
    R.IDs.push_back(I.ID);
  for (const MachineBasicBlock *B : {&MBB, Loop, Rest})
    LoopRecordings[B] = R;

  rewrite(MBB, Items, Window);
  Group Played = Window;
  Played.IsRecorded = false;
  rewrite(*Loop, LoopItems, Played);
  if (MF.getRegInfo().tracksLiveness())
    fullyRecomputeLiveIns({Rest, Loop, &MBB});
  ++NumLoops;
}

/// If MBB is a loop, use the replay buffer for all iterations but the first
/// one. S is the state at its start.
bool RISCVSFPUReplay::runOnLoop(MachineBasicBlock &MBB,
                                const PushDecoder &Decoder, UserState S) {
  MachineBasicBlock *TBB = nullptr, *FBB = nullptr;
  SmallVector<MachineOperand, 3> Cond;
  if (!MBB.isSuccessor(&MBB) || MBB.isEHPad() ||
      TII->analyzeBranch(MBB, TBB, FBB, Cond, /*AllowModify=*/false) ||
      Cond.empty() || TBB != &MBB || FBB == &MBB)
    return false;

  SmallVector<Push, 4> Pushes;
  bool CanDuplicate = true;
  unsigned NumWords = 0, NumOther = 0;
  for (const MachineInstr &MI : MBB.instrs()) {
    if (MI.isCall() || MI.isBundled())
      return false;
    if (MI.isMetaInstruction())
      continue;
    const unsigned NumBefore = Pushes.size();
    Decoder.getPushes(MI, Pushes);
    NumWords += TII->getInstSizeInBytes(MI) / 4;
    if (!MI.isTerminator()) {
      NumOther += Pushes.size() == NumBefore;
      CanDuplicate &= canDuplicate(MI);
    }
  }
  // Leave the timing around an sfploadmacro as it is. If the program uses a mop
  // or the replay buffer itself, the core is probably fast enough.
  if (S.NumInMacro || any_of(Pushes, [](const Push &P) {
        return !P.Word || P.Word->isExpanded() ||
               P.Word->getOpcode() == OP_REPLAY ||
               P.Word->getOpcode() == OP_SFPLOADMACRO;
      }))
    return false;

  SmallVector<Item> Items;
  getItems(MBB, Decoder, S, &Items, nullptr);
  const TargetRegisterInfo &TRI =
      *MBB.getParent()->getSubtarget().getRegisterInfo();
  const LoopCounter Counter = findCounter(MBB, Cond, TRI);
  if (Counter.TripCount == 1)
    return false;

  const auto [Slot, MaxLength] = findLongestFree();
  const unsigned Length = Items.size();
  if (CanDuplicate && Counter.TripCount && NumOther == 1 && Length >= 2 &&
      Length <= MaxLength && Length == Pushes.size() &&
      all_of(Items, [](const Item &I) { return I.MI; }) &&
      !isUnrollDisabled(MBB) && isDeadAfterLoop(MBB, *Counter.Update)) {
    // The core is only slower than the SFPU with very short loops. So unroll
    // these also if that makes them a little larger.
    constexpr unsigned MaxCount = 8, MaxShortCount = 16, MaxShortLength = 4;
    if (Counter.TripCount <= MaxCount ||
        (Counter.TripCount <= MaxShortCount && Length <= MaxShortLength)) {
      unroll(MBB, Counter);
      return true;
    }
  }

  // The SFPU has nothing to do for so many cycles, if the core pushes a word in
  // each of the others.
  const unsigned NumIdle = NumWords + BranchPenalty - Pushes.size();
  // What it saves to replay repeated parts of the loop.
  const Contents Nothing;
  BlockReplay Block(FreeSlots, MinSaved, Items, {}, Nothing);
  Block.run();
  unsigned NumSaved = 0;
  for (const Group &G : Block.Groups)
    NumSaved +=
        (G.Starts.size() - G.IsRecorded) * (G.Length - 1) - G.IsRecorded;

  if (const auto Window =
          chooseWindow(MBB, Items, NumIdle, NumSaved, Slot, MaxLength)) {
    replayLoop(MBB, Items, *Window, /*IsRepeated=*/Counter.TripCount != 0);
    return true;
  }
  return false;
}

/// Find out what the user's code does at the start of each block.
DenseMap<const MachineBasicBlock *, RISCVSFPUReplay::UserState>
RISCVSFPUReplay::findUserStates(MachineFunction &MF,
                                const PushDecoder &Decoder) {
  ReversePostOrderTraversal<MachineFunction *> RPOT(&MF);
  DenseMap<const MachineBasicBlock *, UserState> StateAt;
  bool IsNew;
  do {
    IsNew = false;
    for (MachineBasicBlock *MBB : RPOT) {
      UserState S = StateAt.lookup(MBB);
      getItems(*MBB, Decoder, S, nullptr, nullptr);
      for (const MachineBasicBlock *Succ : MBB->successors())
        IsNew |= StateAt[Succ].merge(S);
    }
  } while (IsNew);
  return StateAt;
}

bool RISCVSFPUReplay::run(MachineFunction &MF) {
  const Function &F = MF.getFunction();
  const auto &STI = MF.getSubtarget<RISCVSubtarget>();
  if (!STI.hasVendorXTTTensixBH() || !F.hasFnAttribute(SlotsAttr))
    return false;
  if (F.getFnAttribute(SlotsAttr).getValueAsString().getAsInteger(0, FreeSlots))
    return false;
  MaxUserRecording = F.getFnAttributeAsParsedInteger(RecordingAttr);
  TII = STI.getInstrInfo();
  // A recording makes the coprocessor wait for a cycle. That isn't worth it to
  // push only one word less.
  MinSaved = F.hasOptSize() ? 1 : 2;

  const PushDecoder Decoder(MF);
  bool Changed = false;
  auto StateAt = findUserStates(MF, Decoder);
  // This makes the program a little larger.
  if (ReplayLoops && !F.hasOptSize()) {
    for (MachineBasicBlock &MBB : make_early_inc_range(MF))
      Changed |= runOnLoop(MBB, Decoder, StateAt.lookup(&MBB));
    if (Changed)
      StateAt = findUserStates(MF, Decoder);
  }

  ReversePostOrderTraversal<MachineFunction *> RPOT(&MF);
  DenseMap<const MachineBasicBlock *, Contents> ContentsAfter;
  for (MachineBasicBlock *MBB : RPOT) {
    // What is in the buffer on all paths. Nothing is known about a loop at its
    // start.
    Contents Before;
    for (const auto &[I, Pred] : enumerate(MBB->predecessors())) {
      auto It = ContentsAfter.find(Pred);
      if (It == ContentsAfter.end()) {
        Before = Contents();
        break;
      }
      if (I == 0)
        Before = It->second;
      for (unsigned Slot = 0; Slot < NumSlots; ++Slot)
        if (Before.IDs[Slot] != It->second.IDs[Slot])
          Before.IDs[Slot] = NoWord;
    }

    SmallVector<Item> Items;
    SmallVector<unsigned> Calls;
    UserState S = StateAt.lookup(MBB);
    getItems(*MBB, Decoder, S, &Items, &Calls);
    uint32_t Free = FreeSlots;
    const auto Loop = LoopRecordings.find(MBB);
    if (Loop != LoopRecordings.end())
      Free &= ~(maskTrailingOnes<uint32_t>(Loop->second.IDs.size())
                << Loop->second.Slot);
    BlockReplay Block(Free, MinSaved, Items, Calls, Before);
    Block.run();
    if (Loop != LoopRecordings.end())
      copy(Loop->second.IDs, Block.After.IDs.begin() + Loop->second.Slot);
    ContentsAfter[MBB] = Block.After;
    rewrite(*MBB, Items, Block.Groups);
    Changed |= !Block.Groups.empty();
  }
  return Changed;
}
