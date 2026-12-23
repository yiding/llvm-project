//===-- RISCVSFPUHazards.cpp - Keep dependent SFPU instructions apart -----===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Some instructions of Tenstorrent's vector unit (SFPU) write their result a
// cycle late. The hardware stalls the next instruction if it reads that result,
// but doesn't notice all reads. Some changes by sfpconfig also take effect too
// late for the next instruction. Then something else has to come between the
// two. This pass inserts an sfpnop where nothing does.
//
// It looks at the final instruction words, so it covers everything that is
// pushed to the coprocessor: selected instructions, constant words of
// llvm.riscv.tt.push, and .ttinsn in inline assembly. The rules for a word are
// in getBlackholeEffects. They are from "Instruction scheduling" in
// https://github.com/tenstorrent/tt-isa-documentation/tree/main/TensixTile/TensixCoprocessor
//
// What is between two SFPU instructions:
//  - RISC-V instructions are no gap, as the coprocessor has its own queue.
//  - Instructions for other units of the coprocessor don't count as one either.
//    They should take a cycle, but the documentation only promises that an
//    unrelated SFPU instruction or sfpnop is enough.
//
// Not everything is known. "The user's" below are all instructions that the
// compiler was told to push as they are, and all that it can't see:
//  - A word made at run time, inline assembly that isn't understood, an
//    expansion of mop or replay, and what a caller or callee pushed could be
//    any instruction. They are kept apart from instructions of the compiler if
//    the latter are at risk. If both sides are the user's, nothing is inserted.
//  - Nothing is ever inserted into a sequence that ttreplay records, as its
//    length is part of the program, or into inline assembly. The same is true
//    between two of the user's words if they could be in a recording that began
//    with an unknown word, or could depend on the timing of an sfploadmacro.
//    There is a warning instead if the words are known to conflict.
//
// A function thus only protects its own instructions: nothing holds at its end
// or at a call, and anything could have been pushed at its start or after a
// call. This costs nothing in practice, as SFPU values don't live across calls.
//
// Not handled: the instructions that an sfploadmacro schedules (except that the
// one right after an sfpconfig sees what this has changed), dependences
// between different units of the coprocessor, and software that turns off the
// automatic stalls.
//
//===----------------------------------------------------------------------===//

#include "RISCV.h"
#include "RISCVInstrInfo.h"
#include "RISCVSFPU.h"
#include "llvm/ADT/PostOrderIterator.h"
#include "llvm/ADT/Statistic.h"
#include "llvm/ADT/StringSwitch.h"
#include "llvm/Analysis/ValueTracking.h"
#include "llvm/CodeGen/MachineFunctionPass.h"
#include "llvm/CodeGen/MachineInstrBuilder.h"
#include "llvm/IR/DiagnosticInfo.h"
#include "llvm/IR/Operator.h"
#include "llvm/MC/MCCodeEmitter.h"
#include "llvm/MC/MCInst.h"
#include "llvm/MC/TargetRegistry.h"
#include "llvm/Support/Endian.h"

using namespace llvm;

#define DEBUG_TYPE "riscv-sfpu-hazards"

STATISTIC(NumNops, "Number of sfpnop inserted");
STATISTIC(NumSwapped, "Number of instructions with swapped inputs");

namespace {
// The upper eight bits of an instruction word.
enum TensixOpcode : uint8_t {
  OP_MOP = 0x01,
  OP_REPLAY = 0x04,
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
};

/// State of the SFPU, apart from its registers, that sfpconfig changes and that
/// the next instruction doesn't reliably see.
enum SFPUConfig : uint8_t {
  /// LaneConfig.DISABLE_BACKDOOR_LOAD.
  CFG_Backdoor = 1 << 0,
  /// LoadMacroConfig.InstructionTemplate.
  CFG_Template = 1 << 1,
  /// LoadMacroConfig.Sequence and LoadMacroConfig.Misc.
  CFG_Sequence = 1 << 2,
};

/// What matters about an SFPU instruction for its neighbours. Each set has a
/// bit for each of L0 to L7, as the others are never written late.
struct SFPUEffects {
  /// Registers that are read in the first cycle of the instruction, and those
  /// of them that the hardware knows about. The latter can also have registers
  /// that are not really read.
  uint8_t Reads = 0;
  uint8_t SeenReads = 0;
  /// Registers that are written in the second cycle, and those for which the
  /// hardware stalls the next instruction if it sees that they are read.
  uint8_t LateWrites = 0;
  uint8_t SeenWrites = 0;
  /// Sets of SFPUConfig that sfpconfig could change, and for which such a
  /// change must not be in the instruction before.
  uint8_t ConfigChanges = 0;
  uint8_t ConfigUses = 0;

