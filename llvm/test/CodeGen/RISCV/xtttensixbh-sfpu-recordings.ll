; RUN: llc -mtriple=riscv32 -mattr=+xtttensixbh -verify-machineinstrs < %s | FileCheck %s
; RUN: sed -E 's/tt[.]push[(]i32 ([0-9u])/tt.push.const(i32 \1/' %s \
; RUN:   | llc -mtriple=riscv32 -mattr=+xtttensixbh -verify-machineinstrs | FileCheck %s
; RUN: not llc -O0 -mtriple=riscv32 -mattr=+xtttensixbh -filetype=null < %s 2>&1 | FileCheck %s --check-prefix=O0
; RUN: llc -mtriple=riscv32 -mattr=+xtttensixbh -stop-after=riscv-sfpu-recordings < %s | FileCheck %s --check-prefix=IR
; RUN: llc -enable-new-pm -mtriple=riscv32 -mattr=+xtttensixbh -stop-after=riscv-sfpu-recordings < %s | FileCheck %s --check-prefix=IR

; The words after a ttreplay that records have to follow it directly. No operation
; that only computes a value may get between them in instruction selection. Without
; optimization, no value can be live across a recording, as it is in another block.

; O0: SFPU values can't be kept in registers without optimization in function 'known'

; Record 2 words. The addition has no order with them in the DAG.
define void @known(i32 %x) nounwind {
; CHECK-LABEL: known:
; CHECK:         .ttinsn 67108897
; CHECK-NEXT:    .ttinsn 939524098
; CHECK-NEXT:    .ttinsn 939524099
; CHECK-NOT:     .ttinsn
; CHECK:         sfpstore
; IR-LABEL: define void @known(
; IR:         br label
; IR:       {{^ *\..*:}}
; IR-NEXT:    call void @llvm.riscv.tt.push(i32 67108897)
; IR-NEXT:    call void @llvm.riscv.tt.push(i32 939524098)
; IR-NEXT:    call void @llvm.riscv.tt.push(i32 939524099)
; IR-NEXT:    br label
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load.v32i32(i32 4, i32 7, i32 0)
  %c = call <32 x i32> @llvm.riscv.tt.sfp.iadd.i(<32 x i32> %a, i32 %x, i32 5)
  call void @llvm.riscv.tt.push(i32 67108897)
  call void @llvm.riscv.tt.push(i32 939524098)
  call void @llvm.riscv.tt.push(i32 939524099)
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %c, i32 4, i32 7, i32 0)
  ret void
}

; The start of the recording is only known at run time, and its opcode only if the
; or doesn't change it. Computing a word may be between the words.
define void @unknown_start(i32 %x, i32 %start) nounwind {
; IR-LABEL: define void @unknown_start(
; IR:         br label
; IR:       {{^ *\..*:}}
; IR-NEXT:    call void @llvm.riscv.tt.push(i32 %begin)
; IR-NEXT:    call void @llvm.riscv.tt.push(i32 939524098)
; IR-NEXT:    %w = or disjoint i32 %x, 939524096
; IR-NEXT:    call void @llvm.riscv.tt.push(i32 %w)
; IR-NEXT:    br label
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load.v32i32(i32 4, i32 7, i32 0)
  %c = call <32 x i32> @llvm.riscv.tt.sfp.iadd.i(<32 x i32> %a, i32 %x, i32 5)
  %at = shl i32 %start, 14
  %begin = or disjoint i32 %at, 67108897
  call void @llvm.riscv.tt.push(i32 %begin)
  call void @llvm.riscv.tt.push(i32 939524098)
  %w = or disjoint i32 %x, 939524096
  call void @llvm.riscv.tt.push(i32 %w)
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %c, i32 4, i32 7, i32 0)
  ret void
}

; LLVM can put such an operation between the words, as it can be anywhere. Move it
; out, with what uses it there. It doesn't count as one of the 2 instructions.
define void @between(i32 %x) nounwind {
; CHECK-LABEL: between:
; CHECK:         .ttinsn 67108897
; CHECK-NEXT:    .ttinsn 939524098
; CHECK-NEXT:    .ttinsn 939524099
; CHECK-NEXT:    sfpnot
; CHECK-NEXT:    sfpabs
; IR-LABEL: define void @between(
; IR:       {{^ *\..*:}}
; IR-NEXT:    call void @llvm.riscv.tt.push(i32 67108897)
; IR-NEXT:    call void @llvm.riscv.tt.push(i32 939524098)
; IR-NEXT:    call void @llvm.riscv.tt.push(i32 939524099)
; IR-NEXT:    br label
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load.v32i32(i32 4, i32 7, i32 0)
  call void @llvm.riscv.tt.push(i32 67108897)
  %b = call <32 x i32> @llvm.riscv.tt.sfp.not(<32 x i32> %a)
  %c = bitcast <32 x i32> %b to <32 x float>
  call void @llvm.riscv.tt.push(i32 939524098)
  %d = call <32 x float> @llvm.riscv.tt.sfp.abs.v32f32(<32 x float> %c, i32 1)
  call void @llvm.riscv.tt.push(i32 939524099)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %d, i32 4, i32 7, i32 0)
  ret void
}

; Two recordings in a block.
define void @two(i32 %x) nounwind {
; CHECK-LABEL: two:
; CHECK:         .ttinsn 67108881
; CHECK-NEXT:    .ttinsn 939524098
; CHECK:         .ttinsn 67371025
; CHECK-NEXT:    .ttinsn 939524099
; CHECK:         sfpstore
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load.v32i32(i32 4, i32 7, i32 0)
  %c = call <32 x i32> @llvm.riscv.tt.sfp.iadd.i(<32 x i32> %a, i32 %x, i32 5)
  call void @llvm.riscv.tt.push(i32 67108881)
  call void @llvm.riscv.tt.push(i32 939524098)
  call void @llvm.riscv.tt.push(i32 67371025)
  call void @llvm.riscv.tt.push(i32 939524099)
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %c, i32 4, i32 7, i32 0)
  ret void
}

; Playing words doesn't need it, nor does a block without such operations.
define void @not_needed(i32 %x) nounwind {
; IR-LABEL: define void @not_needed(
; IR-NOT:     br label
; IR:         ret void
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load.v32i32(i32 4, i32 7, i32 0)
  %c = call <32 x i32> @llvm.riscv.tt.sfp.iadd.i(<32 x i32> %a, i32 %x, i32 5)
  call void @llvm.riscv.tt.push(i32 67108896)
  call void @llvm.riscv.tt.push(i32 939524098)
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %c, i32 4, i32 7, i32 0)
  ret void
}

define void @only_words(i32 %x) nounwind {
; IR-LABEL: define void @only_words(
; IR-NOT:     br label
; IR:         ret void
  call void @llvm.riscv.tt.push(i32 67108881)
  call void @llvm.riscv.tt.push(i32 939524098)
  ret void
}
