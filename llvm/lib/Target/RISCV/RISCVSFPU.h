//===-- RISCVSFPU.h - Tensix SFPU code generation ---------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// This file declares the parts of code generation for the vector unit (SFPU) of
// Tenstorrent's Tensix coprocessor that are not specific to one pass.
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_RISCV_RISCVSFPU_H
#define LLVM_LIB_TARGET_RISCV_RISCVSFPU_H

#include "RISCVSubtarget.h"
#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/STLFunctionalExtras.h"
#include "llvm/ADT/SmallPtrSet.h"
#include "llvm/CodeGen/MachineInstr.h"
#include "llvm/CodeGen/ValueTypes.h"
#include "llvm/IR/Intrinsics.h"
#include "llvm/Support/KnownBits.h"

namespace llvm {

class BasicBlock;
class CallBase;
class Function;
class Instruction;
class IntrinsicInst;
class MCCodeEmitter;
class MCInst;
class Module;
class ScheduleDAGMutation;
class SDLoc;
class SDNode;
class SDValue;
class SelectionDAG;
class RISCVInstrInfo;

namespace RISCVSFPU {

/// An SFPU value. These types are only used for that on cores with an SFPU,
/// even if there are also RVV registers that could hold them.
inline bool isSFPUType(EVT VT) {
  return VT == MVT::v32i32 || VT == MVT::v32f32;
}

/// The error for an operation that only exists for ordinary values.
inline std::string getUnsupportedMessage(StringRef Operation) {
  return (Operation + " is not supported for SFPU values: they need the SFPU "
                      "functions (llvm.riscv.tt.sfp.*)")
      .str();
}

/// The error for a program that is only right with optimization.
inline StringRef getNeedsOptimizationMessage() {
  return "SFPU code needs optimization, at least -O1: its values can only be "
         "kept in registers";
}

/// Return where the code at DL was inlined, for the end of a message, or "".
/// The place itself is often in a library, and not in what the user wrote.
std::string getInlinedAt(const DebugLoc &DL);

/// Whether RC is a class of SFPU registers.
bool isSFPURegClass(const TargetRegisterClass *RC);

/// Return the instruction that the pseudo-instruction Opcode is printed and
/// encoded as, or 0 if it isn't an SFPU pseudo-instruction.
unsigned getBaseInstr(unsigned Opcode);

/// Whether Opcode is an SFPU instruction itself, not a pseudo-instruction.
bool isBaseInstr(unsigned Opcode);

/// Return the read-only register which holds the constant Value in all lanes,
/// if there is one.
Register getConstantReg(uint32_t Value);

/// Compute the constant that an sfploadi of Imm with the modifier Mod writes to
/// all bits. Return false if it isn't known or not all bits are written.
bool getLoadImmValue(unsigned Mod, uint16_t Imm, uint32_t &Value);

/// An operation that is only done in lanes that are enabled by the lane flags.
struct SFPUCCIntrinsicInfo {
  /// The intrinsic, llvm.riscv.tt.sfp.cc.*.
  unsigned CC;
  /// The same operation for all lanes, and whether it accesses state.
  unsigned AllLanes;
  /// Whether CC has the value of disabled lanes as an additional first operand.
  bool HasOld;
  bool IsState;
};
/// Return the information about the intrinsic CC, or about the one for the same
/// operation as AllLanes. They return null if there is none.
const SFPUCCIntrinsicInfo *getSFPUCCIntrinsicInfo(unsigned CC);
const SFPUCCIntrinsicInfo *lookupSFPUCCIntrinsicByAllLanes(unsigned AllLanes);

/// The upper eight bits of an instruction word.
enum TensixOpcode : uint8_t {
  OP_MOP = 0x01,
  OP_NOP = 0x02,
  OP_MOP_CFG = 0x03,
  OP_REPLAY = 0x04,
  OP_SETRWC = 0x37,
  OP_INCRWC = 0x38,
  OP_SFPLOAD = 0x70, // The first of the SFPU.
  OP_SFPLOADI = 0x71,
  OP_SFPSTORE = 0x72,
  OP_SFPLUT = 0x73,
  OP_SFPMULI = 0x74,
  OP_SFPADDI = 0x75,
  OP_SFPDIVP2 = 0x76,
  OP_SFPEXEXP = 0x77,
  OP_SFPEXMAN = 0x78,
  OP_SFPIADD = 0x79,
  OP_SFPSHFT = 0x7a,
  OP_SFPSETCC = 0x7b,
  OP_SFPMOV = 0x7c,
  OP_SFPABS = 0x7d,
  OP_SFPAND = 0x7e,
  OP_SFPOR = 0x7f,
  OP_SFPNOT = 0x80,
  OP_SFPLZ = 0x81,
  OP_SFPSETEXP = 0x82,
  OP_SFPSETMAN = 0x83,
  OP_SFPMAD = 0x84,
  OP_SFPADD = 0x85,
  OP_SFPMUL = 0x86,
  OP_SFPPUSHC = 0x87,
  OP_SFPPOPC = 0x88,
  OP_SFPSETSGN = 0x89,
  OP_SFPENCC = 0x8a,
  OP_SFPCOMPC = 0x8b,
  OP_SFPTRANSP = 0x8c,
  OP_SFPXOR = 0x8d,
  OP_SFPSTOCHRND = 0x8e,
  OP_SFPNOP = 0x8f,
  OP_SFPCAST = 0x90,
  OP_SFPCONFIG = 0x91,
  OP_SFPSWAP = 0x92,
  OP_SFPLOADMACRO = 0x93,
  OP_SFPSHFT2 = 0x94,
  OP_SFPLUTFP32 = 0x95,
  OP_SFPLE = 0x96,
  OP_SFPGT = 0x97,
  OP_SFPMUL24 = 0x98,
  OP_SFPARECIP = 0x99, // The last one on Blackhole.
  OP_SETC16 = 0xb2,
};

/// An instruction word. Immediates that are only known at run time are zero.
struct TensixWord {
  uint32_t Bits = 0;
  bool IsImmKnown = true;

