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
#include "llvm/Support/SaveAndRestore.h"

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
  // Arguments have no place.
  const DebugLoc &Loc = DL.getDebugLoc();
  DAG.getContext()->diagnose(DiagnosticInfoUnsupported(
      MF.getFunction(), Msg + RISCVSFPU::getInlinedAt(Loc),
      Loc ? DiagnosticLocation(Loc)
          : DiagnosticLocation(MF.getFunction().getSubprogram())));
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

SDValue RISCVSFPU::getInstrBuf(const SDLoc &DL, SelectionDAG &DAG) {
  const auto &ST = DAG.getSubtarget<RISCVSubtarget>();
  return DAG.getConstant(ST.getTensixInstrBufAddress(), DL, MVT::i32);
}

namespace {
/// The immediate of an SFPU intrinsic that can also be known only at run time.
struct SFPUImm {
  /// The argument of the intrinsic.
  unsigned Arg;
  /// Its place in the instruction.
  unsigned Shift, Width;
  /// The values allowed for a constant.
  int Min, Max;
};
} // namespace

static std::optional<SFPUImm> getSFPUImm(unsigned IntNo) {
  switch (IntNo) {
  default:
    return std::nullopt;
  case Intrinsic::riscv_tt_sfp_load:
    return {{2, 0, 13, 0, 8191}};
  case Intrinsic::riscv_tt_sfp_load_half:
  case Intrinsic::riscv_tt_sfp_store:
    return {{3, 0, 13, 0, 8191}};
  case Intrinsic::riscv_tt_sfp_loadi:
    return {{1, 0, 16, 0, 65535}};
  case Intrinsic::riscv_tt_sfp_loadi_half:
    return {{2, 0, 16, 0, 65535}};
  case Intrinsic::riscv_tt_sfp_muli:
  case Intrinsic::riscv_tt_sfp_addi:
    return {{1, 8, 16, 0, 65535}};
  case Intrinsic::riscv_tt_sfp_iadd_i:
  case Intrinsic::riscv_tt_sfp_shft_i:
    return {{1, 12, 12, -2048, 2047}};
  case Intrinsic::riscv_tt_sfp_cc_iadd_i_setcc:
    return {{2, 12, 12, -2048, 2047}};
  case Intrinsic::riscv_tt_sfp_divp2:
    // The hardware only reads 8 bits.
    return {{1, 12, 12, -128, 255}};
  case Intrinsic::riscv_tt_sfp_setexp_i:
    return {{1, 12, 8, 0, 255}};
  case Intrinsic::riscv_tt_sfp_setman_i:
    return {{1, 12, 12, 0, 4095}};
  case Intrinsic::riscv_tt_sfp_setsgn_i:
    return {{1, 12, 1, 0, 1}};
  case Intrinsic::riscv_tt_sfp_stochrnd_descale_i:
  case Intrinsic::riscv_tt_sfp_stochrnd_descale_i_rand:
    return {{1, 16, 5, 0, 31}};
  case Intrinsic::riscv_tt_sfp_writeconfig_i:
    return {{0, 8, 16, 0, 65535}};
  }
}

