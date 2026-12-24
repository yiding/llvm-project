//===-- RISCVSFPUBuiltins.cpp - Operations of the SFPI library ------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Tenstorrent's C++ library for the SFPU, SFPI, is written with builtin
// functions, __builtin_rvtt_sfp*. A modifier of these decides which of our
// intrinsics they are, but in the library it usually is a parameter of an
// inline function, or computed from one. So clang can't select the intrinsic.
// It emits llvm.riscv.tt.sfp.builtin with the name and arguments of the
// builtin, which is replaced here as soon as the modifiers are constants. That
// is tried by InstCombine, and for the last time before instruction selection.
//
// Immediates that aren't modifiers don't have to be constants. Then the builtin
// also has the address of the instruction buffer, and parts of the instruction
// word. These are not needed, because our intrinsics make such instructions
// themselves.
//
//===----------------------------------------------------------------------===//

#include "RISCVSFPU.h"
#include "llvm/ADT/PostOrderIterator.h"
#include "llvm/IR/Constants.h"
#include "llvm/IR/DiagnosticInfo.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/InstIterator.h"
#include "llvm/IR/IntrinsicInst.h"
#include "llvm/IR/IntrinsicsRISCV.h"
#include "llvm/IR/Module.h"
#include "llvm/Transforms/Utils/Local.h"

using namespace llvm;

namespace {

bool isBuiltin(const IntrinsicInst &II) {
  return II.getIntrinsicID() == Intrinsic::riscv_tt_sfp_builtin ||
         II.getIntrinsicID() == Intrinsic::riscv_tt_sfp_builtin_void;
}

StringRef getBuiltinName(const IntrinsicInst &II) {
  const auto *Name = dyn_cast<MDString>(
      cast<MetadataAsValue>(II.getArgOperand(0))->getMetadata());
  return Name ? Name->getString() : StringRef();
}

/// Find the arguments of a builtin that have a meaning. Old is the number of
/// the one with the value of disabled lanes, or 0.
void getArgs(const IntrinsicInst &II, unsigned &Old, unsigned &Imm,
             SmallVectorImpl<unsigned> &Args) {
  Old = Imm = 0;
  unsigned Arg = 1, End = II.arg_size();
  // Those with the instruction buffer have an immediate, which is the first
  // argument that isn't a vector.
  const bool HasImm =
      Arg != End && II.getArgOperand(Arg)->getType()->isPointerTy();
  Arg += HasImm;
  if (getBuiltinName(II).ends_with("_lv"))
    Old = Arg++;
  for (; Arg < End; ++Arg) {
    Args.push_back(Arg);
    if (HasImm && !Imm && II.getArgOperand(Arg)->getType()->isIntegerTy()) {
      Imm = Arg;
      // Skip the ID and the bits of the instruction.
      Arg += 2;
    }
  }
}

/// Replaces one builtin.
class BuiltinLowering {
  IntrinsicInst &Call;
  IRBuilder<> B;
  StringRef FullName;
  std::string &Error;

  /// The builtin has the value of disabled lanes as an argument (*_lv).
  Value *Old = nullptr;
  /// The other arguments that have a meaning here, by their number in C++.
  SmallVector<unsigned, 8> Args;

  Type *IntVecTy, *FloatVecTy;

public:
  BuiltinLowering(IntrinsicInst &Call, std::string &Error)
      : Call(Call), B(&Call), Error(Error),
        IntVecTy(FixedVectorType::get(B.getInt32Ty(), 32)),
        FloatVecTy(FixedVectorType::get(B.getFloatTy(), 32)) {
    FullName = getBuiltinName(Call);
  }

  /// Return the new value, or null and an error. For a builtin that returns
  /// nothing the value has no meaning.
  Value *run();

private:
  Value *fail(const Twine &Msg) {
    if (Error.empty())
      Error = Msg.str();
    return nullptr;
  }

  // Arguments by their position in Args. Clang only makes calls with the right
  // types, but this is also reached with IR from elsewhere.
  Value *arg(unsigned I, Type *Ty) {
    if (I < Args.size()) {
      Value *V = Call.getArgOperand(Args[I]);
      if (V->getType() == Ty)
        return V;
    }
    fail("wrong arguments for '__builtin_rvtt_" + FullName + "'");
    return PoisonValue::get(Ty);
  }
  Value *arg(unsigned I) { return arg(I, IntVecTy); }
  Value *floatArg(unsigned I) { return B.CreateBitCast(arg(I), FloatVecTy); }
  Value *scalarArg(unsigned I) { return arg(I, B.getInt32Ty()); }
  std::string describe(unsigned I) const {
    return ("argument " + Twine(Args[I]) + " of '__builtin_rvtt_" + FullName +
            "'")
        .str();
  }

