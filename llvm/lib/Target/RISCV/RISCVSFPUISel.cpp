//===-- RISCVSFPUISel.cpp - Instruction selection for the Tensix SFPU -----===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// The parts of RISCVTargetLowering and RISCVDAGToDAGISel for the vector unit
// (SFPU) of Tenstorrent's Tensix coprocessor.
//
// Only intrinsics operate on SFPU values. Everything else is rejected in LLVM
// IR by RISCVCheckSFPU.cpp. What gets here anyway, for example because a larger
// vector was split, is an error too.
//
//===----------------------------------------------------------------------===//

#include "RISCVISelDAGToDAG.h"
#include "RISCVISelLowering.h"
#include "RISCVMachineFunctionInfo.h"
#include "RISCVSFPU.h"
#include "RISCVSelectionDAGInfo.h"
#include "llvm/CodeGen/SelectionDAGNodes.h"
#include "llvm/IR/DiagnosticInfo.h"
#include "llvm/IR/IntrinsicsRISCV.h"

using namespace llvm;
using RISCVSFPU::isSFPUType;

/// Report an error for DL. An operation is often split up before it is found to
/// be unsupported, so only report the first one in each function.
static void diagnose(SelectionDAG &DAG, const SDLoc &DL, const Twine &Msg) {
  MachineFunction &MF = DAG.getMachineFunction();
  auto *RVFI = MF.getInfo<RISCVMachineFunctionInfo>();
  if (RVFI->hasSFPUError())
    return;
  RVFI->setHasSFPUError();
  DAG.getContext()->diagnose(
      DiagnosticInfoUnsupported(MF.getFunction(), Msg, DL.getDebugLoc()));
}

/// Replace the results of Op by undefined values, but keep its chain.
static SDValue getUndefResults(SDValue Op, SelectionDAG &DAG) {
  SDLoc DL(Op);
  SmallVector<SDValue, 2> Results;
  for (EVT VT : Op->values())
    Results.push_back(VT == MVT::Other ? Op.getOperand(0) : DAG.getUNDEF(VT));
  return DAG.getMergeValues(Results, DL);
}

void RISCVTargetLowering::addSFPUOperationActions() {
  for (MVT VT : {MVT::v32i32, MVT::v32f32}) {
    for (unsigned Op = 0; Op < ISD::BUILTIN_OP_END; ++Op)
      setOperationAction(Op, VT, Expand);
    for (MVT Other : MVT::fixedlen_vector_valuetypes()) {
      setTruncStoreAction(VT, Other, Expand);
      setTruncStoreAction(Other, VT, Expand);
      setLoadExtAction({ISD::EXTLOAD, ISD::SEXTLOAD, ISD::ZEXTLOAD}, VT, Other,
                       Expand);
      setLoadExtAction({ISD::EXTLOAD, ISD::SEXTLOAD, ISD::ZEXTLOAD}, Other, VT,
                       Expand);
    }

    setOperationAction({ISD::UNDEF, ISD::POISON, ISD::FREEZE, ISD::BITCAST}, VT,
                       Legal);
    setOperationAction(ISD::SELECT, VT, Custom);

    // Only to report an error.
    setOperationAction({ISD::ADD,
                        ISD::SUB,
                        ISD::AND,
                        ISD::OR,
                        ISD::XOR,
                        ISD::FADD,
                        ISD::FSUB,
                        ISD::FMUL,
                        ISD::FNEG,
                        ISD::BUILD_VECTOR,
                        ISD::LOAD,
                        ISD::STORE,
                        ISD::EXTRACT_VECTOR_ELT,
                        ISD::INSERT_VECTOR_ELT,
                        ISD::EXTRACT_SUBVECTOR,
                        ISD::INSERT_SUBVECTOR,
                        ISD::CONCAT_VECTORS,
                        ISD::VECTOR_SHUFFLE,
                        ISD::VSELECT,
                        ISD::SETCC,
                        ISD::MUL,
                        ISD::SDIV,
                        ISD::UDIV,
                        ISD::SREM,
                        ISD::UREM,
                        ISD::SHL,
                        ISD::SRL,
                        ISD::SRA,
                        ISD::FDIV,
                        ISD::FREM,
                        ISD::SINT_TO_FP,
                        ISD::UINT_TO_FP,
                        ISD::FP_TO_SINT,
                        ISD::FP_TO_UINT,
                        ISD::FMA,
                        ISD::FMINNUM,
                        ISD::FMAXNUM,
                        ISD::FMINIMUM,
                        ISD::FMAXIMUM,
                        ISD::FMINIMUMNUM,
                        ISD::FMAXIMUMNUM,
                        ISD::FABS,
                        ISD::FCOPYSIGN,
                        ISD::FCANONICALIZE,
                        ISD::FSQRT,
                        ISD::FCBRT,
                        ISD::FSIN,
                        ISD::FCOS,
                        ISD::FTAN,
                        ISD::FASIN,
                        ISD::FACOS,
                        ISD::FATAN,
                        ISD::FATAN2,
                        ISD::FSINH,
                        ISD::FCOSH,
                        ISD::FTANH,
                        ISD::FPOW,
                        ISD::FPOWI,
                        ISD::FLDEXP,
                        ISD::FLOG,
                        ISD::FLOG2,
                        ISD::FLOG10,
                        ISD::FEXP,
                        ISD::FEXP2,
                        ISD::FEXP10,
                        ISD::FFLOOR,
                        ISD::FCEIL,
                        ISD::FTRUNC,
                        ISD::FRINT,
                        ISD::FNEARBYINT,
                        ISD::FROUND,
                        ISD::FROUNDEVEN},
                       VT, Custom);
  }
  setOperationAction(
      {ISD::INTRINSIC_WO_CHAIN, ISD::INTRINSIC_W_CHAIN, ISD::INTRINSIC_VOID},
      MVT::Other, Custom);
}

