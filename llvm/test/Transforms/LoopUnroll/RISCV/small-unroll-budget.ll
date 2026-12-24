; RUN: opt %s -S -mtriple=riscv32 -mattr=+no-default-unroll,+small-unroll-budget -passes=loop-unroll | FileCheck %s --check-prefixes=CHECK,SMALL
; RUN: opt %s -S -mtriple=riscv32 -mcpu=tt-bh -passes=loop-unroll | FileCheck %s --check-prefixes=CHECK,SMALL
; RUN: opt %s -S -mtriple=riscv32 -passes=loop-unroll | FileCheck %s --check-prefixes=CHECK,DEFAULT

; 32 stores of constants.
define void @fill(ptr %p) {
; CHECK-LABEL: @fill(
; SMALL:         br i1 %done
; DEFAULT-NOT:   br i1
; CHECK:         ret void
entry:
  br label %loop
loop:
  %i = phi i32 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i32, ptr %p, i32 %i
  store volatile i32 0, ptr %q
  %next = add nuw nsw i32 %i, 1
  %done = icmp eq i32 %next, 32
  br i1 %done, label %exit, label %loop
exit:
  ret void
}

; Few iterations are still unrolled.
define void @short(ptr %p) {
; CHECK-LABEL: @short(
; CHECK-NOT:     br i1
; CHECK:         ret void
entry:
  br label %loop
loop:
  %i = phi i32 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i32, ptr %p, i32 %i
  store volatile i32 0, ptr %q
  %next = add nuw nsw i32 %i, 1
  %done = icmp eq i32 %next, 4
  br i1 %done, label %exit, label %loop
exit:
  ret void
}