  /// Return an argument that must be a constant from Min to Max, or 0 and an
  /// error.
  int constant(unsigned I, int Min, int Max) {
    Value *V = scalarArg(I);
    if (!Error.empty())
      return 0;
    auto *C = dyn_cast<ConstantInt>(V);
    if (!C) {
      fail(describe(I) + " must be a constant, but its value is not known "
                         "after inlining and optimization");
      return 0;
    }
    const int64_t Value = C->getSExtValue();
    if (Value >= Min && Value <= Max)
      return Value;
    fail(describe(I) + " is " + Twine(Value) + ", which is not in the range [" +
         Twine(Min) + ", " + Twine(Max) + "]");
    return 0;
  }
  /// The same for a modifier. Valid has a bit for each value that is allowed.
  unsigned mod(unsigned I, uint32_t Valid) {
    const unsigned Value = constant(I, 0, 15);
    if (!Error.empty() || (Valid >> Value & 1))
      return Value;
    fail(describe(I) + " is " + Twine(Value) +
         ", which is not a valid modifier");
    return 0;
  }

  /// Return an immediate, of which only the low Width bits are used. A constant
  /// must be in the given range. Return null after an error.
  Value *imm(unsigned I, unsigned Width, bool IsSigned = false,
             int64_t Min = INT64_MIN, int64_t Max = INT64_MAX) {
    Value *V = scalarArg(I);
    auto *C = dyn_cast<ConstantInt>(V);
    if (!C)
      return V;
    const int64_t Value = C->getSExtValue();
    if (Value < Min || Value > Max)
      return fail(describe(I) + " is " + Twine(Value) +
                  ", which is not in the range [" + Twine(Min) + ", " +
                  Twine(Max) + "]");
    APInt Bits = C->getValue().trunc(Width);
    return B.getInt(IsSigned ? Bits.sext(32) : Bits.zext(32));
  }

  Value *make(Intrinsic::ID ID, ArrayRef<Type *> Tys, ArrayRef<Value *> Ops) {
    if (!Error.empty() || is_contained(Ops, nullptr))
      return nullptr;
    return B.CreateIntrinsic(ID, Tys, Ops);
  }
  /// An operation with the value of disabled lanes as its first operand.
  Value *makeOp(Intrinsic::ID ID, Type *Ty, bool IsOverloaded,
                ArrayRef<Value *> Ops) {
    SmallVector<Value *, 8> AllOps = {Old ? B.CreateBitCast(Old, Ty)
                                          : PoisonValue::get(Ty)};
    AllOps.append(Ops.begin(), Ops.end());
    Value *Res =
        make(ID, IsOverloaded ? ArrayRef(Ty) : ArrayRef<Type *>(), AllOps);
    return Res ? B.CreateBitCast(Res, IntVecTy) : nullptr;
  }
  Value *splat(Value *Imm) {
    return make(Intrinsic::riscv_tt_sfp_cc_splat, IntVecTy,
                {PoisonValue::get(IntVecTy), Imm});
  }
  /// Pack the values in a structure.
  Value *makeTuple(Value *Struct) {
    if (!Struct)
      return nullptr;
    SmallVector<Value *, 8> Ops;
    for (unsigned I = 0, E = Struct->getType()->getStructNumElements(); I != E;
         ++I)
      Ops.push_back(B.CreateExtractValue(Struct, I));
    return makeTuple(Ops);
  }
  Value *makeTuple(ArrayRef<Value *> Values) {
    return B.CreateIntrinsic(Intrinsic::riscv_tt_sfp_tuple, Call.getType(),
                             Values);
  }

  Value *select();
  Value *load();
  Value *loadImm();
  Value *extendedLoadImm();
  Value *compare(bool IsGreater);
  Value *addInt(Value *C, Value *D, unsigned Mod);
  Value *addImm();
  Value *setMantissa();
  Value *approxReciprocal();
  Value *round(bool HasDescale, bool IsImm);
  Value *lower(StringRef Name);
};
} // namespace

