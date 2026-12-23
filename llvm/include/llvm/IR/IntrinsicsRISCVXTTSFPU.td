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
// instruction with the same name. Modifiers that set the lane flags or that the
// hardware documentation doesn't define are errors.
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
}

// The modifier of an instruction. Which ones are supported depends on the
// intrinsic. The others are errors when they are selected, not here, to be able
// to explain why.
class SFPUMod<int idx> : SFPUImm<idx, 0, 15>;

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

//===----------------------------------------------------------------------===//
// Dst and constants
//===----------------------------------------------------------------------===//

// V load(i32 modifier, i32 address mode, i32 offset)
// Only for the modifiers that write a whole register. This also writes state,
// as an address mode can move the counters.
def int_riscv_tt_sfp_load
    : RISCVSFPUState<[llvm_anyvector_ty],
                     [llvm_i32_ty, llvm_i32_ty, llvm_i32_ty],
                     !listconcat(SFPUMod<0>.Props,
                                 SFPUImm<1, 0, 7>.Props)>;

// V load.half(V old, i32 modifier, i32 address mode, i32 offset) = old with its
// low (modifier 14) or high (15) half replaced.
def int_riscv_tt_sfp_load_half
    : RISCVSFPUState<[llvm_anyvector_ty],
                     [LLVMMatchType<0>, llvm_i32_ty, llvm_i32_ty, llvm_i32_ty],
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
def int_riscv_tt_sfp_loadi
    : RISCVSFPUPure<[llvm_anyvector_ty], [llvm_i32_ty, llvm_i32_ty],
                    SFPUMod<0>.Props>;
def int_riscv_tt_sfp_loadi_half
    : RISCVSFPUPure<[llvm_anyvector_ty],
                    [LLVMMatchType<0>, llvm_i32_ty, llvm_i32_ty],
                    SFPUMod<1>.Props>;
def int_riscv_tt_sfp_splat
    : RISCVSFPUPure<[llvm_anyvector_ty], [llvm_i32_ty]>;

//===----------------------------------------------------------------------===//
// Arithmetic
//===----------------------------------------------------------------------===//

// mad(a, b, c, i32 modifier) = a * b + c. Modifier 1 negates a and 2 negates c.
def int_riscv_tt_sfp_mad
    : RISCVSFPUPure<[llvm_v32f32_ty],
                    [llvm_v32f32_ty, llvm_v32f32_ty, llvm_v32f32_ty,
                     llvm_i32_ty], SFPUMod<3>.Props>;

// mul(a, b, i32 modifier) = a * b
// add(b, c, i32 modifier) = b + c
def int_riscv_tt_sfp_mul
    : RISCVSFPUPure<[llvm_v32f32_ty],
                    [llvm_v32f32_ty, llvm_v32f32_ty, llvm_i32_ty],
                    SFPUMod<2>.Props>;
def int_riscv_tt_sfp_add
    : RISCVSFPUPure<[llvm_v32f32_ty],
                    [llvm_v32f32_ty, llvm_v32f32_ty, llvm_i32_ty],
                    SFPUMod<2>.Props>;

// muli(d, i32 immediate, i32 modifier) = d * immediate
// addi(d, i32 immediate, i32 modifier) = d + immediate
// The immediate is the high half of a float, 0 to 65535. Modifier 2 negates d.
foreach op = ["muli", "addi"] in
def int_riscv_tt_sfp_ # op
    : RISCVSFPUPure<[llvm_v32f32_ty],
                    [llvm_v32f32_ty, llvm_i32_ty, llvm_i32_ty],
                    SFPUMod<2>.Props>;

// mul24(a, b, i32 modifier) = the low (0) or high (1) 23 bits of the product of
// the low 23 bits of a and b.
def int_riscv_tt_sfp_mul24
    : RISCVSFPUPure<[llvm_v32i32_ty],
                    [llvm_v32i32_ty, llvm_v32i32_ty, llvm_i32_ty],
                    !listconcat([Commutative], SFPUMod<2>.Props)>;

// iadd(c, d, i32 modifier) = c + d (modifier 4), or c - d (6).
// iadd.i(c, i32 immediate, i32 modifier) = c + immediate (5), -2048 to 2047
// The other modifiers set the lane flags.
def int_riscv_tt_sfp_iadd
    : RISCVSFPUPure<[llvm_v32i32_ty],
                    [llvm_v32i32_ty, llvm_v32i32_ty, llvm_i32_ty],
                    SFPUMod<2>.Props>;