  uint8_t getOpcode() const { return Bits >> 24; }
  unsigned getField(unsigned Pos, unsigned Width) const {
    return Bits >> Pos & maskTrailingOnes<uint32_t>(Width);
  }
  bool isSFPU() const {
    return getOpcode() >= OP_SFPLOAD && getOpcode() <= OP_SFPARECIP;
  }
  /// Whether this stands for other instructions, which aren't known.
  bool isExpanded() const {
    return getOpcode() == OP_MOP || (getOpcode() == OP_REPLAY && !(Bits & 1));
  }
};

/// Something that is pushed to the coprocessor.
struct Push {
  /// The word, or nothing if it could be any instruction.
  std::optional<TensixWord> Word;
  /// It could be any number of unknown instructions, even none.
  bool IsSequence = false;
  /// The compiler was told to push this, or can't see what it is.
  bool IsUsers = false;
};

/// Finds out what the instructions of a function push to the coprocessor.
class PushDecoder {
  const RISCVSubtarget &STI;
  const RISCVInstrInfo &TII;
  std::unique_ptr<MCCodeEmitter> Emitter;

  void getInlineAsm(const MachineInstr &MI, SmallVectorImpl<Push> &Out) const;
  bool isStoreToCoprocessor(const MachineInstr &MI) const;

public:
  explicit PushDecoder(const MachineFunction &MF);
  ~PushDecoder();