  /// Whether there is an instruction that must not come right before this one.
  bool isAtRisk() const { return (Reads & ~SeenReads) || ConfigUses; }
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
} // namespace

/// The rules for Blackhole. Another architecture needs a function like this.
///
/// Reserved modifiers are treated like the hardware does according to the
/// documentation. An instruction with a VD of 12 or more isn't executed but
/// stored as a template, unless DISABLE_BACKDOOR_LOAD is set. As that isn't
/// known here, assume that it is executed.
static SFPUEffects getBlackholeEffects(TensixWord W) {
  constexpr uint8_t All = 0xff;
  auto Reg = [](unsigned R) -> uint8_t { return R < 8 ? 1u << R : 0; };

  const uint8_t Opcode = W.getOpcode();
  unsigned Mod = W.getField(0, 4), VD = W.getField(4, 4);
  const unsigned VC = W.getField(8, 4), VB = W.getField(12, 4),
                 VA = W.getField(16, 4);
  if (Opcode == OP_SFPLOAD || Opcode == OP_SFPLOADI || Opcode == OP_SFPSTORE ||
      Opcode == OP_SFPLUT) {
    VD = W.getField(20, 4);
    Mod = W.getField(16, 4);
  }

  SFPUEffects E;
  // The two stores to a template can happen in either order, even if they are
  // to different ones.
  if (VD >= 12 && Opcode != OP_SFPCONFIG && Opcode != OP_SFPLOADMACRO)
    E.ConfigUses = CFG_Backdoor | CFG_Template;
  auto Read = [&E](uint8_t Regs) {
    E.Reads |= Regs;
    E.SeenReads |= Regs;
  };
  auto ReadMissed = [&E](uint8_t Regs) { E.Reads |= Regs; };
  // The result of the MAD sub-unit. It goes to the register whose number is in
  // L7 if the modifier has bit 3 set.
  auto WriteLate = [&] {
    E.LateWrites = E.SeenWrites = Mod & 8 ? All : Reg(VD);
    // SFPMAD.md doesn't say whether the hardware sees this read of L7. It is
    // not in the list of those that are missed, but the page only describes how
    // the bit changes the registers that count as written.
    if (Mod & 8)
      ReadMissed(Reg(7));
  };

  switch (Opcode) {
  case OP_SFPMAD:
  case OP_SFPADD:
  case OP_SFPMUL:
  case OP_SFPMUL24:
    // With bit 2, VA is the register whose number is in L7.
    Read(Mod & 4 ? All : Reg(VA) | Reg(VB) | Reg(VC));
    WriteLate();
    break;
  case OP_SFPMULI:
  case OP_SFPADDI:
    Read(Reg(VD));
    WriteLate();
    break;
  case OP_SFPLUT:
    Read(Reg(0) | Reg(1) | Reg(2) | Reg(3));
    WriteLate();
    break;
  case OP_SFPLUTFP32: {
    // The hardware uses a second copy of bit 3 of the modifier for its stalls.
    // Some modes don't read L4 to L6, but count as if they did.
    const bool IsIndirect = Mod & 8, IsSeenIndirect = W.getField(16, 4) & 8;
    Read(All & ~Reg(7));
    if (IsIndirect)
      ReadMissed(Reg(7));
    if (IsSeenIndirect)
      E.SeenReads = All;
    E.LateWrites = IsIndirect ? All : Reg(VD);
    E.SeenWrites = IsSeenIndirect ? All : Reg(VD);
    break;
  }

  case OP_SFPLOAD:
    // These modes write half of the register, and need the old value for the
    // other half.
    if (Mod == 14 || Mod == 15)
      ReadMissed(Reg(VD));
    break;
  case OP_SFPLOADMACRO:
    E.ConfigUses = CFG_Template | CFG_Sequence;
    // Its lowest address bit is bit 2 of VD, and address counters can flip it.
    Mod = W.getField(16, 4);
    if (Mod == 14 || Mod == 15)
      ReadMissed(Reg(W.getField(20, 2)) | Reg(W.getField(20, 2) + 4));
    break;
  case OP_SFPLOADI:
    if (Mod == 8 || (Mod & 10) == 10)
      ReadMissed(Reg(VD));
    break;

  case OP_SFPAND:
  case OP_SFPOR:
    // Bit 0 selects VB instead of VD, but the hardware always checks VD.
    if (Mod & 1) {
      ReadMissed(Reg(VB));
      E.SeenReads |= Reg(VD);
    } else {
      Read(Reg(VD));
    }
    Read(Reg(VC));
    break;
  case OP_SFPARECIP:
    // The same for a reciprocal that depends on the sign of VB.
    if (Mod == 1) {
      ReadMissed(Reg(VB));
      E.SeenReads |= Reg(VD);
    }
    Read(Reg(VC));
    break;
  case OP_SFPIADD:
    if (!(Mod & 1))
      ReadMissed(Reg(VD));
    Read(Reg(VC));
    break;
  case OP_SFPSHFT:
    // Bit 0 selects an immediate shift amount, and then bit 2 VC as the value.
    if ((Mod & 5) != 5)
      ReadMissed(Reg(VD));
    if ((Mod & 5) != 1)
      Read(Reg(VC));
    break;
  case OP_SFPSETEXP:
  case OP_SFPSETMAN:
  case OP_SFPSETSGN:
    // Bit 0 selects an immediate instead of VD. The hardware has it backwards.
    if (Mod & 1)
      E.SeenReads |= Reg(VD);
    else
      ReadMissed(Reg(VD));
    Read(Reg(VC));
    break;
  case OP_SFPCONFIG:
    // Bit 0 selects an immediate instead of L0, but is ignored for the
    // instruction templates 0 to 3.
    if (VD < 4 || !(Mod & 1))
      ReadMissed(Reg(0));
    if (VD < 4) {
      E.ConfigChanges = CFG_Template;
    } else if (VD < 8) {
      E.ConfigChanges = CFG_Sequence;
    } else if (VD == 8 || VD == 15) {
      // Misc has 12 bits, and bit 1 of LaneConfig is DISABLE_BACKDOOR_LOAD. OR
      // and XOR keep the bits where the value is zero, AND those where it is
      // one.
      const unsigned Mask = VD == 8 ? 0xfff : 1 << 1;
      const unsigned Value = W.getField(8, 16), Operation = Mod & 6;
      const bool IsKept = (Mod & 1) && W.IsImmKnown && Operation != 0 &&
                          (Value & Mask) == (Operation == 4 ? Mask : 0);
      if (!IsKept)
        E.ConfigChanges = VD == 8 ? CFG_Sequence : CFG_Backdoor;
    }
    break;
  case OP_SFPSWAP:
    // The comparison is in the first cycle, but the hardware only knows about
    // the reads in the second one. A plain swap has only those.
    if (Mod != 0)
      ReadMissed(Reg(VC) | Reg(VD));
    else
      Read(Reg(VC) | Reg(VD));
    break;
  case OP_SFPSHFT2:
    switch (Mod) {
    case 0:
      Read(Reg(1) | Reg(2) | Reg(3));
      break;
    case 1:
      Read(Reg(0) | Reg(1) | Reg(2) | Reg(3));
      break;
    case 2:
      ReadMissed(Reg(1) | Reg(2) | Reg(3) | Reg(VC));
      break;
    case 3:
    case 4:
      ReadMissed(Reg(VC));
      break;
    default:
      // Shifts of the bits in VB, but the hardware checks VD.
      ReadMissed(Mod == 6 && !W.IsImmKnown ? All : Reg(VB));
      E.SeenReads |= Reg(VD);
      if (Mod != 6)
        Read(Reg(VC));
      break;
    }
    break;

  // There are no known problems with the reads of all others.
  case OP_SFPSTORE:
    Read(Reg(VD));
    break;
  case OP_SFPXOR:
  case OP_SFPLE:
  case OP_SFPGT:
    Read(Reg(VC) | Reg(VD));
    break;
  case OP_SFPSTOCHRND:
    // Bit 3 selects an immediate instead of VB.
    Read(Mod & 8 ? Reg(VC) : Reg(VB) | Reg(VC));
    break;
  case OP_SFPTRANSP:
    Read(All);
    break;
  case OP_SFPDIVP2:
  case OP_SFPEXEXP:
  case OP_SFPEXMAN:
  case OP_SFPSETCC:
  case OP_SFPMOV:
  case OP_SFPABS:
  case OP_SFPNOT:
  case OP_SFPLZ:
  case OP_SFPCAST:
    Read(Reg(VC));
    break;
  case OP_SFPPUSHC:
  case OP_SFPPOPC:
  case OP_SFPENCC:
  case OP_SFPCOMPC:
  case OP_SFPNOP:
    break;
  default:
    llvm_unreachable("Not an SFPU instruction of Blackhole");
  }
  return E;
}

namespace {
/// Something that is pushed to the coprocessor.
struct Push {
  /// The word, or nothing if it could be any instruction.
  std::optional<TensixWord> Word;
  /// It could be any number of unknown instructions, even none.
  bool IsSequence = false;
  /// Not chosen by the compiler, see above.
  bool IsUsers = false;
};

/// An instruction that the next one could have to be kept apart from. Several
/// are possible if there are several paths to that one.
struct Previous {
  uint8_t LateWrites = 0;
  uint8_t SeenWrites = 0;
  uint8_t ConfigChanges = 0;
  /// It could be any instruction. This is always the user's.
  bool IsUnknown = false;
  bool IsUsers = false;
  /// There was an instruction for another unit in between.
  bool IsOtherBetween = false;

