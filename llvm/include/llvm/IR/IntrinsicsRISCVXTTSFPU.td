//===- IntrinsicsRISCVXTTSFPU.td - Tensix SFPU intrinsics --*- tablegen -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// This file defines the intrinsics for the vector unit (SFPU) of Tenstorrent's
// Tensix coprocessor.
//
// An SFPU value is a <32 x i32> or a <32 x float>. These types only carry a
// value from one of these intrinsics to another. Generic operations on them,
// such as add, fcmp or extractelement, and constants other than undef and
// poison are errors, see RISCVCheckSFPU.cpp. So the meaning of a program is
// that of the intrinsics, which should not be replaced by generic operations.
//
// A value can only live in one of the 8 SFPU registers: there is no way to
// spill it, to pass it to a function that is not inlined, or to keep it across
// a call.
//
// The instruction modifiers, address modes and offsets are those of the
// instruction with the same name. Modifiers that the hardware documentation
// doesn't define are errors. Those that set the lane flags belong to other
// intrinsics, which have names with cc.
//
// Modifiers must be constants. Other immediates, called "immediate" and
// "offset" here, can also be values that are only known at run time. The core
// then stores the instruction to the instruction buffer. A constant that is not
// in the range of the immediate is an error; of a run-time value only the low
// bits are used, as many as the instruction has.
//
// Dst, the counters used to address it, the lane flags and the configuration
// are state that is not visible to the program, so they are modelled as
// inaccessible memory.
//
//===----------------------------------------------------------------------===//

// An operand which must be a constant from lo to hi, inclusive.
class SFPUImm<int idx, int lo, int hi> {
  list<IntrinsicProperty> Props = [ImmArg<ArgIndex<idx>>,
                                   Range<ArgIndex<idx>, lo, !add(hi, 1)>];
  // The same after another operand was added in front.
  list<IntrinsicProperty> ShiftedProps =
      [ImmArg<ArgIndex<!add(idx, 1)>>,
       Range<ArgIndex<!add(idx, 1)>, lo, !add(hi, 1)>];
}

// The modifier of an instruction. Which ones are supported depends on the
// intrinsic. The others are errors when they are selected, not here, to be able
// to explain why.
class SFPUMod<int idx> : SFPUImm<idx, 0, 15>;

// The properties of an operation's immediates.
class SFPUImmProps<list<SFPUImm> imms> {
  list<IntrinsicProperty> Props =
      !foldl([]<IntrinsicProperty>, imms, acc, imm,
             !listconcat(acc, imm.Props));
  list<IntrinsicProperty> ShiftedProps =
      !foldl([]<IntrinsicProperty>, imms, acc, imm,
             !listconcat(acc, imm.ShiftedProps));
}
// The type of an additional first operand like the result.
class SFPUOldParam<LLVMType ret> {
  LLVMType Type = !if(!eq(ret, llvm_anyvector_ty), LLVMMatchType<0>, ret);
}

