//===-- RISCVCheckVectorOps.cpp - Handle missing vector instructions ------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Some processors have only a part of the V extension, see no-fdiv-fsqrt,
// no-vector-int-div, no-fused-fma and fixed-frm in RISCVFeatures.td.
//
// Most of what is missing is replaced in RISCVISelLowering. For what has no
// good replacement, this pass reports an error with the location in the source:
//  - Intrinsics for one of the missing instructions. They are used to control
//    which instructions are executed, so a slow sequence is no substitute.
//  - Other operations on scalable vectors, which can't be split into scalars.
//
// The intrinsics for conversions to integers with static rounding towards zero
// are what C code has to use for a cast, so replace them by an exact sequence
// if the CPU ignores the rounding mode. Other static rounding modes are
// operands of the intrinsics, and are checked by RISCVInsertReadWriteCSR.
//
//===----------------------------------------------------------------------===//

#include "RISCV.h"
#include "RISCVTargetMachine.h"
#include "llvm/ADT/SmallSet.h"
#include "llvm/ADT/Twine.h"
#include "llvm/CodeGen/TargetPassConfig.h"
#include "llvm/IR/DebugInfoMetadata.h"
#include "llvm/IR/DiagnosticInfo.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/InstIterator.h"
#include "llvm/IR/IntrinsicInst.h"
#include "llvm/IR/IntrinsicsRISCV.h"
#include "llvm/IR/PatternMatch.h"
#include "llvm/InitializePasses.h"
#include "llvm/Pass.h"

using namespace llvm;
using namespace llvm::PatternMatch;

#define DEBUG_TYPE "riscv-check-vector-ops"
#define PASS_NAME "RISC-V check vector operations"

namespace {

class RISCVCheckVectorOpsLegacy : public FunctionPass {
public:
  static char ID;

  RISCVCheckVectorOpsLegacy() : FunctionPass(ID) {}

  StringRef getPassName() const override { return PASS_NAME; }

  void getAnalysisUsage(AnalysisUsage &AU) const override {
    AU.setPreservesCFG();
    AU.addRequired<TargetPassConfig>();
  }

  bool runOnFunction(Function &F) override;
};

} // namespace

/// Return whether the instruction for this intrinsic is missing.
static bool isMissing(Intrinsic::ID ID, const RISCVSubtarget &ST) {
  switch (ID) {
  case Intrinsic::riscv_vdiv:
  case Intrinsic::riscv_vdiv_mask:
  case Intrinsic::riscv_vdivu:
  case Intrinsic::riscv_vdivu_mask:
  case Intrinsic::riscv_vrem:
  case Intrinsic::riscv_vrem_mask:
  case Intrinsic::riscv_vremu:
  case Intrinsic::riscv_vremu_mask:
  case Intrinsic::vp_sdiv:
  case Intrinsic::vp_udiv:
  case Intrinsic::vp_srem:
  case Intrinsic::vp_urem:
    return ST.hasNoVectorIntDiv();
  case Intrinsic::riscv_vfdiv:
  case Intrinsic::riscv_vfdiv_mask:
  case Intrinsic::riscv_vfrdiv:
  case Intrinsic::riscv_vfrdiv_mask:
  case Intrinsic::riscv_vfsqrt:
  case Intrinsic::riscv_vfsqrt_mask:
  case Intrinsic::riscv_vfrsqrt7:
  case Intrinsic::riscv_vfrsqrt7_mask:
  case Intrinsic::riscv_vfrec7:
  case Intrinsic::riscv_vfrec7_mask:
    return ST.hasNoFDivSqrt();
  case Intrinsic::riscv_vfncvt_rod_f_f_w:
  case Intrinsic::riscv_vfncvt_rod_f_f_w_mask:
    return ST.hasFixedFRM();
  default:
    return false;
  }
}

