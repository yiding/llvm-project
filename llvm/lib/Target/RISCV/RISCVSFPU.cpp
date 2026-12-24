//===-- RISCVSFPU.cpp - Tensix SFPU code generation -----------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "RISCVSFPU.h"
#include "RISCV.h"
#include "RISCVInstrInfo.h"
#include "llvm/ADT/APFloat.h"
#include "llvm/ADT/DepthFirstIterator.h"
#include "llvm/ADT/PostOrderIterator.h"
#include "llvm/ADT/SmallSet.h"
#include "llvm/ADT/StringSwitch.h"
#include "llvm/Analysis/ValueTracking.h"
#include "llvm/CodeGen/MachineFunctionPass.h"
#include "llvm/CodeGen/MachineInstrBuilder.h"
#include "llvm/CodeGen/MachineScheduler.h"
#include "llvm/IR/DiagnosticInfo.h"
#include "llvm/IR/IntrinsicsRISCV.h"
#include "llvm/IR/Operator.h"
#include "llvm/IR/PatternMatch.h"
#include "llvm/MC/MCCodeEmitter.h"
#include "llvm/MC/MCInst.h"
#include "llvm/MC/TargetRegistry.h"
#include "llvm/Support/Endian.h"

using namespace llvm;
using namespace llvm::RISCVSFPU;

namespace {
struct SFPUPseudoInfo {
  uint16_t Pseudo;
  uint16_t BaseInstr;
  bool HasPassthru;
};

struct SFPUBaseInstr {
  uint16_t Instr;
};

using namespace RISCV;
#define GET_SFPUPseudosTable_DECL
#define GET_SFPUPseudosTable_IMPL
#define GET_SFPUBaseInstrsTable_DECL
#define GET_SFPUBaseInstrsTable_IMPL
#include "RISCVGenSearchableTables.inc"

// Modifiers of sfploadi.
enum : unsigned {
  LoadFloatB = 0, // High half of a float, like bfloat.
  LoadFloatA = 1, // Half-precision float.
  LoadUShort = 2, // Zero-extended.
  LoadShort = 4,  // Sign-extended.
  LoadUpper = 8,  // Only the high half of the register.
  LoadLower = 10, // Only the low half of the register.
};
// The modifier of sfpmov that also copies the lanes that aren't enabled.
constexpr unsigned MovAllLanes = 2;
} // namespace

namespace llvm::RISCVSFPU {
#define GET_SFPUCCIntrinsicsTable_IMPL
#include "RISCVGenSearchableTables.inc"
} // namespace llvm::RISCVSFPU

bool RISCVSFPU::isSFPURegClass(const TargetRegisterClass *RC) {
  return RISCV::SFPRAnyRegClass.hasSubClassEq(RC);
}

unsigned RISCVSFPU::getBaseInstr(unsigned Opcode) {
  const SFPUPseudoInfo *Info = getSFPUPseudoInfo(Opcode);
  return Info ? Info->BaseInstr : 0;
}

bool RISCVSFPU::isBaseInstr(unsigned Opcode) {
  return getSFPUBaseInstr(Opcode);
}

std::string RISCVSFPU::getInlinedAt(const DebugLoc &DL) {
  std::string Result;
  for (const DILocation *Loc = DL ? DL->getInlinedAt() : nullptr; Loc;
       Loc = Loc->getInlinedAt())
    Result += (Twine(Result.empty() ? " (inlined at " : ", ") +
               Loc->getFilename() + ":" + Twine(Loc->getLine()))
                  .str();
  return Result.empty() ? Result : Result + ")";
}

Register RISCVSFPU::getConstantReg(uint32_t Value) {
  switch (Value) {
  default:
    return Register();
  case 0x3f56594b: // 0.8373
    return RISCV::LReg8;
  case 0:
    return RISCV::LReg9;
  case 0x3f800000: // 1.0
    return RISCV::LReg10;
  case 0xbf800000: // -1.0
    return RISCV::LReg11;
  }
}

bool RISCVSFPU::hasPassthru(unsigned Opcode) {
  const SFPUPseudoInfo *Info = getSFPUPseudoInfo(Opcode);
  return Info && Info->HasPassthru;
}

bool RISCVSFPU::hasRunTimeImm(unsigned Opcode) {
  return getBaseInstr(Opcode) && getNamedOperandIdx(Opcode, OpName::buf) != -1;
}

bool RISCVSFPU::lowerToMCInst(const MachineInstr &MI, MCInst &OutMI,
                              const TargetInstrInfo &TII) {
  unsigned Opcode = MI.getOpcode();
  unsigned BaseInstr = getBaseInstr(Opcode);
  if (!BaseInstr)
    return false;

  // Both have the same operands, by name. What only the pseudo-instruction has
  // is not encoded.
  const MCInstrDesc &Desc = TII.get(BaseInstr);
  OutMI.setOpcode(BaseInstr);
  for (unsigned I = 0, E = Desc.getNumOperands(); I != E; ++I)
    OutMI.addOperand(MCOperand());
  for (OpName Name :
       {OpName::vd, OpName::vd_in, OpName::vc, OpName::vc_in, OpName::va,
        OpName::vb, OpName::imm, OpName::mod, OpName::rnd, OpName::addr,
        OpName::addrmode, OpName::dest}) {
    int BaseIdx = getNamedOperandIdx(BaseInstr, Name);
    if (BaseIdx == -1)
      continue;
    OpName From = Name;
    // This is tied to an output but not read, and thus not an operand of all
    // pseudo-instructions.
    if (Name == OpName::vd_in)
      From = OpName::vd;
    // The immediates of all pseudo-instructions have the same name.
    if (Name == OpName::addr)
      From = OpName::imm;

    int Idx = getNamedOperandIdx(Opcode, From);
    const MachineOperand *MO = Idx == -1 ? nullptr : &MI.getOperand(Idx);
    MCOperand &Out = OutMI.getOperand(BaseIdx);
    if (Desc.operands()[BaseIdx].RegClass != -1) {
      // The number of something else can also be encoded as a register. L0 is
      // for fields without effect.
      if (MO && MO->isReg())
        Out = MCOperand::createReg(MO->getReg());
      else
        Out = MCOperand::createReg(RISCV::LReg0 + (MO ? MO->getImm() : 0));
    } else {
      Out = MCOperand::createImm(MO && MO->isImm() ? MO->getImm() : 0);
    }
  }
  return true;
}

void RISCVSFPU::copyPhysReg(MachineBasicBlock &MBB,
                            MachineBasicBlock::iterator MBBI,
                            const DebugLoc &DL, Register DstReg,
                            Register SrcReg, bool KillSrc,
                            const TargetInstrInfo &TII) {
  BuildMI(MBB, MBBI, DL, TII.get(RISCV::PseudoSFPMOV), DstReg)
      .addReg(RISCV::NoRegister)
      .addReg(SrcReg, getKillRegState(KillSrc))
      .addImm(MovAllLanes);
}

/// If a single sfploadi can produce Value, return true and its operands.
static bool getSingleLoadImm(uint32_t Value, unsigned &Imm, unsigned &Mod) {
  if (isUInt<16>(Value)) {
    Imm = Value;
    Mod = LoadUShort;
    return true;
  }
  if (isInt<16>(static_cast<int32_t>(Value))) {
    Imm = Value & 0xffff;
    Mod = LoadShort;
    return true;
  }
  if ((Value & 0xffff) == 0) {
    Imm = Value >> 16;
    Mod = LoadFloatB;
    return true;
  }
  // Only normal numbers. Others are not converted as IEEE 754 says.
  APFloat F(APFloat::IEEEsingle(), APInt(32, Value));
  bool LosesInfo;
  if (F.isNormal() &&
      F.convert(APFloat::IEEEhalf(), APFloat::rmNearestTiesToEven,
                &LosesInfo) == APFloat::opOK &&
      !LosesInfo && F.isNormal()) {
    Imm = F.bitcastToAPInt().getZExtValue();
    Mod = LoadFloatA;
    return true;
  }
  return false;
}

bool RISCVSFPU::getLoadImmValue(unsigned Mod, uint16_t Imm, uint32_t &Value) {
  switch (Mod) {
  default:
    return false;
  case LoadFloatB:
    Value = static_cast<uint32_t>(Imm) << 16;
    return true;
  case LoadFloatA: {
    // As above. Zero is the same too.
    APFloat F(APFloat::IEEEhalf(), APInt(16, Imm));
    if (!F.isNormal() && !F.isZero())
      return false;
    bool LosesInfo;
    F.convert(APFloat::IEEEsingle(), APFloat::rmNearestTiesToEven, &LosesInfo);
    Value = F.bitcastToAPInt().getZExtValue();
    return true;
  }
  case LoadUShort:
    Value = Imm;
    return true;
  case LoadShort:
    Value = SignExtend32<16>(Imm);
    return true;
  }
}

/// Return the operand of MI for the lane flags that it reads, or null.
static const MachineOperand *getLaneFlagUse(const MachineInstr &MI) {
  for (const MachineOperand &MO : MI.implicit_operands())
    if (MO.isReg() && MO.isUse() && MO.getReg() == RISCV::SFPCC)
      return &MO;
  return nullptr;
}

bool RISCVSFPU::isLoadableAnywhere(const MachineInstr &MI) {
  const MachineOperand *MO = getLaneFlagUse(MI);
  return !MO || MO->isUndef();
}

