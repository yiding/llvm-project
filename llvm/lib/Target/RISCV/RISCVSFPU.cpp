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
#include "llvm/ADT/PostOrderIterator.h"
#include "llvm/ADT/SmallSet.h"
#include "llvm/ADT/StringSwitch.h"
#include "llvm/Analysis/ValueTracking.h"
#include "llvm/CodeGen/MachineFunctionPass.h"
#include "llvm/CodeGen/MachineInstrBuilder.h"
#include "llvm/CodeGen/MachineScheduler.h"
#include "llvm/IR/DiagnosticInfo.h"
#include "llvm/IR/Operator.h"
#include "llvm/MC/MCInst.h"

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

void RISCVSFPU::expandLoadImm(MachineBasicBlock &MBB,
                              MachineBasicBlock::iterator MBBI,
                              const TargetInstrInfo &TII) {
  DebugLoc DL = MBBI->getDebugLoc();
  Register DstReg = MBBI->getOperand(0).getReg();
  bool IsMerge = MBBI->getOpcode() == RISCV::PseudoSFPLI_MERGE;
  Register OldReg = IsMerge ? DstReg : Register(RISCV::NoRegister);
  uint32_t Value = MBBI->getOperand(IsMerge ? 2 : 1).getImm();

  const MCInstrDesc &Load = TII.get(RISCV::PseudoSFPLOADI);
  unsigned Imm, Mod;
  if (getSingleLoadImm(Value, Imm, Mod)) {
    BuildMI(MBB, MBBI, DL, Load, DstReg).addReg(OldReg).addImm(Imm).addImm(Mod);
  } else {
    BuildMI(MBB, MBBI, DL, Load, DstReg)
        .addReg(OldReg)
        .addImm(Value & 0xffff)
        .addImm(LoadUShort);
    BuildMI(MBB, MBBI, DL, Load, DstReg)
        .addReg(DstReg)
        .addImm(Value >> 16)
        .addImm(LoadUpper);
  }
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
    F.getContext().diagnose(DiagnosticInfoRegAllocFailure(Msg, F, DL));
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
  auto Diagnose = [&](unsigned Reg, const DebugLoc &DL) {
    const Function &F = MF.getFunction();
    F.getContext().diagnose(DiagnosticInfoRegAllocFailure(
        "the value of L" + Twine(Reg) +
            " can't stay in this register, because it is also needed for "
            "another value",
        F, DL));
  };

  for (const MachineBasicBlock &MBB : MF) {
    // Which marker each register had last, without changes since then. At the
    // start or after a call registers have the values that get takes.
    MarkerKind Last[8];
    std::fill(std::begin(Last), std::end(Last),
              &MBB == &MF.front() ? MarkerKind::Get : MarkerKind::None);
    for (const MachineInstr &MI : MBB) {
      MarkerKind Kind = getMarkerKind(MI.getOpcode());
      if (Kind != MarkerKind::None) {
        unsigned Reg = MI.getOperand(0).getReg() - RISCV::LReg0;
        if ((Kind == MarkerKind::Take && Last[Reg] != MarkerKind::Hold) ||
            (Kind == MarkerKind::Get && Last[Reg] != MarkerKind::Get))
          return Diagnose(Reg, MI.getDebugLoc());
        Last[Reg] = Kind;
        continue;
      }
      if (MI.isCall()) {
        std::fill(std::begin(Last), std::end(Last), MarkerKind::Get);
        continue;
      }
      for (unsigned Reg = 0; Reg != 8; ++Reg) {
        if (!MI.modifiesRegister(RISCV::LReg0 + Reg, TRI))
          continue;
        if (Last[Reg] == MarkerKind::Keep)
          return Diagnose(Reg, MI.getDebugLoc());
        Last[Reg] = MarkerKind::None;
      }
    }
  }
}

bool RISCVSFPU::parseInlineAsm(
    StringRef Asm, function_ref<std::optional<int64_t>(unsigned)> GetOperand,
    SmallVectorImpl<uint32_t> &Words) {
  while (!Asm.empty()) {
    StringRef Line;
    std::tie(Line, Asm) = Asm.split('\n');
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
        return false;
    }
  }
  return true;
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
      Words);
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
class RISCVSFPUConstants {
  MachineRegisterInfo *MRI = nullptr;
  const TargetInstrInfo *TII = nullptr;
  DenseMap<const MachineBasicBlock *, RegSet> LiveIn;

