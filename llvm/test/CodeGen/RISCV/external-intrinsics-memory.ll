; RUN: opt -S -passes=riscv-external-intrinsics < %s | FileCheck %s
; RUN: opt -S -O2 < %s | FileCheck %s --check-prefix=O2

; C ABIs pass vectors in memory, which rustc uses for all external functions.
; There are no fixed intrinsics on such vectors yet, so this uses overloaded
; ones, whose types are in the name.

target triple = "riscv32-unknown-unknown-elf"

declare void @__llvm_riscv_vadd_v32i32_v32i32_i32(ptr sret([128 x i8]) align 128, ptr align 128, ptr align 128, ptr align 128, i32)
declare void @"__llvm.riscv.vfadd.v32f32.v32f32.i32"(ptr, ptr, ptr, ptr, i32, i32)
declare void @__llvm_riscv_vse_v32i32_p0_i32(ptr, ptr, i32)
declare i64 @__llvm_riscv_vadd_v2i32_v2i32_i32(i64, i64, i64, i32)

; Two chained operations in the form that rustc writes. No memory is left even
; without optimization, except for the access of the caller's own data.
; CHECK-LABEL: define void @chain(
; CHECK-NEXT:    [[X:%.*]] = load <32 x i32>, ptr %p, align 128
; CHECK-NEXT:    [[Y:%.*]] = load <32 x i32>, ptr %q, align 128
; CHECK-NEXT:    [[Z:%.*]] = call <32 x i32> @llvm.riscv.vadd.v32i32.v32i32.i32(<32 x i32> [[X]], <32 x i32> [[X]], <32 x i32> [[Y]], i32 32)
; CHECK-NEXT:    [[Y2:%.*]] = load <32 x i32>, ptr %q, align 128
; CHECK-NEXT:    [[R:%.*]] = call <32 x i32> @llvm.riscv.vadd.v32i32.v32i32.i32(<32 x i32> [[X]], <32 x i32> [[Z]], <32 x i32> [[Y2]], i32 32)
; CHECK-NEXT:    store <32 x i32> [[R]], ptr %p, align 128
; CHECK-NEXT:    ret void
;
; O2-LABEL: define void @chain(
; O2-NEXT:    [[X:%.*]] = load <32 x i32>, ptr %p, align 128
; O2-NEXT:    [[Y:%.*]] = load <32 x i32>, ptr %q, align 128
; O2-NEXT:    [[Z:%.*]] = tail call <32 x i32> @llvm.riscv.vadd.v32i32.v32i32.i32(<32 x i32> [[X]], <32 x i32> [[X]], <32 x i32> [[Y]], i32 32)
; O2-NEXT:    [[R:%.*]] = tail call <32 x i32> @llvm.riscv.vadd.v32i32.v32i32.i32(<32 x i32> [[X]], <32 x i32> [[Z]], <32 x i32> [[Y]], i32 32)
; O2-NEXT:    store <32 x i32> [[R]], ptr %p, align 128
; O2-NEXT:    ret void
define void @chain(ptr align 128 %p, ptr align 128 %q) #0 {
  %a = alloca <32 x i32>, align 128
  %b = alloca <32 x i32>, align 128
  %t = alloca <32 x i32>, align 128
  %r = alloca <32 x i32>, align 128
  %x = load <32 x i32>, ptr %p, align 128
  store <32 x i32> %x, ptr %a, align 128
  %y = load <32 x i32>, ptr %q, align 128
  store <32 x i32> %y, ptr %b, align 128
  call void @llvm.lifetime.start.p0(ptr %t)
  call void @__llvm_riscv_vadd_v32i32_v32i32_i32(ptr sret([128 x i8]) align 128 %t, ptr align 128 %a, ptr align 128 %a, ptr align 128 %b, i32 32)
  %y2 = load <32 x i32>, ptr %q, align 128
  store <32 x i32> %y2, ptr %b, align 128
  call void @__llvm_riscv_vadd_v32i32_v32i32_i32(ptr sret([128 x i8]) align 128 %r, ptr align 128 %a, ptr align 128 %t, ptr align 128 %b, i32 32)
  call void @llvm.lifetime.end.p0(ptr %t)
  %v = load <32 x i32>, ptr %r, align 128
  store <32 x i32> %v, ptr %p, align 128
  ret void
}

; Without an align attribute, only the alignment that is known is used.
; CHECK-LABEL: define void @fp(
; CHECK-NEXT:    [[X:%.*]] = load <32 x float>, ptr %p, align 1
; CHECK-NEXT:    [[Y:%.*]] = load <32 x float>, ptr %q, align 16
; CHECK-NEXT:    [[Z:%.*]] = load <32 x float>, ptr %p, align 4
; CHECK-NEXT:    [[R:%.*]] = call <32 x float> @llvm.riscv.vfadd.v32f32.v32f32.i32(<32 x float> [[X]], <32 x float> [[Y]], <32 x float> [[Z]], i32 7, i32 32)
; CHECK-NEXT:    store <32 x float> [[R]], ptr %p, align 1
define void @fp(ptr %p, ptr align 16 %q) #0 {
  call void @"__llvm.riscv.vfadd.v32f32.v32f32.i32"(ptr %p, ptr %p, ptr %q, ptr align 4 %p, i32 7, i32 32)
  ret void
}

; A parameter that is a pointer for the intrinsic is passed on.
; CHECK-LABEL: define void @pointer(
; CHECK-NEXT:    [[X:%.*]] = load <32 x i32>, ptr %p, align 1
; CHECK-NEXT:    call void @llvm.riscv.vse.v32i32.p0.i32(<32 x i32> [[X]], ptr %q, i32 32)
define void @pointer(ptr %p, ptr %q) #0 {
  call void @__llvm_riscv_vse_v32i32_p0_i32(ptr %p, ptr %q, i32 32)
  ret void
}

; Small vectors are passed as an integer.
; CHECK-LABEL: define i64 @small(
; CHECK-NEXT:    [[X:%.*]] = bitcast i64 %x to <2 x i32>
; CHECK-NEXT:    [[Y:%.*]] = bitcast i64 %y to <2 x i32>
; CHECK-NEXT:    [[Z:%.*]] = bitcast i64 %x to <2 x i32>
; CHECK-NEXT:    [[R:%.*]] = call <2 x i32> @llvm.riscv.vadd.v2i32.v2i32.i32(<2 x i32> [[X]], <2 x i32> [[Y]], <2 x i32> [[Z]], i32 2)
; CHECK-NEXT:    [[I:%.*]] = bitcast <2 x i32> [[R]] to i64
; CHECK-NEXT:    ret i64 [[I]]
define i64 @small(i64 %x, i64 %y) #0 {
  %r = call i64 @__llvm_riscv_vadd_v2i32_v2i32_i32(i64 %x, i64 %y, i64 %x, i32 2)
  ret i64 %r
}

attributes #0 = { nounwind "target-features"="+v" }