void RISCVSFPU::expandLoadImm(MachineBasicBlock &MBB,
                              MachineBasicBlock::iterator MBBI,
                              const TargetInstrInfo &TII) {
  DebugLoc DL = MBBI->getDebugLoc();
  Register DstReg = MBBI->getOperand(0).getReg();
  bool IsMerge = MBBI->getOpcode() == RISCV::PseudoSFPLI_MERGE;
  Register OldReg = IsMerge ? DstReg : Register(RISCV::NoRegister);
  uint32_t Value = MBBI->getOperand(IsMerge ? 2 : 1).getImm();

  const MCInstrDesc &Load = TII.get(RISCV::PseudoSFPLOADI);
  MachineBasicBlock::iterator First;
  unsigned Imm, Mod;
  if (getSingleLoadImm(Value, Imm, Mod)) {
    First = BuildMI(MBB, MBBI, DL, Load, DstReg)
                .addReg(OldReg)
                .addImm(Imm)
                .addImm(Mod);
  } else {
    First = BuildMI(MBB, MBBI, DL, Load, DstReg)
                .addReg(OldReg)
                .addImm(Value & 0xffff)
                .addImm(LoadUShort);
    BuildMI(MBB, MBBI, DL, Load, DstReg)
        .addReg(DstReg)
        .addImm(Value >> 16)
        .addImm(LoadUpper);
  }
  // Even if it doesn't matter where the constant is loaded, both instructions
  // have to stay there from now on.
  if (getLaneFlagUse(*MBBI))
    for (MachineInstr &MI : make_range(First, MBBI))
      MI.addOperand(MachineOperand::CreateReg(RISCV::SFPCC, /*isDef=*/false,
                                              /*isImp=*/true));
  MBBI->eraseFromParent();
}

namespace {
using RegSet = SmallSet<Register, 16>;

/// Whether MO is a virtual SFPU register.
bool isVirtualSFPUReg(const MachineOperand &MO,
                      const MachineRegisterInfo &MRI) {
  return MO.isReg() && MO.getReg().isVirtual() &&
         RISCVSFPU::isSFPURegClass(MRI.getRegClass(MO.getReg()));
}

/// Liveness of the virtual SFPU registers in a function, computed from its
/// instructions. This is only used to explain an error.
class SFPUPressure {
  const MachineRegisterInfo &MRI;
  Register Spilled;
  DenseMap<const MachineBasicBlock *, RegSet> LiveIn;

  bool isSFPU(const MachineOperand &MO) const {
    return MO.isReg() && MO.getReg().isVirtual() &&
           RISCVSFPU::isSFPURegClass(MRI.getRegClass(MO.getReg()));
  }

  /// The register that Reg is only a copy of, or Reg itself. The allocator
  /// makes such copies when it splits a live range.
  Register getOriginal(Register Reg) const {
    // Limited because copies could form a cycle.
    for (unsigned I = 0; I != 16; ++I) {
      Register Src;
      for (const MachineInstr &Def : MRI.def_instructions(Reg)) {
        if (!Def.isFullCopy() || (Src && Src != Def.getOperand(1).getReg()))
          return Reg;
        Src = Def.getOperand(1).getReg();
      }
      if (!Src.isVirtual())
        break;
      Reg = Src;
    }
    return Reg;
  }

  unsigned countValues(const RegSet &Regs) const {
    RegSet Values;
    for (Register Reg : Regs)
      Values.insert(getOriginal(Reg));
    return Values.size();
  }

  /// Walk MBB backwards. Call Visit for each instruction with the registers
  /// that are live after it, including the ones it defines, and those before
  /// it.
  template <typename Fn> RegSet walk(const MachineBasicBlock &MBB, Fn Visit) {
    RegSet Live;
    for (const MachineBasicBlock *Succ : MBB.successors())
      Live.insert_range(LiveIn[Succ]);
    for (const MachineInstr &MI : reverse(MBB.instrs())) {
      if (MI.isDebugInstr())
        continue;
      // The definition of a spilled register is already replaced by Spilled,
      // but its uses are not.
      if (Spilled.isVirtual() && MI.definesRegister(Spilled, nullptr))
        for (Register Reg : RegSet(Live))
          if (MRI.def_empty(Reg))
            Live.erase(Reg);
      RegSet After = Live;
      for (const MachineOperand &MO : MI.operands())
        if (isSFPU(MO) && MO.isDef()) {
          After.insert(MO.getReg());
          Live.erase(MO.getReg());
        }
      for (const MachineOperand &MO : MI.operands())
        if (isSFPU(MO) && MO.readsReg())
          Live.insert(MO.getReg());
      Visit(MI, After, Live);
    }
    return Live;
  }

public:
  /// A call that values are live across.
  const MachineInstr *Call = nullptr;
  /// The instruction with the most live values, and how many there are.
  const MachineInstr *Max = nullptr;
  unsigned NumMax = 0;

  SFPUPressure(const MachineFunction &MF, Register Spilled)
      : MRI(MF.getRegInfo()), Spilled(Spilled) {
    bool Changed;
    do {
      Changed = false;
      for (const MachineBasicBlock *MBB : post_order(&MF)) {
        RegSet Live = walk(*MBB, [](auto &...) {});
        RegSet &Old = LiveIn[MBB];
        if (Live.size() != Old.size()) {
          Old = std::move(Live);
          Changed = true;
        }
      }
    } while (Changed);

    for (const MachineBasicBlock &MBB : MF)
      walk(MBB, [&](const MachineInstr &MI, const RegSet &After,
                    const RegSet &Before) {
        if (MI.isCall() &&
            any_of(After, [&](Register Reg) { return Before.contains(Reg); }))
          Call = &MI;
        // Of equals prefer the first in a block, which made the last value.
        unsigned Num = countValues(After);
        if (Num > NumMax ||
            (Num == NumMax && Max && Max->getParent() == &MBB)) {
          NumMax = Num;
          Max = &MI;
        }
      });
  }
};
} // namespace

void RISCVSFPU::diagnoseSpill(MachineBasicBlock &MBB,
                              MachineBasicBlock::iterator I, Register Reg) {
  MachineFunction &MF = *MBB.getParent();
  // One error is enough, as the allocator keeps going.
  if (MF.getProperties().hasFailedRegAlloc())
    return;
  MF.getProperties().setFailedRegAlloc();

  auto Diagnose = [&](const DebugLoc &DL, const Twine &Msg) {
    const Function &F = MF.getFunction();
    F.getContext().diagnose(
        DiagnosticInfoRegAllocFailure(Msg + getInlinedAt(DL), F, DL));
  };

  // The fast allocator spills everything that is live between basic blocks.
  if (MF.getTarget().getOptLevel() == CodeGenOptLevel::None) {
    Diagnose(MBB.findDebugLoc(I),
             "SFPU values can't be kept in registers without optimization");
    return;
  }

  const unsigned NumRegs = RISCV::SFPRRegClass.getNumRegs();
  SFPUPressure Pressure(MF, Reg);
  if (Pressure.Call)
    Diagnose(Pressure.Call->getDebugLoc(),
             "SFPU values can't be live across a call, as it can overwrite all "
             "SFPU registers");
  else if (Pressure.NumMax > NumRegs)
    Diagnose(Pressure.Max->getDebugLoc(),
             "too many SFPU values live here (" + Twine(Pressure.NumMax) +
                 ", at most " + Twine(NumRegs) + ")");
  else
    // They could fit, but not with the copies that the allocator found.
    Diagnose(MBB.findDebugLoc(I),
             "not enough SFPU registers for the values live here and their "
             "copies (at most " +
                 Twine(NumRegs) + ")");
}

namespace {
enum class MarkerKind { None, Get, Hold, Take, Keep };
} // namespace

static MarkerKind getMarkerKind(unsigned Opcode) {
#define MARKERS(KIND, NAME)                                                    \
  case RISCV::PseudoSFPLREG_##NAME##_L0:                                       \
  case RISCV::PseudoSFPLREG_##NAME##_L1:                                       \
  case RISCV::PseudoSFPLREG_##NAME##_L2:                                       \
  case RISCV::PseudoSFPLREG_##NAME##_L3:                                       \
  case RISCV::PseudoSFPLREG_##NAME##_L4:                                       \
  case RISCV::PseudoSFPLREG_##NAME##_L5:                                       \
  case RISCV::PseudoSFPLREG_##NAME##_L6:                                       \
  case RISCV::PseudoSFPLREG_##NAME##_L7:                                       \
    return MarkerKind::KIND;
  switch (Opcode) {
  default:
    return MarkerKind::None;
    MARKERS(Get, GET)
    MARKERS(Hold, HOLD)
    MARKERS(Take, TAKE)
    MARKERS(Keep, KEEP)
  }
#undef MARKERS
}

bool RISCVSFPU::isRegisterMarker(const MachineInstr &MI) {
  return getMarkerKind(MI.getOpcode()) != MarkerKind::None;
}