SDValue RISCVTargetLowering::lowerSFPUIntrinsic(SDValue Op,
                                                SelectionDAG &DAG) const {
  bool HasChain = Op.getOpcode() != ISD::INTRINSIC_WO_CHAIN;
  ArrayRef<SDUse> Args = Op->ops().drop_front(HasChain ? 2 : 1);
  auto Imm = [&](unsigned Idx) {
    return cast<ConstantSDNode>(Args[Idx])->getSExtValue();
  };
  // Check that an operand can be encoded, and that the modifier doesn't have
  // effects that the intrinsic doesn't describe.
  bool Valid = true;

  switch (Op.getConstantOperandVal(HasChain ? 1 : 0)) {
  default:
    return SDValue();
  case Intrinsic::riscv_tt_sfp_assign_lv: {
    // Drop the chain so that this can be combined with the operation that
    // computes the new value. Nothing in a function changes the lane flags yet.
    SDLoc DL(Op);
    SDValue Merge = DAG.getNode(RISCVISD::SFPU_ASSIGN_LV, DL, Op.getValueType(),
                                Args[0], Args[1]);
    return DAG.getMergeValues({Merge, Op.getOperand(0)}, DL);
  }
  case Intrinsic::riscv_tt_sfp_load:
    // 14 and 15 only load half of a register.
    Valid = isUInt<4>(Imm(0)) && Imm(0) < 14 && isUInt<3>(Imm(1)) &&
            isUInt<13>(Imm(2));
    break;
  case Intrinsic::riscv_tt_sfp_store:
    Valid = isUInt<4>(Imm(1)) && isUInt<3>(Imm(2)) && isUInt<13>(Imm(3));
    break;
  case Intrinsic::riscv_tt_sfp_loadi:
    Valid = is_contained({0, 1, 2, 4}, Imm(0)) && isUInt<16>(Imm(1));
    break;
  case Intrinsic::riscv_tt_sfp_loadi_half:
    Valid = is_contained({8, 10}, Imm(1)) && isUInt<16>(Imm(2));
    break;
  case Intrinsic::riscv_tt_sfp_mad:
    // 4 and 8 take a register number from L7.
    Valid = isUInt<2>(Imm(3));
    break;
  case Intrinsic::riscv_tt_sfp_mul:
  case Intrinsic::riscv_tt_sfp_add:
    Valid = isUInt<2>(Imm(2));
    break;
  case Intrinsic::riscv_tt_sfp_iadd:
    Valid = Imm(2) == 4 || Imm(2) == 6;
    break;
  case Intrinsic::riscv_tt_sfp_iadd_i:
    Valid = isInt<12>(Imm(1)) && Imm(2) == 5;
    break;
  case Intrinsic::riscv_tt_sfp_mov:
    Valid = isUInt<1>(Imm(1));
    break;
  }
  if (Valid)
    return Op;

  diagnose(DAG, SDLoc(Op), "invalid immediate operand of an SFPU intrinsic");
  return Op.getOpcode() == ISD::INTRINSIC_VOID ? Op.getOperand(0)
                                               : getUndefResults(Op, DAG);
}