  bool operator==(const Previous &O) const {
    return LateWrites == O.LateWrites && SeenWrites == O.SeenWrites &&
           ConfigChanges == O.ConfigChanges && IsUnknown == O.IsUnknown &&
           IsUsers == O.IsUsers && IsOtherBetween == O.IsOtherBetween;
  }
};

/// All that could have come before, without duplicates.
class PreviousSet {
  SmallVector<Previous, 2> Elements;

public:
  auto begin() const { return Elements.begin(); }
  auto end() const { return Elements.end(); }
  bool empty() const { return Elements.empty(); }
  void clear() { Elements.clear(); }
  bool insert(const Previous &P) {
    if (is_contained(Elements, P))
      return false;
    Elements.push_back(P);
    return true;
  }
  bool insert(const PreviousSet &Set) {
    bool Changed = false;
    for (const Previous &P : Set)
      Changed |= insert(P);
    return Changed;
  }
  void insertUnknown() {
    Previous P;
    P.IsUnknown = P.IsUsers = true;
    insert(P);
  }
  void setOtherBetween() {
    PreviousSet New;
    for (Previous P : Elements) {
      P.IsOtherBetween = true;
      New.insert(P);
    }
    *this = std::move(New);
  }
};

/// What has to be done about an instruction.
enum class Action {
  None,
  Insert, ///< Insert an sfpnop before it.
  Warn,   ///< An sfpnop is needed, but it would change what the user wrote.
};

/// The state between two instructions.
struct State {
  PreviousSet Prev;

