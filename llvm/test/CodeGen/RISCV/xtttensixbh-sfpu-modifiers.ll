; RUN: not llc -mtriple=riscv32 -mattr=+xtttensixbh -filetype=null < %s 2>&1 \
; RUN:   | FileCheck %s --implicit-check-not=error:
; RUN: not llc -mtriple=riscv32 -mattr=+xtttensixbh -filetype=null < %s 2>&1 \
; RUN:   | FileCheck %s --check-prefix=LOC

; Errors for constant operands that are not supported.

; Modifiers that set the lane flags.
; CHECK: error: {{.*}}in function iadd_1 void (): this modifier of an SFPU intrinsic changes the lane flags, which needs another intrinsic
define void @iadd_1() {
  %r = call <32 x i32> @llvm.riscv.tt.sfp.iadd(<32 x i32> undef, <32 x i32> undef, i32 0)
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %r, i32 0, i32 0, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function iadd_i_2 void (): this modifier of an SFPU intrinsic changes the lane flags, which needs another intrinsic
define void @iadd_i_2() {
  %r = call <32 x i32> @llvm.riscv.tt.sfp.iadd.i(<32 x i32> undef, i32 1, i32 1)
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %r, i32 0, i32 0, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function exexp_3 void (): this modifier of an SFPU intrinsic changes the lane flags, which needs another intrinsic
define void @exexp_3() {
  %r = call <32 x i32> @llvm.riscv.tt.sfp.exexp(<32 x float> undef, i32 2)
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %r, i32 0, i32 0, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function exexp_4 void (): this modifier of an SFPU intrinsic changes the lane flags, which needs another intrinsic
define void @exexp_4() {
  %r = call <32 x i32> @llvm.riscv.tt.sfp.exexp(<32 x float> undef, i32 9)
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %r, i32 0, i32 0, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function lz_5 void (): this modifier of an SFPU intrinsic changes the lane flags, which needs another intrinsic
define void @lz_5() {
  %r = call <32 x i32> @llvm.riscv.tt.sfp.lz(<32 x i32> undef, i32 2)
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %r, i32 0, i32 0, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function gt_6 void (): this modifier of an SFPU intrinsic changes the lane flags, which needs another intrinsic
define void @gt_6() {
  %r = call <32 x i32> @llvm.riscv.tt.sfp.gt.v32f32(<32 x float> undef, <32 x float> undef, i32 1)
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %r, i32 0, i32 0, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function le_7 void (): this modifier of an SFPU intrinsic changes the lane flags, which needs another intrinsic
define void @le_7() {
  %r = call <32 x i32> @llvm.riscv.tt.sfp.le.v32i32(<32 x i32> undef, <32 x i32> undef, i32 9)
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %r, i32 0, i32 0, i32 0)
  ret void
}

; Modifiers that are for another intrinsic or that don't exist.
; CHECK: error: {{.*}}in function load_8 void (): invalid modifier of an SFPU intrinsic
define void @load_8() {
  %r = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 14, i32 0, i32 0)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %r, i32 0, i32 0, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function loadi_half_9 void (): invalid modifier of an SFPU intrinsic
define void @loadi_half_9() {
  %r = call <32 x i32> @llvm.riscv.tt.sfp.loadi.half.v32i32(<32 x i32> undef, i32 9, i32 0)
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %r, i32 0, i32 0, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function mul24_10 void (): invalid modifier of an SFPU intrinsic
define void @mul24_10() {
  %r = call <32 x i32> @llvm.riscv.tt.sfp.mul24(<32 x i32> undef, <32 x i32> undef, i32 2)
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %r, i32 0, i32 0, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function muli_11 void (): invalid modifier of an SFPU intrinsic
define void @muli_11() {
  %r = call <32 x float> @llvm.riscv.tt.sfp.muli(<32 x float> undef, i32 0, i32 1)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %r, i32 0, i32 0, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function addi_12 void (): invalid modifier of an SFPU intrinsic
define void @addi_12() {
  %r = call <32 x float> @llvm.riscv.tt.sfp.addi(<32 x float> undef, i32 0, i32 1)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %r, i32 0, i32 0, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function mad_13 void (): invalid modifier of an SFPU intrinsic
define void @mad_13() {
  %r = call <32 x float> @llvm.riscv.tt.sfp.mad(<32 x float> undef, <32 x float> undef, <32 x float> undef, i32 4)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %r, i32 0, i32 0, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function abs_14 void (): invalid modifier of an SFPU intrinsic
define void @abs_14() {
  %r = call <32 x i32> @llvm.riscv.tt.sfp.abs.v32i32(<32 x i32> undef, i32 2)
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %r, i32 0, i32 0, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function shft_15 void (): invalid modifier of an SFPU intrinsic
define void @shft_15() {
  %r = call <32 x i32> @llvm.riscv.tt.sfp.shft(<32 x i32> undef, <32 x i32> undef, i32 1)
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %r, i32 0, i32 0, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function shft_i_16 void (): invalid modifier of an SFPU intrinsic
define void @shft_i_16() {
  %r = call <32 x i32> @llvm.riscv.tt.sfp.shft.i(<32 x i32> undef, i32 0, i32 6)
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %r, i32 0, i32 0, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function gt_17 void (): invalid modifier of an SFPU intrinsic
define void @gt_17() {
  %r = call <32 x i32> @llvm.riscv.tt.sfp.gt.v32f32(<32 x float> undef, <32 x float> undef, i32 0)
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %r, i32 0, i32 0, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function setexp_18 void (): invalid modifier of an SFPU intrinsic
define void @setexp_18() {
  %r = call <32 x float> @llvm.riscv.tt.sfp.setexp(<32 x float> undef, <32 x i32> undef, i32 1)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %r, i32 0, i32 0, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function setman_19 void (): invalid modifier of an SFPU intrinsic
define void @setman_19() {
  %r = call <32 x float> @llvm.riscv.tt.sfp.setman(<32 x float> undef, <32 x i32> undef, i32 1)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %r, i32 0, i32 0, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function setsgn_i_20 void (): invalid modifier of an SFPU intrinsic
define void @setsgn_i_20() {
  %r = call <32 x float> @llvm.riscv.tt.sfp.setsgn.i(<32 x float> undef, i32 0, i32 0)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %r, i32 0, i32 0, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function divp2_21 void (): invalid modifier of an SFPU intrinsic
define void @divp2_21() {
  %r = call <32 x float> @llvm.riscv.tt.sfp.divp2(<32 x float> undef, i32 0, i32 2)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %r, i32 0, i32 0, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function arecip_22 void (): invalid modifier of an SFPU intrinsic
define void @arecip_22() {
  %r = call <32 x float> @llvm.riscv.tt.sfp.arecip(<32 x float> undef, i32 1)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %r, i32 0, i32 0, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function cast_23 void (): invalid modifier of an SFPU intrinsic
define void @cast_23() {
  %r = call <32 x float> @llvm.riscv.tt.sfp.cast.v32f32(<32 x i32> undef, i32 1)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %r, i32 0, i32 0, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function cast_rand_24 void (): invalid modifier of an SFPU intrinsic
define void @cast_rand_24() {
  %r = call <32 x float> @llvm.riscv.tt.sfp.cast.rand(<32 x i32> undef, i32 0)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %r, i32 0, i32 0, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function stochrnd_25 void (): invalid modifier of an SFPU intrinsic
define void @stochrnd_25() {
  %r = call <32 x i32> @llvm.riscv.tt.sfp.stochrnd.v32i32(<32 x float> undef, i32 4, i32 0)
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %r, i32 0, i32 0, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function stochrnd_26 void (): invalid modifier of an SFPU intrinsic
define void @stochrnd_26() {
  %r = call <32 x i32> @llvm.riscv.tt.sfp.stochrnd.v32i32(<32 x float> undef, i32 2, i32 1)
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %r, i32 0, i32 0, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function stochrnd_rand_27 void (): invalid modifier of an SFPU intrinsic
define void @stochrnd_rand_27() {
  %r = call <32 x i32> @llvm.riscv.tt.sfp.stochrnd.rand.v32i32(<32 x float> undef, i32 2, i32 0)
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %r, i32 0, i32 0, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function stochrnd_descale_28 void (): invalid modifier of an SFPU intrinsic
define void @stochrnd_descale_28() {
  %r = call <32 x i32> @llvm.riscv.tt.sfp.stochrnd.descale(<32 x i32> undef, <32 x i32> undef, i32 3, i32 0)
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %r, i32 0, i32 0, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function stochrnd_descale_i_29 void (): invalid modifier of an SFPU intrinsic
define void @stochrnd_descale_i_29() {
  %r = call <32 x i32> @llvm.riscv.tt.sfp.stochrnd.descale.i(<32 x i32> undef, i32 0, i32 5, i32 0)
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %r, i32 0, i32 0, i32 0)
  ret void
}

; Only these tables are guaranteed to work by the documentation.
; CHECK: error: {{.*}}in function lut_30 void (): invalid modifier of an SFPU intrinsic
define void @lut_30() {
  %r = call <32 x float> @llvm.riscv.tt.sfp.lut(<32 x i32> undef, <32 x i32> undef, <32 x i32> undef, <32 x float> undef, i32 0)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %r, i32 0, i32 0, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function lutfp32_31 void (): invalid modifier of an SFPU intrinsic
define void @lutfp32_31() {
  %r = call <32 x float> @llvm.riscv.tt.sfp.lutfp32(<32 x i32> undef, <32 x i32> undef, <32 x i32> undef, <32 x i32> undef, <32 x i32> undef, <32 x i32> undef, <32 x float> undef, i32 10)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %r, i32 0, i32 0, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function swap_32 void (): invalid modifier of an SFPU intrinsic
define void @swap_32() {
  %r = call { <32 x float>, <32 x float> } @llvm.riscv.tt.sfp.swap.v32f32(<32 x float> undef, <32 x float> undef, i32 10)
  %s = extractvalue { <32 x float>, <32 x float> } %r, 0
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %s, i32 0, i32 0, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function shft2_lanes_33 void (): invalid modifier of an SFPU intrinsic
define void @shft2_lanes_33() {
  %r = call <32 x i32> @llvm.riscv.tt.sfp.shft2.lanes.v32i32(<32 x i32> undef, i32 5)
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %r, i32 0, i32 0, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function shft2_copy4_34 void (): invalid modifier of an SFPU intrinsic
define void @shft2_copy4_34() {
  %r = call { <32 x i32>, <32 x i32>, <32 x i32>, <32 x i32> } @llvm.riscv.tt.sfp.shft2.copy4.v32i32(<32 x i32> undef, <32 x i32> undef, <32 x i32> undef, <32 x i32> undef, i32 2)
  %s = extractvalue { <32 x i32>, <32 x i32>, <32 x i32>, <32 x i32> } %r, 0
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %s, i32 0, i32 0, i32 0)
  ret void
}

; Configuration registers that don't exist or have another use.
; CHECK: error: {{.*}}in function readconfig_35 void (): this SFPU configuration can't be read
define void @readconfig_35() {
  %r = call <32 x i32> @llvm.riscv.tt.sfp.readconfig.v32i32(i32 10)
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %r, i32 0, i32 0, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function writeconfig_36 void (): this SFPU configuration can't be written
define void @writeconfig_36() {
  call void @llvm.riscv.tt.sfp.writeconfig.v32i32(<32 x i32> undef, i32 9, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function writeconfig_i_37 void (): this SFPU configuration can't be written
define void @writeconfig_i_37() {
  call void @llvm.riscv.tt.sfp.writeconfig.i(i32 0, i32 3, i32 1)
  ret void
}

; CHECK: error: {{.*}}in function writeconfig_38 void (): L11 can't be written, as it is used for the constant -1.0
define void @writeconfig_38() {
  call void @llvm.riscv.tt.sfp.writeconfig.v32f32(<32 x float> undef, i32 11, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function writeconfig_i_39 void (): invalid modifier of an SFPU intrinsic
define void @writeconfig_i_39() {
  call void @llvm.riscv.tt.sfp.writeconfig.i(i32 0, i32 15, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function writeconfig_40 void (): invalid modifier of an SFPU intrinsic
define void @writeconfig_40() {
  call void @llvm.riscv.tt.sfp.writeconfig.v32i32(<32 x i32> undef, i32 4, i32 2)
  ret void
}

; CHECK: error: {{.*}}in function writeconfig_i_41 void (): this SFPU lane configuration is not supported, as it changes which lanes or registers are written
define void @writeconfig_i_41() {
  call void @llvm.riscv.tt.sfp.writeconfig.i(i32 4, i32 15, i32 1)
  ret void
}

; CHECK: error: {{.*}}in function writeconfig_i_42 void (): this SFPU lane configuration is not supported, as it changes which lanes or registers are written
define void @writeconfig_i_42() {
  call void @llvm.riscv.tt.sfp.writeconfig.i(i32 4096, i32 15, i32 3)
  ret void
}

; Constant immediates that don't fit.
; CHECK: error: {{.*}}in function load_43 void (): the immediate operand 8192 of an SFPU intrinsic is not in the range from 0 to 8191
define void @load_43() {
  %r = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 0, i32 0, i32 8192)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %r, i32 0, i32 0, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function store_44 void (): the immediate operand -1 of an SFPU intrinsic is not in the range from 0 to 8191
define void @store_44() {
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> undef, i32 0, i32 0, i32 -1)
  ret void
}

; CHECK: error: {{.*}}in function loadi_45 void (): the immediate operand 65536 of an SFPU intrinsic is not in the range from 0 to 65535
define void @loadi_45() {
  %r = call <32 x float> @llvm.riscv.tt.sfp.loadi.v32f32(i32 0, i32 65536)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %r, i32 0, i32 0, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function loadi_half_46 void (): the immediate operand -1 of an SFPU intrinsic is not in the range from 0 to 65535
define void @loadi_half_46() {
  %r = call <32 x i32> @llvm.riscv.tt.sfp.loadi.half.v32i32(<32 x i32> undef, i32 8, i32 -1)
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %r, i32 0, i32 0, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function muli_47 void (): the immediate operand 65536 of an SFPU intrinsic is not in the range from 0 to 65535
define void @muli_47() {
  %r = call <32 x float> @llvm.riscv.tt.sfp.muli(<32 x float> undef, i32 65536, i32 0)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %r, i32 0, i32 0, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function addi_48 void (): the immediate operand -1 of an SFPU intrinsic is not in the range from 0 to 65535
define void @addi_48() {
  %r = call <32 x float> @llvm.riscv.tt.sfp.addi(<32 x float> undef, i32 -1, i32 0)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %r, i32 0, i32 0, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function iadd_i_49 void (): the immediate operand 2048 of an SFPU intrinsic is not in the range from -2048 to 2047
define void @iadd_i_49() {
  %r = call <32 x i32> @llvm.riscv.tt.sfp.iadd.i(<32 x i32> undef, i32 2048, i32 5)
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %r, i32 0, i32 0, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function shft_i_50 void (): the immediate operand -2049 of an SFPU intrinsic is not in the range from -2048 to 2047
define void @shft_i_50() {
  %r = call <32 x i32> @llvm.riscv.tt.sfp.shft.i(<32 x i32> undef, i32 -2049, i32 5)
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %r, i32 0, i32 0, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function setexp_i_51 void (): the immediate operand 256 of an SFPU intrinsic is not in the range from 0 to 255
define void @setexp_i_51() {
  %r = call <32 x float> @llvm.riscv.tt.sfp.setexp.i(<32 x float> undef, i32 256, i32 1)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %r, i32 0, i32 0, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function setman_i_52 void (): the immediate operand 4096 of an SFPU intrinsic is not in the range from 0 to 4095
define void @setman_i_52() {
  %r = call <32 x float> @llvm.riscv.tt.sfp.setman.i(<32 x float> undef, i32 4096, i32 1)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %r, i32 0, i32 0, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function setsgn_i_53 void (): the immediate operand 2 of an SFPU intrinsic is not in the range from 0 to 1
define void @setsgn_i_53() {
  %r = call <32 x float> @llvm.riscv.tt.sfp.setsgn.i(<32 x float> undef, i32 2, i32 1)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %r, i32 0, i32 0, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function divp2_54 void (): the immediate operand 256 of an SFPU intrinsic is not in the range from -128 to 255
define void @divp2_54() {
  %r = call <32 x float> @llvm.riscv.tt.sfp.divp2(<32 x float> undef, i32 256, i32 0)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %r, i32 0, i32 0, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function stochrnd_descale_i_55 void (): the immediate operand 32 of an SFPU intrinsic is not in the range from 0 to 31
define void @stochrnd_descale_i_55() {
  %r = call <32 x i32> @llvm.riscv.tt.sfp.stochrnd.descale.i(<32 x i32> undef, i32 32, i32 12, i32 0)
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %r, i32 0, i32 0, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function writeconfig_i_56 void (): the immediate operand 65536 of an SFPU intrinsic is not in the range from 0 to 65535
define void @writeconfig_i_56() {
  call void @llvm.riscv.tt.sfp.writeconfig.i(i32 65536, i32 15, i32 1)
  ret void
}

; CHECK: error: {{.*}}in function location void (): invalid modifier of an SFPU intrinsic
; LOC: a.cc:7:3: in function location void (): invalid modifier of an SFPU intrinsic
define void @location() !dbg !4 {
  %r = call { <32 x float>, <32 x float> } @llvm.riscv.tt.sfp.swap.v32f32(<32 x float> undef, <32 x float> undef, i32 12), !dbg !7
  %s = extractvalue { <32 x float>, <32 x float> } %r, 0
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %s, i32 0, i32 0, i32 0)
  ret void
}

declare <32 x i32> @llvm.riscv.tt.sfp.abs.v32i32(<32 x i32>, i32)
declare <32 x float> @llvm.riscv.tt.sfp.addi(<32 x float>, i32, i32)
declare <32 x float> @llvm.riscv.tt.sfp.arecip(<32 x float>, i32)
declare <32 x float> @llvm.riscv.tt.sfp.cast.rand(<32 x i32>, i32)
declare <32 x float> @llvm.riscv.tt.sfp.cast.v32f32(<32 x i32>, i32)
declare <32 x float> @llvm.riscv.tt.sfp.divp2(<32 x float>, i32, i32)
declare <32 x i32> @llvm.riscv.tt.sfp.exexp(<32 x float>, i32)
declare <32 x i32> @llvm.riscv.tt.sfp.gt.v32f32(<32 x float>, <32 x float>, i32)
declare <32 x i32> @llvm.riscv.tt.sfp.iadd(<32 x i32>, <32 x i32>, i32)
declare <32 x i32> @llvm.riscv.tt.sfp.iadd.i(<32 x i32>, i32, i32)
declare <32 x i32> @llvm.riscv.tt.sfp.le.v32i32(<32 x i32>, <32 x i32>, i32)
declare <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32, i32, i32)
declare <32 x i32> @llvm.riscv.tt.sfp.loadi.half.v32i32(<32 x i32>, i32, i32)
declare <32 x float> @llvm.riscv.tt.sfp.loadi.v32f32(i32, i32)
declare <32 x float> @llvm.riscv.tt.sfp.lut(<32 x i32>, <32 x i32>, <32 x i32>, <32 x float>, i32)
declare <32 x float> @llvm.riscv.tt.sfp.lutfp32(<32 x i32>, <32 x i32>, <32 x i32>, <32 x i32>, <32 x i32>, <32 x i32>, <32 x float>, i32)
declare <32 x i32> @llvm.riscv.tt.sfp.lz(<32 x i32>, i32)
declare <32 x float> @llvm.riscv.tt.sfp.mad(<32 x float>, <32 x float>, <32 x float>, i32)
declare <32 x i32> @llvm.riscv.tt.sfp.mul24(<32 x i32>, <32 x i32>, i32)
declare <32 x float> @llvm.riscv.tt.sfp.muli(<32 x float>, i32, i32)
declare <32 x i32> @llvm.riscv.tt.sfp.readconfig.v32i32(i32)
declare <32 x float> @llvm.riscv.tt.sfp.setexp(<32 x float>, <32 x i32>, i32)
declare <32 x float> @llvm.riscv.tt.sfp.setexp.i(<32 x float>, i32, i32)
declare <32 x float> @llvm.riscv.tt.sfp.setman(<32 x float>, <32 x i32>, i32)
declare <32 x float> @llvm.riscv.tt.sfp.setman.i(<32 x float>, i32, i32)
declare <32 x float> @llvm.riscv.tt.sfp.setsgn.i(<32 x float>, i32, i32)
declare <32 x i32> @llvm.riscv.tt.sfp.shft(<32 x i32>, <32 x i32>, i32)
declare <32 x i32> @llvm.riscv.tt.sfp.shft.i(<32 x i32>, i32, i32)
declare { <32 x i32>, <32 x i32>, <32 x i32>, <32 x i32> } @llvm.riscv.tt.sfp.shft2.copy4.v32i32(<32 x i32>, <32 x i32>, <32 x i32>, <32 x i32>, i32)
declare <32 x i32> @llvm.riscv.tt.sfp.shft2.lanes.v32i32(<32 x i32>, i32)
declare <32 x i32> @llvm.riscv.tt.sfp.stochrnd.descale(<32 x i32>, <32 x i32>, i32, i32)
declare <32 x i32> @llvm.riscv.tt.sfp.stochrnd.descale.i(<32 x i32>, i32, i32, i32)
declare <32 x i32> @llvm.riscv.tt.sfp.stochrnd.rand.v32i32(<32 x float>, i32, i32)
declare <32 x i32> @llvm.riscv.tt.sfp.stochrnd.v32i32(<32 x float>, i32, i32)
declare void @llvm.riscv.tt.sfp.store.v32f32(<32 x float>, i32, i32, i32)
declare void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32>, i32, i32, i32)
declare { <32 x float>, <32 x float> } @llvm.riscv.tt.sfp.swap.v32f32(<32 x float>, <32 x float>, i32)
declare void @llvm.riscv.tt.sfp.writeconfig.i(i32, i32, i32)
declare void @llvm.riscv.tt.sfp.writeconfig.v32f32(<32 x float>, i32, i32)
declare void @llvm.riscv.tt.sfp.writeconfig.v32i32(<32 x i32>, i32, i32)

!llvm.dbg.cu = !{!0}
!llvm.module.flags = !{!2, !3}
!0 = distinct !DICompileUnit(language: DW_LANG_C_plus_plus, file: !1, emissionKind: FullDebug)
!1 = !DIFile(filename: "a.cc", directory: "/")
!2 = !{i32 7, !"Dwarf Version", i32 5}
!3 = !{i32 2, !"Debug Info Version", i32 3}
!4 = distinct !DISubprogram(name: "location", file: !1, line: 6, type: !5, unit: !0, spFlags: DISPFlagDefinition)
!5 = !DISubroutineType(types: !6)
!6 = !{null}
!7 = !DILocation(line: 7, column: 3, scope: !4)