def int_riscv_tt_sfp_iadd_i
    : RISCVSFPUPure<[llvm_v32i32_ty],
                    [llvm_v32i32_ty, llvm_i32_ty, llvm_i32_ty],
                    SFPUMod<2>.Props>;

// and(b, c) = b & c, or(b, c) = b | c, xor(c, d) = c ^ d
foreach op = ["and", "or", "xor"] in
def int_riscv_tt_sfp_ # op
    : RISCVSFPUPure<[llvm_v32i32_ty], [llvm_v32i32_ty, llvm_v32i32_ty],
                    [Commutative]>;

// mov(c, i32 modifier) = c (0), or c with its sign bit inverted (1).
def int_riscv_tt_sfp_mov
    : RISCVSFPUPure<[llvm_anyvector_ty], [LLVMMatchType<0>, llvm_i32_ty],
                    SFPUMod<1>.Props>;

// not(c) = ~c
def int_riscv_tt_sfp_not : RISCVSFPUPure<[llvm_v32i32_ty], [llvm_v32i32_ty]>;

// abs(c, i32 modifier) = the absolute value of an integer (0) or a float (1),
// which leaves the smallest integer and negative NaNs unchanged.
def int_riscv_tt_sfp_abs
    : RISCVSFPUPure<[llvm_anyvector_ty], [LLVMMatchType<0>, llvm_i32_ty],
                    SFPUMod<1>.Props>;

// shft(d, c, i32 modifier) = d << c, or d >> -c if c is negative. The right
// shift is logical (0) or arithmetic (2). The amount is taken modulo 32.
// shft.i(c, i32 immediate, i32 modifier) = the same by an immediate from -2048
// to 2047, logical (5) or arithmetic (7).
def int_riscv_tt_sfp_shft
    : RISCVSFPUPure<[llvm_v32i32_ty],
                    [llvm_v32i32_ty, llvm_v32i32_ty, llvm_i32_ty],
                    SFPUMod<2>.Props>;
def int_riscv_tt_sfp_shft_i
    : RISCVSFPUPure<[llvm_v32i32_ty],
                    [llvm_v32i32_ty, llvm_i32_ty, llvm_i32_ty],
                    SFPUMod<2>.Props>;

// gt(d, c, i32 modifier) = d > c ? -1 : 0
// le(d, c, i32 modifier) = d <= c ? -1 : 0
// Only for modifier 8. The inputs are floats or sign-magnitude integers in
// their total order: -NaN < -infinity < ... < -0 < 0 < ... < infinity < NaN.
foreach op = ["gt", "le"] in
def int_riscv_tt_sfp_ # op
    : RISCVSFPUPure<[llvm_v32i32_ty],
                    [llvm_anyvector_ty, LLVMMatchType<0>, llvm_i32_ty],
                    SFPUMod<2>.Props>;

//===----------------------------------------------------------------------===//
// Fields of floats
//===----------------------------------------------------------------------===//

// exexp(c, i32 modifier) = the exponent, without (0) or with (1) its bias.
// exman(c, i32 modifier) = the mantissa, with (0) or without (1) the hidden
// bit.
foreach op = ["exexp", "exman"] in
def int_riscv_tt_sfp_ # op
    : RISCVSFPUPure<[llvm_v32i32_ty], [llvm_v32f32_ty, llvm_i32_ty],
                    SFPUMod<1>.Props>;

// lz(c, i32 modifier) = the number of leading zeros of c (0), or of c without
// its sign bit (4).
def int_riscv_tt_sfp_lz
    : RISCVSFPUPure<[llvm_v32i32_ty], [llvm_v32i32_ty, llvm_i32_ty],
                    SFPUMod<1>.Props>;

// setexp(c, d, i32 modifier) = c with the exponent field replaced by the low 8
// bits (0) or the exponent field (2) of d.
// setman(c, d, i32 modifier) = c with the mantissa of d (0)
// setsgn(c, d, i32 modifier) = c with the sign of d (0)
foreach op = ["setexp", "setman", "setsgn"] in
def int_riscv_tt_sfp_ # op
    : RISCVSFPUPure<[llvm_v32f32_ty],
                    [llvm_v32f32_ty, llvm_v32i32_ty, llvm_i32_ty],
                    SFPUMod<2>.Props>;