  /// How many of the next instructions are recorded by a ttreplay. The two
  /// numbers differ if that isn't known.
  unsigned MinRecorded = 0;
  unsigned MaxRecorded = 0;
  /// If they are recorded without being executed, what was executed last.
  PreviousSet BeforeRecording;
  /// How many of the next SFPU instructions can coincide with one that an
  /// sfploadmacro of the user has scheduled.
  unsigned NumInMacro = 0;

  static constexpr unsigned MaxReplay = 64;
  static constexpr unsigned MaxMacroDelay = 8;

  /// Add what is possible on another path. Return whether anything changed.
  bool merge(const State &O) {
    bool Changed = O.MinRecorded < MinRecorded || O.MaxRecorded > MaxRecorded ||
                   O.NumInMacro > NumInMacro;
    MinRecorded = std::min(MinRecorded, O.MinRecorded);
    MaxRecorded = std::max(MaxRecorded, O.MaxRecorded);
    NumInMacro = std::max(NumInMacro, O.NumInMacro);
    Changed |= Prev.insert(O.Prev);
    if (MinRecorded > 0)
      return BeforeRecording.insert(O.BeforeRecording) || Changed;
    Changed |= Prev.insert(O.BeforeRecording);
    forgetRecording();
    return Changed;
  }

  Action getAction(const Push &P, bool CanInsertBefore) const;
  void advance(const Push &P);
  /// Something unknown happens that isn't pushed by this function.
  void advanceCall();

private:
  void countRecorded();
  void forgetRecording();
};

class RISCVSFPUHazards {
  MachineFunction *MF = nullptr;
  const RISCVSubtarget *STI = nullptr;
  const RISCVInstrInfo *TII = nullptr;
  std::unique_ptr<MCCodeEmitter> Emitter;

  std::optional<TensixWord> getWord(const MachineInstr &MI) const;
  void getInlineAsm(const MachineInstr &MI, SmallVectorImpl<Push> &Out) const;
  bool isStoreToCoprocessor(const MachineInstr &MI) const;
  void getPushes(const MachineInstr &MI, SmallVectorImpl<Push> &Out) const;
  bool swapInputs(MachineInstr &MI, const State &S) const;
  bool runOnBlock(MachineBasicBlock &MBB, State &S, bool Rewrite) const;

public:
  bool run(MachineFunction &MF);
};

class RISCVSFPUHazardsLegacy : public MachineFunctionPass {
public:
  static char ID;