void RISCVSFPU::checkRegisterMarkers(const MachineFunction &MF) {
  const TargetRegisterInfo *TRI = MF.getSubtarget().getRegisterInfo();
  // Most functions have no markers.
  if (none_of(MF, [](const MachineBasicBlock &MBB) {
        return any_of(MBB, isRegisterMarker);
      }))
    return;
  auto Diagnose = [&](unsigned Reg, const DebugLoc &DL) {
    const Function &F = MF.getFunction();
    F.getContext().diagnose(DiagnosticInfoRegAllocFailure(
        "the value of L" + Twine(Reg) +
            " can't stay in this register, because it is also needed for "
            "another value" +
            RISCVSFPU::getInlinedAt(DL),
        F, DL));
  };

  // Which marker each register had last, without changes since then. At the
  // start or after a call registers have the values that get takes. Branch
  // folding can separate markers that were next to each other, so this has to
  // be known at the end of each block.
  using Markers = std::array<MarkerKind, 8>;
  DenseMap<const MachineBasicBlock *, Markers> AtEnd;
  // Return the first instruction where a value isn't in its register.
  auto Visit = [&](const MachineBasicBlock &MBB, Markers &Last,
                   unsigned &Reg) -> const MachineInstr * {
    Last.fill(&MBB == &MF.front() ? MarkerKind::Get : MarkerKind::None);
    bool IsFirst = &MBB != &MF.front();
    for (const MachineBasicBlock *Pred : MBB.predecessors()) {
      auto It = AtEnd.find(Pred);
      // Not visited yet, or it can't be reached.
      if (It == AtEnd.end())
        continue;
      for (auto [Marker, Other] : zip(Last, It->second))
        Marker = IsFirst || Marker == Other ? Other : MarkerKind::None;
      IsFirst = false;
    }
    for (const MachineInstr &MI : MBB) {
      MarkerKind Kind = getMarkerKind(MI.getOpcode());
      if (Kind != MarkerKind::None) {
        Reg = MI.getOperand(0).getReg() - RISCV::LReg0;
        if ((Kind == MarkerKind::Take && Last[Reg] != MarkerKind::Hold) ||
            (Kind == MarkerKind::Get && Last[Reg] != MarkerKind::Get))
          return &MI;
        Last[Reg] = Kind;
        continue;
      }
      if (MI.isCall()) {
        Last.fill(MarkerKind::Get);
        continue;
      }
      for (Reg = 0; Reg != 8; ++Reg) {
        if (!MI.modifiesRegister(RISCV::LReg0 + Reg, TRI))
          continue;
        if (Last[Reg] == MarkerKind::Keep)
          return &MI;
        Last[Reg] = MarkerKind::None;
      }
    }
    return nullptr;
  };

  ReversePostOrderTraversal<const MachineFunction *> RPOT(&MF);
  bool Changed;
  do {
    Changed = false;
    for (const MachineBasicBlock *MBB : RPOT) {
      Markers Last;
      unsigned Reg;
      if (const MachineInstr *MI = Visit(*MBB, Last, Reg))
        return Diagnose(Reg, MI->getDebugLoc());
      auto [It, IsNew] = AtEnd.try_emplace(MBB, Last);
      Changed |= IsNew || It->second != Last;
      It->second = Last;
    }
  } while (Changed);
}

RISCVSFPU::LaneFlagEffect RISCVSFPU::getLaneFlagEffect(uint32_t Word,
                                                       uint32_t Known) {
  if ((Known >> 24) != 0xff)
    return LaneFlagEffect::Unknown;
  const uint8_t Opcode = Word >> 24;
  switch (Opcode) {
  case OP_SFPLOADMACRO:
  case OP_MOP:
    return LaneFlagEffect::Expanded;
  case OP_REPLAY:
    // Bit 0 says whether to record.
    return (Word & 1) || !(Known & 1) ? LaneFlagEffect::Record
                                      : LaneFlagEffect::Expanded;
  default:
    return Opcode >= OP_SFPLOAD && Opcode <= OP_SFPARECIP
               ? LaneFlagEffect::Read
               : LaneFlagEffect::None;
  case OP_SFPIADD:
  case OP_SFPLZ:
  case OP_SFPEXEXP:
  case OP_SFPSETCC:
  case OP_SFPGT:
  case OP_SFPLE:
  case OP_SFPENCC:
  case OP_SFPPUSHC:
  case OP_SFPPOPC:
  case OP_SFPCOMPC:
    break;
  }
  if (Known != ~0u)
    return LaneFlagEffect::Unknown;

  const unsigned Mod = Word & 0xf, VD = Word >> 4 & 0xf, Imm = Word >> 12;
  // This is stored as a template for sfploadmacro. It would only be executed if
  // the user has disabled that in the configuration.
  if (VD >= 12)
    return LaneFlagEffect::Expanded;
  switch (Opcode) {
  case OP_SFPIADD:
    // Bit 3 inverts the flags, also if bit 2 says not to set them.
    return (Mod & 12) == 4 ? LaneFlagEffect::Read : LaneFlagEffect::Narrow;
  case OP_SFPLZ:
  case OP_SFPEXEXP:
    // Inverting the flags of enabled lanes can also only disable them.
    return Mod & 10 ? LaneFlagEffect::Narrow : LaneFlagEffect::Read;
  case OP_SFPSETCC:
    return LaneFlagEffect::Narrow;
  case OP_SFPGT:
  case OP_SFPLE:
    if (Mod & 2)
      return LaneFlagEffect::Other;
    return Mod & 1 ? LaneFlagEffect::Narrow : LaneFlagEffect::Read;
  case OP_SFPENCC: {
    // Bits 0 and 1 of the modifier are about whether the flags are used, bit 3
    // is about their value.
    const bool AreUsed = (Mod & 3) == 0 || ((Mod & 3) == 2 && (Imm & 1));
    const bool AreSet = !(Mod & 8) || (Imm & 2);
    return AreUsed && AreSet ? LaneFlagEffect::EnableAll
                             : LaneFlagEffect::Other;
  }
  case OP_SFPPUSHC:
    return Mod == 0 ? LaneFlagEffect::Push : LaneFlagEffect::Other;
  case OP_SFPPOPC:
    return Mod == 0 ? LaneFlagEffect::Pop : LaneFlagEffect::Other;
  case OP_SFPCOMPC:
    return LaneFlagEffect::Complement;
  }
  llvm_unreachable("All other opcodes were handled above");
}

bool RISCVSFPU::parseInlineAsm(
    StringRef Asm, function_ref<std::optional<int64_t>(unsigned)> GetOperand,
    function_ref<bool(unsigned)> IsOtherAddress,
    SmallVectorImpl<uint32_t> &Words) {
  // Stores to addresses that aren't known.
  SmallVector<StringRef, 2> Stores;
  while (!Asm.empty()) {
    StringRef Line;
    std::tie(Line, Asm) = Asm.split('\n');
    Line = Line.split('#').first;
    while (!Line.empty()) {
      StringRef Statement;
      std::tie(Statement, Line) = Line.split(';');
      Statement = Statement.trim();
      // Leave out labels.
      while (true) {
        const size_t End = Statement.find_first_of(": \t\"");
        if (End == StringRef::npos || Statement[End] != ':')
          break;
        Statement = Statement.drop_front(End + 1).ltrim();
      }
      if (Statement.empty())
        continue;
      auto [Mnemonic, Argument] = Statement.split(' ');
      Mnemonic = Mnemonic.split('\t').first;
      Argument = Statement.drop_front(Mnemonic.size()).trim();

      if (Mnemonic == "sfpnop" && Argument.empty()) {
        Words.push_back(uint32_t(OP_SFPNOP) << 24);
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
          return false;
        Words.push_back(static_cast<uint32_t>(*Value));
        continue;
      }
      if (Mnemonic.starts_with("csr") || Mnemonic.starts_with("fence") ||
          Mnemonic == ".reloc")
        continue;
      if (Mnemonic == "sw" || Mnemonic == "sh" || Mnemonic == "sb") {
        // The address is usually an operand of the form ($1).
        StringRef Address = Argument.split(',').second.trim();
        StringRef Operand = Address;
        unsigned Index;
        if (!Operand.consume_front("($") || !Operand.consume_back(")") ||
            Operand.getAsInteger(10, Index) || !IsOtherAddress(Index))
          Stores.push_back(Address);
        continue;
      }
      if (Mnemonic == "lw") {
        // Reading a value again to wait for the store is only useful for other
        // addresses, not for the instruction buffer.
        erase(Stores, Argument.split(',').second.trim());
        continue;
      }
      const bool PushesNothing =
          StringSwitch<bool>(Mnemonic)
              .Cases({"nop", "li", "lui", "la", "mv", "ebreak"}, true)
              .Cases({"add", "addi", "sub", "and", "andi"}, true)
              .Cases({"or", "ori", "xor", "xori", "not", "neg"}, true)
              .Cases({"sll", "slli", "srl", "srli", "sra", "srai"}, true)
              .Cases({"lh", "lhu", "lb", "lbu"}, true)
              .Default(false);
      if (!PushesNothing)
        return false;
    }
  }
  return Stores.empty();
}

bool RISCVSFPU::parseInlineAsm(const MachineInstr &MI,
                               SmallVectorImpl<uint32_t> &Words) {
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
  return parseInlineAsm(
      MI.getOperand(InlineAsm::MIOp_AsmString).getSymbolName(), GetOperand,
      /*IsOtherAddress=*/[](unsigned) { return false; }, Words);
}

RISCVSFPU::StoreTarget RISCVSFPU::getStoreTarget(const Value *Ptr,
                                                 uint32_t InstrBufAddress) {
  // C++ code can use the address of the buffer directly, or a symbol for it.
  const Value *Base = getUnderlyingObject(Ptr);
  if (const auto *Op = dyn_cast<Operator>(Base);
      Op && Op->getOpcode() == Instruction::IntToPtr)
    if (const auto *Address = dyn_cast<ConstantInt>(Op->getOperand(0)))
      return Address->getZExtValue() == InstrBufAddress ? StoreTarget::InstrBuf
                                                        : StoreTarget::Other;
  if (isa<GlobalVariable>(Base))
    return Base->getName() == "__instrn_buffer" ? StoreTarget::InstrBuf
                                                : StoreTarget::Other;
  return isa<AllocaInst>(Base) ? StoreTarget::Other : StoreTarget::Unknown;
}