/// Return whether the operation can only be done element by element.
static bool needsUnrolling(const Instruction &I, const RISCVSubtarget &ST) {
  switch (I.getOpcode()) {
  case Instruction::SDiv:
  case Instruction::UDiv:
  case Instruction::SRem:
  case Instruction::URem: {
    // Divisions by constants become multiplications, except for minsize and a
    // remainder for -1.
    const APInt *Divisor;
    return ST.hasNoVectorIntDiv() &&
           (I.getFunction()->hasMinSize() ||
            !match(I.getOperand(1), m_APInt(Divisor)) || Divisor->isZero() ||
            (I.getOpcode() == Instruction::SRem && Divisor->isAllOnes()));
  }
  case Instruction::FDiv:
    return ST.hasNoFDivSqrt();
  }
  const auto *II = dyn_cast<IntrinsicInst>(&I);
  if (!II)
    return false;
  switch (II->getIntrinsicID()) {
  case Intrinsic::masked_sdiv:
  case Intrinsic::masked_udiv:
  case Intrinsic::masked_srem:
  case Intrinsic::masked_urem:
    return ST.hasNoVectorIntDiv();
  case Intrinsic::sqrt:
  case Intrinsic::experimental_constrained_fdiv:
  case Intrinsic::experimental_constrained_sqrt:
    return ST.hasNoFDivSqrt();
  case Intrinsic::fma:
  case Intrinsic::experimental_constrained_fma:
    return ST.hasNoFusedFMA();
  default:
    return false;
  }
}

/// Return whether this is a vsetvli or vsetvlimax for a vtype that is reserved,
/// because the elements are too large. Tenstorrent's baby cores don't have
/// vill: the instruction sets vl to an unpredictable value then.
static bool hasInvalidVType(const IntrinsicInst &II, const RISCVSubtarget &ST) {
  unsigned Idx;
  switch (II.getIntrinsicID()) {
  case Intrinsic::riscv_vsetvli:
    Idx = 1;
    break;
  case Intrinsic::riscv_vsetvlimax:
    Idx = 0;
    break;
  default:
    return false;
  }
  uint64_t SEW = cast<ConstantInt>(II.getArgOperand(Idx))->getZExtValue();
  uint64_t LMUL = cast<ConstantInt>(II.getArgOperand(Idx + 1))->getZExtValue();
  if (SEW > 3 || LMUL > 7 || LMUL == RISCVVType::LMUL_RESERVED)
    return true;
  auto [Num, Fractional] = RISCVVType::decodeVLMUL(RISCVVType::VLMUL(LMUL));
  unsigned Bits = 8 << SEW;
  return Bits > ST.getELen() || (Fractional && Bits * Num > ST.getELen());
}

/// Return whether this is a segment load or store with elements that are too
/// large. The type doesn't show this: tuples always consist of i8, and the
/// element size is the last operand.
static bool isInvalidSegmentAccess(const IntrinsicInst &II,
                                   const RISCVSubtarget &ST) {
  if (!Intrinsic::getBaseName(II.getIntrinsicID())
           .starts_with("llvm.riscv.v") ||
      II.arg_empty())
    return false;
  const auto *Tuple = dyn_cast<TargetExtType>(II.getArgOperand(0)->getType());
  if (!Tuple || Tuple->getName() != "riscv.vector.tuple")
    return false;
  uint64_t Log2SEW =
      cast<ConstantInt>(II.getArgOperand(II.arg_size() - 1))->getZExtValue();
  if (Log2SEW > 6)
    return true;
  // As for vsetvli, a part of a register has to hold SEW / ELEN registers.
  unsigned MinBits =
      Tuple->getTypeParameter(0)->getPrimitiveSizeInBits().getKnownMinValue();
  uint64_t SEW = 1ULL << Log2SEW;
  return SEW > ST.getELen() ||
         SEW * RISCV::RVVBitsPerBlock > uint64_t(MinBits) * ST.getELen();
}