/// Check the modifiers of an intrinsic. Return what is wrong with them, or an
/// empty string. Imm returns the value of a constant argument.
static StringRef checkSFPUModifiers(unsigned IntNo,
                                    function_ref<int64_t(unsigned)> Imm) {
  const StringRef Invalid = "invalid modifier of an SFPU intrinsic";
  const StringRef SetsFlags =
      "this modifier of an SFPU intrinsic changes the lane flags, which needs "
      "another intrinsic (llvm.riscv.tt.sfp.cc.*.setcc)";
  auto Check = [&](unsigned Arg, std::initializer_list<int64_t> Valid) {
    return is_contained(Valid, Imm(Arg)) ? StringRef() : Invalid;
  };

  switch (IntNo) {
  default:
    return "";
  case Intrinsic::riscv_tt_sfp_load:
    // 14 and 15 only load half of a register.
    return isUInt<4>(Imm(0)) && Imm(0) < 14 && isUInt<3>(Imm(1)) ? "" : Invalid;
  case Intrinsic::riscv_tt_sfp_load_half:
    return (Imm(1) == 14 || Imm(1) == 15) && isUInt<3>(Imm(2)) ? "" : Invalid;
  case Intrinsic::riscv_tt_sfp_store:
    return isUInt<4>(Imm(1)) && isUInt<3>(Imm(2)) ? "" : Invalid;
  case Intrinsic::riscv_tt_sfp_loadi:
    return Check(0, {0, 1, 2, 4});
  case Intrinsic::riscv_tt_sfp_loadi_half:
    return Check(1, {8, 10});

  case Intrinsic::riscv_tt_sfp_mad:
    // 4 and 8 take a register number from L7.
    return Check(3, {0, 1, 2, 3});
  case Intrinsic::riscv_tt_sfp_mul:
  case Intrinsic::riscv_tt_sfp_add:
    return Check(2, {0, 1, 2, 3});
  case Intrinsic::riscv_tt_sfp_muli:
  case Intrinsic::riscv_tt_sfp_addi:
  case Intrinsic::riscv_tt_sfp_setexp:
  case Intrinsic::riscv_tt_sfp_shft:
    return Check(2, {0, 2});
  case Intrinsic::riscv_tt_sfp_mul24:
  case Intrinsic::riscv_tt_sfp_divp2:
    return Check(2, {0, 1});
  case Intrinsic::riscv_tt_sfp_iadd:
    return is_contained({0, 2, 8, 10}, Imm(2)) ? SetsFlags : Check(2, {4, 6});
  case Intrinsic::riscv_tt_sfp_iadd_i:
    return is_contained({1, 9}, Imm(2)) ? SetsFlags : Check(2, {5});
  case Intrinsic::riscv_tt_sfp_shft_i:
    return Check(2, {5, 7});
  case Intrinsic::riscv_tt_sfp_mov:
  case Intrinsic::riscv_tt_sfp_abs:
  case Intrinsic::riscv_tt_sfp_exman:
    return Check(1, {0, 1});
  case Intrinsic::riscv_tt_sfp_exexp:
    return isUInt<4>(Imm(1)) && (Imm(1) & 10) ? SetsFlags : Check(1, {0, 1});
  case Intrinsic::riscv_tt_sfp_lz:
    return isUInt<4>(Imm(1)) && (Imm(1) & 10) ? SetsFlags : Check(1, {0, 4});
  case Intrinsic::riscv_tt_sfp_gt:
  case Intrinsic::riscv_tt_sfp_le:
    return isUInt<4>(Imm(2)) && (Imm(2) & 7) ? SetsFlags : Check(2, {8});
  case Intrinsic::riscv_tt_sfp_setman:
  case Intrinsic::riscv_tt_sfp_setsgn:
    return Check(2, {0});
  case Intrinsic::riscv_tt_sfp_setexp_i:
  case Intrinsic::riscv_tt_sfp_setman_i:
  case Intrinsic::riscv_tt_sfp_setsgn_i:
  case Intrinsic::riscv_tt_sfp_arecip_cond:
    return Check(2, {1});
  case Intrinsic::riscv_tt_sfp_arecip:
    return Check(1, {0, 2});

  // The other tables are described for this hardware, but not guaranteed.
  case Intrinsic::riscv_tt_sfp_lut:
    return Check(4, {4});
  case Intrinsic::riscv_tt_sfp_lutfp32:
    return Check(7, {2, 6});

  case Intrinsic::riscv_tt_sfp_cast:
    return Check(1, {0, 2, 3});
  case Intrinsic::riscv_tt_sfp_cast_rand:
    return Check(1, {1});
  case Intrinsic::riscv_tt_sfp_stochrnd:
  case Intrinsic::riscv_tt_sfp_stochrnd_rand: {
    StringRef Msg = Check(1, {0, 1, 2, 3, 6, 7});
    if (!Msg.empty())
      return Msg;
    return IntNo == Intrinsic::riscv_tt_sfp_stochrnd ? Check(2, {0, 2})
                                                     : Check(2, {1});
  }
  case Intrinsic::riscv_tt_sfp_stochrnd_descale:
  case Intrinsic::riscv_tt_sfp_stochrnd_descale_rand:
  case Intrinsic::riscv_tt_sfp_stochrnd_descale_i:
  case Intrinsic::riscv_tt_sfp_stochrnd_descale_i_rand: {
    bool IsImm = IntNo == Intrinsic::riscv_tt_sfp_stochrnd_descale_i ||
                 IntNo == Intrinsic::riscv_tt_sfp_stochrnd_descale_i_rand;
    bool IsRand = IntNo == Intrinsic::riscv_tt_sfp_stochrnd_descale_rand ||
                  IntNo == Intrinsic::riscv_tt_sfp_stochrnd_descale_i_rand;
    StringRef Msg = IsImm ? Check(2, {12, 13}) : Check(2, {4, 5});
    if (!Msg.empty())
      return Msg;
    return IsRand ? Check(3, {1}) : Check(3, {0, 2});
  }

  case Intrinsic::riscv_tt_sfp_swap:
    return isUInt<4>(Imm(2)) && Imm(2) <= 9 ? "" : Invalid;
  case Intrinsic::riscv_tt_sfp_shft2_copy4:
    return Check(4, {0, 1});
  case Intrinsic::riscv_tt_sfp_shft2_copy4_ror:
    return Check(4, {2});
  case Intrinsic::riscv_tt_sfp_shft2_lanes:
    return Check(1, {3, 4});

  case Intrinsic::riscv_tt_sfp_readconfig:
    return isUInt<4>(Imm(0)) && (Imm(0) <= 9 || Imm(0) == 15)
               ? ""
               : "this SFPU configuration can't be read";
  case Intrinsic::riscv_tt_sfp_writeconfig:
  case Intrinsic::riscv_tt_sfp_writeconfig_i: {
    bool IsImm = IntNo == Intrinsic::riscv_tt_sfp_writeconfig_i;
    int64_t Dest = Imm(1);
    if (Dest == 11)
      return "L11 can't be written, as it is used for the constant -1.0";
    if (!isUInt<4>(Dest) || Dest == 9 || Dest == 10 || (IsImm && Dest < 4))
      return "this SFPU configuration can't be written";
    // Only these can be combined with the old value.
    if (Dest != 8 && Dest != 15)
      return Check(2, {IsImm});
    return IsImm ? Check(2, {1, 3, 5, 7}) : Check(2, {0, 2, 4, 6});
  }

  case Intrinsic::riscv_tt_sfp_cc_setcc:
    return Check(1, {0, 2, 4, 6});
  case Intrinsic::riscv_tt_sfp_cc_setcc_i:
    return isUInt<12>(Imm(0)) ? Check(1, {1, 8}) : Invalid;
  case Intrinsic::riscv_tt_sfp_cc_encc:
    // Bits 0 and 1 are one field, where 3 isn't defined.
    return isUInt<2>(Imm(0)) ? Check(1, {0, 1, 2, 8, 9, 10}) : Invalid;
  case Intrinsic::riscv_tt_sfp_cc_pushc:
  case Intrinsic::riscv_tt_sfp_cc_popc:
    return isUInt<4>(Imm(0)) ? "" : Invalid;
  case Intrinsic::riscv_tt_sfp_cc_iadd_setcc:
    return Check(3, {0, 2, 8, 10});
  case Intrinsic::riscv_tt_sfp_cc_iadd_i_setcc:
    return Check(3, {1, 9});
  case Intrinsic::riscv_tt_sfp_cc_lz_setcc:
    return Check(2, {2, 6, 10, 14});
  case Intrinsic::riscv_tt_sfp_cc_exexp_setcc:
    return Check(2, {2, 3, 10, 11});
  case Intrinsic::riscv_tt_sfp_cc_gt_setcc:
  case Intrinsic::riscv_tt_sfp_cc_le_setcc:
    return Check(3, {9, 10, 11, 14, 15});
  case Intrinsic::riscv_tt_sfp_cc_gt_test:
  case Intrinsic::riscv_tt_sfp_cc_le_test:
    return Check(2, {1, 2, 3, 6, 7});

  case Intrinsic::riscv_tt_sfp_readlreg:
    return isUInt<4>(Imm(0)) ? "" : "invalid SFPU register";
  case Intrinsic::riscv_tt_sfp_writelreg:
    return isUInt<3>(Imm(1)) ? "" : "invalid SFPU register";
  }
}