// setexp.i(c, i32 immediate, i32 modifier), an exponent field from 0 to 255
// setman.i(c, i32 immediate, i32 modifier), the high 12 bits of the mantissa
// setsgn.i(c, i32 immediate, i32 modifier), a sign bit
// Only for modifier 1.
foreach op = ["setexp", "setman", "setsgn"] in
def int_riscv_tt_sfp_ # op # _i
    : RISCVSFPUPure<[llvm_v32f32_ty],
                    [llvm_v32f32_ty, llvm_i32_ty, llvm_i32_ty],
                    SFPUMod<2>.Props>;

// divp2(c, i32 immediate, i32 modifier) = c with the exponent field replaced by
// the immediate (0), or with the immediate added to it (1) unless c is infinite
// or NaN. From -128 to 255; only 8 bits are used.
def int_riscv_tt_sfp_divp2
    : RISCVSFPUPure<[llvm_v32f32_ty],
                    [llvm_v32f32_ty, llvm_i32_ty, llvm_i32_ty],
                    SFPUMod<2>.Props>;

//===----------------------------------------------------------------------===//
// Approximations
//===----------------------------------------------------------------------===//

// arecip(c, i32 modifier) = approximately 1 / c (0) or e^|c| with the sign of c
// (2).
// arecip.cond(c, b, i32 modifier) = approximately 1 / |c| in lanes where b is
// negative, c in the others (1).
def int_riscv_tt_sfp_arecip
    : RISCVSFPUPure<[llvm_v32f32_ty], [llvm_v32f32_ty, llvm_i32_ty],
                    SFPUMod<1>.Props>;
def int_riscv_tt_sfp_arecip_cond
    : RISCVSFPUPure<[llvm_v32f32_ty],
                    [llvm_v32f32_ty, llvm_v32i32_ty, llvm_i32_ty],
                    SFPUMod<2>.Props>;

// lut(l0, l1, l2, x, i32 modifier)
// A linear function of |x| with 8-bit coefficients from l0, l1 or l2, and the
// sign of x (4).
// lutfp32(l0, l1, l2, l4, l5, l6, x, i32 modifier)
// The same with 16-bit coefficients. The sign is that of the function (2) or of
// x (6).
def int_riscv_tt_sfp_lut
    : RISCVSFPUPure<[llvm_v32f32_ty],
                    [llvm_v32i32_ty, llvm_v32i32_ty, llvm_v32i32_ty,
                     llvm_v32f32_ty, llvm_i32_ty], SFPUMod<4>.Props>;
def int_riscv_tt_sfp_lutfp32
    : RISCVSFPUPure<[llvm_v32f32_ty],
                    [llvm_v32i32_ty, llvm_v32i32_ty, llvm_v32i32_ty,
                     llvm_v32i32_ty, llvm_v32i32_ty, llvm_v32i32_ty,
                     llvm_v32f32_ty, llvm_i32_ty], SFPUMod<7>.Props>;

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
def int_riscv_tt_sfp_cast
    : RISCVSFPUPure<[llvm_anyvector_ty], [llvm_v32i32_ty, llvm_i32_ty],
                    SFPUMod<1>.Props>;
def int_riscv_tt_sfp_stochrnd
    : RISCVSFPUPure<[llvm_anyvector_ty],
                    [llvm_v32f32_ty, llvm_i32_ty, llvm_i32_ty],
                    !listconcat(SFPUMod<1>.Props,
                                SFPUImm<2, 0, 3>.Props)>;
def int_riscv_tt_sfp_stochrnd_descale
    : RISCVSFPUPure<[llvm_v32i32_ty],
                    [llvm_v32i32_ty, llvm_v32i32_ty, llvm_i32_ty, llvm_i32_ty],
                    !listconcat(SFPUMod<2>.Props,
                                SFPUImm<3, 0, 3>.Props)>;