SDValue RISCVTargetLowering::lowerSFPUOperation(SDValue Op,
                                                SelectionDAG &DAG) const {
  switch (Op.getOpcode()) {
  case ISD::INTRINSIC_WO_CHAIN:
  case ISD::INTRINSIC_W_CHAIN:
  case ISD::INTRINSIC_VOID:
    return lowerSFPUIntrinsic(Op, DAG);
  }

  // Everything else is only here because of the type of a value.
  auto IsSFPU = [](EVT VT) { return isSFPUType(VT); };
  if (none_of(Op->values(), IsSFPU) && none_of(Op->op_values(), [&](SDValue V) {
        return IsSFPU(V.getValueType());
      }))
    return SDValue();

  SDLoc DL(Op);
  EVT VT = Op.getValueType();
  switch (Op.getOpcode()) {
  case ISD::SELECT:
    // The same for all lanes, so this is a branch.
    return DAG.getBitcast(
        VT, DAG.getNode(RISCVISD::SELECT_CC, DL, MVT::v32i32,
                        {Op.getOperand(0),
                         DAG.getConstant(0, DL, Subtarget.getXLenVT()),
                         DAG.getCondCode(ISD::SETNE),
                         DAG.getBitcast(MVT::v32i32, Op.getOperand(1)),
                         DAG.getBitcast(MVT::v32i32, Op.getOperand(2))}));
  case ISD::LOAD:
  case ISD::STORE:
    diagnose(DAG, DL,
             "SFPU values can't be loaded from or stored to memory, "
             "and must stay in registers");
    break;
  default:
    diagnose(DAG, DL,
             RISCVSFPU::getUnsupportedMessage(Op->getOperationName(&DAG)));
    break;
  }
  if (Op.getOpcode() == ISD::STORE)
    return Op.getOperand(0);
  return getUndefResults(Op, DAG);
}

bool RISCVTargetLowering::diagnoseSFPUCallValues(ArrayRef<ISD::InputArg> Ins,
                                                 ArrayRef<ISD::OutputArg> Outs,
                                                 const SDLoc &DL,
                                                 SelectionDAG &DAG) const {
  if (none_of(Ins, [](const auto &Arg) { return isSFPUType(Arg.VT); }) &&
      none_of(Outs, [](const auto &Arg) { return isSFPUType(Arg.VT); }))
    return false;
  diagnose(DAG, DL,
           "SFPU values can't be passed to or returned from a function that is "
           "not inlined");
  return true;
}

/// Ordinary data must not become an SFPU value, for example the words of a copy
/// that was split by RISCVCheckSFPU.
bool RISCVTargetLowering::canMergeStoresTo(unsigned AddressSpace, EVT MemVT,
                                           const MachineFunction &MF) const {
  return !Subtarget.hasVendorXTTTensixBH() || !isSFPUType(MemVT);
}

static SDValue getLoadImm(uint32_t Value, EVT VT, const SDLoc &DL,
                          SelectionDAG &DAG) {
  return DAG.getNode(
      RISCVISD::SFPU_LI, DL, VT,
      DAG.getSignedTargetConstant(static_cast<int32_t>(Value), DL, MVT::i32));
}