/// Whether writing the constant Value to the lane configuration would make
/// instructions write other registers or lanes than we expect.
static bool isUnsupportedLaneConfig(unsigned Mod, uint64_t Value) {
  const unsigned EnableDestIndex = 1 << 2, RowMask = 0xf << 12;
  return (Mod & 6) != 4 && (Value & (EnableDestIndex | RowMask));
}

/// Return SFPU_LI for a constant in all lanes.
static SDValue getLoadImm(uint32_t Value, EVT VT, const SDLoc &DL,
                          SelectionDAG &DAG) {
  return DAG.getNode(
      RISCVISD::SFPU_LI, DL, VT,
      DAG.getSignedTargetConstant(static_cast<int32_t>(Value), DL, MVT::i32));
}

/// Return an immediate that is only known at run time. The other bits of the
/// instruction depend on the registers that are used, so they are only added in
/// the end.
static SDValue getRunTimeImm(SDValue Value, unsigned Shift, unsigned Width,
                             const SDLoc &DL, SelectionDAG &DAG) {
  uint32_t Mask = maskTrailingOnes<uint32_t>(Width) << Shift;
  if (Shift)
    Value = DAG.getNode(ISD::SHL, DL, MVT::i32, Value,
                        DAG.getShiftAmountConstant(Shift, MVT::i32, DL));
  Value = DAG.getNode(ISD::AND, DL, MVT::i32, Value,
                      DAG.getConstant(Mask, DL, MVT::i32));
  return DAG.getNode(RISCVISD::SFPU_RT_IMM, DL, MVT::i32, Value,
                     RISCVSFPU::getInstrBuf(DL, DAG));
}