/// Replace a conversion that rounds towards zero by one that rounds to nearest,
/// and a correction. Returns false if II is something else.
static bool expandRTZConversion(IntrinsicInst &II) {
  Intrinsic::ID ToInt, ToFP;
  bool IsSigned = true;
  bool BackHasFRM = true;
  switch (II.getIntrinsicID()) {
  case Intrinsic::riscv_vfcvt_rtz_x_f_v:
  case Intrinsic::riscv_vfcvt_rtz_x_f_v_mask:
    ToInt = Intrinsic::riscv_vfcvt_x_f_v;
    ToFP = Intrinsic::riscv_vfcvt_f_x_v;
    break;
  case Intrinsic::riscv_vfcvt_rtz_xu_f_v:
  case Intrinsic::riscv_vfcvt_rtz_xu_f_v_mask:
    ToInt = Intrinsic::riscv_vfcvt_xu_f_v;
    ToFP = Intrinsic::riscv_vfcvt_f_xu_v;
    IsSigned = false;
    break;
  case Intrinsic::riscv_vfwcvt_rtz_x_f_v:
  case Intrinsic::riscv_vfwcvt_rtz_x_f_v_mask:
    ToInt = Intrinsic::riscv_vfwcvt_x_f_v;
    ToFP = Intrinsic::riscv_vfncvt_f_x_w;
    break;
  case Intrinsic::riscv_vfwcvt_rtz_xu_f_v:
  case Intrinsic::riscv_vfwcvt_rtz_xu_f_v_mask:
    ToInt = Intrinsic::riscv_vfwcvt_xu_f_v;
    ToFP = Intrinsic::riscv_vfncvt_f_xu_w;
    IsSigned = false;
    break;
  case Intrinsic::riscv_vfncvt_rtz_x_f_w:
  case Intrinsic::riscv_vfncvt_rtz_x_f_w_mask:
    ToInt = Intrinsic::riscv_vfncvt_x_f_w;
    ToFP = Intrinsic::riscv_vfwcvt_f_x_v;
    BackHasFRM = false;
    break;
  case Intrinsic::riscv_vfncvt_rtz_xu_f_w:
  case Intrinsic::riscv_vfncvt_rtz_xu_f_w_mask:
    ToInt = Intrinsic::riscv_vfncvt_xu_f_w;
    ToFP = Intrinsic::riscv_vfwcvt_f_xu_v;
    IsSigned = false;
    BackHasFRM = false;
    break;
  default:
    return false;
  }

  IRBuilder<> B(&II);
  bool IsMasked = II.arg_size() == 5;
  Value *Passthru = II.getArgOperand(0);
  Value *Src = B.CreateFreeze(II.getArgOperand(1));
  Value *VL = II.getArgOperand(IsMasked ? 3 : 2);
  Type *IntTy = II.getType();
  Type *FPTy = Src->getType();
  Type *XLenTy = VL->getType();
  Value *FRM = ConstantInt::get(XLenTy, RISCVFPRndMode::DYN);

  // Only the result for the first VL elements matters, so generic operations on
  // the whole register are fine. If the rounded value has a larger magnitude,
  // move it by one. Saturated values and NaN stay as they are.
  Value *Int = B.CreateIntrinsic(ToInt, {IntTy, FPTy, XLenTy},
                                 {PoisonValue::get(IntTy), Src, FRM, VL});
  SmallVector<Value *, 4> Args = {PoisonValue::get(FPTy), Int, VL};
  if (BackHasFRM)
    Args.insert(Args.begin() + 2, FRM);
  Value *Rounded = B.CreateIntrinsic(ToFP, {FPTy, IntTy, XLenTy}, Args);
  Value *TooLarge =
      B.CreateFCmpOLT(B.CreateUnaryIntrinsic(Intrinsic::fabs, Src),
                      B.CreateUnaryIntrinsic(Intrinsic::fabs, Rounded));
  Value *Unit = ConstantInt::get(IntTy, 1);
  if (IsSigned)
    Unit =
        B.CreateOr(B.CreateAShr(Int, IntTy->getScalarSizeInBits() - 1), Unit);
  Value *Res = B.CreateSelect(TooLarge, B.CreateSub(Int, Unit), Int);

  // Agnostic elements may keep their value, so there is no need to look at the
  // policy.
  if (IsMasked)
    Res = B.CreateIntrinsic(Intrinsic::riscv_vmerge, {IntTy, IntTy, XLenTy},
                            {Passthru, Passthru, Res, II.getArgOperand(2), VL});
  else if (!isa<PoisonValue>(Passthru))
    Res = B.CreateIntrinsic(Intrinsic::riscv_vmv_v_v, {IntTy, XLenTy},
                            {Passthru, Res, VL});
  II.replaceAllUsesWith(Res);
  II.eraseFromParent();
  return true;
}