def int_riscv_tt_sfp_stochrnd_descale_i
    : RISCVSFPUPure<[llvm_v32i32_ty],
                    [llvm_v32i32_ty, llvm_i32_ty, llvm_i32_ty, llvm_i32_ty],
                    !listconcat(SFPUMod<2>.Props,
                                SFPUImm<3, 0, 3>.Props)>;

// The same with stochastic rounding (1). The result depends on random numbers,
// so these are never removed, duplicated or reordered.
def int_riscv_tt_sfp_cast_rand
    : RISCVSFPUState<[llvm_v32f32_ty], [llvm_v32i32_ty, llvm_i32_ty],
                     SFPUMod<1>.Props>;
def int_riscv_tt_sfp_stochrnd_rand
    : RISCVSFPUState<[llvm_anyvector_ty],
                     [llvm_v32f32_ty, llvm_i32_ty, llvm_i32_ty],
                     !listconcat(SFPUMod<1>.Props,
                                 SFPUImm<2, 0, 3>.Props)>;
def int_riscv_tt_sfp_stochrnd_descale_rand
    : RISCVSFPUState<[llvm_v32i32_ty],
                     [llvm_v32i32_ty, llvm_v32i32_ty, llvm_i32_ty, llvm_i32_ty],
                     !listconcat(SFPUMod<2>.Props,
                                 SFPUImm<3, 0, 3>.Props)>;
def int_riscv_tt_sfp_stochrnd_descale_i_rand
    : RISCVSFPUState<[llvm_v32i32_ty],
                     [llvm_v32i32_ty, llvm_i32_ty, llvm_i32_ty, llvm_i32_ty],
                     !listconcat(SFPUMod<2>.Props,
                                 SFPUImm<3, 0, 3>.Props)>;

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

// {8 x V} transp(8 x V), which transposes two groups of 4 values: row j of
// value i becomes row i of value j. This needs all registers.
def int_riscv_tt_sfp_transp
    : RISCVSFPUPure<!listconcat([llvm_anyvector_ty],
                                !listsplat(LLVMMatchType<0>, 7)),
                    !listsplat(LLVMMatchType<0>, 8)>;

// {4 x V} shft2.copy4(a, b, c, d, i32 modifier) = {b, c, d, x}, where x is 0
// (0), or a moved down by one row of 8 lanes (1).
// {4 x V} shft2.copy4.ror(b, c, d, v, i32 modifier) = {b, c, d, x}, where x is
// v with each row rotated by one lane (2).
// shft2.lanes(c, i32 modifier) = c with each row rotated (3) or shifted (4) by
// one lane.
def int_riscv_tt_sfp_shft2_copy4
    : RISCVSFPUPure<!listconcat([llvm_anyvector_ty],
                                !listsplat(LLVMMatchType<0>, 3)),
                    !listconcat(!listsplat(LLVMMatchType<0>, 4), [llvm_i32_ty]),
                    SFPUMod<4>.Props>;
def int_riscv_tt_sfp_shft2_copy4_ror
    : RISCVSFPUPure<!listconcat([llvm_anyvector_ty],
                                !listsplat(LLVMMatchType<0>, 3)),
                    !listconcat(!listsplat(LLVMMatchType<0>, 4), [llvm_i32_ty]),
                    SFPUMod<4>.Props>;
def int_riscv_tt_sfp_shft2_lanes
    : RISCVSFPUPure<[llvm_anyvector_ty], [LLVMMatchType<0>, llvm_i32_ty],
                    SFPUMod<1>.Props>;

//===----------------------------------------------------------------------===//
// Configuration
//===----------------------------------------------------------------------===//

// V readconfig(i32 source) = an instruction template (0 to 3), a sequence (4 to
// 7) or the other settings (8) of sfploadmacro, a random number (9), or the
// lane configuration (15).
def int_riscv_tt_sfp_readconfig
    : RISCVSFPUState<[llvm_anyvector_ty], [llvm_i32_ty],
                     SFPUImm<0, 0, 15>.Props>;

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

// assign.lv(old, new) = new in the lanes that are enabled by the lane flags,
// old in the others.
def int_riscv_tt_sfp_assign_lv
    : DefaultAttrsIntrinsic<[llvm_anyvector_ty],
                            [LLVMMatchType<0>, LLVMMatchType<0>],
                            [IntrReadMem, IntrInaccessibleMemOnly]>;

} // TargetPrefix = "riscv"