/// Return the opcode of an instruction word if some term of the sum V has it.
///
/// Macros like TT_SETC16 add the operands to the opcode without checking their
/// range. If they were too large, the word would be some other instruction, so
/// assume that there is no carry.
static std::optional<uint8_t> getOpcode(const Value *V, const DataLayout &DL,
                                        unsigned Depth = 0) {
  using namespace PatternMatch;
  const KnownBits Known = computeKnownBits(V, DL);
  const uint32_t One = Known.One.getZExtValue(),
                 Zero = Known.Zero.getZExtValue();
  // If bits 20 to 23 are set, that could come from a constant negative offset
  // that has borrowed from the opcode.
  if (((One | Zero) >> 24) == 0xff)
    return (One >> 24) && (Zero & 0x00f00000)
               ? std::optional<uint8_t>(One >> 24)
               : std::nullopt;
  const Value *A, *B;
  constexpr unsigned MaxDepth = 6;
  if (Depth == MaxDepth || !match(V, m_AddLike(m_Value(A), m_Value(B))))
    return std::nullopt;
  if (std::optional<uint8_t> Opcode = getOpcode(A, DL, Depth + 1))
    return Opcode;
  return getOpcode(B, DL, Depth + 1);
}

KnownBits RISCVSFPU::getKnownWord(const Value *V, const DataLayout &DL) {
  KnownBits Known = computeKnownBits(V, DL);
  if ((Known.One | Known.Zero).countl_one() >= 8)
    return Known;
  if (std::optional<uint8_t> Opcode = getOpcode(V, DL)) {
    Known = KnownBits(32);
    Known.One = static_cast<uint32_t>(*Opcode) << 24;
    Known.Zero = static_cast<uint32_t>(static_cast<uint8_t>(~*Opcode)) << 24;
  }
  return Known;
}

/// Combine the effects of two instructions.
static LaneFlagEffect combine(LaneFlagEffect A, LaneFlagEffect B) {
  if (A == LaneFlagEffect::None ||
      (A == LaneFlagEffect::Read && B != LaneFlagEffect::None))
    return B;
  if (B == LaneFlagEffect::None || B == LaneFlagEffect::Read || A == B)
    return A;
  return LaneFlagEffect::Unknown;
}

RISCVSFPU::LaneFlagEffect RISCVSFPU::getLaneFlagEffect(const MachineInstr &MI) {
  switch (MI.getOpcode()) {
  case RISCV::PseudoSFPSETCC:
  case RISCV::PseudoSFPSETCC_I:
  case RISCV::PseudoSFPIADD_SETCC:
  case RISCV::PseudoSFPIADD_I_SETCC:
  case RISCV::PseudoSFPIADD_I_SETCC_RT:
  case RISCV::PseudoSFPLZ_SETCC:
  case RISCV::PseudoSFPEXEXP_SETCC:
    return LaneFlagEffect::Narrow;
  case RISCV::PseudoSFPGT_SETCC:
  case RISCV::PseudoSFPLE_SETCC:
  case RISCV::PseudoSFPGT_TEST:
  case RISCV::PseudoSFPLE_TEST: {
    int Mod = getNamedOperandIdx(MI.getOpcode(), OpName::mod);
    return MI.getOperand(Mod).getImm() & 2 ? LaneFlagEffect::Other
                                           : LaneFlagEffect::Narrow;
  }
  case RISCV::PseudoSFPENCC:
    return getLaneFlagEffect(OP_SFPENCC << 24 |
                             MI.getOperand(0).getImm() << 12 |
                             MI.getOperand(1).getImm());
  case RISCV::PseudoSFPPUSHC:
    return getLaneFlagEffect(OP_SFPPUSHC << 24 | MI.getOperand(0).getImm());
  case RISCV::PseudoSFPPOPC:
    return getLaneFlagEffect(OP_SFPPOPC << 24 | MI.getOperand(0).getImm());
  case RISCV::PseudoSFPCOMPC:
    return LaneFlagEffect::Complement;
  case RISCV::PseudoSFPLI:
  case RISCV::PseudoSFPLI_MERGE:
    return LaneFlagEffect::Read;
  case RISCV::TT_TTINSN:
    return getLaneFlagEffect(static_cast<uint32_t>(MI.getOperand(0).getImm()));
  }
  if (getBaseInstr(MI.getOpcode()))
    return LaneFlagEffect::Read;
  if (isRegisterMarker(MI))
    return LaneFlagEffect::None;

  if (MI.isInlineAsm()) {
    SmallVector<uint32_t, 4> Words;
    if (!parseInlineAsm(MI, Words))
      return LaneFlagEffect::Unknown;
    LaneFlagEffect Effect = LaneFlagEffect::None;
    for (uint32_t Word : Words)
      Effect = combine(Effect, getLaneFlagEffect(Word));
    return Effect;
  }
  if (MI.mayStore() && !MI.isCall()) {
    const uint32_t InstrBuf =
        MI.getMF()->getSubtarget<RISCVSubtarget>().getTensixInstrBufAddress();
    // An ordinary store can't be used for this, as C++ doesn't keep its order.
    if (MI.memoperands_empty() || any_of(MI.memoperands(), [&](auto *MMO) {
          return (MMO->getFlags() & MOTensixPush) ||
                 (MMO->isVolatile() &&
                  (!MMO->getValue() ||
                   getStoreTarget(MMO->getValue(), InstrBuf) !=
                       StoreTarget::Other));
        }))
      return LaneFlagEffect::Unknown;
  }
  return LaneFlagEffect::None;
}

void RISCVSFPU::addLaneFlagOperands(MachineFunction &MF) {
  Attribute Attr = MF.getFunction().getFnAttribute(LaneFlagsAttr);
  if (!Attr.isValid())
    return;
  const bool IsMasked = Attr.getValueAsString() == "masked";
  for (MachineBasicBlock &MBB : MF)
    for (MachineInstr &MI : MBB) {
      const LaneFlagEffect Effect = getLaneFlagEffect(MI);
      if (Effect == LaneFlagEffect::None)
        continue;
      if (getLaneFlagUse(MI)) {
        // Instruction selection doesn't know who uses the definition.
        for (MachineOperand &MO : MI.implicit_operands())
          if (MO.isReg() && MO.isDef() && MO.getReg() == RISCV::SFPCC)
            MO.setIsDead(false);
        continue;
      }
      // A constant for all lanes can be loaded anywhere.
      if (MI.getOpcode() == RISCV::PseudoSFPLI && !IsMasked)
        continue;
      if (Effect != LaneFlagEffect::Read)
        MI.addOperand(MF, MachineOperand::CreateReg(RISCV::SFPCC,
                                                    /*isDef=*/true,
                                                    /*isImp=*/true));
      MI.addOperand(MF, MachineOperand::CreateReg(RISCV::SFPCC, /*isDef=*/false,
                                                  /*isImp=*/true));
    }
}

/// Whether MI could be an SFPU instruction that we don't know, which is written
/// as a word or in inline assembly.
static bool canBeSFPUInstr(const MachineInstr &MI) {
  if (RISCVSFPU::getBaseInstr(MI.getOpcode()) ||
      RISCVSFPU::isRegisterMarker(MI))
    return false;
  return MI.isCall() || MI.isInlineAsm() || MI.hasUnmodeledSideEffects() ||
         (MI.mayStore() && MI.hasOrderedMemoryRef());
}

namespace {
/// The scheduler tries not to use too many registers, but if it fails to do
/// that the values can't be spilled. The programmer can only make a program fit
/// if we keep the order of the SFPU instructions.
class SFPUOrderMutation : public ScheduleDAGMutation {
public:
  void apply(ScheduleDAGInstrs *DAG) override;
};

/// After register allocation SFPU instructions can move, but not past one that
/// we don't know. It could write L11 to L14, the lane flags or the
/// configuration, and nothing else tells the scheduler which instructions
/// depend on those.
class SFPUBarrierMutation : public ScheduleDAGMutation {
public:
  void apply(ScheduleDAGInstrs *DAG) override;
};
} // namespace

/// Whether MI becomes an SFPU instruction or has SFPU registers.
static bool usesSFPU(const MachineInstr &MI, const MachineRegisterInfo &MRI) {
  return RISCVSFPU::getBaseInstr(MI.getOpcode()) ||
         any_of(MI.operands(), [&](const MachineOperand &MO) {
           return isVirtualSFPUReg(MO, MRI) ||
                  (MO.isReg() && RISCV::SFPRAnyRegClass.contains(MO.getReg()));
         });
}

void SFPUOrderMutation::apply(ScheduleDAGInstrs *DAG) {
  SUnit *Last = nullptr;
  for (SUnit &SU : DAG->SUnits) {
    const MachineInstr &MI = *SU.getInstr();
    if (!canBeSFPUInstr(MI) && !usesSFPU(MI, DAG->MRI))
      continue;
    if (Last)
      DAG->addEdge(&SU, SDep(Last, SDep::Artificial));
    Last = &SU;
  }
}

void SFPUBarrierMutation::apply(ScheduleDAGInstrs *DAG) {
  SUnit *Barrier = nullptr;
  SmallVector<SUnit *> SinceBarrier;
  for (SUnit &SU : DAG->SUnits) {
    const MachineInstr &MI = *SU.getInstr();
    if (canBeSFPUInstr(MI)) {
      for (SUnit *Before : SinceBarrier)
        DAG->addEdge(&SU, SDep(Before, SDep::Artificial));
      SinceBarrier.clear();
      Barrier = &SU;
    } else if (usesSFPU(MI, DAG->MRI)) {
      if (Barrier)
        DAG->addEdge(&SU, SDep(Barrier, SDep::Artificial));
      SinceBarrier.push_back(&SU);
    }
  }
}