/// sfpselect2, 4 and 8, which take one value from a tuple.
Value *BuiltinLowering::select() {
  unsigned Num;
  if (FullName.drop_front(strlen("sfpselect")).getAsInteger(10, Num))
    llvm_unreachable("No number");
  Value *Tuple = arg(0, FixedVectorType::get(B.getInt32Ty(), Num * 32));
  const unsigned Idx = constant(1, 0, Num - 1);
  if (!Error.empty())
    return nullptr;
  if (isa<UndefValue>(Tuple))
    return PoisonValue::get(IntVecTy);
  auto *II = dyn_cast<IntrinsicInst>(Tuple);
  if (II && II->getIntrinsicID() == Intrinsic::riscv_tt_sfp_tuple)
    return II->getArgOperand(Idx);
  return fail(describe(0) +
              " must be the result of another SFPU builtin after inlining and "
              "optimization");
}

Value *BuiltinLowering::load() {
  const unsigned Mod = constant(1, 0, 15);
  Value *Offset = imm(0, 13, /*IsSigned=*/false, -4096, 8191);
  Value *AddrMode = B.getInt32(constant(2, 0, 7));
  if (Mod == 14 || Mod == 15)
    return make(Intrinsic::riscv_tt_sfp_cc_load_half, IntVecTy,
                {Old ? Old : PoisonValue::get(IntVecTy), B.getInt32(Mod),
                 AddrMode, Offset});
  return makeOp(Intrinsic::riscv_tt_sfp_cc_load, IntVecTy, true,
                {B.getInt32(Mod), AddrMode, Offset});
}

Value *BuiltinLowering::loadImm() {
  // Halves need a value to replace the half of.
  const unsigned Mod = mod(1, Old ? 0x517 : 0x17);
  Value *Imm = imm(0, 16);
  if (Mod == 8 || Mod == 10)
    return make(Intrinsic::riscv_tt_sfp_cc_loadi_half, IntVecTy,
                {Old, B.getInt32(Mod), Imm});
  return makeOp(Intrinsic::riscv_tt_sfp_cc_loadi, IntVecTy, true,
                {B.getInt32(Mod), Imm});
}

/// sfpxloadi says how many bits of the immediate matter: the low -N if it is
/// negative, and otherwise N and a sign. Only the size of a half is used.
Value *BuiltinLowering::extendedLoadImm() {
  const int Num = constant(1, -32, 31);
  if (Num < -16 || Num > 15)
    return splat(scalarArg(0));
  return make(
      Intrinsic::riscv_tt_sfp_cc_loadi, IntVecTy,
      {PoisonValue::get(IntVecTy), B.getInt32(Num < 0 ? 2 : 4), imm(0, 16)});
}

/// sfpgt and sfple. Bit 3 of the modifier, to write the result, is implied.
Value *BuiltinLowering::compare(bool IsGreater) {
  const unsigned Mod = constant(2, 0, 15) & 7;
  Value *D = arg(0), *C = arg(1);
  if (Mod == 0)
    return makeOp(IsGreater ? Intrinsic::riscv_tt_sfp_cc_gt
                            : Intrinsic::riscv_tt_sfp_cc_le,
                  IntVecTy, true, {D, C, B.getInt32(8)});
  if (Call.use_empty())
    return make(IsGreater ? Intrinsic::riscv_tt_sfp_cc_gt_test
                          : Intrinsic::riscv_tt_sfp_cc_le_test,
                IntVecTy, {D, C, B.getInt32(Mod)});
  return make(
      IsGreater ? Intrinsic::riscv_tt_sfp_cc_gt_setcc
                : Intrinsic::riscv_tt_sfp_cc_le_setcc,
      IntVecTy,
      {Old ? Old : PoisonValue::get(IntVecTy), D, C, B.getInt32(Mod | 8)});
}

/// C + D, or C - D with bit 1 of the modifier.
Value *BuiltinLowering::addInt(Value *C, Value *D, unsigned Mod) {
  return makeOp(Mod & 4 ? Intrinsic::riscv_tt_sfp_cc_iadd
                        : Intrinsic::riscv_tt_sfp_cc_iadd_setcc,
                IntVecTy, false, {C, D, B.getInt32(Mod)});
}