  RegSet getLiveOut(const MachineBasicBlock &MBB);
  template <typename Fn> RegSet walk(MachineBasicBlock &MBB, Fn Visit);
  void computeLiveIn(MachineFunction &MF);
  Register findConstant(MachineInstr &MI, const RegSet &Live);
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

/// Find the constant in Live that is not used for the longest time after MI.
/// Loading it later has to make it dead at another instruction that isn't only
/// such a load, or this would never end.
Register RISCVSFPUConstants::findConstant(MachineInstr &MI,
                                          const RegSet &Live) {
  RegSet Constants;
  for (Register Reg : Live)
    if (MRI->getVRegDef(Reg)->getOpcode() == RISCV::PseudoSFPLI)
      Constants.insert(Reg);

  MachineBasicBlock &MBB = *MI.getParent();
  bool IsFirst = true;
  for (const MachineInstr &Next :
       make_range(std::next(MachineBasicBlock::iterator(MI)), MBB.end())) {
    if (Next.isDebugInstr() || Next.getOpcode() == RISCV::PseudoSFPLI)
      continue;
    if (Next.isTerminator())
      break;
    for (const MachineOperand &MO : Next.all_uses())
      if (IsFirst ? !isConstantMerge(Next, MO.getReg()) : Constants.size() > 1)
        Constants.erase(MO.getReg());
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

/// Change all uses of the constant Reg that can be reached from MI to use a new
/// register, which is set just before the first of them in each basic block.
void RISCVSFPUConstants::reload(Register Reg, MachineInstr &MI) {
  MachineInstr &Def = *MRI->getVRegDef(Reg);
  MachineBasicBlock &MBB = *MI.getParent();

  auto Clone = [&](MachineBasicBlock &To, MachineBasicBlock::iterator Before) {
    Register New = MRI->createVirtualRegister(MRI->getRegClass(Reg));
    TII->reMaterialize(To, Before, New, 0, Def);
    return New;
  };
  auto ReplaceIn = [&](MachineBasicBlock &In, MachineBasicBlock::iterator Begin,
                       MachineBasicBlock::iterator End) {
    Register New;
    for (MachineInstr &Use : make_range(Begin, End)) {
      if (Use.isPHI() || Use.isDebugInstr() || !Use.readsRegister(Reg, nullptr))
        continue;
      if (isConstantMerge(Use, Reg)) {
        foldConstantMerge(Use, Def, *TII);
        continue;
      }
      if (!New)
        New = Clone(In, Use);
      for (MachineOperand &MO : Use.all_uses())
        if (MO.getReg() == Reg)
          MO.setReg(New);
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

/// Use L8 to L11 for the constants they hold. Instruction selection does the
/// same, but only if the use is in the same basic block.
bool RISCVSFPUConstants::useConstantRegs(MachineFunction &MF) {
  bool Changed = false;
  for (MachineBasicBlock &MBB : MF)
    for (MachineInstr &MI : make_early_inc_range(MBB)) {
      if (MI.getOpcode() != RISCV::PseudoSFPLI)
        continue;
      Register ConstantReg =
          RISCVSFPU::getConstantReg(MI.getOperand(1).getImm());
      if (!ConstantReg)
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
      for (MachineInstr &Use :
           make_range(std::next(MachineBasicBlock::iterator(MI)), MBB.end())) {
        for (MachineOperand &MO : Use.all_uses())
          if (MO.getReg() == Reg && canUseReadOnlyReg(MO, ReadOnlyReg, *TII)) {
            MO.setReg(ReadOnlyReg);
            MO.setIsKill(false);
            Changed = true;
          }
        if (Use.modifiesRegister(ReadOnlyReg, TRI) || canBeSFPUInstr(Use))
          break;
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

  computeLiveIn(MF);
  for (MachineBasicBlock &MBB : MF) {
    while (true) {
      MachineInstr *At = nullptr;
      Register Reg;
      walk(MBB, [&](MachineInstr &MI, const RegSet &Live) {
        if (Live.size() <= NumRegs)
          return true;
        Reg = findConstant(MI, Live);
        At = &MI;
        return !Reg;
      });
      if (!Reg)
        break;
      reload(Reg, *At);
      computeLiveIn(MF);
      Changed = true;
    }
  }
  Changed |= copyFixedOperands(MF);
  return Changed;
}