std::unique_ptr<ScheduleDAGMutation> RISCVSFPU::createOrderDAGMutation() {
  return std::make_unique<SFPUOrderMutation>();
}

std::unique_ptr<ScheduleDAGMutation> RISCVSFPU::createBarrierDAGMutation() {
  return std::make_unique<SFPUBarrierMutation>();
}

namespace {
/// Load constants again where there are not enough SFPU registers to keep them.
///
/// A constant is shared by all its uses, even if they are far apart. The
/// register allocator can load it again instead of spilling it, but it can also
/// choose to spill another value, which is an error for this register class. So
/// make sure before register allocation that all values fit, if constants can
/// achieve that.
///
/// In a function that changes the lane flags, a constant is only loaded into
/// the lanes that are enabled at that place. Loading it again is right if these
/// include all lanes that matter to its later uses:
/// - Most uses only read lanes that are enabled there. It is always possible to
///   load the constant just before them, and to share it with later uses as
///   long as no other lanes are enabled in between.
/// - Other uses, like a phi or the value that disabled lanes keep, need all
///   lanes that had the constant. Here, all lanes have to be known to be
///   enabled for that.
/// Without that, one that is also in L8 to L10 can still be copied from there,
/// because sfpmov has a modifier that copies all lanes.
/// If that isn't enough, the same is done with the result of a simple operation
/// whose operand is needed for longer anyway. Common subexpression elimination
/// produces such values, even if a program computes them twice in order to need
/// less registers.
///
/// The register allocator can load a constant again at any place where it is
/// live. So it may only do that if no flags change there that matter to the
/// uses, see allowReloads.
class RISCVSFPUConstants {
  MachineRegisterInfo *MRI = nullptr;
  const TargetInstrInfo *TII = nullptr;
  DenseMap<const MachineBasicBlock *, RegSet> LiveIn;
  /// Whether operations depend on the lane flags, and if so the blocks where
  /// all lanes are known to be enabled at the start.
  bool IsMasked = false;
  SmallPtrSet<const MachineBasicBlock *, 8> AllEnabledIn;
  /// The constants that can be loaded again wherever they are live.
  RegSet Reloadable;

  bool readsOnlyEnabledLanes(const MachineOperand &MO,
                             unsigned Depth = 0) const;
  void computeAllEnabled(const MachineFunction &MF);
  bool isAllEnabled(const MachineBasicBlock &MBB,
                    MachineBasicBlock::const_iterator Before) const;
  bool canReload(Register Reg, const MachineInstr &MI) const;
  MCRegister getFixedCopy(const MachineInstr &Def) const;
  void findReloadable(MachineFunction &MF);
  bool allowReloads(MachineFunction &MF);
  RegSet getLiveOut(const MachineBasicBlock &MBB);
  template <typename Fn> RegSet walk(MachineBasicBlock &MBB, Fn Visit);
  void computeLiveIn(MachineFunction &MF);
  Register findConstant(MachineInstr &MI, const RegSet &Live, bool IsFull,
                        bool CanCopy = false);
  Register findRecomputable(MachineInstr &MI, const RegSet &Live);
  void reload(Register Reg, MachineInstr &MI);
  void eraseConstant(Register Reg);
  bool useConstantRegs(MachineFunction &MF);
  bool useReadOnlyRegs(MachineFunction &MF);
  bool copyFixedOperands(MachineFunction &MF);

public:
  bool run(MachineFunction &MF);
};

class RISCVSFPUConstantsLegacy : public MachineFunctionPass {
public:
  static char ID;

  RISCVSFPUConstantsLegacy() : MachineFunctionPass(ID) {}

  bool runOnMachineFunction(MachineFunction &MF) override {
    return !skipFunction(MF.getFunction()) && RISCVSFPUConstants().run(MF);
  }

  void getAnalysisUsage(AnalysisUsage &AU) const override {
    AU.setPreservesCFG();
    MachineFunctionPass::getAnalysisUsage(AU);
  }

  StringRef getPassName() const override { return "RISC-V SFPU Constants"; }
};
} // namespace

char RISCVSFPUConstantsLegacy::ID = 0;

INITIALIZE_PASS(RISCVSFPUConstantsLegacy, "riscv-sfpu-constants",
                "RISC-V SFPU Constants", false, false)

FunctionPass *llvm::createRISCVSFPUConstantsLegacyPass() {
  return new RISCVSFPUConstantsLegacy();
}

PreservedAnalyses
RISCVSFPUConstantsPass::run(MachineFunction &MF,
                            MachineFunctionAnalysisManager &) {
  if (!RISCVSFPUConstants().run(MF))
    return PreservedAnalyses::all();
  return getMachineFunctionPassPreservedAnalyses().preserveSet<CFGAnalyses>();
}

RegSet RISCVSFPUConstants::getLiveOut(const MachineBasicBlock &MBB) {
  RegSet Live;
  for (const MachineBasicBlock *Succ : MBB.successors()) {
    Live.insert_range(LiveIn[Succ]);
    for (const MachineInstr &Phi : Succ->phis())
      for (unsigned I = 1, E = Phi.getNumOperands(); I != E; I += 2)
        if (Phi.getOperand(I + 1).getMBB() == &MBB &&
            isVirtualSFPUReg(Phi.getOperand(I), *MRI))
          Live.insert(Phi.getOperand(I).getReg());
  }
  return Live;
}

/// Walk MBB backwards and return the registers that are live at its start. Call
/// Visit for each instruction with the registers that are live after it, and
/// those that it defines. It returns false to stop.
template <typename Fn>
RegSet RISCVSFPUConstants::walk(MachineBasicBlock &MBB, Fn Visit) {
  RegSet Live = getLiveOut(MBB);
  for (MachineInstr &MI : reverse(MBB)) {
    if (MI.isDebugInstr())
      continue;
    for (const MachineOperand &MO : MI.all_defs())
      if (isVirtualSFPUReg(MO, *MRI))
        Live.insert(MO.getReg());
    if (!Visit(MI, Live))
      break;
    for (const MachineOperand &MO : MI.all_defs())
      Live.erase(MO.getReg());
    if (!MI.isPHI())
      for (const MachineOperand &MO : MI.all_uses())
        if (isVirtualSFPUReg(MO, *MRI) && MO.readsReg())
          Live.insert(MO.getReg());
  }
  return Live;
}

void RISCVSFPUConstants::computeLiveIn(MachineFunction &MF) {
  LiveIn.clear();
  bool Changed;
  do {
    Changed = false;
    for (MachineBasicBlock *MBB : post_order(&MF)) {
      RegSet Live = walk(*MBB, [](auto &...) { return true; });
      RegSet &Old = LiveIn[MBB];
      if (Live.size() != Old.size()) {
        Old = std::move(Live);
        Changed = true;
      }
    }
  } while (Changed);
}

/// Find the blocks where all lanes are enabled at the start on every path. This
/// doesn't follow the stack, as the outermost condition ends with an sfpencc.
void RISCVSFPUConstants::computeAllEnabled(const MachineFunction &MF) {
  AllEnabledIn.clear();
  for (const MachineBasicBlock &MBB : MF)
    AllEnabledIn.insert(&MBB);
  bool Changed;
  do {
    Changed = false;
    for (const MachineBasicBlock &MBB : MF)
      if (!isAllEnabled(MBB, MBB.end()))
        for (const MachineBasicBlock *Succ : MBB.successors())
          Changed |= AllEnabledIn.erase(Succ);
  } while (Changed);
}

/// Whether there can be lanes that are enabled after MI but not before it.
static bool canEnableLanes(const MachineInstr &MI) {
  switch (RISCVSFPU::getLaneFlagEffect(MI)) {
  case LaneFlagEffect::None:
  case LaneFlagEffect::Read:
  case LaneFlagEffect::Narrow:
  case LaneFlagEffect::Push:
    return false;
  default:
    return true;
  }
}

/// Whether all lanes are known to be enabled in MBB before an instruction.
bool RISCVSFPUConstants::isAllEnabled(
    const MachineBasicBlock &MBB,
    MachineBasicBlock::const_iterator Before) const {
  bool Result = AllEnabledIn.contains(&MBB);
  for (const MachineInstr &MI : make_range(MBB.begin(), Before))
    switch (RISCVSFPU::getLaneFlagEffect(MI)) {
    case LaneFlagEffect::None:
    case LaneFlagEffect::Read:
    case LaneFlagEffect::Push:
      break;
    case LaneFlagEffect::EnableAll:
      Result = true;
      break;
    default:
      Result = false;
      break;
    }
  return Result;
}