/// sfpiadd_i. The immediate can have any size, unlike in the instruction.
Value *BuiltinLowering::addImm() {
  const unsigned Mod = mod(2, 0x111);
  auto *Imm = dyn_cast<ConstantInt>(scalarArg(1));
  if (!Imm || !isInt<12>(Imm->getSExtValue()))
    return addInt(splat(scalarArg(1)), arg(0), Mod);
  return makeOp(Mod & 4 ? Intrinsic::riscv_tt_sfp_cc_iadd_i
                        : Intrinsic::riscv_tt_sfp_cc_iadd_i_setcc,
                IntVecTy, false, {arg(0), Imm, B.getInt32(Mod | 1)});
}

/// sfpsetman_i. A constant up to 4095 is the upper 12 bits of the mantissa,
/// like in the instruction. Anything else is all 23 bits.
Value *BuiltinLowering::setMantissa() {
  mod(2, 1);
  auto *Imm = dyn_cast<ConstantInt>(scalarArg(1));
  if (Imm && isUInt<12>(Imm->getZExtValue()))
    return makeOp(Intrinsic::riscv_tt_sfp_cc_setman_i, FloatVecTy, false,
                  {floatArg(0), Imm, B.getInt32(1)});
  return makeOp(Intrinsic::riscv_tt_sfp_cc_setman, FloatVecTy, false,
                {floatArg(0), splat(scalarArg(1)), B.getInt32(0)});
}

Value *BuiltinLowering::approxReciprocal() {
  const unsigned Mod = mod(1, 7);
  if (Mod != 1)
    return makeOp(Intrinsic::riscv_tt_sfp_cc_arecip, FloatVecTy, false,
                  {floatArg(0), B.getInt32(Mod)});
  // The instruction also reads a condition, which the builtin has no argument
  // for. It is in L0.
  if (!Error.empty())
    return nullptr;
  Value *Cond = make(Intrinsic::riscv_tt_sfp_readlreg, IntVecTy, B.getInt32(0));
  return makeOp(Intrinsic::riscv_tt_sfp_cc_arecip_cond, FloatVecTy, false,
                {floatArg(0), Cond, B.getInt32(1)});
}

/// sfpstochrnd*. Random rounding depends on state.
Value *BuiltinLowering::round(bool HasDescale, bool IsImm) {
  if (!HasDescale) {
    Value *Mod = B.getInt32(mod(1, 0xcf));
    const unsigned Rnd = mod(2, 7);
    return makeOp(Rnd == 1 ? Intrinsic::riscv_tt_sfp_cc_stochrnd_rand
                           : Intrinsic::riscv_tt_sfp_cc_stochrnd,
                  IntVecTy, true, {floatArg(0), Mod, B.getInt32(Rnd)});
  }
  const unsigned Mod = mod(2, 0x30);
  const unsigned Rnd = mod(3, 7);
  if (IsImm)
    return makeOp(Rnd == 1 ? Intrinsic::riscv_tt_sfp_cc_stochrnd_descale_i_rand
                           : Intrinsic::riscv_tt_sfp_cc_stochrnd_descale_i,
                  IntVecTy, false,
                  {arg(0), imm(1, 5, /*IsSigned=*/false, 0, 31),
                   B.getInt32(Mod | 8), B.getInt32(Rnd)});
  return makeOp(Rnd == 1 ? Intrinsic::riscv_tt_sfp_cc_stochrnd_descale_rand
                         : Intrinsic::riscv_tt_sfp_cc_stochrnd_descale,
                IntVecTy, false,
                {arg(0), arg(1), B.getInt32(Mod), B.getInt32(Rnd)});
}

Value *BuiltinLowering::run() {
  StringRef Name = FullName;
  Name.consume_back("_lv");
  unsigned OldArg, Imm;
  getArgs(Call, OldArg, Imm, Args);
  if (OldArg && OldArg < Call.arg_size() &&
      Call.getArgOperand(OldArg)->getType() == IntVecTy)
    Old = Call.getArgOperand(OldArg);
  else if (OldArg)
    return fail("wrong arguments for '__builtin_rvtt_" + FullName + "'");
  Value *Res = lower(Name);
  assert((Res || !Error.empty()) && "Failed without an error");
  if (Error.empty() && !Call.getType()->isVoidTy() &&
      Res->getType() != Call.getType())
    return fail("wrong type for the result of '__builtin_rvtt_" + FullName +
                "'");
  return Error.empty() ? Res : nullptr;
}

