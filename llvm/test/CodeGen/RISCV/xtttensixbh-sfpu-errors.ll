; RUN: not llc -mtriple=riscv32 -mattr=+xtttensixbh -filetype=null < %s 2>&1 | FileCheck %s --implicit-check-not=error:
; RUN: not llc -mtriple=riscv32 -mattr=+xtttensixbh,+v,+zvl1024b -filetype=null < %s 2>&1 | FileCheck %s --implicit-check-not=error:

; SFPU values are only kept in SFPU registers. All of these have to be normal
; errors, not a crash or a value on the stack.

; CHECK: error: {{.*}}in function load void (ptr): SFPU values can't be loaded from or stored to memory, and must stay in registers
define void @load(ptr %p) {
  %a = load <32 x i32>, ptr %p
  call void @llvm.riscv.tt.sfp.store(<32 x i32> %a, i32 4, i32 7, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function store void (ptr): SFPU values can't be loaded from or stored to memory, and must stay in registers
define void @store(ptr %p) {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load(i32 4, i32 7, i32 0)
  store <32 x i32> %a, ptr %p
  ret void
}

; CHECK: error: {{.*}}in function call_arg void (): SFPU values can't be passed to or returned from a function that is not inlined
define void @call_arg() {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load(i32 4, i32 7, i32 0)
  call void @f(<32 x i32> %a)
  ret void
}
declare void @f(<32 x i32>)

; CHECK: error: {{.*}}in function call_result void (): SFPU values can't be passed to or returned from a function that is not inlined
define void @call_result() {
  %a = call <32 x i32> @r()
  call void @llvm.riscv.tt.sfp.store(<32 x i32> %a, i32 4, i32 7, i32 0)
  ret void
}
declare <32 x i32> @r()

; CHECK: error: {{.*}}in function argument void (<32 x float>): SFPU values can't be passed to or returned from a function that is not inlined
define void @argument(<32 x float> %a) {
  call void @llvm.riscv.tt.sfp.store(<32 x float> %a, i32 4, i32 7, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function result <32 x i32> (): SFPU values can't be passed to or returned from a function that is not inlined
define <32 x i32> @result() {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load(i32 4, i32 7, i32 0)
  ret <32 x i32> %a
}

; Larger vectors would be split into two SFPU values.
; CHECK: error: {{.*}}in function larger void (ptr): {{.*}} SFPU values
define void @larger(ptr %p) {
  %a = load <64 x i32>, ptr %p
  %b = add <64 x i32> %a, %a
  store <64 x i32> %b, ptr %p
  ret void
}

; Modifier 3 is in the range of the operand, but doesn't exist.
; CHECK: error: {{.*}}in function immediate void (): invalid immediate operand of an SFPU intrinsic
define void @immediate() {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.loadi(i32 3, i32 0)
  call void @llvm.riscv.tt.sfp.store(<32 x i32> %a, i32 4, i32 7, i32 0)
  ret void
}

; CHECK: error: {{.*}}SFPU values can't be live across a call, as it can overwrite all SFPU registers
define void @across_call() {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load(i32 4, i32 7, i32 0)
  call void @g()
  call void @llvm.riscv.tt.sfp.store(<32 x i32> %a, i32 4, i32 7, i32 0)
  ret void
}
declare void @g()