/// Whether the lanes of MO that are not enabled don't matter.
bool RISCVSFPUConstants::readsOnlyEnabledLanes(const MachineOperand &MO,
                                               unsigned Depth) const {
  const MachineInstr &MI = *MO.getParent();
  const unsigned Opcode = MI.getOpcode();
  if (!RISCVSFPU::getBaseInstr(Opcode) || MO.isImplicit())
    return false;
  if (MO.isTied()) {
    // The result has them too, so look at its uses. No other lanes may be
    // enabled before those.
    const MachineOperand &Result =
        MI.getOperand(MI.findTiedOperandIdx(MO.getOperandNo()));
    if (Depth == 4 || !Result.getReg().isVirtual())
      return false;
    return all_of(
        MRI->use_nodbg_operands(Result.getReg()), [&](const MachineOperand &U) {
          const MachineInstr &Use = *U.getParent();
          if (Use.getParent() != MI.getParent())
            return false;
          for (const MachineInstr &Between : make_range(
                   std::next(MI.getIterator()), MI.getParent()->instr_end())) {
            if (&Between == &Use)
              return readsOnlyEnabledLanes(U, Depth + 1);
            if (canEnableLanes(Between))
              break;
          }
          return false;
        });
  }
  auto GetMod = [&] {
    return MI.getOperand(getNamedOperandIdx(Opcode, OpName::mod)).getImm();
  };
  switch (Opcode) {
  default:
    return true;
  case RISCV::PseudoSFPSTORE:
  case RISCV::PseudoSFPSTORE_RT:
    // This modifier stores all lanes.
    return GetMod() != 10;
  case RISCV::PseudoSFPGT_SETCC:
  case RISCV::PseudoSFPLE_SETCC:
  case RISCV::PseudoSFPGT_TEST:
  case RISCV::PseudoSFPLE_TEST:
    // Bit 1 changes the top of the stack in all lanes.
    return !(GetMod() & 2);
  case RISCV::PseudoSFPMOV:
  case RISCV::PseudoSFPMOV_CONFIG:
    return GetMod() != MovAllLanes;
  case RISCV::PseudoSFPSHFT2_LANES:
  case RISCV::PseudoSFPSHFT2_COPY4:
  case RISCV::PseudoSFPSHFT2_COPY4_ROR:
  case RISCV::PseudoSFPTRANSP:
  case RISCV::PseudoSFPCONFIG:
    // Lanes read others.
    return false;
  }
}

/// Whether loading the constant Reg again for its uses after MI gives them the
/// same value, see reload.
bool RISCVSFPUConstants::canReload(Register Reg, const MachineInstr &MI) const {
  if (!IsMasked)
    return true;
  const MachineBasicBlock &MBB = *MI.getParent();
  const MachineInstr &Def = *MRI->getVRegDef(Reg);
  return all_of(MRI->use_nodbg_operands(Reg), [&](const MachineOperand &MO) {
    if (readsOnlyEnabledLanes(MO))
      return true;
    const MachineInstr &Use = *MO.getParent();
    if (Use.isPHI()) {
      const MachineBasicBlock &Pred =
          *Use.getOperand(MO.getOperandNo() + 1).getMBB();
      return isAllEnabled(Pred, Pred.getFirstTerminator());
    }
    // This one isn't changed if the definition stays in front of it.
    if (Use.getParent() == &MBB && Def.getParent() == &MBB &&
        none_of(make_range(std::next(MI.getIterator()), MBB.instr_end()),
                [&](const MachineInstr &After) { return &After == &Use; }))
      return true;
    return isAllEnabled(*Use.getParent(), Use);
  });
}

/// Return the read-only register that always has the constant from Def, if any.
/// The user can change L11.
MCRegister RISCVSFPUConstants::getFixedCopy(const MachineInstr &Def) const {
  if (Def.getOpcode() != RISCV::PseudoSFPLI)
    return MCRegister();
  Register Reg = RISCVSFPU::getConstantReg(Def.getOperand(1).getImm());
  return Reg && Reg != RISCV::LReg11 ? Reg.asMCReg() : MCRegister();
}

/// Find the constants that can be loaded again wherever they are live. If only
/// their enabled lanes are read, that is the case as long as no lanes are
/// enabled while the constant is live. Copies are not tied to the place where
/// they are, so they could later be used under other flags.
void RISCVSFPUConstants::findReloadable(MachineFunction &MF) {
  Reloadable.clear();
  RegSet Narrowed, Widened;
  for (MachineBasicBlock &MBB : MF)
    walk(MBB, [&](MachineInstr &MI, const RegSet &Live) {
      if (canEnableLanes(MI))
        Widened.insert_range(Live);
      else if (RISCVSFPU::getLaneFlagEffect(MI) == LaneFlagEffect::Narrow)
        Narrowed.insert_range(Live);
      return true;
    });

  for (MachineBasicBlock &MBB : MF)
    for (MachineInstr &MI : MBB) {
      if (MI.getOpcode() != RISCV::PseudoSFPLI)
        continue;
      Register Reg = MI.getOperand(0).getReg();
      if (Widened.contains(Reg))
        continue;
      auto IsAllowed = [&](const MachineOperand &MO) {
        return readsOnlyEnabledLanes(MO) ||
               (!Narrowed.contains(Reg) &&
                RISCVSFPU::getBaseInstr(MO.getParent()->getOpcode()));
      };
      if (all_of(MRI->use_nodbg_operands(Reg), IsAllowed))
        Reloadable.insert(Reg);
    }
}

/// Tell the register allocator about these constants.
bool RISCVSFPUConstants::allowReloads(MachineFunction &MF) {
  for (Register Reg : Reloadable)
    for (MachineOperand &MO : MRI->getVRegDef(Reg)->implicit_operands())
      if (MO.isReg() && MO.getReg() == RISCV::SFPCC)
        MO.setIsUndef();
  return !Reloadable.empty();
}

/// Whether MI merges the constant Reg into another value. It can do that
/// without another register for the constant.
static bool isConstantMerge(const MachineInstr &MI, Register Reg) {
  return MI.getOpcode() == RISCV::PseudoSFPMOV &&
         MI.getOperand(1).getReg() != Reg && MI.getOperand(2).getReg() == Reg &&
         MI.getOperand(3).getImm() == 0;
}

/// Load the constant from Def in the instruction that merges it.
static void foldConstantMerge(MachineInstr &MI, const MachineInstr &Def,
                              const TargetInstrInfo &TII) {
  MI.setDesc(TII.get(RISCV::PseudoSFPLI_MERGE));
  MI.removeOperand(3);
  MI.getOperand(2).ChangeToImmediate(Def.getOperand(1).getImm());
}

/// Find the constant in Live that is not used for the longest time after MI, or
/// only one that the register allocator can't load again if IsFull is not set.
/// Loading it later has to make it dead at another instruction that isn't only
/// such a load, or this would never end. If MI overwrites the constant, that is
/// also the case if the next instruction uses it, because it isn't copied. With
/// CanCopy, also find those that can only be copied from a read-only register.
///
/// In a loop, a constant from outside has to be loaded in every iteration then,
/// so first take those that one instruction can load.
Register RISCVSFPUConstants::findConstant(MachineInstr &MI, const RegSet &Live,
                                          bool IsFull, bool CanCopy) {
  RegSet Constants;
  for (Register Reg : Live)
    if (MRI->getVRegDef(Reg)->getOpcode() == RISCV::PseudoSFPLI &&
        (IsFull || !Reloadable.contains(Reg)) &&
        (canReload(Reg, MI) ||
         (CanCopy && getFixedCopy(*MRI->getVRegDef(Reg)))))
      Constants.insert(Reg);

  auto IsOverwritten = [&](Register Reg) {
    return any_of(MI.explicit_uses(), [&](const MachineOperand &MO) {
      return MO.isReg() && MO.getReg() == Reg && MO.isTied();
    });
  };
  MachineBasicBlock &MBB = *MI.getParent();
  const RegSet LiveOut = getLiveOut(MBB);
  auto EraseExpensive = [&] {
    RegSet Expensive;
    for (Register Reg : Constants) {
      const MachineInstr &Def = *MRI->getVRegDef(Reg);
      unsigned Imm, Mod;
      if (Def.getParent() != &MBB && LiveOut.contains(Reg) &&
          !getSingleLoadImm(Def.getOperand(1).getImm(), Imm, Mod))
        Expensive.insert(Reg);
    }
    if (Expensive.size() != Constants.size())
      for (Register Reg : Expensive)
        Constants.erase(Reg);
  };
  bool IsFirst = true;
  for (const MachineInstr &Next :
       make_range(std::next(MachineBasicBlock::iterator(MI)), MBB.end())) {
    if (Next.isDebugInstr() || Next.getOpcode() == RISCV::PseudoSFPLI)
      continue;
    if (Next.isTerminator())
      break;
    for (const MachineOperand &MO : Next.all_uses())
      if (IsFirst ? !isConstantMerge(Next, MO.getReg()) &&
                        !IsOverwritten(MO.getReg())
                  : Constants.size() > 1)
        Constants.erase(MO.getReg());
    if (IsFirst)
      EraseExpensive();
    IsFirst = false;
  }
  if (IsFirst)
    for (const MachineBasicBlock *Succ : MBB.successors())
      for (const MachineInstr &Phi : Succ->phis())
        for (const MachineOperand &MO : Phi.all_uses())
          Constants.erase(MO.getReg());

  // Prefer the one that was made first, so that the result doesn't depend on
  // the order of the set.
  Register Result;
  for (Register Reg : Constants)
    if (!Result || Reg.virtRegIndex() < Result.virtRegIndex())
      Result = Reg;
  return Result;
}

/// Whether MI computes something from only one register, which it doesn't
/// overwrite.
static bool isSimpleOperation(const MachineInstr &MI) {
  switch (MI.getOpcode()) {
  default:
    return false;
  case RISCV::PseudoSFPABS:
  case RISCV::PseudoSFPEXEXP:
  case RISCV::PseudoSFPEXMAN:
  case RISCV::PseudoSFPNOT:
  case RISCV::PseudoSFPSETEXP_I:
  case RISCV::PseudoSFPSETMAN_I:
  case RISCV::PseudoSFPSETSGN_I:
    return !MI.getOperand(1).getReg() && MI.getOperand(2).isReg() &&
           MI.getOperand(2).getReg().isVirtual();
  }
}