  RISCVSFPUHazardsLegacy() : MachineFunctionPass(ID) {}

  // This is needed for correct code, so don't skip it.
  bool runOnMachineFunction(MachineFunction &MF) override {
    return RISCVSFPUHazards().run(MF);
  }

  void getAnalysisUsage(AnalysisUsage &AU) const override {
    AU.setPreservesCFG();
    MachineFunctionPass::getAnalysisUsage(AU);
  }

  MachineFunctionProperties getRequiredProperties() const override {
    return MachineFunctionProperties().setNoVRegs();
  }

  StringRef getPassName() const override { return "RISC-V SFPU Hazards"; }
};
} // namespace

char RISCVSFPUHazardsLegacy::ID = 0;

INITIALIZE_PASS(RISCVSFPUHazardsLegacy, DEBUG_TYPE, "RISC-V SFPU Hazards",
                false, false)

FunctionPass *llvm::createRISCVSFPUHazardsLegacyPass() {
  return new RISCVSFPUHazardsLegacy();
}

PreservedAnalyses RISCVSFPUHazardsPass::run(MachineFunction &MF,
                                            MachineFunctionAnalysisManager &) {
  if (!RISCVSFPUHazards().run(MF))
    return PreservedAnalyses::all();
  return getMachineFunctionPassPreservedAnalyses().preserveSet<CFGAnalyses>();
}

/// Whether two known instructions need something in between.
static bool isHazard(const Previous &P, const SFPUEffects &E) {
  // If the hardware stalls for one register, all others are ready too.
  const bool IsStalled = P.SeenWrites & E.SeenReads;
  return ((P.LateWrites & E.Reads) && !IsStalled) ||
         (P.ConfigChanges & E.ConfigUses);
}

Action State::getAction(const Push &P, bool CanInsertBefore) const {
  const bool IsKnown = P.Word && !P.Word->isExpanded();
  if (IsKnown && !P.Word->isSFPU())
    return Action::None;
  const SFPUEffects E = IsKnown ? getBlackholeEffects(*P.Word) : SFPUEffects();

  Action Result = Action::None;
  for (const Previous &Before : Prev) {
    const bool BothUsers = Before.IsUsers && P.IsUsers;
    if (Before.IsUnknown || !IsKnown) {
      if (BothUsers || (Before.IsUnknown && !E.isAtRisk()))
        continue;
      if (MinRecorded == 0 && CanInsertBefore)
        return Action::Insert;
      continue;
    }
    if (!isHazard(Before, E))
      continue;
    const bool ChangesMeaning =
        MinRecorded > 0 || (BothUsers && (MaxRecorded > 0 || NumInMacro > 0)) ||
        !CanInsertBefore;
    if (!ChangesMeaning)
      return Action::Insert;
    // The other instruction should be a gap, so this isn't worth a warning.
    if (!Before.IsOtherBetween)
      Result = Action::Warn;
  }
  return Result;
}

/// It isn't known anymore whether the next instruction is recorded.
void State::forgetRecording() {
  MinRecorded = 0;
  Prev.insert(BeforeRecording);
  BeforeRecording.clear();
}

/// An instruction was pushed. If it is recorded, there is one less to record.
void State::countRecorded() {
  if (MaxRecorded == 0)
    return;
  --MaxRecorded;
  if (MinRecorded == 0 || --MinRecorded != 0)
    return;
  // What was recorded without being executed is not what was executed last.
  if (MaxRecorded == 0 && !BeforeRecording.empty())
    Prev.clear();
  forgetRecording();
}

void State::advance(const Push &P) {
  if (!P.Word) {
    // It could also not be for the SFPU, so keep what was before.
    Prev.setOtherBetween();
    Prev.insertUnknown();
    if (P.IsSequence)
      forgetRecording();
    else
      countRecorded();
    MaxRecorded = MaxReplay;
    return;
  }

  const TensixWord W = *P.Word;
  if (W.isSFPU()) {
    if (NumInMacro > 0)
      --NumInMacro;
    if (W.getOpcode() == OP_SFPLOADMACRO)
      NumInMacro = MaxMacroDelay;
    const SFPUEffects E = getBlackholeEffects(W);
    Prev.clear();
    if (W.getOpcode() == OP_SFPLOADMACRO)
      Prev.insertUnknown();
    else if (E.LateWrites || E.ConfigChanges)
      Prev.insert({E.LateWrites, E.SeenWrites, E.ConfigChanges,
                   /*IsUnknown=*/false, P.IsUsers, /*IsOtherBetween=*/false});
    countRecorded();
    return;
  }

  const bool IsReplay = W.getOpcode() == OP_REPLAY && MinRecorded == 0;
  const bool IsLoad = W.Bits & 1, IsExec = W.Bits & 2;
  if (IsReplay && IsLoad) {
    // Begin a recording. The ttreplay itself isn't passed on, so it isn't even
    // an instruction for another unit.
    const unsigned Count = W.getField(4, 6);
    MinRecorded = MaxRecorded = Count ? Count : MaxReplay;
    if (!IsExec) {
      BeforeRecording = Prev;
      // Always have an element, so that countRecorded sees what to do.
      BeforeRecording.insert(Previous());
      Prev.clear();
      Prev.insertUnknown();
    }
    return;
  }

  Prev.setOtherBetween();
  if (W.getOpcode() == OP_MOP) {
    // This expands to unknown instructions, which can also be recorded.
    Prev.insertUnknown();
    forgetRecording();
    if (MaxRecorded > 0)
      --MaxRecorded;
    return;
  }
  countRecorded();
  if (IsReplay)
    Prev.insertUnknown();
}

void State::advanceCall() {
  Prev.clear();
  Prev.insertUnknown();
  // The callee could have pushed some of what is recorded. Assume that it
  // doesn't begin a recording that it doesn't end.
  forgetRecording();
}

/// Encode an SFPU instruction or pseudo-instruction, with all registers. Return
/// nothing if MI is something else.
std::optional<TensixWord>
RISCVSFPUHazards::getWord(const MachineInstr &MI) const {
  MCInst Inst;
  if (RISCVSFPU::isBaseInstr(MI.getOpcode())) {
    Inst.setOpcode(MI.getOpcode());
    for (const MachineOperand &MO : MI.explicit_operands())
      Inst.addOperand(MO.isReg() ? MCOperand::createReg(MO.getReg())
                                 : MCOperand::createImm(MO.getImm()));
  } else if (!RISCVSFPU::lowerToMCInst(MI, Inst, *TII)) {
    return std::nullopt;
  }

  TensixWord Word;
  const MCInstrDesc &Desc = TII->get(Inst.getOpcode());
  if (Inst.getNumOperands() != Desc.getNumOperands())
    reportFatalInternalError("SFPU hazards: a pseudo-instruction doesn't have "
                             "the operands of its base instruction");
  // An immediate that is only known at run time is in a register of the core.
  Word.IsImmKnown = none_of(MI.explicit_operands(), [](const auto &MO) {
    return MO.isReg() && RISCV::GPRRegClass.contains(MO.getReg());
  });
  for (const auto &[MO, Info] : zip_equal(Inst, Desc.operands()))
    if (Info.OperandType != MCOI::OPERAND_REGISTER && MO.isReg())
      MO = MCOperand::createImm(0);

  SmallVector<char, 4> Bytes;
  SmallVector<MCFixup, 1> Fixups;
  Emitter->encodeInstruction(Inst, Bytes, Fixups, *STI);
  assert(Bytes.size() == 4 && Fixups.empty() && "Not an SFPU instruction");
  // See TT_TTINSN.
  Word.Bits = llvm::rotr(support::endian::read32le(Bytes.data()), 2);
  return Word;
}

/// Find out what the inline assembly MI pushes. This understands .ttinsn with a
/// number or a constant operand, and common instructions that push nothing.
void RISCVSFPUHazards::getInlineAsm(const MachineInstr &MI,
                                    SmallVectorImpl<Push> &Out) const {
  const size_t OldSize = Out.size();
  auto GiveUp = [&] {
    Out.truncate(OldSize);
    Out.push_back({std::nullopt, /*IsSequence=*/true, /*IsUsers=*/true});
  };

  // Return the value of the constant operand Index.
  auto GetOperand = [&](unsigned Index) -> std::optional<int64_t> {
    for (unsigned I = InlineAsm::MIOp_FirstOperand, E = MI.getNumOperands();
         I < E && MI.getOperand(I).isImm(); --Index) {
      const InlineAsm::Flag Flag(MI.getOperand(I).getImm());
      if (Index == 0) {
        if (Flag.isImmKind() && MI.getOperand(I + 1).isImm())
          return MI.getOperand(I + 1).getImm();
        break;
      }
      I += 1 + Flag.getNumOperandRegisters();
    }
    return std::nullopt;
  };

  StringRef Rest = MI.getOperand(InlineAsm::MIOp_AsmString).getSymbolName();
  while (!Rest.empty()) {
    StringRef Line;
    std::tie(Line, Rest) = Rest.split('\n');
    Line = Line.split('#').first;
    while (!Line.empty()) {
      StringRef Statement;
      std::tie(Statement, Line) = Line.split(';');
      Statement = Statement.trim();
      if (Statement.empty())
        continue;
      auto [Mnemonic, Argument] = Statement.split(' ');
      Mnemonic = Mnemonic.split('\t').first;
      Argument = Statement.drop_front(Mnemonic.size()).trim();

      if (Mnemonic == "sfpnop" && Argument.empty()) {
        Out.push_back({TensixWord{uint32_t(OP_SFPNOP) << 24}, false, true});
        continue;
      }
      if (Mnemonic == ".ttinsn") {
        std::optional<int64_t> Value;
        int64_t Number;
        if (!Argument.getAsInteger(0, Number)) {
          Value = Number;
        } else if (Argument.consume_front("$")) {
          // Also accept ${0:c}, where the modifier has no effect on a constant.
          if (Argument.consume_front("{") && Argument.consume_back("}"))
            Argument = Argument.split(':').first;
          unsigned Index;
          if (!Argument.getAsInteger(10, Index))
            Value = GetOperand(Index);
        }
        if (!Value)
          return GiveUp();
        Out.push_back({TensixWord{static_cast<uint32_t>(*Value)}, false, true});
        continue;
      }
      if (Mnemonic.starts_with("csr") || Mnemonic.starts_with("fence"))
        continue;
      const bool PushesNothing =
          StringSwitch<bool>(Mnemonic)
              .Cases({"nop", "li", "lui", "la", "mv", "ebreak"}, true)
              .Cases({"add", "addi", "sub", "and", "andi"}, true)
              .Cases({"or", "ori", "xor", "xori", "not", "neg"}, true)
              .Cases({"sll", "slli", "srl", "srli", "sra", "srai"}, true)
              .Cases({"lw", "lh", "lhu", "lb", "lbu"}, true)
              .Default(false);
      if (!PushesNothing)
        return GiveUp();
    }
  }
}

/// Whether MI stores a word that isn't known to the instruction buffer.
bool RISCVSFPUHazards::isStoreToCoprocessor(const MachineInstr &MI) const {
  if (!MI.mayStore() || MI.isCall() || MI.isInlineAsm())
    return false;
  // Every store that is made from IR has a memory operand, so this was made by
  // something that expands a pseudo-instruction.
  if (MI.getOpcode() == RISCV::SW && MI.memoperands_empty())
    return true;
  return any_of(MI.memoperands(), [&](const MachineMemOperand *MMO) {
    if (MMO->getFlags() & MOTensixPush)
      return true;
    if (!MMO->isVolatile() || !MMO->getValue())
      return false;
    // C++ code can also use the address of the buffer directly.
    const Value *Base = getUnderlyingObject(MMO->getValue());
    if (const auto *Op = dyn_cast<Operator>(Base);
        Op && Op->getOpcode() == Instruction::IntToPtr)
      if (const auto *Address = dyn_cast<ConstantInt>(Op->getOperand(0)))
        return Address->getZExtValue() == STI->getTensixInstrBufAddress();
    return isa<GlobalVariable>(Base) && Base->getName() == "__instrn_buffer";
  });
}

/// Append what MI pushes to the coprocessor to Out.
void RISCVSFPUHazards::getPushes(const MachineInstr &MI,
                                 SmallVectorImpl<Push> &Out) const {
  if (MI.isInlineAsm())
    return getInlineAsm(MI, Out);
  if (MI.isMetaInstruction())
    return;
  if (MI.getOpcode() == RISCV::TT_TTINSN) {
    const auto Bits = static_cast<uint32_t>(MI.getOperand(0).getImm());
    Out.push_back({TensixWord{Bits}, /*IsSequence=*/false, /*IsUsers=*/true});
    return;
  }
  if (std::optional<TensixWord> Word = getWord(MI)) {
    Out.push_back({Word});
    return;
  }
  if (isStoreToCoprocessor(MI)) {
    Out.push_back({std::nullopt, /*IsSequence=*/false, /*IsUsers=*/true});
    return;
  }
  // Don't silently ignore an instruction that this pass should know about.
  for (const MachineOperand &MO : MI.explicit_operands())
    if (MO.isReg() && RISCV::SFPRAnyRegClass.contains(MO.getReg()))
      reportFatalInternalError(
          Twine("SFPU hazards: no base instruction is known for ") +
          TII->getName(MI.getOpcode()));
}

/// The hardware misses a read of VB in sfpand and sfpor, but not one of VC. So
/// swapping the inputs of MI can be enough to make it stall by itself.
bool RISCVSFPUHazards::swapInputs(MachineInstr &MI, const State &S) const {
  unsigned Opcode = MI.getOpcode();
  if (!RISCVSFPU::isBaseInstr(Opcode))
    Opcode = RISCVSFPU::getBaseInstr(Opcode);
  if (Opcode != RISCV::SFPAND && Opcode != RISCV::SFPOR)
    return false;
  // The operands end with VB, VC and the modifier.
  const unsigned Num = MI.getNumExplicitOperands();
  MachineOperand &VB = MI.getOperand(Num - 3), &VC = MI.getOperand(Num - 2);
  if (!(MI.getOperand(Num - 1).getImm() & 1))
    return false;

  auto Swap = [&] {
    const Register Reg = VB.getReg();
    const bool IsKill = VB.isKill(), IsUndef = VB.isUndef();
    VB.setReg(VC.getReg());
    VB.setIsKill(VC.isKill());
    VB.setIsUndef(VC.isUndef());
    VC.setReg(Reg);
    VC.setIsKill(IsKill);
    VC.setIsUndef(IsUndef);
  };
  Swap();
  if (S.getAction({getWord(MI)}, /*CanInsertBefore=*/true) == Action::None)
    return true;
  Swap();
  return false;
}

/// Update S from the start to the end of MBB. Change instructions if Rewrite is
/// set. The state at the end doesn't depend on that.
bool RISCVSFPUHazards::runOnBlock(MachineBasicBlock &MBB, State &S,
                                  bool Rewrite) const {
  bool Changed = false;
  SmallVector<Push, 4> Pushes;
  for (MachineInstr &MI : MBB.instrs()) {
    Pushes.clear();
    getPushes(MI, Pushes);
    for (const auto &[I, P] : enumerate(Pushes)) {
      const bool IsFirst = I == 0;
      const Action Todo = S.getAction(P, /*CanInsertBefore=*/IsFirst);
      if (Todo == Action::Insert) {
        // What was before doesn't matter anymore, even if P is unknown.
        if (Rewrite) {
          if (!P.IsUsers && swapInputs(MI, S)) {
            ++NumSwapped;
          } else {
            BuildMI(MBB, MI.getIterator(), MI.getDebugLoc(),
                    TII->get(RISCV::SFPNOP));
            ++NumNops;
          }
          Changed = true;
        }
        S.Prev.clear();
      } else if (Todo == Action::Warn && Rewrite) {
        const Function &F = MF->getFunction();
        F.getContext().diagnose(DiagnosticInfoUnsupported(
            F,
            "this SFPU instruction comes too early after the previous one, so "
            "its effect is unpredictable. An sfpnop is needed between them, "
            "but can't be inserted here",
            MI.getDebugLoc(), DS_Warning));
      }
      S.advance(P);
    }
    if (MI.isCall() && !MI.isReturn())
      S.advanceCall();
  }
  return Changed;
}

bool RISCVSFPUHazards::run(MachineFunction &Fn) {
  MF = &Fn;
  STI = &Fn.getSubtarget<RISCVSubtarget>();
  if (!STI->hasVendorXTTTensixBH())
    return false;
  TII = STI->getInstrInfo();
  Emitter.reset(
      Fn.getTarget().getTarget().createMCCodeEmitter(*TII, Fn.getContext()));

  // Find what can come before each block, on all paths to it.
  State Entry;
  Entry.Prev.insertUnknown();
  DenseMap<const MachineBasicBlock *, State> In;
  In[&Fn.front()] = Entry;
  ReversePostOrderTraversal<MachineFunction *> RPOT(&Fn);
  bool IsNew;
  do {
    IsNew = false;
    for (MachineBasicBlock *MBB : RPOT) {
      State S = In.at(MBB);
      runOnBlock(*MBB, S, /*Rewrite=*/false);
      for (const MachineBasicBlock *Succ : MBB->successors()) {
        auto [It, Inserted] = In.try_emplace(Succ, S);
        IsNew |= Inserted || It->second.merge(S);
      }
    }
  } while (IsNew);

  bool Changed = false;
  for (MachineBasicBlock &MBB : Fn) {
    auto It = In.find(&MBB);
    State S = It == In.end() ? Entry : It->second;
    Changed |= runOnBlock(MBB, S, /*Rewrite=*/true);
  }
  return Changed;
}