/// Lower splat or, if Old isn't null, cc.splat. Constants are one node.
/// Anything else is loaded in two halves. Return the value and the chain.
static std::pair<SDValue, SDValue> lowerSplat(SDValue Value, SDValue Old,
                                              SDValue Chain, EVT VT,
                                              const SDLoc &DL,
                                              SelectionDAG &DAG) {
  // Do New only in enabled lanes if necessary.
  auto Merge = [&](SDValue OldVal, SDValue New) {
    if (!Old)
      return New;
    SDValue Res =
        DAG.getNode(RISCVISD::SFPU_CC, DL, DAG.getVTList(VT, MVT::Other),
                    {Chain, OldVal, New});
    Chain = Res.getValue(1);
    return Res;
  };
  if (auto *C = dyn_cast<ConstantSDNode>(Value))
    if (Old)
      return {Merge(Old, getLoadImm(C->getZExtValue(), VT, DL, DAG)), Chain};

  auto GetIntrinsic = [&](Intrinsic::ID ID, ArrayRef<SDValue> IntArgs) {
    SmallVector<SDValue, 4> Ops = {DAG.getTargetConstant(ID, DL, MVT::i32)};
    Ops.append(IntArgs.begin(), IntArgs.end());
    return DAG.getNode(ISD::INTRINSIC_WO_CHAIN, DL, VT, Ops);
  };
  SDValue Low = DAG.getNode(ISD::AND, DL, MVT::i32, Value,
                            DAG.getConstant(0xffff, DL, MVT::i32));
  SDValue High = DAG.getNode(ISD::SRL, DL, MVT::i32, Value,
                             DAG.getShiftAmountConstant(16, MVT::i32, DL));
  auto GetImm = [&](SDValue V) {
    return Old ? getRunTimeImm(V, /*Shift=*/0, /*Width=*/16, DL, DAG) : V;
  };
  SDValue Half = Merge(
      Old, GetIntrinsic(Intrinsic::riscv_tt_sfp_loadi,
                        {DAG.getTargetConstant(2, DL, MVT::i32), GetImm(Low)}));
  SDValue Res =
      Merge(Half, GetIntrinsic(Intrinsic::riscv_tt_sfp_loadi_half,
                               {Half, DAG.getTargetConstant(8, DL, MVT::i32),
                                GetImm(High)}));
  return {Res, Chain};
}

