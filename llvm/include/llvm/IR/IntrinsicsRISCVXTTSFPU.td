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
// An SFPU value is a <32 x i32> or a <32 x float>. These types only carry a value
// from one of these intrinsics to another. Generic operations on them, such as
// add, fcmp or extractelement, and constants other than undef and poison are
// errors, see RISCVCheckSFPU.cpp. So the meaning of a program is that of the
// intrinsics, which should not be replaced by generic operations.
//
// A value can only live in one of the 8 SFPU registers: there is no way to spill
// it, to pass it to a function that is not inlined, or to keep it across a call.
//
// The instruction modifiers, address modes and offsets are those of the
// instruction with the same name.
//
// Dst, the counters used to address it, the lane flags and the configuration
// are state that is not visible to the program, so they are modelled as
// inaccessible memory.
//
//===----------------------------------------------------------------------===//

// An operand which must be a constant from lo to hi, inclusive. Modifiers that
// are in the range can still be rejected when they are selected.
class SFPUImm<int idx, int lo, int hi> {
  list<IntrinsicProperty> Props = [ImmArg<ArgIndex<idx>>,
                                   Range<ArgIndex<idx>, lo, !add(hi, 1)>];
}

let TargetPrefix = "riscv" in {

// An operation that computes all lanes from its operands and nothing else.
class RISCVSFPUPure<list<LLVMType> ret, list<LLVMType> params,
                    list<IntrinsicProperty> props = []>
    : DefaultAttrsIntrinsic<ret, params,
                            !listconcat([IntrNoMem, IntrSpeculatable], props)>;

// V load(i32 modifier, i32 address mode, i32 offset)
// Only for the modifiers that write a whole register. This also writes state, as
// an address mode can move the counters.
def int_riscv_tt_sfp_load
    : DefaultAttrsIntrinsic<
          [llvm_anyvector_ty], [llvm_i32_ty, llvm_i32_ty, llvm_i32_ty],
          !listconcat([IntrInaccessibleMemOnly], SFPUImm<0, 0, 13>.Props,
                      SFPUImm<1, 0, 7>.Props, SFPUImm<2, 0, 8191>.Props)>;

// void store(V value, i32 modifier, i32 address mode, i32 offset)
def int_riscv_tt_sfp_store
    : DefaultAttrsIntrinsic<
          [], [llvm_anyvector_ty, llvm_i32_ty, llvm_i32_ty, llvm_i32_ty],
          !listconcat([IntrInaccessibleMemOnly], SFPUImm<1, 0, 15>.Props,
                      SFPUImm<2, 0, 7>.Props, SFPUImm<3, 0, 8191>.Props)>;

// V loadi(i32 modifier, i32 immediate), the same constant in all lanes. The
// modifier is 0 for the high half of a float, 1 for a half-precision float, 2 for
// a zero-extended and 4 for a sign-extended integer.
//
// V loadi.half(V old, i32 modifier, i32 immediate) = old with its high (modifier
// 8) or low (10) half replaced. Together with loadi this makes any constant.
//
// The immediate is the 16 bits of the instruction. These only describe the
// constant: it may be in one of the registers that always hold it, be loaded by
// other instructions, or more than once.
def int_riscv_tt_sfp_loadi
    : RISCVSFPUPure<[llvm_anyvector_ty], [llvm_i32_ty, llvm_i32_ty],
                    !listconcat(SFPUImm<0, 0, 4>.Props,
                                SFPUImm<1, 0, 65535>.Props)>;
def int_riscv_tt_sfp_loadi_half
    : RISCVSFPUPure<[llvm_anyvector_ty],
                    [LLVMMatchType<0>, llvm_i32_ty, llvm_i32_ty],
                    !listconcat(SFPUImm<1, 8, 10>.Props,
                                SFPUImm<2, 0, 65535>.Props)>;

// mad(a, b, c, i32 modifier) = a * b + c. Modifier 1 negates a and 2 negates c.
def int_riscv_tt_sfp_mad
    : RISCVSFPUPure<[llvm_v32f32_ty],
                    [llvm_v32f32_ty, llvm_v32f32_ty, llvm_v32f32_ty,
                     llvm_i32_ty], SFPUImm<3, 0, 3>.Props>;

// mul(a, b, i32 modifier) = a * b
// add(b, c, i32 modifier) = b + c
def int_riscv_tt_sfp_mul
    : RISCVSFPUPure<[llvm_v32f32_ty],
                    [llvm_v32f32_ty, llvm_v32f32_ty, llvm_i32_ty],
                    SFPUImm<2, 0, 3>.Props>;
def int_riscv_tt_sfp_add
    : RISCVSFPUPure<[llvm_v32f32_ty],
                    [llvm_v32f32_ty, llvm_v32f32_ty, llvm_i32_ty],
                    SFPUImm<2, 0, 3>.Props>;

// iadd(c, d, i32 modifier) = c + d (modifier 4), or c - d (6).
// iadd.i(c, i32 immediate, i32 modifier) = c + immediate (5)
// The other modifiers set the lane flags.
def int_riscv_tt_sfp_iadd
    : RISCVSFPUPure<[llvm_v32i32_ty],
                    [llvm_v32i32_ty, llvm_v32i32_ty, llvm_i32_ty],
                    SFPUImm<2, 4, 6>.Props>;
def int_riscv_tt_sfp_iadd_i
    : RISCVSFPUPure<[llvm_v32i32_ty],
                    [llvm_v32i32_ty, llvm_i32_ty, llvm_i32_ty],
                    !listconcat(SFPUImm<1, -2048, 2047>.Props,
                                SFPUImm<2, 5, 5>.Props)>;

// and(b, c) = b & c, or(b, c) = b | c, xor(c, d) = c ^ d
foreach op = ["and", "or", "xor"] in
def int_riscv_tt_sfp_ # op
    : RISCVSFPUPure<[llvm_v32i32_ty], [llvm_v32i32_ty, llvm_v32i32_ty],
                    [Commutative]>;

// mov(c, i32 modifier) = c (0), or c with its sign bit inverted (1).
def int_riscv_tt_sfp_mov
    : RISCVSFPUPure<[llvm_anyvector_ty], [LLVMMatchType<0>, llvm_i32_ty],
                    SFPUImm<1, 0, 1>.Props>;

// assign.lv(old, new) = new in the lanes that are enabled by the lane flags,
// old in the others.
def int_riscv_tt_sfp_assign_lv
    : DefaultAttrsIntrinsic<[llvm_anyvector_ty],
                            [LLVMMatchType<0>, LLVMMatchType<0>],
                            [IntrReadMem, IntrInaccessibleMemOnly]>;

} // TargetPrefix = "riscv"