  /// Encode an SFPU instruction or pseudo-instruction, with all registers.
  /// Return nothing if MI is something else.
  std::optional<TensixWord> getWord(const MachineInstr &MI) const;
  /// Append what MI pushes to Out.
  void getPushes(const MachineInstr &MI, SmallVectorImpl<Push> &Out) const;
};

/// How an instruction changes which lanes are enabled.
enum class LaneFlagEffect {
  /// It isn't an SFPU instruction.
  None,
  /// It isn't changed, but could matter.
  Read,
  /// Some lanes are disabled, or none.
  Narrow,
  /// All lanes are enabled.
  EnableAll,
  /// sfpcompc, sfppushc and sfppopc with modifier 0.
  Complement,
  Push,
  Pop,
  /// Any other change of the flags, but not of how many are on the stack.
  Other,
  /// Instructions that were programmed or recorded somewhere else, for a mop,
  /// replay or sfploadmacro, or that are programmed by this one. Like a
  /// function that is called, they are expected to leave all lanes enabled if
  /// they are enabled before.
  Expanded,
  /// Unknown instructions.
  Unknown,
  /// The same, and the next instructions are recorded.
  Record,
};
/// Return the effect of the instruction word Word, of which only the bits in
/// Known are known.
LaneFlagEffect getLaneFlagEffect(uint32_t Word, uint32_t Known = ~0u);
/// Return the effect of MI, which can also be an instruction of the core that
/// pushes something to the coprocessor.
LaneFlagEffect getLaneFlagEffect(const MachineInstr &MI);

/// Find out what an inline assembly statement pushes to the coprocessor. This
/// understands .ttinsn with a number or a constant operand, and common
/// instructions that push nothing. Return false for anything else. GetOperand
/// returns the value of a constant operand, IsOtherAddress whether an operand
/// is known to be an address outside of the instruction buffer.
bool parseInlineAsm(StringRef Asm,
                    function_ref<std::optional<int64_t>(unsigned)> GetOperand,
                    function_ref<bool(unsigned)> IsOtherAddress,
                    SmallVectorImpl<uint32_t> &Words);
bool parseInlineAsm(const MachineInstr &MI, SmallVectorImpl<uint32_t> &Words);

/// Where a volatile store to an address goes.
enum class StoreTarget { InstrBuf, Other, Unknown };
StoreTarget getStoreTarget(const Value *Ptr, uint32_t InstrBufAddress);

/// Return what is known about an instruction word that is pushed.
KnownBits getKnownWord(const Value *V, const DataLayout &DL);

/// The same for a call of inline assembly.
bool parseInlineAsm(const CallBase &CB, uint32_t InstrBufAddress,
                    SmallVectorImpl<uint32_t> &Words);

/// Whether this intrinsic pushes its argument, an instruction word: tt.push and
/// tt.push.const.
bool isPush(Intrinsic::ID ID);

/// Whether the compiler can make calls to the function Name by itself, for
/// example memcpy. These don't use the coprocessor.
bool isRuntimeFunction(StringRef Name);

/// Whether one of the instructions in the configuration of the MOP expander can
/// be in the Size bytes at Ptr. By default, that is the whole configuration.
bool isMopConfig(const Value *Ptr, const DataLayout &DL, uint64_t Size = 36);

/// What an instruction in IR pushes to the coprocessor.
struct PushedWord {
  enum KindTy {
    Nothing,
    /// One instruction word.
    Word,
    /// The same, or nothing.
    MaybeWord,
    /// Any number of SFPU instructions.
    Operation,
    /// What another function pushes.
    Call,
    /// Any number of unknown instructions.
    Anything,
  };
  KindTy Kind = Nothing;
  /// What is known about the word.
  KnownBits Known = KnownBits(32);
};
PushedWord getPushedWord(const Instruction &I, uint32_t InstrBufAddress);

constexpr unsigned NumReplaySlots = 32;

/// What an instruction word does with L0 to L7, with a bit for each.
struct RegisterUse {
  /// It can be an SFPU instruction.
  bool MayAccess = false;
  /// It is not known which registers it uses. Reads has those that it could
  /// read.
  bool IsUnknown = false;
  uint8_t Reads = 0;
  /// Registers that it can change.
  uint8_t Writes = 0;
  /// Registers whose old value doesn't matter if all lanes are enabled.
  uint8_t Overwrites = 0;
  /// Registers of which only the lower or upper 16 bits are replaced. They are
  /// also in Reads.
  uint8_t OverwritesLow = 0;
  uint8_t OverwritesHigh = 0;
  /// It is an sfploadmacro, and L7 can say where the results of a template are.
  bool HasIndirectResult = false;
  /// Registers in Reads in which such a result could be.
  uint8_t ReadsResults = 0;
};

/// Return this for a word of which only the bits in Known are known.
RegisterUse getRegisterUse(uint32_t Word, uint32_t Known);

/// What mops, ttreplays and calls in a module can do, if this is known.
class ProgramWords {
  const Module &M;
  const uint32_t InstrBufAddress;
  bool IsWholeProgram = false;
  bool CanMopUseSFPU = false;
  bool CanMopRecord = false;
  /// Whether words with 12 or more in the VD field can be executed. Normally
  /// the SFPU stores them as a template for sfploadmacro instead.
  bool CanExecuteTemplates = true;
  /// The registers that these templates name.
  uint8_t TemplateRegs = 0;
  /// Whether L7 has the number of the register for the result of one of them.
  bool HasIndirectTemplate = false;
  /// The slots of the replay buffer in which SFPU instructions can be.
  uint32_t SFPUSlots = 0;
  /// Functions that push an SFPU instruction or record, or call one that does.
  SmallPtrSet<const Function *, 8> UsesSFPU, Records;