/// Return SFPU_LI for the intrinsic loadi, or a loadi.half of another constant.
/// So a constant is one node and one instruction until after register
/// allocation, no matter how many are needed to load it.
static SDValue combineLoadImm(SDNode *N, SelectionDAG &DAG) {
  SDLoc DL(N);
  EVT VT = N->getValueType(0);
  switch (N->getConstantOperandVal(0)) {
  case Intrinsic::riscv_tt_sfp_loadi: {
    uint64_t Mod = N->getConstantOperandVal(1),
             Imm = N->getConstantOperandVal(2);
    uint32_t Value;
    if (isUInt<16>(Imm) && RISCVSFPU::getLoadImmValue(Mod, Imm, Value))
      return getLoadImm(Value, VT, DL, DAG);
    break;
  }
  case Intrinsic::riscv_tt_sfp_loadi_half: {
    SDValue Old = N->getOperand(1);
    uint64_t Mod = N->getConstantOperandVal(2),
             Imm = N->getConstantOperandVal(3);
    if (Old.getOpcode() != RISCVISD::SFPU_LI || !isUInt<16>(Imm))
      break;
    uint32_t Value = Old.getConstantOperandVal(0);
    if (Mod == 8)
      return getLoadImm((Value & 0xffff) | (Imm << 16), VT, DL, DAG);
    if (Mod == 10)
      return getLoadImm((Value & 0xffff0000) | Imm, VT, DL, DAG);
    break;
  }
  }
  return SDValue();
}

SDValue RISCVTargetLowering::performSFPUCombine(SDNode *N,
                                                SelectionDAG &DAG) const {
  switch (N->getOpcode()) {
  case RISCVISD::SFPU_ASSIGN_LV: {
    // Look through a change of type, so that the operation before it can be
    // selected together with this.
    SDValue New = N->getOperand(1);
    if (New.getOpcode() != ISD::BITCAST || !New.hasOneUse() ||
        !isSFPUType(New.getOperand(0).getValueType()))
      break;
    SDLoc DL(N);
    New = New.getOperand(0);
    EVT VT = New.getValueType();
    return DAG.getBitcast(N->getValueType(0),
                          DAG.getNode(RISCVISD::SFPU_ASSIGN_LV, DL, VT,
                                      DAG.getBitcast(VT, N->getOperand(0)),
                                      New));
  }
  case ISD::INTRINSIC_WO_CHAIN:
    return combineLoadImm(N, DAG);
  case ISD::BITCAST: {
    SDValue Src = N->getOperand(0);
    if (Src.getOpcode() == RISCVISD::SFPU_LI && isSFPUType(N->getValueType(0)))
      return getLoadImm(Src.getConstantOperandVal(0), N->getValueType(0),
                        SDLoc(N), DAG);
    break;
  }
  case ISD::BUILD_VECTOR:
  case ISD::INSERT_VECTOR_ELT:
    // Without scalar floating point the operands of these can't be legalized,
    // so handle them before that.
    if (N->getValueType(0) == MVT::v32f32 && !isTypeLegal(MVT::f32))
      return lowerSFPUOperation(SDValue(N, 0), DAG);
    break;
  }
  return SDValue();
}

bool RISCVSFPU::isMergedNearby(const SDNode *N) {
  // A larger distance rarely saves an instruction, but makes register
  // allocation fail more often.
  const unsigned MaxDistance = 2;
  if (!N->hasNUsesOfValue(1, 0))
    return false;
  for (const SDUse &Use : N->uses())
    if (Use.getResNo() == 0)
      return Use.getUser()->getIROrder() <= N->getIROrder() + MaxDistance;
  return false;
}

/// Select an operand that can be any SFPU register, including those that hold
/// constants.
bool RISCVDAGToDAGISel::selectSFPUSrc(SDValue N, SDValue &Src) {
  Src = N;
  if (N.getOpcode() != RISCVISD::SFPU_LI)
    return true;
  if (Register Reg = RISCVSFPU::getConstantReg(N.getConstantOperandVal(0)))
    Src = CurDAG->getRegister(Reg, N.getValueType());
  return true;
}