let TargetPrefix = "riscv" in {

// An operation that computes all lanes from its operands and nothing else.
class RISCVSFPUPure<list<LLVMType> ret, list<LLVMType> params,
                    list<IntrinsicProperty> props = []>
    : DefaultAttrsIntrinsic<ret, params,
                            !listconcat([IntrNoMem, IntrSpeculatable], props)>;

// An operation that also depends on state, or changes it.
class RISCVSFPUState<list<LLVMType> ret, list<LLVMType> params,
                     list<IntrinsicProperty> props = []>
    : DefaultAttrsIntrinsic<ret, params,
                            !listconcat([IntrInaccessibleMemOnly], props)>;

// An operation that is only done in lanes that are enabled by the lane flags.
// It must not move past anything that could change them, and that includes
// ordinary stores: C++ code can write to the instruction buffer.
class RISCVSFPUMasked<list<LLVMType> ret, list<LLVMType> params,
                      list<IntrinsicProperty> props = []>
    : DefaultAttrsIntrinsic<ret, params, !listconcat([IntrReadMem], props)>;

// The same if it also changes the lane flags or other state.
class RISCVSFPUMaskedState<list<LLVMType> ret, list<LLVMType> params,
                           list<IntrinsicProperty> props = []>
    : DefaultAttrsIntrinsic<ret, params,
                            !listconcat([IntrWrite<[InaccessibleMem]>],
                                        props)>;

// These define an operation for all lanes, <x>, and the same one under the lane
// flags, cc.<x>. See "Lane flags" below.
// props are only for the first one, where two operands can commute.
multiclass SFPUOp<LLVMType ret, list<LLVMType> params, list<SFPUImm> imms = [],
                  list<IntrinsicProperty> props = []> {
  def "" : RISCVSFPUPure<[ret], params,
                         !listconcat(props, SFPUImmProps<imms>.Props)>;
  def !subst("_sfp_", "_sfp_cc_", NAME)
      : RISCVSFPUMasked<[ret],
                        !listconcat([SFPUOldParam<ret>.Type], params),
                        SFPUImmProps<imms>.ShiftedProps>;
}
multiclass SFPUStateOp<LLVMType ret, list<LLVMType> params,
                       list<SFPUImm> imms = []> {
  def "" : RISCVSFPUState<[ret], params, SFPUImmProps<imms>.Props>;
  def !subst("_sfp_", "_sfp_cc_", NAME)
      : RISCVSFPUMaskedState<[ret],
                             !listconcat([SFPUOldParam<ret>.Type], params),
                             SFPUImmProps<imms>.ShiftedProps>;
}
// Disabled lanes keep an operand that the instruction has anyway.
multiclass SFPUTiedOp<list<LLVMType> ret, list<LLVMType> params,
                      list<SFPUImm> imms = []> {
  def "" : RISCVSFPUPure<ret, params, SFPUImmProps<imms>.Props>;
  def !subst("_sfp_", "_sfp_cc_", NAME)
      : RISCVSFPUMasked<ret, params, SFPUImmProps<imms>.Props>;
}

//===----------------------------------------------------------------------===//
// Dst and constants
//===----------------------------------------------------------------------===//

// V load(i32 modifier, i32 address mode, i32 offset)
// Only for the modifiers that write a whole register. This also writes state,
// as an address mode can move the counters.
defm int_riscv_tt_sfp_load
    : SFPUStateOp<llvm_anyvector_ty, [llvm_i32_ty, llvm_i32_ty, llvm_i32_ty],
                  [SFPUMod<0>, SFPUImm<1, 0, 7>]>;

// V load.half(V old, i32 modifier, i32 address mode, i32 offset) = old with its
// low (modifier 14) or high (15) half replaced.
def int_riscv_tt_sfp_load_half
    : RISCVSFPUState<[llvm_anyvector_ty],
                     [LLVMMatchType<0>, llvm_i32_ty, llvm_i32_ty, llvm_i32_ty],
                     !listconcat(SFPUMod<1>.Props,
                                 SFPUImm<2, 0, 7>.Props)>;
def int_riscv_tt_sfp_cc_load_half
    : RISCVSFPUMaskedState<[llvm_anyvector_ty],
                           [LLVMMatchType<0>, llvm_i32_ty, llvm_i32_ty,
                            llvm_i32_ty],
                           !listconcat(SFPUMod<1>.Props,
                                       SFPUImm<2, 0, 7>.Props)>;

// void store(V value, i32 modifier, i32 address mode, i32 offset)
def int_riscv_tt_sfp_store
    : RISCVSFPUState<[],
                     [llvm_anyvector_ty, llvm_i32_ty, llvm_i32_ty, llvm_i32_ty],
                     !listconcat(SFPUMod<1>.Props,
                                 SFPUImm<2, 0, 7>.Props)>;

// V loadi(i32 modifier, i32 immediate), the same constant in all lanes. The
// modifier is 0 for the high half of a float, 1 for a half-precision float, 2
// for a zero-extended and 4 for a sign-extended integer.
//
// V loadi.half(V old, i32 modifier, i32 immediate) = old with its high
// (modifier 8) or low (10) half replaced. Together with loadi this makes any
// constant.
//
// V splat(i32 value) = any constant or run-time value in all lanes.
//
// The immediate is the 16 bits of the instruction. These only describe the
// constant: it may be in one of the registers that always hold it, be loaded by
// other instructions, or more than once.
defm int_riscv_tt_sfp_loadi
    : SFPUOp<llvm_anyvector_ty, [llvm_i32_ty, llvm_i32_ty], [SFPUMod<0>]>;
defm int_riscv_tt_sfp_loadi_half
    : SFPUTiedOp<[llvm_anyvector_ty], [LLVMMatchType<0>, llvm_i32_ty,
                 llvm_i32_ty], [SFPUMod<1>]>;
defm int_riscv_tt_sfp_splat : SFPUOp<llvm_anyvector_ty, [llvm_i32_ty]>;

//===----------------------------------------------------------------------===//
// Arithmetic
//===----------------------------------------------------------------------===//

// mad(a, b, c, i32 modifier) = a * b + c. Modifier 1 negates a and 2 negates c.
defm int_riscv_tt_sfp_mad
    : SFPUOp<llvm_v32f32_ty, [llvm_v32f32_ty, llvm_v32f32_ty, llvm_v32f32_ty,
             llvm_i32_ty], [SFPUMod<3>]>;

// mul(a, b, i32 modifier) = a * b
// add(b, c, i32 modifier) = b + c
defm int_riscv_tt_sfp_mul
    : SFPUOp<llvm_v32f32_ty, [llvm_v32f32_ty, llvm_v32f32_ty, llvm_i32_ty],
             [SFPUMod<2>]>;
defm int_riscv_tt_sfp_add
    : SFPUOp<llvm_v32f32_ty, [llvm_v32f32_ty, llvm_v32f32_ty, llvm_i32_ty],
             [SFPUMod<2>]>;

// muli(d, i32 immediate, i32 modifier) = d * immediate
// addi(d, i32 immediate, i32 modifier) = d + immediate
// The immediate is the high half of a float, 0 to 65535. Modifier 2 negates d.
foreach op = ["muli", "addi"] in
defm int_riscv_tt_sfp_ # op
    : SFPUOp<llvm_v32f32_ty, [llvm_v32f32_ty, llvm_i32_ty, llvm_i32_ty],
             [SFPUMod<2>]>;

// mul24(a, b, i32 modifier) = the low (0) or high (1) 23 bits of the product of
// the low 23 bits of a and b.
defm int_riscv_tt_sfp_mul24
    : SFPUOp<llvm_v32i32_ty, [llvm_v32i32_ty, llvm_v32i32_ty, llvm_i32_ty],
             [SFPUMod<2>], [Commutative]>;

// iadd(c, d, i32 modifier) = c + d (modifier 4), or c - d (6).
// iadd.i(c, i32 immediate, i32 modifier) = c + immediate (5), -2048 to 2047
// The other modifiers set the lane flags, see cc.iadd.setcc.
defm int_riscv_tt_sfp_iadd
    : SFPUOp<llvm_v32i32_ty, [llvm_v32i32_ty, llvm_v32i32_ty, llvm_i32_ty],
             [SFPUMod<2>]>;
defm int_riscv_tt_sfp_iadd_i
    : SFPUOp<llvm_v32i32_ty, [llvm_v32i32_ty, llvm_i32_ty, llvm_i32_ty],
             [SFPUMod<2>]>;

// and(b, c) = b & c, or(b, c) = b | c, xor(c, d) = c ^ d
foreach op = ["and", "or", "xor"] in
defm int_riscv_tt_sfp_ # op
    : SFPUOp<llvm_v32i32_ty, [llvm_v32i32_ty, llvm_v32i32_ty], [],
             [Commutative]>;

// mov(c, i32 modifier) = c (0), or c with its sign bit inverted (1).
defm int_riscv_tt_sfp_mov
    : SFPUOp<llvm_anyvector_ty, [LLVMMatchType<0>, llvm_i32_ty], [SFPUMod<1>]>;

// not(c) = ~c
defm int_riscv_tt_sfp_not : SFPUOp<llvm_v32i32_ty, [llvm_v32i32_ty]>;

// abs(c, i32 modifier) = the absolute value of an integer (0) or a float (1),
// which leaves the smallest integer and negative NaNs unchanged.
defm int_riscv_tt_sfp_abs
    : SFPUOp<llvm_anyvector_ty, [LLVMMatchType<0>, llvm_i32_ty], [SFPUMod<1>]>;

// shft(d, c, i32 modifier) = d << c, or d >> -c if c is negative. The right
// shift is logical (0) or arithmetic (2). The amount is taken modulo 32.
// shft.i(c, i32 immediate, i32 modifier) = the same by an immediate from -2048
// to 2047, logical (5) or arithmetic (7).
defm int_riscv_tt_sfp_shft
    : SFPUOp<llvm_v32i32_ty, [llvm_v32i32_ty, llvm_v32i32_ty, llvm_i32_ty],
             [SFPUMod<2>]>;
defm int_riscv_tt_sfp_shft_i
    : SFPUOp<llvm_v32i32_ty, [llvm_v32i32_ty, llvm_i32_ty, llvm_i32_ty],
             [SFPUMod<2>]>;

// gt(d, c, i32 modifier) = d > c ? -1 : 0
// le(d, c, i32 modifier) = d <= c ? -1 : 0
// Only for modifier 8. The inputs are floats or sign-magnitude integers in
// their total order: -NaN < -infinity < ... < -0 < 0 < ... < infinity < NaN.
foreach op = ["gt", "le"] in
defm int_riscv_tt_sfp_ # op
    : SFPUOp<llvm_v32i32_ty, [llvm_anyvector_ty, LLVMMatchType<0>, llvm_i32_ty],
             [SFPUMod<2>]>;

//===----------------------------------------------------------------------===//
// Fields of floats
//===----------------------------------------------------------------------===//

// exexp(c, i32 modifier) = the exponent, without (0) or with (1) its bias.
// exman(c, i32 modifier) = the mantissa, with (0) or without (1) the hidden
// bit.
foreach op = ["exexp", "exman"] in
defm int_riscv_tt_sfp_ # op
    : SFPUOp<llvm_v32i32_ty, [llvm_v32f32_ty, llvm_i32_ty], [SFPUMod<1>]>;

// lz(c, i32 modifier) = the number of leading zeros of c (0), or of c without
// its sign bit (4).
defm int_riscv_tt_sfp_lz
    : SFPUOp<llvm_v32i32_ty, [llvm_v32i32_ty, llvm_i32_ty], [SFPUMod<1>]>;

// setexp(c, d, i32 modifier) = c with the exponent field replaced by the low 8
// bits (0) or the exponent field (2) of d.
// setman(c, d, i32 modifier) = c with the mantissa of d (0)
// setsgn(c, d, i32 modifier) = c with the sign of d (0)
foreach op = ["setexp", "setman", "setsgn"] in
defm int_riscv_tt_sfp_ # op
    : SFPUOp<llvm_v32f32_ty, [llvm_v32f32_ty, llvm_v32i32_ty, llvm_i32_ty],
             [SFPUMod<2>]>;

// setexp.i(c, i32 immediate, i32 modifier), an exponent field from 0 to 255
// setman.i(c, i32 immediate, i32 modifier), the high 12 bits of the mantissa
// setsgn.i(c, i32 immediate, i32 modifier), a sign bit
// Only for modifier 1.
foreach op = ["setexp", "setman", "setsgn"] in
defm int_riscv_tt_sfp_ # op # _i
    : SFPUOp<llvm_v32f32_ty, [llvm_v32f32_ty, llvm_i32_ty, llvm_i32_ty],
             [SFPUMod<2>]>;

// divp2(c, i32 immediate, i32 modifier) = c with the exponent field replaced by
// the immediate (0), or with the immediate added to it (1) unless c is infinite
// or NaN. From -128 to 255; only 8 bits are used.
defm int_riscv_tt_sfp_divp2
    : SFPUOp<llvm_v32f32_ty, [llvm_v32f32_ty, llvm_i32_ty, llvm_i32_ty],
             [SFPUMod<2>]>;

//===----------------------------------------------------------------------===//
// Approximations
//===----------------------------------------------------------------------===//

// arecip(c, i32 modifier) = approximately 1 / c (0) or e^|c| with the sign of c
// (2).
// arecip.cond(c, b, i32 modifier) = approximately 1 / |c| in lanes where b is
// negative, c in the others (1).
defm int_riscv_tt_sfp_arecip
    : SFPUOp<llvm_v32f32_ty, [llvm_v32f32_ty, llvm_i32_ty], [SFPUMod<1>]>;
defm int_riscv_tt_sfp_arecip_cond
    : SFPUOp<llvm_v32f32_ty, [llvm_v32f32_ty, llvm_v32i32_ty, llvm_i32_ty],
             [SFPUMod<2>]>;

// lut(l0, l1, l2, x, i32 modifier)
// A linear function of |x| with 8-bit coefficients from l0, l1 or l2, and the
// sign of x (4).
// lutfp32(l0, l1, l2, l4, l5, l6, x, i32 modifier)
// The same with 16-bit coefficients. The sign is that of the function (2) or of
// x (6).
defm int_riscv_tt_sfp_lut
    : SFPUOp<llvm_v32f32_ty, [llvm_v32i32_ty, llvm_v32i32_ty, llvm_v32i32_ty,
             llvm_v32f32_ty, llvm_i32_ty], [SFPUMod<4>]>;
defm int_riscv_tt_sfp_lutfp32
    : SFPUOp<llvm_v32f32_ty, [llvm_v32i32_ty, llvm_v32i32_ty, llvm_v32i32_ty,
             llvm_v32i32_ty, llvm_v32i32_ty, llvm_v32i32_ty, llvm_v32f32_ty,
             llvm_i32_ty], [SFPUMod<7>]>;

//===----------------------------------------------------------------------===//
// Conversions
//===----------------------------------------------------------------------===//

// cast(c, i32 modifier) = a sign-magnitude integer as a float (0), the absolute
// value of an integer (2), or a two's complement integer as sign-magnitude or
// the opposite (3).
//
// stochrnd(c, i32 modifier, i32 rounding) = a float with the precision of a
// 16-bit format (0, 1), or as a uint8 (2), int8 (3), uint16 (6) or int16 (7).
// stochrnd.descale(c, b, i32 modifier, i32 rounding) = a sign-magnitude integer
// divided by 2^b, as a uint8 (4) or int8 (5).
// stochrnd.descale.i(c, i32 immediate, i32 modifier, i32 rounding) = the same
// by an immediate from 0 to 31, as a uint8 (12) or int8 (13).
// The rounding is to nearest (0), with ties away from zero, or towards zero
// (2), except that Blackhole also rounds away from zero if all bits that are
// removed are ones. Integers are clamped, and signed ones are sign-magnitude.
//
// The hardware also makes a new random number for each stochrnd, even though
// the result doesn't depend on it. That isn't modelled.
defm int_riscv_tt_sfp_cast
    : SFPUOp<llvm_anyvector_ty, [llvm_v32i32_ty, llvm_i32_ty], [SFPUMod<1>]>;
defm int_riscv_tt_sfp_stochrnd
    : SFPUOp<llvm_anyvector_ty, [llvm_v32f32_ty, llvm_i32_ty, llvm_i32_ty],
             [SFPUMod<1>, SFPUImm<2, 0, 3>]>;
defm int_riscv_tt_sfp_stochrnd_descale
    : SFPUOp<llvm_v32i32_ty, [llvm_v32i32_ty, llvm_v32i32_ty, llvm_i32_ty,
             llvm_i32_ty], [SFPUMod<2>, SFPUImm<3, 0, 3>]>;
defm int_riscv_tt_sfp_stochrnd_descale_i
    : SFPUOp<llvm_v32i32_ty, [llvm_v32i32_ty, llvm_i32_ty, llvm_i32_ty,
             llvm_i32_ty], [SFPUMod<2>, SFPUImm<3, 0, 3>]>;

// The same with stochastic rounding (1). The result depends on random numbers,
// so these are never removed, duplicated or reordered.
defm int_riscv_tt_sfp_cast_rand
    : SFPUStateOp<llvm_v32f32_ty, [llvm_v32i32_ty, llvm_i32_ty], [SFPUMod<1>]>;
defm int_riscv_tt_sfp_stochrnd_rand
    : SFPUStateOp<llvm_anyvector_ty, [llvm_v32f32_ty, llvm_i32_ty, llvm_i32_ty],
                  [SFPUMod<1>, SFPUImm<2, 0, 3>]>;
defm int_riscv_tt_sfp_stochrnd_descale_rand
    : SFPUStateOp<llvm_v32i32_ty, [llvm_v32i32_ty, llvm_v32i32_ty, llvm_i32_ty,
                  llvm_i32_ty], [SFPUMod<2>, SFPUImm<3, 0, 3>]>;
defm int_riscv_tt_sfp_stochrnd_descale_i_rand
    : SFPUStateOp<llvm_v32i32_ty, [llvm_v32i32_ty, llvm_i32_ty, llvm_i32_ty,
                  llvm_i32_ty], [SFPUMod<2>, SFPUImm<3, 0, 3>]>;

//===----------------------------------------------------------------------===//
// Several results, and moves between lanes
//===----------------------------------------------------------------------===//

// {V, V} swap(d, c, i32 modifier) = {c, d} (0), or {min(d, c), max(d, c)} (1)
// in the order of gt. 2 to 8 have the maximum first in some rows of 8 lanes,
// and 9 in all of them. The configuration can exchange minimum and maximum.
def int_riscv_tt_sfp_swap
    : DefaultAttrsIntrinsic<[llvm_anyvector_ty, LLVMMatchType<0>],
                            [LLVMMatchType<0>, LLVMMatchType<0>, llvm_i32_ty],
                            !listconcat([IntrReadMem, IntrInaccessibleMemOnly],
                                        SFPUMod<2>.Props)>;
def int_riscv_tt_sfp_cc_swap
    : RISCVSFPUMasked<[llvm_anyvector_ty, LLVMMatchType<0>],
                      [LLVMMatchType<0>, LLVMMatchType<0>, llvm_i32_ty],
                      SFPUMod<2>.Props>;

// {8 x V} transp(8 x V), which transposes two groups of 4 values: row j of
// value i becomes row i of value j. This needs all registers.
defm int_riscv_tt_sfp_transp
    : SFPUTiedOp<!listconcat([llvm_anyvector_ty],
                             !listsplat(LLVMMatchType<0>, 7)),
                 !listsplat(LLVMMatchType<0>, 8)>;

// {4 x V} shft2.copy4(a, b, c, d, i32 modifier) = {b, c, d, x}, where x is 0
// (0), or a moved down by one row of 8 lanes (1).
// {4 x V} shft2.copy4.ror(b, c, d, v, i32 modifier) = {b, c, d, x}, where x is
// v with each row rotated by one lane (2).
// shft2.lanes(c, i32 modifier) = c with each row rotated (3) or shifted (4) by
// one lane.
defm int_riscv_tt_sfp_shft2_copy4
    : SFPUTiedOp<!listconcat([llvm_anyvector_ty],
                             !listsplat(LLVMMatchType<0>, 3)),
                 !listconcat(!listsplat(LLVMMatchType<0>, 4), [llvm_i32_ty]),
                 [SFPUMod<4>]>;
defm int_riscv_tt_sfp_shft2_copy4_ror
    : SFPUTiedOp<!listconcat([llvm_anyvector_ty],
                             !listsplat(LLVMMatchType<0>, 3)),
                 !listconcat(!listsplat(LLVMMatchType<0>, 4), [llvm_i32_ty]),
                 [SFPUMod<4>]>;
defm int_riscv_tt_sfp_shft2_lanes
    : SFPUOp<llvm_anyvector_ty, [LLVMMatchType<0>, llvm_i32_ty], [SFPUMod<1>]>;

//===----------------------------------------------------------------------===//
// Configuration
//===----------------------------------------------------------------------===//

// V readconfig(i32 source) = an instruction template (0 to 3), a sequence (4 to
// 7) or the other settings (8) of sfploadmacro, a random number (9), or the
// lane configuration (15).
defm int_riscv_tt_sfp_readconfig
    : SFPUStateOp<llvm_anyvector_ty, [llvm_i32_ty], [SFPUImm<0, 0, 15>]>;

// void writeconfig(V value, i32 destination, i32 modifier)
// void writeconfig.i(i32 immediate, i32 destination, i32 modifier)
// The destinations are those of readconfig except 9, and the registers L12 to
// L14, which readlreg reads. The modifier is 0, or for 8 and 15 also 2, 4 or 6
// to combine the value with the old one by or, and or xor. For an immediate, 0
// to 65535, it is one more. The immediate can't be used for an instruction
// template, and sets L12 to L14 to their default values. Values use only the
// first row.
//
// L11 can't be written, because it is used for the constant -1.0. Values are
// not correct if the lane configuration turns off lanes or enables the tracking
// of indices (ENABLE_DEST_INDEX, ROW_MASK). These are errors in a constant.
def int_riscv_tt_sfp_writeconfig
    : RISCVSFPUState<[], [llvm_anyvector_ty, llvm_i32_ty, llvm_i32_ty],
                     !listconcat(SFPUImm<1, 0, 15>.Props,
                                 SFPUMod<2>.Props)>;
def int_riscv_tt_sfp_writeconfig_i
    : RISCVSFPUState<[], [llvm_i32_ty, llvm_i32_ty, llvm_i32_ty],
                     !listconcat(SFPUImm<1, 0, 15>.Props,
                                 SFPUMod<2>.Props)>;

// An sfpnop at this place among the operations that access state, including
// llvm.riscv.tt.push.
def int_riscv_tt_sfp_nop : RISCVSFPUState<[], []>;

//===----------------------------------------------------------------------===//
// Registers by name
//===----------------------------------------------------------------------===//

// void writelreg(V value, i32 register), 0 to 7
// V readlreg(i32 register), 0 to 15
//
// These connect values with SFPU instructions that the compiler doesn't know,
// from llvm.riscv.tt.push or inline assembly, and with the functions that run
// before and after this one.
//
// A register is reserved from writelreg to the last readlreg that can follow,
// or to the end of the function if there is none. During that time it holds the
// value at each unknown instruction, which may change it. A readlreg without an
// earlier writelreg reserves the register from the start of the function. A
// call that is not inlined ends the reservation; a later readlreg returns what
// the function left in the register.
//
// Registers that are not reserved can be used for other values at any time, so
// unknown instructions must only change reserved ones or those without a value.
def int_riscv_tt_sfp_writelreg
    : RISCVSFPUState<[], [llvm_anyvector_ty, llvm_i32_ty],
                     SFPUImm<1, 0, 7>.Props>;
def int_riscv_tt_sfp_readlreg
    : RISCVSFPUState<[llvm_anyvector_ty], [llvm_i32_ty],
                     SFPUImm<0, 0, 15>.Props>;

// What RISCVCheckSFPU makes from these, only for use in code generation. No
// instruction is needed for them. The value is in the given register at:
// - get: the start of the function, or after a call
// - hold: writelreg, or before an unknown instruction
// - take: after an unknown instruction
// - keep: the end of the function, or before a call
def int_riscv_tt_sfp_lreg_get
    : RISCVSFPUState<[llvm_v32i32_ty], [llvm_i32_ty], SFPUImm<0, 0, 7>.Props>;
foreach op = ["hold", "take"] in
def int_riscv_tt_sfp_lreg_ # op
    : RISCVSFPUState<[llvm_v32i32_ty], [llvm_v32i32_ty, llvm_i32_ty],
                     SFPUImm<1, 0, 7>.Props>;
def int_riscv_tt_sfp_lreg_keep
    : RISCVSFPUState<[], [llvm_v32i32_ty, llvm_i32_ty],
                     SFPUImm<1, 0, 7>.Props>;

//===----------------------------------------------------------------------===//
// Lane flags
//===----------------------------------------------------------------------===//

// Each lane has a flag that says whether it is enabled. Instructions leave
// their destination unchanged in lanes that aren't. A stack holds up to 8
// earlier sets of flags.
//
// All of the operations above except stores are defined for all lanes: they
// have no other operand, so they can't say what a disabled lane contains, and
// they can move past changes of the flags. They are only correct where all
// lanes are enabled. cc.<x> is the same operation under the flags that are set
// at this place in the program:
//
//   V cc.<x>(V old, operands of <x>...)
//     = <x>(operands...) in enabled lanes, old in the others
//
// old is poison if the others don't matter. cc.load.half, cc.loadi.half,
// cc.swap, cc.transp and cc.shft2.copy4 don't have it. They keep the operand
// that <x> replaces, which is the one with the same position as the result.
// cc.shft2.copy4.ror(b, c, d, v) keeps {undefined, b, c, d}.
//
// store, nop, assign.lv, readlreg, writelreg, writeconfig and writeconfig.i
// belong to both kinds. A store writes enabled lanes only, except with modifier
// 10. readlreg and writelreg copy all lanes.
//
// A function can have both kinds, usually after inlining. <x> means all lanes
// wherever it is. If it only computes a value, LLVM can move it between changes
// of the flags, and all lanes are enabled around it there. If it accesses state,
// like load, it stays where it is, and all lanes have to be enabled already.
//
// All lanes are enabled and the stack is empty when a function starts. The same
// has to be true when it returns and when it calls a function that isn't
// inlined. It is an error if that can't be shown, see RISCVSFPULaneFlags.cpp.

// assign.lv(old, new) = new in the lanes that are enabled by the lane flags,
// old in the others.
def int_riscv_tt_sfp_assign_lv
    : RISCVSFPUMasked<[llvm_anyvector_ty],
                      [LLVMMatchType<0>, LLVMMatchType<0>]>;

// These instructions change the flags. The modifiers and immediates are those
// of the hardware:
//
// setcc(V, i32 modifier) disables lanes unless V is negative (0), not zero (2),
// not negative (4) or zero (6) there, as an integer.
// setcc.i(i32 immediate, i32 modifier) disables all lanes unless bit 0 of the
// immediate is set (1), or in any case (8).
// encc(i32 immediate, i32 modifier) sets all lanes. (3, 10) enables them.
// compc() enables the lanes that are enabled by the top of the stack, or all if
// it is empty, but are disabled now.
// pushc(i32 modifier) copies the flags to the stack (0), or combines them with
// its top.
// popc(i32 modifier) takes them from the stack (0), or combines them with its
// top, which stays there.
def int_riscv_tt_sfp_cc_setcc
    : RISCVSFPUMaskedState<[], [llvm_anyvector_ty, llvm_i32_ty],
                           SFPUMod<1>.Props>;
def int_riscv_tt_sfp_cc_setcc_i
    : RISCVSFPUMaskedState<[], [llvm_i32_ty, llvm_i32_ty],
                           !listconcat(SFPUImm<0, 0, 4095>.Props,
                                       SFPUMod<1>.Props)>;
def int_riscv_tt_sfp_cc_encc
    : RISCVSFPUMaskedState<[], [llvm_i32_ty, llvm_i32_ty],
                           !listconcat(SFPUImm<0, 0, 3>.Props,
                                       SFPUMod<1>.Props)>;
def int_riscv_tt_sfp_cc_compc : RISCVSFPUMaskedState<[], []>;
foreach op = ["pushc", "popc"] in
def int_riscv_tt_sfp_cc_ # op
    : RISCVSFPUMaskedState<[], [llvm_i32_ty], SFPUMod<0>.Props>;

// Arithmetic that also disables lanes, depending on its result:
//
// iadd.setcc(old, c, d, i32 modifier), iadd.i.setcc(old, c, i32 immediate, i32
// modifier): unless it is negative (0, 2 and 1) or not negative (8, 10 and 9).
// lz.setcc(old, c, i32 modifier): unless c is not zero (2, 6), or zero (10,
// 14).
// exexp.setcc(old, c, i32 modifier): unless the result is negative (2, 3) or
// not negative (10, 11).
// gt.setcc(old, d, c, i32 modifier), le.setcc: unless the comparison is true.
// The modifier has bit 3 set, and at least one of these bits:
// - 0: change the flags
// - 1: instead or also change the top of the stack, to the result of the
//   comparison and the old top (2), or the comparison or the old top (6)
// gt.test(d, c, i32 modifier), le.test: only set the flags. The modifier is the
// same without bit 3.
def int_riscv_tt_sfp_cc_iadd_setcc
    : RISCVSFPUMaskedState<[llvm_v32i32_ty],
                           [llvm_v32i32_ty, llvm_v32i32_ty, llvm_v32i32_ty,
                            llvm_i32_ty], SFPUMod<3>.Props>;
def int_riscv_tt_sfp_cc_iadd_i_setcc
    : RISCVSFPUMaskedState<[llvm_v32i32_ty],
                           [llvm_v32i32_ty, llvm_v32i32_ty, llvm_i32_ty,
                            llvm_i32_ty], SFPUMod<3>.Props>;
def int_riscv_tt_sfp_cc_lz_setcc
    : RISCVSFPUMaskedState<[llvm_v32i32_ty],
                           [llvm_v32i32_ty, llvm_v32i32_ty, llvm_i32_ty],
                           SFPUMod<2>.Props>;
def int_riscv_tt_sfp_cc_exexp_setcc
    : RISCVSFPUMaskedState<[llvm_v32i32_ty],
                           [llvm_v32i32_ty, llvm_v32f32_ty, llvm_i32_ty],
                           SFPUMod<2>.Props>;
foreach op = ["gt", "le"] in {
def int_riscv_tt_sfp_cc_ # op # _setcc
    : RISCVSFPUMaskedState<[llvm_v32i32_ty],
                           [llvm_v32i32_ty, llvm_anyvector_ty,
                            LLVMMatchType<0>, llvm_i32_ty], SFPUMod<3>.Props>;
def int_riscv_tt_sfp_cc_ # op # _test
    : RISCVSFPUMaskedState<[], [llvm_anyvector_ty, LLVMMatchType<0>,
                                llvm_i32_ty], SFPUMod<2>.Props>;
}

// Conditions, for languages where they are expressions. A condition is only a
// description that can be combined with others. cc.apply disables the lanes
// where it is false, with whatever instructions that needs. The operands are
// compared in the lanes that are enabled at that time.
//
// i32 cc.cmp(a, b, i32 comparison)
//   Bits 0 to 3: a < b (0), a >= b (1), a == b (2), a != b (3), a > b (4), or
//   a <= b (5).
//   Bits 4 to 7: how to compare. As unsigned (0) or signed (16) integers, both
//   by the sign of the 32-bit difference, which is wrong if that overflows; or
//   sign-magnitude integers (32) or floats (48), both in the order of gt.
// i32 cc.logic(x, y, i32 operation) = x and y (0), x or y (1), not x (2), or
//   x (3)
// void cc.apply(i32 condition)
//
// The operand of cc.logic and cc.apply has to be one of the first two after
// optimization. It can't be a phi, so these calls are not merged.
def int_riscv_tt_sfp_cc_cmp
    : DefaultAttrsIntrinsic<[llvm_i32_ty],
                            [llvm_anyvector_ty, LLVMMatchType<0>, llvm_i32_ty],
                            !listconcat([IntrReadMem, IntrInaccessibleMemOnly,
                                         IntrNoMerge],
                                        SFPUImm<2, 0, 53>.Props)>;
def int_riscv_tt_sfp_cc_logic
    : DefaultAttrsIntrinsic<[llvm_i32_ty],
                            [llvm_i32_ty, llvm_i32_ty, llvm_i32_ty],
                            !listconcat([IntrReadMem, IntrInaccessibleMemOnly,
                                         IntrNoMerge],
                                        SFPUImm<2, 0, 3>.Props)>;
def int_riscv_tt_sfp_cc_apply
    : RISCVSFPUMaskedState<[], [llvm_i32_ty], [IntrNoMerge]>;

//===----------------------------------------------------------------------===//
// Operations of SFPI
//===----------------------------------------------------------------------===//

// V sfp.builtin(metadata name, arguments...), sfp.builtin.void
//
// The operation of __builtin_rvtt_<name>, which Tenstorrent's C++ library SFPI
// is made of, under the lane flags. Clang emits these because the modifiers of
// such a builtin are usually parameters of the inline functions around it. They
// have to be constants, which select the intrinsic, but only after inlining.
// Then this is replaced by one of the intrinsics above, see
// RISCVSFPUBuiltins.cpp. It is an error if that isn't possible in the end.
//
// The arguments are those of the builtin.
def int_riscv_tt_sfp_builtin
    : RISCVSFPUMaskedState<[llvm_any_ty], [llvm_metadata_ty, llvm_vararg_ty],
                           [IntrNoMerge]>;
def int_riscv_tt_sfp_builtin_void
    : RISCVSFPUMaskedState<[], [llvm_metadata_ty, llvm_vararg_ty],
                           [IntrNoMerge]>;

// W sfp.tuple(V...) = several SFPU values, as the only operands of builtins
// that select one of them. SFPI has vector types for that.
def int_riscv_tt_sfp_tuple
    : RISCVSFPUPure<[llvm_anyvector_ty], [llvm_vararg_ty]>;

//===----------------------------------------------------------------------===//
// Masks
//===----------------------------------------------------------------------===//

// The other way to write conditions, for languages in which an assignment can't
// depend on the lane flags. A mask is an ordinary SFPU value, <32 x i32>, and
// true in the lanes where it isn't zero. All of these return -1 for true and 0
// for false, so a mask can also be used as an integer. The compiler decides how
// to get the effect with the lane flags, and only keeps a mask in a register if
// it is needed there. See RISCVSFPUMasks.cpp.
//
// These are used with the operations for all lanes, not with cc.<x>. What a
// mask should apply to is said by mask.merge: an operation without a mask
// computes all lanes. Those which do something else than returning a value have
// a form with a mask. The others, like store and writeconfig, and unknown
// instructions, for example from llvm.riscv.tt.push, run with all lanes
// enabled. The same function can also have code with cc.<x>, as long as that
// has enabled all lanes again where one of these accesses state.
//
// These calls are not merged with others in different branches, because the
// masks would be, too, and then can't be made from comparisons anymore.

// An operation that computes a mask, or uses it to choose between values.
class RISCVSFPUMask<list<LLVMType> ret, list<LLVMType> params,
                    list<IntrinsicProperty> props = []>
    : RISCVSFPUPure<ret, params, !listconcat([IntrNoMerge], props)>;
class RISCVSFPUMaskState<list<LLVMType> ret, list<LLVMType> params,
                         list<IntrinsicProperty> props = []>
    : RISCVSFPUState<ret, params, !listconcat([IntrNoMerge], props)>;

// mask.cmp(a, b, i32 comparison) = whether the comparison is true. This has the
// same operand as cc.cmp, which describes it.
// mask.cmp.i(a, i32 value, i32 comparison) = the same for a constant or a value
// that is known at run time, with any 32 bits.
def int_riscv_tt_sfp_mask_cmp
    : RISCVSFPUMask<[llvm_v32i32_ty],
                    [llvm_anyvector_ty, LLVMMatchType<0>, llvm_i32_ty],
                    SFPUImm<2, 0, 53>.Props>;
def int_riscv_tt_sfp_mask_cmp_i
    : RISCVSFPUMask<[llvm_v32i32_ty],
                    [llvm_anyvector_ty, llvm_i32_ty, llvm_i32_ty],
                    SFPUImm<2, 0, 53>.Props>;

// mask.and(x, y), mask.or(x, y), mask.xor(x, y), mask.not(x)
// mask.all() = true in all lanes
foreach op = ["and", "or", "xor"] in
def int_riscv_tt_sfp_mask_ # op
    : RISCVSFPUMask<[llvm_v32i32_ty], [llvm_v32i32_ty, llvm_v32i32_ty]>;
def int_riscv_tt_sfp_mask_not
    : RISCVSFPUMask<[llvm_v32i32_ty], [llvm_v32i32_ty]>;
def int_riscv_tt_sfp_mask_all : RISCVSFPUMask<[llvm_v32i32_ty], []>;

// mask.merge(mask, new, old) = new in the lanes where mask is true, old in the
// others.
def int_riscv_tt_sfp_mask_merge
    : RISCVSFPUMask<[llvm_anyvector_ty],
                    [llvm_v32i32_ty, LLVMMatchType<0>, LLVMMatchType<0>]>;

// Arithmetic that also returns a mask, from the same instruction if possible:
//
// {V, mask} mask.iadd(c, d, i32 modifier), mask.iadd.i(c, i32 immediate, i32
// modifier): whether the result is negative (0, 2 and 1) or not negative (8, 10
// and 9). It is c + d (0, 8), c - d (2, 10) or c + immediate (1, 9).
// {V, mask} mask.lz(c, i32 modifier): whether c isn't zero (2) or is zero (10),
// or the same for c without its sign bit (6, 14).
// {V, mask} mask.exexp(c, i32 modifier): whether the result is negative (2, 3)
// or not negative (10, 11). It is with the bias for 3 and 11.
def int_riscv_tt_sfp_mask_iadd
    : RISCVSFPUMask<[llvm_v32i32_ty, llvm_v32i32_ty],
                    [llvm_v32i32_ty, llvm_v32i32_ty, llvm_i32_ty],
                    SFPUMod<2>.Props>;
def int_riscv_tt_sfp_mask_iadd_i
    : RISCVSFPUMask<[llvm_v32i32_ty, llvm_v32i32_ty],
                    [llvm_v32i32_ty, llvm_i32_ty, llvm_i32_ty],
                    SFPUMod<2>.Props>;
def int_riscv_tt_sfp_mask_lz
    : RISCVSFPUMask<[llvm_v32i32_ty, llvm_v32i32_ty],
                    [llvm_v32i32_ty, llvm_i32_ty], SFPUMod<1>.Props>;
def int_riscv_tt_sfp_mask_exexp
    : RISCVSFPUMask<[llvm_v32i32_ty, llvm_v32i32_ty],
                    [llvm_v32f32_ty, llvm_i32_ty], SFPUMod<1>.Props>;

// The operations that change state. They are only done in the lanes where the
// mask is true:
//
// mask.store(mask, value, i32 modifier, i32 address mode, i32 offset), not for
// modifier 10, which always stores all lanes. The counters are always changed.
// mask.writeconfig(mask, value, i32 destination, i32 modifier) and
// mask.writeconfig.i(mask, i32 immediate, i32 destination, i32 modifier), where
// only the first row of the mask is used, like that of the value.
//
// Those below return old in the other lanes, and new random numbers are only
// made for lanes where the mask is true:
//
// V mask.<x>(mask, V old, operands of <x>...)
def int_riscv_tt_sfp_mask_store
    : RISCVSFPUMaskState<[], [llvm_v32i32_ty, llvm_anyvector_ty, llvm_i32_ty,
                              llvm_i32_ty, llvm_i32_ty],
                         !listconcat(SFPUMod<2>.Props,
                                     SFPUImm<3, 0, 7>.Props)>;
def int_riscv_tt_sfp_mask_writeconfig
    : RISCVSFPUMaskState<[], [llvm_v32i32_ty, llvm_anyvector_ty, llvm_i32_ty,
                              llvm_i32_ty],
                         !listconcat(SFPUImm<2, 0, 15>.Props,
                                     SFPUMod<3>.Props)>;
def int_riscv_tt_sfp_mask_writeconfig_i
    : RISCVSFPUMaskState<[], [llvm_v32i32_ty, llvm_i32_ty, llvm_i32_ty,
                              llvm_i32_ty],
                         !listconcat(SFPUImm<2, 0, 15>.Props,
                                     SFPUMod<3>.Props)>;
def int_riscv_tt_sfp_mask_cast_rand
    : RISCVSFPUMaskState<[llvm_v32f32_ty],
                         [llvm_v32i32_ty, llvm_v32f32_ty, llvm_v32i32_ty,
                          llvm_i32_ty], SFPUMod<3>.Props>;
def int_riscv_tt_sfp_mask_stochrnd_rand
    : RISCVSFPUMaskState<[llvm_anyvector_ty],
                         [llvm_v32i32_ty, LLVMMatchType<0>, llvm_v32f32_ty,
                          llvm_i32_ty, llvm_i32_ty],
                         !listconcat(SFPUMod<3>.Props,
                                     SFPUImm<4, 0, 3>.Props)>;
def int_riscv_tt_sfp_mask_stochrnd_descale_rand
    : RISCVSFPUMaskState<[llvm_v32i32_ty],
                         [llvm_v32i32_ty, llvm_v32i32_ty, llvm_v32i32_ty,
                          llvm_v32i32_ty, llvm_i32_ty, llvm_i32_ty],
                         !listconcat(SFPUMod<4>.Props,
                                     SFPUImm<5, 0, 3>.Props)>;
def int_riscv_tt_sfp_mask_stochrnd_descale_i_rand
    : RISCVSFPUMaskState<[llvm_v32i32_ty],
                         [llvm_v32i32_ty, llvm_v32i32_ty, llvm_v32i32_ty,
                          llvm_i32_ty, llvm_i32_ty, llvm_i32_ty],
                         !listconcat(SFPUMod<4>.Props,
                                     SFPUImm<5, 0, 3>.Props)>;
def int_riscv_tt_sfp_mask_readconfig
    : RISCVSFPUMaskState<[llvm_anyvector_ty],
                         [llvm_v32i32_ty, LLVMMatchType<0>, llvm_i32_ty],
                         SFPUImm<2, 0, 15>.Props>;

} // TargetPrefix = "riscv"