/// Find a value in Live that can be computed again later instead of keeping it
/// after MI, without needing its operand for longer. Only look at values that
/// are used in one block.
Register RISCVSFPUConstants::findRecomputable(MachineInstr &MI,
                                              const RegSet &Live) {
  MachineBasicBlock &MBB = *MI.getParent();
  const RegSet LiveOut = getLiveOut(MBB);
  Register Result;
  unsigned MaxDistance = 1;
  for (Register Reg : Live) {
    const MachineInstr &Def = *MRI->getVRegDef(Reg);
    if (!isSimpleOperation(Def) || Def.getParent() != &MBB ||
        any_of(MRI->use_nodbg_instructions(Reg),
               [&](const MachineInstr &Use) {
                 return Use.isPHI() || Use.getParent() != &MBB;
               }) ||
        !canReload(Reg, MI))
      continue;
    const Register Operand = Def.getOperand(2).getReg();
    unsigned Distance = 0;
    std::optional<unsigned> FirstUse;
    bool IsOperandLive = LiveOut.contains(Operand);
    for (const MachineInstr &Next :
         make_range(std::next(MachineBasicBlock::iterator(MI)), MBB.end())) {
      if (Next.isDebugInstr())
        continue;
      // Don't count what could be moved again itself, or this would never end.
      if (Next.getOpcode() != RISCV::PseudoSFPLI && !isSimpleOperation(Next))
        ++Distance;
      if (Next.readsRegister(Reg, nullptr)) {
        if (!FirstUse)
          FirstUse = Distance;
        IsOperandLive = LiveOut.contains(Operand);
      }
      IsOperandLive |= Next.readsRegister(Operand, nullptr);
    }
    // The order of the set must not matter.
    if (IsOperandLive && FirstUse &&
        (*FirstUse > MaxDistance ||
         (*FirstUse == MaxDistance && Result &&
          Reg.virtRegIndex() < Result.virtRegIndex()))) {
      Result = Reg;
      MaxDistance = *FirstUse;
    }
  }
  return Result;
}

/// Change all uses of the constant Reg that can be reached from MI to use a new
/// register, which is set just before the first of them in each basic block,
/// and again after lanes were enabled.
void RISCVSFPUConstants::reload(Register Reg, MachineInstr &MI) {
  MachineInstr &Def = *MRI->getVRegDef(Reg);
  MachineBasicBlock &MBB = *MI.getParent();
  const bool IsConstant = Def.getOpcode() == RISCV::PseudoSFPLI;
  const bool IsCopy = IsConstant && !canReload(Reg, MI);
  if (!IsConstant)
    MRI->clearKillFlags(Def.getOperand(2).getReg());

  auto Clone = [&](MachineBasicBlock &To, MachineBasicBlock::iterator Before) {
    Register New = MRI->createVirtualRegister(MRI->getRegClass(Reg));
    if (IsCopy)
      RISCVSFPU::copyPhysReg(To, Before, Def.getDebugLoc(), New,
                             getFixedCopy(Def), /*KillSrc=*/false, *TII);
    else
      TII->reMaterialize(To, Before, New, 0, Def);
    return New;
  };
  auto ReplaceIn = [&](MachineBasicBlock &In, MachineBasicBlock::iterator Begin,
                       MachineBasicBlock::iterator End) {
    Register New;
    for (MachineInstr &Use : make_range(Begin, End)) {
      if (Use.isPHI() || Use.isDebugInstr())
        continue;
      if (Use.readsRegister(Reg, nullptr)) {
        if (IsConstant && isConstantMerge(Use, Reg)) {
          foldConstantMerge(Use, Def, *TII);
          continue;
        }
        if (!New)
          New = Clone(In, Use);
        for (MachineOperand &MO : Use.all_uses())
          if (MO.getReg() == Reg)
            MO.setReg(New);
      }
      if (IsMasked && !IsCopy && canEnableLanes(Use))
        New = Register();
    }
  };

  SmallSetVector<MachineBasicBlock *, 8> Blocks;
  SmallVector<MachineOperand *, 4> PhiUses;
  for (MachineOperand &MO : MRI->use_nodbg_operands(Reg)) {
    if (MO.getParent()->isPHI())
      PhiUses.push_back(&MO);
    else
      Blocks.insert(MO.getParent()->getParent());
  }
  for (MachineOperand *MO : PhiUses) {
    MachineInstr *Phi = MO->getParent();
    MachineBasicBlock *Pred = Phi->getOperand(MO->getOperandNo() + 1).getMBB();
    MO->setReg(Clone(*Pred, Pred->getFirstTerminator()));
  }
  for (MachineBasicBlock *In : Blocks) {
    if (In != &MBB) {
      // Uses in the block of the definition can only be before MI in a loop
      // that doesn't include it.
      if (In != Def.getParent())
        ReplaceIn(*In, In->begin(), In->end());
      continue;
    }
    MachineBasicBlock::iterator After =
        std::next(MachineBasicBlock::iterator(MI));
    ReplaceIn(MBB, After, MBB.end());
    if (Def.getParent() != &MBB)
      ReplaceIn(MBB, MBB.begin(), After);
  }
  if (MRI->use_nodbg_empty(Reg))
    eraseConstant(Reg);
}

/// Whether MI can read ReadOnlyReg directly instead of the register in MO.
static bool canUseReadOnlyReg(const MachineOperand &MO, Register ReadOnlyReg,
                              const TargetInstrInfo &TII) {
  const MachineInstr &MI = *MO.getParent();
  if (!RISCVSFPU::getBaseInstr(MI.getOpcode()))
    return false;
  const TargetRegisterClass *RC =
      TII.getRegClass(MI.getDesc(), MO.getOperandNo());
  return RC && RC->contains(ReadOnlyReg);
}

/// Whether the user's code has an instruction that certainly writes L11. That
/// is normally -1.0. A function that needs the register for something else has
/// to restore it before it returns, but other code could be inlined into the
/// same function, or moved to where the other value still is.
static bool hasWriteOfL11(const MachineFunction &MF) {
  auto IsWrite = [](uint32_t Word) {
    return Word >> 24 == OP_SFPCONFIG && (Word >> 4 & 0xf) == 11;
  };
  for (const MachineBasicBlock &MBB : MF)
    for (const MachineInstr &MI : MBB) {
      SmallVector<uint32_t, 4> Words;
      if (MI.getOpcode() == RISCV::TT_TTINSN)
        Words.push_back(MI.getOperand(0).getImm());
      else if (MI.isInlineAsm())
        RISCVSFPU::parseInlineAsm(MI, Words);
      if (any_of(Words, IsWrite))
        return true;
    }
  return false;
}

/// Use L8 to L11 for the constants they hold. Instruction selection does the
/// same, but only if the use is in the same basic block, and not for L11.
bool RISCVSFPUConstants::useConstantRegs(MachineFunction &MF) {
  bool Changed = false;
  const bool CanUseL11 = !hasWriteOfL11(MF);
  for (MachineBasicBlock &MBB : MF)
    for (MachineInstr &MI : make_early_inc_range(MBB)) {
      if (MI.getOpcode() != RISCV::PseudoSFPLI)
        continue;
      Register ConstantReg =
          RISCVSFPU::getConstantReg(MI.getOperand(1).getImm());
      if (!ConstantReg || (ConstantReg == RISCV::LReg11 && !CanUseL11))
        continue;
      Register Reg = MI.getOperand(0).getReg();
      for (MachineOperand &MO :
           make_early_inc_range(MRI->use_nodbg_operands(Reg))) {
        if (!canUseReadOnlyReg(MO, ConstantReg, *TII))
          continue;
        MO.setReg(ConstantReg);
        MO.setIsKill(false);
        Changed = true;
      }
      if (MRI->use_nodbg_empty(Reg)) {
        eraseConstant(Reg);
        Changed = true;
      }
    }
  return Changed;
}

/// Whether MI might write one of L11 to L14, for example with an sfpconfig.
static bool canWriteReadOnlyReg(const MachineInstr &MI, MCRegister Reg,
                                const TargetRegisterInfo *TRI) {
  if (MI.modifiesRegister(Reg, TRI))
    return true;
  if (MI.getOpcode() != RISCV::TT_TTINSN)
    return canBeSFPUInstr(MI);
  switch (static_cast<uint32_t>(MI.getOperand(0).getImm()) >> 24) {
  case OP_MOP:
  case OP_REPLAY:
  case OP_SFPCONFIG:
  case OP_SFPLOADMACRO:
    return true;
  default:
    return false;
  }
}

/// Whether anything that can follow MI might write Reg.
static bool canBeWrittenAfter(const MachineInstr &MI, MCRegister Reg,
                              const TargetRegisterInfo *TRI) {
  auto CanWrite = [&](const MachineInstr &Other) {
    return canWriteReadOnlyReg(Other, Reg, TRI);
  };
  const MachineBasicBlock &MBB = *MI.getParent();
  if (any_of(make_range(std::next(MI.getIterator()), MBB.instr_end()),
             CanWrite))
    return true;
  df_iterator_default_set<const MachineBasicBlock *> Visited;
  for (const MachineBasicBlock *Succ : MBB.successors())
    for (const MachineBasicBlock *Reached : depth_first_ext(Succ, Visited))
      if (any_of(*Reached, CanWrite))
        return true;
  return false;
}

