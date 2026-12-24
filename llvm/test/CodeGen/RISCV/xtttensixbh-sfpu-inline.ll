; RUN: opt -mtriple=riscv32 -mattr=+xtttensixbh -passes=riscv-inline-sfpu -S < %s | FileCheck %s

; Functions that would be errors if they weren't inlined are marked for it.

%struct.vFloat = type { <32 x i32> }

; CHECK: define <32 x i32> @value(<32 x i32> %a) [[INLINE:#[0-9]+]]
define <32 x i32> @value(<32 x i32> %a) {
  ret <32 x i32> %a
}

; An object of a class is passed in memory.
; CHECK: define void @object(ptr sret(%struct.vFloat) %out, ptr byval(%struct.vFloat) %in) [[INLINE]]
define void @object(ptr sret(%struct.vFloat) %out, ptr byval(%struct.vFloat) %in) {
  %v = load <32 x i32>, ptr %in
  store <32 x i32> %v, ptr %out
  ret void
}

; It is also possible to see that only where the function is called.
; CHECK: define void @copy(ptr %out, ptr %in) [[INLINE]]
define void @copy(ptr %out, ptr %in) {
  call void @llvm.memcpy.p0.p0.i32(ptr %out, ptr %in, i32 128, i1 false)
  ret void
}

; CHECK: define void @calls_copy() [[NONE:#[0-9]+]] {
define void @calls_copy() {
  %a = alloca %struct.vFloat
  %b = alloca %struct.vFloat
  call void @copy(ptr %a, ptr %b)
  ret void
}

; A modifier has to be a constant. This one goes through another function and a
; variable.
; CHECK: define void @mode(i32 %other, i32 %mod) [[INLINE]]
define void @mode(i32 %other, i32 %mod) {
  %v = call <32 x i32> @llvm.riscv.tt.sfp.load.v32i32(i32 0, i32 7, i32 0)
  %n = call <32 x i32> (metadata, ...) @llvm.riscv.tt.sfp.builtin.v32i32(metadata !"sfpabs", <32 x i32> %v, i32 %mod)
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %n, i32 0, i32 7, i32 0)
  ret void
}

; CHECK: define void @calls_mode(i1 %c) [[INLINE]]
define void @calls_mode(i1 %c) {
  %p = alloca i32
  %mod = select i1 %c, i32 0, i32 1
  store i32 %mod, ptr %p
  %x = load i32, ptr %p
  call void @mode(i32 5, i32 %x)
  ret void
}

; This one is only the first argument, which nothing needs.
; CHECK: define void @calls_mode_other(i32 %other) [[NONE]] {
define void @calls_mode_other(i32 %other) {
  call void @mode(i32 %other, i32 1)
  ret void
}

; SFPU code can stay a function of its own...
; CHECK: define void @operation() [[NONE]] {
define void @operation() {
  %v = call <32 x i32> @llvm.riscv.tt.sfp.load.v32i32(i32 0, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %v, i32 2, i32 7, i32 0)
  ret void
}

; CHECK: define void @calls_operation() [[NONE]] {
define void @calls_operation() {
  call void @operation()
  ret void
}

; ...but not if lanes could be disabled when it is called.
; CHECK: define void @masked_operation() [[INLINE]]
define void @masked_operation() {
  %v = call <32 x i32> @llvm.riscv.tt.sfp.load.v32i32(i32 0, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %v, i32 2, i32 7, i32 0)
  ret void
}

; CHECK: define void @calls_masked_operation() [[NONE]] {
define void @calls_masked_operation() {
  %v = call <32 x i32> @llvm.riscv.tt.sfp.load.v32i32(i32 0, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.cc.pushc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.setcc.v32i32(<32 x i32> %v, i32 0)
  call void @masked_operation()
  call void @llvm.riscv.tt.sfp.cc.popc(i32 0)
  ret void
}

; An explicit noinline wins.
; CHECK: define <32 x i32> @noinline(<32 x i32> %a) [[NOINLINE:#[0-9]+]]
define <32 x i32> @noinline(<32 x i32> %a) noinline {
  ret <32 x i32> %a
}

; CHECK: define i32 @scalar(i32 %a) [[NONE]] {
define i32 @scalar(i32 %a) {
  ret i32 %a
}

; CHECK: attributes [[INLINE]] = { alwaysinline
; CHECK-NOT: inline
; CHECK: attributes [[NONE]] =
; CHECK-NOT: inline
; CHECK: attributes [[NOINLINE]] = { noinline 
