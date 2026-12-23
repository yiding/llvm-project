; RUN: opt -S -passes=riscv-external-intrinsics < %s | FileCheck %s --check-prefix=EARLY
; RUN: opt -S -O1 < %s | FileCheck %s
; RUN: opt -S -O2 < %s | FileCheck %s
; RUN: opt -S -passes='thinlto-pre-link<O2>' < %s | FileCheck %s
; RUN: opt -S -passes='lto<O2>' < %s | FileCheck %s
; RUN: opt -S -passes='thinlto<O2>' < %s | FileCheck %s
; RUN: opt -O2 < %s | llc | FileCheck %s --check-prefix=ASM

; An argument which must be a constant may only become one by inlining. Such a
; call is left for later, and mapped after inlining.

target triple = "riscv32-unknown-unknown-elf"

declare i32 @__llvm_riscv_tt_grevi(i32, i32)

; EARLY-LABEL: define internal i32 @wrapper(
; EARLY-NEXT:    call i32 @__llvm_riscv_tt_grevi(i32 %x, i32 %control)
define internal i32 @wrapper(i32 %x, i32 %control) alwaysinline #0 {
  %r = call i32 @__llvm_riscv_tt_grevi(i32 %x, i32 %control)
  ret i32 %r
}

; CHECK-NOT: __llvm
; CHECK-LABEL: define {{.*}}i32 @f(
; CHECK-NEXT:    [[A:%.*]] = {{.*}}call {{.*}}i32 @llvm.riscv.tt.grevi(i32 %x, i32 3)
; CHECK-NEXT:    [[B:%.*]] = {{.*}}call {{.*}}i32 @llvm.riscv.tt.grevi(i32 [[A]], i32 9)
; CHECK-NEXT:    ret i32 [[B]]
; CHECK-NOT: __llvm
;
; ASM-LABEL: f:
; ASM: grevi a0, a0, 3
; ASM-NEXT: grevi a0, a0, 9
define i32 @f(i32 %x) #0 {
  %a = call i32 @wrapper(i32 %x, i32 3)
  %b = call i32 @wrapper(i32 %a, i32 9)
  ret i32 %b
}

attributes #0 = { "target-cpu"="tt-bh" }
