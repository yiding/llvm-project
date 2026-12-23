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
#include "llvm/CodeGen/MachineInstr.h"
#include "llvm/CodeGen/ValueTypes.h"

namespace llvm {

class Function;
class MCInst;
class ScheduleDAGMutation;
class SDLoc;
class SDNode;
class SDValue;
class SelectionDAG;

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

/// Replace the intrinsics that read and write registers by name by values that
/// are fixed to these registers where that matters.
bool lowerNamedRegisters(Function &F);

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
