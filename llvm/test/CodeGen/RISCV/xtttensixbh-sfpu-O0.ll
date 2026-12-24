; RUN: not llc -O0 -mtriple=riscv32 -mattr=+xtttensixbh -filetype=null < %s 2>&1 | FileCheck %s --implicit-check-not=error:

; Without optimization, LLVM keeps values that are used in another block in
; memory, which is not possible for SFPU values.

define void @one_block() {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load(i32 4, i32 7, i32 0)
  %b = call <32 x i32> @llvm.riscv.tt.sfp.iadd(<32 x i32> %a, <32 x i32> %a, i32 4)
  call void @llvm.riscv.tt.sfp.store(<32 x i32> %b, i32 4, i32 7, i32 0)
  ret void
}

; CHECK: error: {{.*}}SFPU values can't be kept in registers without optimization
define void @two_blocks(i1 %c) {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load(i32 4, i32 7, i32 0)
  br i1 %c, label %yes, label %no

yes:
  call void @llvm.riscv.tt.sfp.store(<32 x i32> %a, i32 4, i32 7, i32 0)
  ret void

no:
  ret void
}

; Clang and rustc keep every variable on the stack until it is promoted. Only one
; error per function.
; CHECK: error: {{.*}}in function variable {{.*}}: SFPU code needs optimization, at least -O1: its values can only be kept in registers
define void @variable() {
  %p = alloca <32 x i32>
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load(i32 4, i32 7, i32 0)
  store <32 x i32> %a, ptr %p
  %b = load <32 x i32>, ptr %p
  call void @llvm.riscv.tt.sfp.store(<32 x i32> %b, i32 4, i32 7, i32 0)
  ret void
}