  void visitMopConfig(const Value *V, uint32_t &PlayedSlots);
  void visitTemplate(const KnownBits &Word);
  void visitConfig(const KnownBits &Dest, const KnownBits &Mod,
                   const KnownBits &Imm, bool &SetsLaneConfig);
  void visit(const BasicBlock &BB, uint32_t &PlayedSlots, bool &SetsLaneConfig);

public:
  ProgramWords(const Module &M, uint32_t InstrBufAddress);

  /// Whether all of the program is in this module. It begins at _start then.
  bool isWholeProgram() const { return IsWholeProgram; }
  /// Whether a word can execute an SFPU instruction.
  bool canUseSFPU(const KnownBits &Word) const;
  bool canCallUseSFPU(const CallBase &CB) const;
  bool canCallRecord(const CallBase &CB) const;
  bool canMopRecord() const { return CanMopRecord; }
  /// The same as RISCVSFPU::getRegisterUse, but with what is known about the
  /// instructions that sfploadmacro schedules, and none for a template.
  RegisterUse getRegisterUse(const KnownBits &Word) const;
  /// Whether something can use the SFPU after F has returned.
  bool isSFPUUsedAfter(const Function &F) const;
};

/// The instructions that ttreplays in a function record and execute.
struct ReplayedWords {
  /// Instructions that are recorded and not executed at the same time.
  SmallPtrSet<const Instruction *, 32> Recorded;
  /// Instructions for which that isn't known, because the length of what the
  /// compiler makes before them isn't known yet.
  SmallPtrSet<const Instruction *, 32> MaybeRecorded;
  /// The ttreplays that begin a recording, and whether the lane flags are the
  /// same after it.
  DenseMap<const Instruction *, bool> Recordings;
  /// What is known about the words that a ttreplay executes, if this includes
  /// at least which instructions they are.
  DenseMap<const Instruction *, SmallVector<KnownBits, 0>> Played;
  /// The registers with a name that a ttreplay can read, if this is known.
  /// This is also possible if it executes operations of which the instructions
  /// don't exist yet: they have only what readlreg gets in the recording.
  DenseMap<const Instruction *, uint8_t> PlayedReads;
  /// Any instruction could be recorded.
  bool HasUnknownRecording = false;

  /// Whether I has no effect until something is played: it is only recorded,
  /// or a ttreplay before such instructions. If it isn't known where the
  /// recording ends, it only counts if this doesn't matter for the lane flags.
  bool isOnlyRecorded(const Instruction &I) const {
    return Recorded.contains(&I) || Recordings.lookup(&I);
  }