/// Read L8 to L15 directly instead of a copy, which readlreg makes. L11 to L14
/// can change, so only do that before the next instruction that might write
/// them.
bool RISCVSFPUConstants::useReadOnlyRegs(MachineFunction &MF) {
  const TargetRegisterInfo *TRI = MF.getSubtarget().getRegisterInfo();
  bool Changed = false;
  for (MachineBasicBlock &MBB : MF)
    for (MachineInstr &MI : make_early_inc_range(MBB)) {
      // The others read the configuration.
      if (MI.getOpcode() != RISCV::PseudoSFPMOV_CONFIG ||
          MI.getOperand(3).getImm() != MovAllLanes)
        continue;
      Register Reg = MI.getOperand(0).getReg();
      MCRegister ReadOnlyReg = RISCV::LReg0 + MI.getOperand(2).getImm();
      auto Replace = [&](MachineOperand &MO) {
        if (!canUseReadOnlyReg(MO, ReadOnlyReg, *TII))
          return;
        MO.setReg(ReadOnlyReg);
        MO.setIsKill(false);
        Changed = true;
      };
      if (!canBeWrittenAfter(MI, ReadOnlyReg, TRI)) {
        for (MachineOperand &MO :
             make_early_inc_range(MRI->use_nodbg_operands(Reg)))
          Replace(MO);
      } else {
        for (MachineInstr &Use : make_range(
                 std::next(MachineBasicBlock::iterator(MI)), MBB.end())) {
          for (MachineOperand &MO : Use.all_uses())
            if (MO.getReg() == Reg)
              Replace(MO);
          if (canWriteReadOnlyReg(Use, ReadOnlyReg, TRI))
            break;
        }
      }
      if (MRI->use_nodbg_empty(Reg)) {
        eraseConstant(Reg);
        Changed = true;
      }
    }
  return Changed;
}

/// Copy values into the fixed registers that some instructions read, if they
/// are also used by others. Machine CSE has removed these copies, which
/// restricts all uses to the fixed register, and even everything computed by
/// instructions that overwrite the value.
bool RISCVSFPUConstants::copyFixedOperands(MachineFunction &MF) {
  RegSet Copied;
  for (MachineBasicBlock &MBB : MF)
    for (MachineInstr &MI : MBB) {
      if (!RISCVSFPU::getBaseInstr(MI.getOpcode()))
        continue;
      for (MachineOperand &MO : MI.explicit_uses()) {
        if (!isVirtualSFPUReg(MO, *MRI) || MRI->hasOneNonDBGUse(MO.getReg()))
          continue;
        const TargetRegisterClass *RC =
            TII->getRegClass(MI.getDesc(), MO.getOperandNo());
        if (!RC || RC->getNumRegs() != 1)
          continue;
        Register New = MRI->createVirtualRegister(RC);
        BuildMI(MBB, MI, MI.getDebugLoc(), TII->get(TargetOpcode::COPY), New)
            .addReg(MO.getReg());
        Copied.insert(MO.getReg());
        MO.setReg(New);
        MO.setIsKill(false);
      }
    }
  for (Register Reg : Copied)
    MRI->recomputeRegClass(Reg);
  return !Copied.empty();
}

/// Remove the constant Reg, which is not used anymore.
void RISCVSFPUConstants::eraseConstant(Register Reg) {
  MRI->markUsesInDebugValueAsUndef(Reg);
  MRI->getVRegDef(Reg)->eraseFromParent();
}

bool RISCVSFPUConstants::run(MachineFunction &MF) {
  const auto &STI = MF.getSubtarget<RISCVSubtarget>();
  if (!STI.hasVendorXTTTensixBH())
    return false;
  MRI = &MF.getRegInfo();
  TII = STI.getInstrInfo();
  IsMasked = MF.getFunction()
                 .getFnAttribute(RISCVSFPU::LaneFlagsAttr)
                 .getValueAsString() == "masked";
  if (IsMasked)
    computeAllEnabled(MF);

  // Every change ends the live range of a constant at an instruction with too
  // many live values and doesn't make another one longer, so this ends.
  const unsigned NumRegs = RISCV::SFPRRegClass.getNumRegs();
  bool Changed = false;
  for (MachineBasicBlock &MBB : MF)
    for (MachineInstr &MI : MBB) {
      if (MI.getOpcode() != RISCV::PseudoSFPMOV)
        continue;
      Register Reg = MI.getOperand(2).getReg();
      if (!Reg.isVirtual() || !MRI->hasOneNonDBGUse(Reg) ||
          !isConstantMerge(MI, Reg))
        continue;
      MachineInstr *Def = MRI->getVRegDef(Reg);
      if (Def->getOpcode() != RISCV::PseudoSFPLI)
        continue;
      foldConstantMerge(MI, *Def, *TII);
      eraseConstant(Reg);
      Changed = true;
    }

  Changed |= useConstantRegs(MF);
  Changed |= useReadOnlyRegs(MF);

  auto Update = [&] {
    computeLiveIn(MF);
    if (IsMasked)
      findReloadable(MF);
  };
  Update();
  for (MachineBasicBlock &MBB : MF) {
    while (true) {
      MachineInstr *At = nullptr;
      Register Reg;
      walk(MBB, [&](MachineInstr &MI, const RegSet &Live) {
        // Copies often need one more register. The allocator then finds others
        // to load again if it is allowed to do that.
        const bool IsFull = Live.size() > NumRegs;
        if (!IsFull && !(IsMasked && Live.size() == NumRegs))
          return true;
        Reg = findConstant(MI, Live, IsFull);
        if (!Reg && IsFull)
          Reg = findConstant(MI, Live, IsFull, /*CanCopy=*/true);
        if (!Reg && IsFull)
          Reg = findRecomputable(MI, Live);
        At = &MI;
        return !Reg;
      });
      if (!Reg)
        break;
      reload(Reg, *At);
      Update();
      Changed = true;
    }
  }
  if (IsMasked)
    Changed |= allowReloads(MF);
  Changed |= copyFixedOperands(MF);
  return Changed;
}

PushDecoder::PushDecoder(const MachineFunction &MF)
    : STI(MF.getSubtarget<RISCVSubtarget>()), TII(*STI.getInstrInfo()),
      Emitter(MF.getTarget().getTarget().createMCCodeEmitter(TII,
                                                             MF.getContext())) {
}

PushDecoder::~PushDecoder() = default;

/// Encode an SFPU instruction or pseudo-instruction, with all registers. Return
/// nothing if MI is something else.
std::optional<TensixWord> PushDecoder::getWord(const MachineInstr &MI) const {
  MCInst Inst;
  if (isBaseInstr(MI.getOpcode())) {
    Inst.setOpcode(MI.getOpcode());
    for (const MachineOperand &MO : MI.explicit_operands())
      Inst.addOperand(MO.isReg() ? MCOperand::createReg(MO.getReg())
                                 : MCOperand::createImm(MO.getImm()));
  } else if (!lowerToMCInst(MI, Inst, TII)) {
    return std::nullopt;
  }

  TensixWord Word;
  const MCInstrDesc &Desc = TII.get(Inst.getOpcode());
  if (Inst.getNumOperands() != Desc.getNumOperands())
    reportFatalInternalError(
        "SFPU instructions: a pseudo-instruction doesn't have "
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
  Emitter->encodeInstruction(Inst, Bytes, Fixups, STI);
  assert(Bytes.size() == 4 && Fixups.empty() && "Not an SFPU instruction");
  // See TT_TTINSN.
  Word.Bits = llvm::rotr(support::endian::read32le(Bytes.data()), 2);
  return Word;
}

/// Find out what the inline assembly MI pushes.
void PushDecoder::getInlineAsm(const MachineInstr &MI,
                               SmallVectorImpl<Push> &Out) const {
  SmallVector<uint32_t, 4> Words;
  if (!parseInlineAsm(MI, Words)) {
    Out.push_back({std::nullopt, /*IsSequence=*/true, /*IsUsers=*/true});
    return;
  }
  for (uint32_t Word : Words)
    Out.push_back({TensixWord{Word}, /*IsSequence=*/false, /*IsUsers=*/true});
}

/// Whether MI stores a word that isn't known to the instruction buffer.
bool PushDecoder::isStoreToCoprocessor(const MachineInstr &MI) const {
  if (!MI.mayStore() || MI.isCall() || MI.isInlineAsm())
    return false;
  // Every store that is made from IR has a memory operand, so this was made by
  // something that expands a pseudo-instruction.
  if (MI.getOpcode() == RISCV::SW && MI.memoperands_empty())
    return true;
  return any_of(MI.memoperands(), [&](const MachineMemOperand *MMO) {
    if (MMO->getFlags() & MOTensixPush)
      return true;
    return MMO->isVolatile() && MMO->getValue() &&
           getStoreTarget(MMO->getValue(), STI.getTensixInstrBufAddress()) ==
               StoreTarget::InstrBuf;
  });
}

/// Append what MI pushes to the coprocessor to Out.
void PushDecoder::getPushes(const MachineInstr &MI,
                            SmallVectorImpl<Push> &Out) const {
  if (MI.isInlineAsm())
    return getInlineAsm(MI, Out);
  if (MI.isMetaInstruction() || MI.getOpcode() == TargetOpcode::INIT_UNDEF)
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
  // Don't silently ignore an instruction that should be known here.
  for (const MachineOperand &MO : MI.explicit_operands())
    if (MO.isReg() && RISCV::SFPRAnyRegClass.contains(MO.getReg()))
      reportFatalInternalError(
          Twine("SFPU instructions: no base instruction is known for ") +
          TII.getName(MI.getOpcode()));
}