SDValue RISCVTargetLowering::lowerSFPUIntrinsic(SDValue Op,
                                                SelectionDAG &DAG) const {
  bool HasChain = Op.getOpcode() != ISD::INTRINSIC_WO_CHAIN;
  unsigned FirstArg = HasChain ? 2 : 1;
  unsigned IntNo = Op.getConstantOperandVal(FirstArg - 1);
  ArrayRef<SDUse> Args = Op->ops().drop_front(FirstArg);
  SDLoc DL(Op);

  // An operation under the lane flags is lowered to the same one for all lanes
  // and a node that merges its result.
  const auto *CCInfo = RISCVSFPU::getSFPUCCIntrinsicInfo(IntNo);
  SDValue Old;
  if (CCInfo) {
    IntNo = CCInfo->AllLanes;
    if (CCInfo->HasOld) {
      Old = Args.front();
      Args = Args.drop_front();
      ++FirstArg;
    }
  }

  auto Error = [&](const Twine &Msg) {
    diagnose(DAG, DL, Msg);
    return Op.getOpcode() == ISD::INTRINSIC_VOID ? Op.getOperand(0)
                                                 : getUndefResults(Op, DAG);
  };
  StringRef Msg = checkSFPUModifiers(IntNo, [&](unsigned Idx) {
    return cast<ConstantSDNode>(Args[Idx])->getSExtValue();
  });
  if (!Msg.empty())
    return Error(Msg);

  switch (IntNo) {
  case Intrinsic::riscv_tt_sfp_assign_lv: {
    // Drop the chain so that this can be combined with the operation that
    // computes the new value. RISCVSFPULaneFlags has replaced this intrinsic if
    // something in the function could change the lane flags.
    SDValue Merge = DAG.getNode(RISCVISD::SFPU_ASSIGN_LV, DL, Op.getValueType(),
                                Args[0], Args[1]);
    return DAG.getMergeValues({Merge, Op.getOperand(0)}, DL);
  }
  case Intrinsic::riscv_tt_sfp_splat: {
    auto [Value, Chain] =
        lowerSplat(Args[0], Old, HasChain ? Op.getOperand(0) : SDValue(),
                   Op.getValueType(), DL, DAG);
    return HasChain ? DAG.getMergeValues({Value, Chain}, DL) : Value;
  }
  // These are selected directly, as they have several results.
  case Intrinsic::riscv_tt_sfp_swap:
  case Intrinsic::riscv_tt_sfp_transp:
  case Intrinsic::riscv_tt_sfp_shft2_copy4:
  case Intrinsic::riscv_tt_sfp_shft2_copy4_ror:
    return SDValue();
  }

  SmallVector<SDValue, 8> NewArgs(Args.begin(), Args.end());
  bool Changed = false;
  if (std::optional<SFPUImm> Imm = getSFPUImm(IntNo)) {
    SDValue &Value = NewArgs[Imm->Arg];
    if (Value.getOpcode() == ISD::TargetConstant ||
        Value.getOpcode() == RISCVISD::SFPU_RT_IMM) {
      // This is already lowered.
    } else if (auto *C = dyn_cast<ConstantSDNode>(Value)) {
      int64_t ImmVal = C->getSExtValue();
      if (ImmVal < Imm->Min || ImmVal > Imm->Max)
        return Error("the immediate operand " + Twine(ImmVal) +
                     " of an SFPU intrinsic is not in the range from " +
                     Twine(Imm->Min) + " to " + Twine(Imm->Max));
      if (IntNo == Intrinsic::riscv_tt_sfp_writeconfig_i &&
          Args[1].getNode()->getAsZExtVal() == 15 &&
          isUnsupportedLaneConfig(Args[2].getNode()->getAsZExtVal(), ImmVal))
        return Error("this SFPU lane configuration is not supported, as it "
                     "changes which lanes or registers are written");
      Value = DAG.getSignedTargetConstant(ImmVal, DL, MVT::i32);
      Changed = true;
    } else {
      Value = getRunTimeImm(Value, Imm->Shift, Imm->Width, DL, DAG);
      Changed = true;
    }
  }

  SDValue ID = DAG.getTargetConstant(IntNo, DL, MVT::i32);
  if (!CCInfo) {
    if (!Changed)
      return SDValue();
    SmallVector<SDValue, 8> Ops;
    if (HasChain)
      Ops.push_back(Op.getOperand(0));
    Ops.push_back(ID);
    append_range(Ops, NewArgs);
    return DAG.getNode(Op.getOpcode(), DL, Op->getVTList(), Ops);
  }

  // Those without an own operand for this keep their first input.
  if (!CCInfo->HasOld)
    Old = NewArgs[0];
  EVT VT = Op.getValueType();
  SDVTList ChainVTs = DAG.getVTList(VT, MVT::Other);
  NewArgs.insert(NewArgs.begin(), ID);
  if (CCInfo->IsState) {
    NewArgs.insert(NewArgs.begin(), Op.getOperand(0));
    SDValue New = DAG.getNode(ISD::INTRINSIC_W_CHAIN, DL, ChainVTs, NewArgs);
    SDValue Merge = DAG.getNode(RISCVISD::SFPU_CC_STATE, DL, VT, Old, New);
    return DAG.getMergeValues({Merge, New.getValue(1)}, DL);
  }
  SDValue New = DAG.getNode(ISD::INTRINSIC_WO_CHAIN, DL, VT, NewArgs);
  return DAG.getNode(RISCVISD::SFPU_CC, DL, ChainVTs, Op.getOperand(0), Old,
                     New);
}