Value *BuiltinLowering::lower(StringRef Name) {
  using namespace Intrinsic;
  auto Is = [&](StringRef S) { return Name == S; };
  auto Int = [&](unsigned V) { return B.getInt32(V); };

  // Values.
  if (Is("sfpassign"))
    return Old ? make(riscv_tt_sfp_assign_lv, IntVecTy, {Old, arg(0)}) : arg(0);
  if (Is("sfpconcat2"))
    return makeTuple({arg(0), arg(1)});
  if (Is("sfpselect2") || Is("sfpselect4") || Is("sfpselect8"))
    return select();
  if (Is("sfpload"))
    return load();
  if (Is("sfpstore"))
    return make(riscv_tt_sfp_store, IntVecTy,
                {arg(0), Int(constant(2, 0, 15)), Int(constant(3, 0, 7)),
                 imm(1, 13, /*IsSigned=*/false, -4096, 8191)});
  if (Is("sfploadi"))
    return loadImm();
  if (Is("sfpxloadi"))
    return extendedLoadImm();
  if (Is("sfpreadlreg"))
    return make(riscv_tt_sfp_readlreg, IntVecTy, Int(constant(0, 0, 15)));
  if (Is("sfpwritelreg"))
    return make(riscv_tt_sfp_writelreg, IntVecTy,
                {arg(0), Int(constant(1, 0, 7))});

  // Arithmetic.
  if (Is("sfpmad"))
    return makeOp(riscv_tt_sfp_cc_mad, FloatVecTy, false,
                  {floatArg(0), floatArg(1), floatArg(2), Int(mod(3, 0xf))});
  if (Is("sfpmul") || Is("sfpadd")) {
    // These are what the operators of vFloat use. The vendor GCC makes an
    // sfpmad of both, and libraries expect that.
    FastMathFlags FMF;
    FMF.setAllowContract();
    B.setFastMathFlags(FMF);
    return makeOp(Is("sfpmul") ? riscv_tt_sfp_cc_mul : riscv_tt_sfp_cc_add,
                  FloatVecTy, false,
                  {floatArg(0), floatArg(1), Int(mod(2, 0xf))});
  }
  if (Is("sfpmuli") || Is("sfpaddi"))
    return makeOp(Is("sfpmuli") ? riscv_tt_sfp_cc_muli : riscv_tt_sfp_cc_addi,
                  FloatVecTy, false,
                  {floatArg(0), imm(1, 16), Int(mod(2, 0x5))});
  if (Is("sfpmul24"))
    return makeOp(riscv_tt_sfp_cc_mul24, IntVecTy, false,
                  {arg(0), arg(1), Int(mod(2, 3))});
  if (Is("sfpiadd_v"))
    // The second operand is the one that isn't negated.
    return addInt(arg(1), arg(0), mod(2, 0x555));
  if (Is("sfpiadd_i"))
    return addImm();
  if (Is("sfpand") || Is("sfpor") || Is("sfpxor"))
    return makeOp(Is("sfpand")  ? riscv_tt_sfp_cc_and
                  : Is("sfpor") ? riscv_tt_sfp_cc_or
                                : riscv_tt_sfp_cc_xor,
                  IntVecTy, false, {arg(0), arg(1)});
  if (Is("sfpnot"))
    return makeOp(riscv_tt_sfp_cc_not, IntVecTy, false, arg(0));
  if (Is("sfpmov") || Is("sfpabs"))
    return makeOp(Is("sfpmov") ? riscv_tt_sfp_cc_mov : riscv_tt_sfp_cc_abs,
                  IntVecTy, true, {arg(0), Int(mod(1, 3))});
  if (Is("sfpshft_v"))
    return makeOp(riscv_tt_sfp_cc_shft, IntVecTy, false,
                  {arg(0), arg(1), Int(mod(2, 0x5))});
  if (Is("sfpshft_i"))
    return makeOp(
        riscv_tt_sfp_cc_shft_i, IntVecTy, false,
        {arg(0), imm(1, 12, /*IsSigned=*/true), Int(mod(2, 0x5) | 5)});
  if (Is("sfpgt") || Is("sfple"))
    return compare(Is("sfpgt"));

  // Fields of floats.
  if (Is("sfpexexp")) {
    const unsigned Mod = mod(1, 0xc0f);
    return makeOp(Mod & 10 ? riscv_tt_sfp_cc_exexp_setcc
                           : riscv_tt_sfp_cc_exexp,
                  IntVecTy, false, {floatArg(0), Int(Mod)});
  }
  if (Is("sfpexman"))
    return makeOp(riscv_tt_sfp_cc_exman, IntVecTy, false,
                  {floatArg(0), Int(mod(1, 3))});
  if (Is("sfplz")) {
    const unsigned Mod = mod(1, 0x4455);
    return makeOp(Mod & 10 ? riscv_tt_sfp_cc_lz_setcc : riscv_tt_sfp_cc_lz,
                  IntVecTy, false, {arg(0), Int(Mod)});
  }
  if (Is("sfpsetexp_v") || Is("sfpsetman_v") || Is("sfpsetsgn_v"))
    return makeOp(
        Is("sfpsetexp_v")   ? riscv_tt_sfp_cc_setexp
        : Is("sfpsetman_v") ? riscv_tt_sfp_cc_setman
                            : riscv_tt_sfp_cc_setsgn,
        FloatVecTy, false,
        {floatArg(0), arg(1), Int(mod(2, Is("sfpsetexp_v") ? 5 : 1))});
  if (Is("sfpsetexp_i") || Is("sfpsetsgn_i")) {
    // The modifier says that there is an immediate.
    mod(2, 1);
    return makeOp(Is("sfpsetexp_i") ? riscv_tt_sfp_cc_setexp_i
                                    : riscv_tt_sfp_cc_setsgn_i,
                  FloatVecTy, false,
                  {floatArg(0), imm(1, Is("sfpsetexp_i") ? 8 : 1), Int(1)});
  }
  if (Is("sfpsetman_i"))
    return setMantissa();
  if (Is("sfpdivp2"))
    return makeOp(riscv_tt_sfp_cc_divp2, FloatVecTy, false,
                  {floatArg(0), imm(1, 8), Int(mod(2, 3))});

  // Approximations and conversions.
  if (Is("sfparecip"))
    return approxReciprocal();
  if (Is("sfplut") || Is("sfplutfp32_3r") || Is("sfplutfp32_6r")) {
    // The documentation only guarantees these tables.
    const unsigned Num = Is("sfplutfp32_6r") ? 7 : 4;
    const unsigned Mod = constant(Num, 0, 15);
    if (!Error.empty())
      return nullptr;
    if (Is("sfplutfp32_3r") || (Is("sfplut") && Mod != 4) ||
        (Is("sfplutfp32_6r") && Mod != 2 && Mod != 6))
      return fail("the lookup table with modifier " + Twine(Mod) +
                  " of '__builtin_rvtt_" + FullName +
                  "' is not supported, because the hardware documentation "
                  "doesn't guarantee what it does");
    SmallVector<Value *, 8> Ops;
    for (unsigned I = 0; I != Num - 1; ++I)
      Ops.push_back(arg(I));
    Ops.append({floatArg(Num - 1), Int(Mod)});
    return makeOp(Is("sfplut") ? riscv_tt_sfp_cc_lut : riscv_tt_sfp_cc_lutfp32,
                  FloatVecTy, false, Ops);
  }
  if (Is("sfpcast")) {
    const unsigned Mod = mod(1, 0xf);
    if (Mod == 1)
      return makeOp(riscv_tt_sfp_cc_cast_rand, FloatVecTy, false,
                    {arg(0), Int(Mod)});
    return makeOp(riscv_tt_sfp_cc_cast, IntVecTy, true, {arg(0), Int(Mod)});
  }
  if (Is("sfpstochrnd"))
    return round(/*HasDescale=*/false, /*IsImm=*/false);
  if (Is("sfpstochrnd_descale_v") || Is("sfpstochrnd_descale_i"))
    return round(/*HasDescale=*/true, Is("sfpstochrnd_descale_i"));

  // Several results, and moves between lanes.
  if (Is("sfpswap"))
    return makeTuple(make(riscv_tt_sfp_cc_swap, IntVecTy,
                          {arg(0), arg(1), Int(mod(2, 0x3ff))}));
  if (Is("sfptransp")) {
    SmallVector<Value *, 8> Ops;
    for (unsigned I = 0; I != 8; ++I)
      Ops.push_back(arg(I));
    return makeTuple(make(riscv_tt_sfp_cc_transp, IntVecTy, Ops));
  }
  if (Is("sfpshft2_copy4"))
    // The first of the four registers is overwritten without being used.
    return makeTuple(make(
        riscv_tt_sfp_cc_shft2_copy4, IntVecTy,
        {PoisonValue::get(IntVecTy), arg(0), arg(1), arg(2), Int(mod(3, 1))}));
  if (Is("sfpshft2_subvec_copy4"))
    // The one that is shifted is the last argument.
    return makeTuple(make(riscv_tt_sfp_cc_shft2_copy4, IntVecTy,
                          {arg(3), arg(0), arg(1), arg(2), Int(mod(4, 2))}));
  if (Is("sfpshft2_subvec_shfl1_copy4"))
    return makeTuple(make(riscv_tt_sfp_cc_shft2_copy4_ror, IntVecTy,
                          {arg(0), arg(1), arg(2), arg(3), Int(mod(4, 4))}));
  if (Is("sfpshft2_subvec_shfl1"))
    return makeOp(riscv_tt_sfp_cc_shft2_lanes, IntVecTy, true,
                  {arg(0), Int(mod(1, 0x18))});

  // Configuration.
  if (Is("sfpreadconfig"))
    return makeOp(riscv_tt_sfp_cc_readconfig, IntVecTy, true,
                  Int(constant(0, 0, 15)));
  if (Is("sfpwriteconfig_v"))
    return make(riscv_tt_sfp_writeconfig, IntVecTy,
                {arg(0), Int(constant(2, 0, 15)), Int(mod(1, 0x55))});
  if (Is("sfpwriteconfig_i"))
    return make(riscv_tt_sfp_writeconfig_i, {},
                {imm(0, 16), Int(constant(2, 0, 15)), Int(mod(1, 0x55) | 1)});
  if (Is("sfpnop"))
    return make(riscv_tt_sfp_nop, {}, {});

  // Lane flags.
  if (Is("sfpsetcc"))
    return make(riscv_tt_sfp_cc_setcc, IntVecTy, {arg(0), Int(mod(1, 0x55))});
  if (Is("sfpencc"))
    return make(riscv_tt_sfp_cc_encc, {},
                {Int(constant(1, 0, 3)), Int(mod(0, 0x707))});
  if (Is("sfpcompc"))
    return make(riscv_tt_sfp_cc_compc, {}, {});
  if (Is("sfppushc") || Is("sfppopc"))
    return make(Is("sfppushc") ? riscv_tt_sfp_cc_pushc : riscv_tt_sfp_cc_popc,
                {}, Int(constant(0, 0, 15)));
  if (Is("sfpxcmp"))
    // Comparisons 0 to 5 with one of four types.
    return make(riscv_tt_sfp_cc_cmp, IntVecTy,
                {arg(0), arg(1), Int(constant(2, 0, 53))});
  if (Is("sfpxlogic"))
    return make(riscv_tt_sfp_cc_logic, {},
                {scalarArg(1), scalarArg(2), Int(constant(0, 0, 3))});
  if (Is("sfpxcond")) {
    make(riscv_tt_sfp_cc_apply, {}, scalarArg(2));
    return Int(0);
  }
  if (Is("sfpxpred"))
    // Only connects the parts of a v_if. Our intrinsics don't need that.
    return Int(0);

  return fail("unknown SFPU builtin '" + FullName + "'");
}

