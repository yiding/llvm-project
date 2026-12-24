; RUN: llc -mtriple=riscv32 -mcpu=tt-bh-vector-tensix -verify-machineinstrs < %s \
; RUN:   | FileCheck %s
; RUN: llc -mtriple=riscv32 -mcpu=tt-bh-tensix -mattr=+zve32f \
; RUN:   -verify-machineinstrs < %s | FileCheck %s
; RUN: llc -O0 -mtriple=riscv32 -mcpu=tt-bh-vector-tensix -verify-machineinstrs \
; RUN:   < %s | FileCheck %s

;; SFPU values and vectors of RISCV T2 can be used in one function. <32 x float>
;; and <32 x i32> are always SFPU registers.

; CHECK-LABEL: both:
; CHECK-DAG: sfpload L{{[0-7]}}, 0, 0, 7
; CHECK-DAG: vfadd.vv v{{[0-9]+}}, v{{[0-9]+}}, v{{[0-9]+}}
; CHECK-DAG: sfpstore L{{[0-7]}}, 2, 0, 7
; CHECK: ret
define <vscale x 2 x float> @both(<vscale x 2 x float> %a, <vscale x 2 x float> %b, i32 %vl) {
  %x = call <32 x float> @llvm.riscv.tt.sfp.load(i32 0, i32 7, i32 0)
  %r = call <vscale x 2 x float> @llvm.riscv.vfadd.nxv2f32.nxv2f32.i32(<vscale x 2 x float> poison, <vscale x 2 x float> %a, <vscale x 2 x float> %b, i32 7, i32 %vl)
  call void @llvm.riscv.tt.sfp.store(<32 x float> %x, i32 0, i32 7, i32 2)
  ret <vscale x 2 x float> %r
}