void RISCVTargetLowering::adjustSFPUInstr(MachineInstr &MI) const {
  switch (MI.getOpcode()) {
  case RISCV::PseudoSFPCONFIG:
  case RISCV::PseudoSFPCONFIG_I:
  case RISCV::PseudoSFPCONFIG_I_RT: {
    int Idx = RISCV::getNamedOperandIdx(MI.getOpcode(), RISCV::OpName::dest);
    unsigned Dest = MI.getOperand(Idx).getImm();
    if (Dest >= 11 && Dest <= 14)
      MI.addOperand(MachineOperand::CreateReg(RISCV::LReg0 + Dest,
                                              /*isDef=*/true, /*isImp=*/true));
    break;
  }
  }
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
  if (Subtarget.hasNoImplicitVector() && MemVT.isVector())
    return false;
  return !Subtarget.hasVendorXTTTensixBH() || !isSFPUType(MemVT);
}

/// Return SFPU_LI for the intrinsics splat and loadi with a constant, or a
/// loadi.half of another constant.
/// So a constant is one node and one instruction until after register
/// allocation, no matter how many are needed to load it.
static SDValue combineLoadImm(SDNode *N, SelectionDAG &DAG) {
  SDLoc DL(N);
  EVT VT = N->getValueType(0);
  switch (N->getConstantOperandVal(0)) {
  case Intrinsic::riscv_tt_sfp_splat:
    if (auto *C = dyn_cast<ConstantSDNode>(N->getOperand(1)))
      return getLoadImm(C->getZExtValue(), VT, DL, DAG);
    break;
  case Intrinsic::riscv_tt_sfp_loadi: {
    if (!isa<ConstantSDNode>(N->getOperand(2)))
      break;
    uint64_t Mod = N->getConstantOperandVal(1),
             Imm = N->getConstantOperandVal(2);
    uint32_t Value;
    if (isUInt<16>(Imm) && RISCVSFPU::getLoadImmValue(Mod, Imm, Value))
      return getLoadImm(Value, VT, DL, DAG);
    break;
  }
  case Intrinsic::riscv_tt_sfp_loadi_half: {
    SDValue Old = N->getOperand(1);
    if (!isa<ConstantSDNode>(N->getOperand(3)))
      break;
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
/// constants. RISCVSFPUConstants does that for L11, because it is only known
/// there whether the user has changed that one.
bool RISCVDAGToDAGISel::selectSFPUSrc(SDValue N, SDValue &Src) {
  Src = N;
  if (N.getOpcode() != RISCVISD::SFPU_LI)
    return true;
  Register Reg = RISCVSFPU::getConstantReg(N.getConstantOperandVal(0));
  if (Reg && Reg != RISCV::LReg11)
    Src = CurDAG->getRegister(Reg, N.getValueType());
  return true;
}

/// Select the intrinsics that have no patterns: those with several results, and
/// those where the instruction depends on an operand.
bool RISCVDAGToDAGISel::trySelectSFPU(SDNode *Node) {
  // Operations that access state are always selected together with this.
  // Without optimization patterns don't do that for anything with a chain.
  if (Node->getOpcode() == RISCVISD::SFPU_CC_STATE) {
    SaveAndRestore Restore(OptLevel, CodeGenOptLevel::Default);
    SelectCode(Node);
    return true;
  }
  if (Node->getOpcode() != ISD::INTRINSIC_WO_CHAIN &&
      Node->getOpcode() != ISD::INTRINSIC_W_CHAIN &&
      Node->getOpcode() != ISD::INTRINSIC_VOID)
    return false;

  SDLoc DL(Node);
  bool HasChain = Node->getOpcode() != ISD::INTRINSIC_WO_CHAIN;
  unsigned FirstArg = HasChain ? 2 : 1;
  SmallVector<SDValue, 8> Ops(drop_begin(Node->op_values(), FirstArg));
  auto Select = [&](unsigned Opcode) {
    if (HasChain)
      Ops.push_back(Node->getOperand(0));
    ReplaceNode(Node,
                CurDAG->getMachineNode(Opcode, DL, Node->getVTList(), Ops));
    return true;
  };
  auto GetUndef = [&] {
    return SDValue(CurDAG->getMachineNode(TargetOpcode::IMPLICIT_DEF, DL,
                                          Node->getValueType(0)),
                   0);
  };
#define REGISTERS(NAME)                                                        \
  {                                                                            \
    RISCV::PseudoSFPLREG_##NAME##_L0, RISCV::PseudoSFPLREG_##NAME##_L1,        \
        RISCV::PseudoSFPLREG_##NAME##_L2, RISCV::PseudoSFPLREG_##NAME##_L3,    \
        RISCV::PseudoSFPLREG_##NAME##_L4, RISCV::PseudoSFPLREG_##NAME##_L5,    \
        RISCV::PseudoSFPLREG_##NAME##_L6, RISCV::PseudoSFPLREG_##NAME##_L7     \
  }
  auto SelectMarker = [&](ArrayRef<unsigned> Opcodes) {
    return Select(Opcodes[Ops.pop_back_val()->getAsZExtVal()]);
  };

  switch (Node->getConstantOperandVal(FirstArg - 1)) {
  default:
    return false;
  case Intrinsic::riscv_tt_sfp_swap:
  case Intrinsic::riscv_tt_sfp_cc_swap:
    return Select(RISCV::PseudoSFPSWAP);
  case Intrinsic::riscv_tt_sfp_transp:
  case Intrinsic::riscv_tt_sfp_cc_transp:
    return Select(RISCV::PseudoSFPTRANSP);
  case Intrinsic::riscv_tt_sfp_shft2_copy4:
    // Only modifier 1 reads L0.
    if (Ops.back()->getAsZExtVal() == 0)
      Ops[0] = GetUndef();
    return Select(RISCV::PseudoSFPSHFT2_COPY4);
  case Intrinsic::riscv_tt_sfp_cc_shft2_copy4:
    // Disabled lanes also keep L0.
    return Select(RISCV::PseudoSFPSHFT2_COPY4);
  case Intrinsic::riscv_tt_sfp_shft2_copy4_ror:
  case Intrinsic::riscv_tt_sfp_cc_shft2_copy4_ror:
    Ops.insert(Ops.begin(), GetUndef());
    return Select(RISCV::PseudoSFPSHFT2_COPY4_ROR);
  case Intrinsic::riscv_tt_sfp_lreg_get:
    return SelectMarker(REGISTERS(GET));
  case Intrinsic::riscv_tt_sfp_lreg_hold:
    return SelectMarker(REGISTERS(HOLD));
  case Intrinsic::riscv_tt_sfp_lreg_take:
    return SelectMarker(REGISTERS(TAKE));
  case Intrinsic::riscv_tt_sfp_lreg_keep:
    return SelectMarker(REGISTERS(KEEP));
  }
#undef REGISTERS
}