void RISCVSFPU::getConstantArgs(const IntrinsicInst &II,
                                SmallVectorImpl<unsigned> &Args) {
  if (!isBuiltin(II))
    return;
  unsigned Old, Imm;
  getArgs(II, Old, Imm, Args);
  erase_if(Args, [&](unsigned Arg) {
    return Arg == Imm || !II.getArgOperand(Arg)->getType()->isIntegerTy();
  });
}

bool RISCVSFPU::changesLaneFlags(const IntrinsicInst &II) {
  switch (II.getIntrinsicID()) {
  case Intrinsic::riscv_tt_sfp_builtin:
  case Intrinsic::riscv_tt_sfp_builtin_void:
    return is_contained(
        {"sfpsetcc", "sfpencc", "sfpcompc", "sfppushc", "sfppopc", "sfpxcond"},
        getBuiltinName(II));
  case Intrinsic::riscv_tt_sfp_cc_setcc:
  case Intrinsic::riscv_tt_sfp_cc_encc:
  case Intrinsic::riscv_tt_sfp_cc_compc:
  case Intrinsic::riscv_tt_sfp_cc_pushc:
  case Intrinsic::riscv_tt_sfp_cc_popc:
  case Intrinsic::riscv_tt_sfp_cc_apply:
    return true;
  default:
    return false;
  }
}