  ReplayedWords(const Function &F, const ProgramWords &Program,
                uint32_t InstrBufAddress);
};

/// Replace Call, a llvm.riscv.tt.sfp.builtin or sfp.builtin.void, by the
/// intrinsics that do what the builtin in SFPI does. Return the new value, or
/// anything but null for a builtin without a result. The new instructions are
/// appended to New, and the caller has to remove Call. If that isn't possible,
/// for example because a modifier isn't a constant yet, return null and the
/// reason in Error.
Value *lowerBuiltin(IntrinsicInst &Call, SmallVectorImpl<Instruction *> &New,
                    std::string &Error);

/// Combine a multiplication or addition with the operations that compute its
/// operands. Return the new operation, or null if there is nothing to do.
///
/// This is done as soon as possible: a program that computes a product twice,
/// for two additions, wants two sfpmad, but common subexpression elimination
/// would leave only one sfpmul.
Value *combineMultiplyAdd(IntrinsicInst &II, IRBuilderBase &B);

/// Whether Call is a builtin that should not be replaced before more is known:
/// - sfpmul if nothing uses the result here, for example because an inline
///   function returns it. The intrinsic could be subject to common
///   subexpression elimination, see above.
/// - sfpsetman_i with an immediate that isn't a constant yet, because small
///   constants mean something else.
bool isTooEarlyToLower(const IntrinsicInst &Call);

/// Return the operands of an SFPU intrinsic that have to be known in the
/// function where it is: modifiers, and results of comparisons.
void getConstantArgs(const IntrinsicInst &II, SmallVectorImpl<unsigned> &Args);

/// Whether an SFPU intrinsic is made to change which lanes are enabled.
bool changesLaneFlags(const IntrinsicInst &II);

/// How II changes the number of lane flags on the stack.
int getStackChange(const IntrinsicInst &II);

/// Replace all builtins that are left in F, and report those where that isn't
/// possible. Without optimization, there is only one error in each function.
bool lowerBuiltins(Function &F, bool IsOptimized, bool &HasError);

/// Return the effect of everything that the instruction I pushes to the
/// coprocessor, or Unknown if there is more than one. This is Record for the
/// start of every recording.
LaneFlagEffect getLaneFlagEffect(const Instruction &I,
                                 uint32_t InstrBufAddress);

/// Whether CB calls a function that could rely on the lane flags or change
/// them.
bool dependsOnLaneFlags(const CallBase &CB);

/// Whether an instruction is an operation that is defined for all lanes, with a
/// mask or without: one that only computes a value, which LLVM can move, or one
/// that also accesses state.
enum class AllLanesKind { None, Value, State };
AllLanesKind getAllLanesKind(const Instruction &I);

/// Whether I is an SFPU operation that is only defined under the lane flags, or
/// assign.lv. The operations that can be used with either kind don't count.
bool isFlagOp(const Instruction &I);

/// Compute values of operations for all lanes, with a mask or without, again
/// after calls and after SFPU code that uses the lane flags or instruction
/// words, so that they aren't live there.
bool sinkAllLanesOps(Function &F, uint32_t InstrBufAddress);

/// Replace operations with explicit masks, and those for all lanes in the same
/// function, by ones that depend on the lane flags, and set the flags where
/// that is necessary. The function can also have operations that depend on the
/// lane flags already. This has to be done before lowerLaneFlags. If HasError
/// is set, don't report anything, and set it after an error.
bool lowerMasks(Function &F, uint32_t InstrBufAddress, bool IsOptimized,
                bool &HasError);

/// Replace conditions by instructions that set the lane flags, and check and
/// simplify the use of the flags. Remove merges where possible, and put all
/// operations that remain in the right order to changes of the flags. This has
/// to be done before instruction selection, even without optimization.
/// If HasError is set, don't report anything.
bool lowerLaneFlags(Function &F, uint32_t InstrBufAddress, bool IsOptimized,
                    bool HasError);

/// The function attribute that lowerLaneFlags adds if the order of SFPU
/// operations and changes of the lane flags matters. The value is "masked" or,
/// if only assign.lv depends on the flags, "all-lanes".
constexpr StringLiteral LaneFlagsAttr = "riscv-sfpu-lane-flags";

/// Add SFPCC as an operand to all instructions that depend on the lane flags or
/// could change them, if that matters in this function.
void addLaneFlagOperands(MachineFunction &MF);

/// Whether the constant that MI, a PseudoSFPLI, loads can also be loaded at any
/// other place where its register is live. Its use of SFPCC is marked as undef
/// if that is known in a function where the lane flags matter.
bool isLoadableAnywhere(const MachineInstr &MI);

/// Find the instructions before which all lanes are enabled.
void findAllLanesEnabled(Function &F, uint32_t InstrBufAddress,
                         SmallPtrSetImpl<const Instruction *> &Out);

/// Find the instructions before which lanes may be disabled.
void findMasked(Function &F, uint32_t InstrBufAddress,
                SmallPtrSetImpl<const Instruction *> &Out);

/// Find the instructions before which it isn't known that all lanes are
/// enabled. Unlike findAllLanesEnabled, this expects that they are where the
/// program uses operations for all lanes that access state.
void findNotEnabled(Function &F, uint32_t InstrBufAddress,
                    SmallPtrSetImpl<const Instruction *> &Out);

/// Whether I is an operation of the SFPU for all lanes or on masks that only
/// computes a value: it can be at any place, and more than once.
bool isMovableOp(const Instruction &I);

/// A recording for the replay buffer of which the instructions are pushed as
/// words, one directly after the other.
struct WordRecording {
  /// The last word that is known to be in the recording, or null if there is
  /// no recording or it begins with something else.
  Instruction *End = nullptr;
  /// Whether the recording certainly ends there.
  bool IsComplete = false;
};
/// Return the recording that Begin starts. Operations that can be anywhere
/// don't count, as they have no place among the words.
WordRecording getWordRecording(Instruction &Begin, uint32_t InstrBufAddress);

/// Move operations that can be anywhere out of recordings that only have words
/// otherwise. If they stayed there, they would be recorded.
bool moveOutOfRecordings(Function &F, uint32_t InstrBufAddress);

/// Find the instructions that could be in a recording for the replay buffer.
/// An operation for all lanes that accesses state isn't expected in one.
void findMaybeRecorded(Function &F, uint32_t InstrBufAddress,
                       SmallPtrSetImpl<const Instruction *> &Out);

/// Save the lane flags and enable all lanes around operations for all lanes
/// that are in such places, except those that access state. Return how many
/// elements the stack for flags can have at any operation for all lanes.
unsigned enableForAllLanes(Function &F, uint32_t InstrBufAddress);

/// Replace the intrinsics that read and write registers by name by values that
/// are fixed to these registers where that matters.
bool lowerNamedRegisters(Function &F, uint32_t InstrBufAddress);

/// Return the address of the Tensix instruction buffer. Storing an instruction
/// there has the same effect as executing it with .ttinsn.
SDValue getInstrBuf(const SDLoc &DL, SelectionDAG &DAG);

/// Whether the only use of N merges it into another value, soon after N in the
/// source. Selecting both as one instruction is only good then: it is where the
/// merge is, so the inputs of N have to be kept until there.
bool isMergedNearby(const SDNode *N);

/// Whether the first input of the pseudo-instruction Opcode is only the value
/// that disabled lanes keep.
bool hasPassthru(unsigned Opcode);

/// Whether the pseudo-instruction Opcode has an immediate that is only known at
/// run time. The core has to make the instruction and store it.
bool hasRunTimeImm(unsigned Opcode);

/// Lower an SFPU pseudo-instruction to its base instruction. An immediate that
/// is only known at run time is 0 there. Return false if MI isn't one.
bool lowerToMCInst(const MachineInstr &MI, MCInst &OutMI,
                   const TargetInstrInfo &TII);

/// Whether MI is one of PseudoSFPLREG_*, which are not real instructions.
bool isRegisterMarker(const MachineInstr &MI);

/// Check that the values described by PseudoSFPLREG_* are in their registers.
/// Report an error if the register allocator had to move one of them.
void checkRegisterMarkers(const MachineFunction &MF);

/// Copy all lanes of an SFPU register, whether they are enabled or not.
void copyPhysReg(MachineBasicBlock &MBB, MachineBasicBlock::iterator MBBI,
                 const DebugLoc &DL, Register DstReg, Register SrcReg,
                 bool KillSrc, const TargetInstrInfo &TII);

/// Expand PseudoSFPLI or PseudoSFPLI_MERGE to one or two instructions.
void expandLoadImm(MachineBasicBlock &MBB, MachineBasicBlock::iterator MBBI,
                   const TargetInstrInfo &TII);

/// Report that an SFPU register would have to be stored to the stack at I. Reg
/// is the operand of that store, or of the load.
void diagnoseSpill(MachineBasicBlock &MBB, MachineBasicBlock::iterator I,
                   Register Reg);

/// Prevent the scheduler before register allocation from making more SFPU
/// values live at the same time than there are registers.
std::unique_ptr<ScheduleDAGMutation> createOrderDAGMutation();

/// Prevent the scheduler after register allocation from moving SFPU
/// instructions past others that we don't know, like llvm.riscv.tt.push.
std::unique_ptr<ScheduleDAGMutation> createBarrierDAGMutation();

} // namespace RISCVSFPU
} // namespace llvm

#endif