static bool checkVectorOps(Function &F, const RISCVSubtarget &ST) {
  if (!ST.hasVInstructions() ||
      !(ST.hasNoFDivSqrt() || ST.hasNoVectorIntDiv() || ST.hasNoFusedFMA() ||
        ST.hasFixedFRM()))
    return false;

  bool Changed = false;
  SmallSet<std::pair<const DILocation *, std::string>, 4> Reported;
  auto Reject = [&](Instruction &I, const Twine &Message) {
    if (Reported.insert({I.getDebugLoc().get(), Message.str()}).second)
      F.getContext().diagnose(
          DiagnosticInfoUnsupported(F, Message, I.getDebugLoc()));
    I.replaceAllUsesWith(PoisonValue::get(I.getType()));
    I.eraseFromParent();
    Changed = true;
  };

  for (Instruction &I : make_early_inc_range(instructions(F))) {
    auto *II = dyn_cast<IntrinsicInst>(&I);
    if (II && isMissing(II->getIntrinsicID(), ST)) {
      StringRef Name = Intrinsic::getBaseName(II->getIntrinsicID());
      Name.consume_front("llvm.");
      Name.consume_front("riscv.");
      Name.consume_back(".mask");
      Reject(I, Name + " is not supported: this CPU has no instruction for it");
      continue;
    }
    if (II && hasInvalidVType(*II, ST)) {
      Reject(I, "vsetvli is not supported for this element size and LMUL");
      continue;
    }
    if (II && isInvalidSegmentAccess(*II, ST)) {
      Reject(I, "segment access is not supported for this element size and "
                "LMUL");
      continue;
    }
    if (II && ST.hasFixedFRM() && expandRTZConversion(*II)) {
      Changed = true;
      continue;
    }
    if (I.getType()->isScalableTy() && needsUnrolling(I, ST)) {
      StringRef Name = II ? Intrinsic::getBaseName(II->getIntrinsicID())
                          : StringRef(I.getOpcodeName());
      Reject(I, Name + " of scalable vectors is not supported: this CPU has no "
                       "instruction for it");
    }
  }
  return Changed;
}

bool RISCVCheckVectorOpsLegacy::runOnFunction(Function &F) {
  // Not subject to skipFunction: this is needed for correct code.
  auto &TM = getAnalysis<TargetPassConfig>().getTM<RISCVTargetMachine>();
  return checkVectorOps(F, TM.getSubtarget<RISCVSubtarget>(F));
}

PreservedAnalyses RISCVCheckVectorOpsPass::run(Function &F,
                                               FunctionAnalysisManager &) {
  return checkVectorOps(F, TM->getSubtarget<RISCVSubtarget>(F))
             ? PreservedAnalyses::allInSet<CFGAnalyses>()
             : PreservedAnalyses::all();
}

char RISCVCheckVectorOpsLegacy::ID = 0;

INITIALIZE_PASS_BEGIN(RISCVCheckVectorOpsLegacy, DEBUG_TYPE, PASS_NAME, false,
                      false)
INITIALIZE_PASS_DEPENDENCY(TargetPassConfig)
INITIALIZE_PASS_END(RISCVCheckVectorOpsLegacy, DEBUG_TYPE, PASS_NAME, false,
                    false)

FunctionPass *llvm::createRISCVCheckVectorOpsLegacyPass() {
  return new RISCVCheckVectorOpsLegacy();
}