int RISCVSFPU::getStackChange(const IntrinsicInst &II) {
  StringRef Name;
  switch (II.getIntrinsicID()) {
  case Intrinsic::riscv_tt_sfp_cc_pushc:
    return 1;
  case Intrinsic::riscv_tt_sfp_cc_popc:
    return -1;
  case Intrinsic::riscv_tt_sfp_builtin:
  case Intrinsic::riscv_tt_sfp_builtin_void:
    Name = getBuiltinName(II);
    return Name == "sfppushc" ? 1 : Name == "sfppopc" ? -1 : 0;
  default:
    return 0;
  }
}

/// Whether an intrinsic uses V, or a cast of it to the other type.
static bool isUsedByIntrinsic(const Value &V) {
  return any_of(V.users(), [](const User *U) {
    return isa<IntrinsicInst>(U) ||
           (isa<BitCastInst>(U) && isUsedByIntrinsic(*U));
  });
}

bool RISCVSFPU::isTooEarlyToLower(const IntrinsicInst &Call) {
  if (!isBuiltin(Call))
    return false;
  StringRef Name = getBuiltinName(Call);
  if (Name == "sfpmul")
    return !Call.use_empty() && !isUsedByIntrinsic(Call);
  if (Name == "sfpsetman_i" || Name == "sfpsetman_i_lv") {
    unsigned Old, Imm;
    SmallVector<unsigned, 8> Args;
    getArgs(Call, Old, Imm, Args);
    return !isa<ConstantInt>(Call.getArgOperand(Imm));
  }
  return false;
}

/// Replace Call by other intrinsics. If that isn't possible, return null and
/// set Error. Otherwise append the new instructions to New.
Value *RISCVSFPU::lowerBuiltin(IntrinsicInst &Call,
                               SmallVectorImpl<Instruction *> &New,
                               std::string &Error) {
  BasicBlock &BB = *Call.getParent();
  Instruction *Prev = Call.getPrevNode();
  Value *Res = BuiltinLowering(Call, Error).run();
  auto Begin = Prev ? std::next(Prev->getIterator()) : BB.begin();
  if (!Res) {
    // Leave nothing behind that InstCombine would see as a change.
    while (Call.getPrevNode() != Prev)
      Call.getPrevNode()->eraseFromParent();
    return nullptr;
  }
  for (Instruction &I : make_range(Begin, Call.getIterator()))
    New.push_back(&I);
  return Res;
}

/// Replace all builtins that are left before instruction selection.
bool RISCVSFPU::lowerBuiltins(Function &F, bool IsOptimized, bool &HasError) {
  SmallVector<IntrinsicInst *> Calls, Tuples;
  for (BasicBlock *BB : ReversePostOrderTraversal<Function *>(&F))
    for (Instruction &I : *BB)
      if (auto *II = dyn_cast<IntrinsicInst>(&I))
        if (isBuiltin(*II))
          Calls.push_back(II);

  for (IntrinsicInst *Call : Calls) {
    SmallVector<Instruction *, 16> New;
    std::string Error;
    Value *Res = lowerBuiltin(*Call, New, Error);
    if (!Res) {
      // Without optimization, all errors have the same reason.
      if (IsOptimized)
        F.getContext().diagnose(DiagnosticInfoUnsupported(
            F, Error + RISCVSFPU::getInlinedAt(Call->getDebugLoc()),
            Call->getDebugLoc()));
      else if (!HasError)
        F.getContext().diagnose(DiagnosticInfoUnsupported(
            F, getNeedsOptimizationMessage(), Call->getDebugLoc()));
      HasError = true;
    }
    if (!Call->getType()->isVoidTy())
      Call->replaceAllUsesWith(Res ? Res : PoisonValue::get(Call->getType()));
    Call->eraseFromParent();
  }

  for (Instruction &I : instructions(F))
    if (auto *II = dyn_cast<IntrinsicInst>(&I))
      if (II->getIntrinsicID() == Intrinsic::riscv_tt_sfp_tuple &&
          II->use_empty())
        Tuples.push_back(II);
  for (IntrinsicInst *Tuple : Tuples)
    RecursivelyDeleteTriviallyDeadInstructions(Tuple);
  return !Calls.empty() || !Tuples.empty();
}
