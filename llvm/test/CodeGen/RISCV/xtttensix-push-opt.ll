; RUN: opt -S -O2 -mtriple=riscv32 -mcpu=tt-bh-tensix < %s | FileCheck %s
; RUN: opt -S -O3 -mtriple=riscv32 -mcpu=tt-bh-tensix < %s | FileCheck %s
; The form that has to be a constant is optimized in the same way.
; RUN: sed 's/llvm.riscv.tt.push/llvm.riscv.tt.push.const/' %s > %t.ll
; RUN: opt -S -O2 -mtriple=riscv32 -mcpu=tt-bh-tensix < %t.ll | FileCheck %t.ll

; What the optimizer may and may not do with pushed Tensix instructions.

@g = global i32 0
@h = global i32 0

declare void @llvm.riscv.tt.push(i32)
declare void @use(i32)

define internal void @push_field(i32 %x) {
  %f = shl i32 %x, 14
  %w = or i32 %f, u0x38000000
  call void @llvm.riscv.tt.push(i32 %w)
  ret void
}

; The word becomes a constant.
; CHECK-LABEL: define {{.*}}void @inlined(
; CHECK-NEXT: tail call void @llvm.riscv.tt.push(i32 939556864)
; CHECK-NEXT: ret void
define void @inlined() {
  call void @push_field(i32 2)
  ret void
}

; Equal pushes are not merged.
; CHECK-LABEL: define {{.*}}void @repeated(
; CHECK-COUNT-3: call void @llvm.riscv.tt.push(i32 1)
; CHECK-NOT: push
; CHECK: ret void
define void @repeated() {
  call void @llvm.riscv.tt.push(i32 1)
  call void @llvm.riscv.tt.push(i32 1)
  call void @llvm.riscv.tt.push(i32 1)
  ret void
}

; Branches with different constants are not turned into a push of a select,
; which would have to be a store.
; CHECK-LABEL: define {{.*}}void @branches(
; CHECK: br i1
; CHECK: call void @llvm.riscv.tt.push(i32 1)
; CHECK: call void @llvm.riscv.tt.push(i32 2)
; CHECK: ret void
define void @branches(i1 %c) {
  br i1 %c, label %a, label %b
a:
  call void @llvm.riscv.tt.push(i32 1)
  br label %exit
b:
  call void @llvm.riscv.tt.push(i32 2)
  br label %exit
exit:
  ret void
}

; A push is not speculated.
; CHECK-LABEL: define {{.*}}void @conditional(
; CHECK-NEXT: br i1 %c, label %[[A:.*]], label %[[EXIT:.*]]
; CHECK: [[A]]:
; CHECK-NEXT: call void @llvm.riscv.tt.push(i32 1)
; CHECK: [[EXIT]]:
; CHECK-NEXT: ret void
define void @conditional(i1 %c) {
  br i1 %c, label %a, label %exit
a:
  call void @llvm.riscv.tt.push(i32 1)
  br label %exit
exit:
  ret void
}

; Ordinary memory is not affected by a push: the first store to @g is dead, and
; the value stored to @h is known.
; CHECK-LABEL: define {{.*}}i32 @memory(
; CHECK-NEXT: store i32 %x, ptr @h
; CHECK-NEXT: call void @llvm.riscv.tt.push(i32 1)
; CHECK-NEXT: store i32 2, ptr @g
; CHECK-NEXT: ret i32 %x
define i32 @memory(i32 %x) {
  store i32 1, ptr @g
  store i32 %x, ptr @h
  call void @llvm.riscv.tt.push(i32 1)
  store i32 2, ptr @g
  %y = load i32, ptr @h
  ret i32 %y
}

; A fence keeps the stores before it.
; CHECK-LABEL: define {{.*}}void @fences(
; CHECK-NEXT: store i32 1, ptr @g
; CHECK-NEXT: fence seq_cst
; CHECK-NEXT: call void @llvm.riscv.tt.push(i32 1)
; CHECK-NEXT: fence seq_cst
; CHECK-NEXT: store i32 2, ptr @g
; CHECK-NEXT: ret void
define void @fences() {
  store i32 1, ptr @g
  fence seq_cst
  call void @llvm.riscv.tt.push(i32 1)
  fence seq_cst
  store i32 2, ptr @g
  ret void
}

; CHECK-LABEL: define {{.*}}i32 @volatile(
; CHECK-NEXT: store volatile i32 1, ptr @g
; CHECK-NEXT: call void @llvm.riscv.tt.push(i32 1)
; CHECK-NEXT: store volatile i32 1, ptr @g
; CHECK-NEXT: call void @llvm.riscv.tt.push(i32 1)
; CHECK-NEXT: %a = load volatile i32, ptr @h
; CHECK-NEXT: call void @llvm.riscv.tt.push(i32 1)
; CHECK-NEXT: %b = load volatile i32, ptr @h
; CHECK-NEXT: call void @llvm.riscv.tt.push(i32 1)
; CHECK-NEXT: %s = add i32 %b, %a
; CHECK-NEXT: ret i32 %s
define i32 @volatile() {
  store volatile i32 1, ptr @g
  call void @llvm.riscv.tt.push(i32 1)
  store volatile i32 1, ptr @g
  call void @llvm.riscv.tt.push(i32 1)
  %a = load volatile i32, ptr @h
  call void @llvm.riscv.tt.push(i32 1)
  %b = load volatile i32, ptr @h
  call void @llvm.riscv.tt.push(i32 1)
  %s = add i32 %a, %b
  ret i32 %s
}

; An invariant load leaves the loop, but the push does not, even though the loop
; has no other effect.
; CHECK-LABEL: define {{.*}}void @loop(
; CHECK: load i32, ptr @g
; CHECK: [[BODY:[a-z.]+]]:
; CHECK-NOT: load
; CHECK: call void @llvm.riscv.tt.push(
; CHECK: br i1 {{.*}}label %[[BODY]]
define void @loop(i32 %n) {
entry:
  br label %body
body:
  %i = phi i32 [ 0, %entry ], [ %inc, %body ]
  %v = load i32, ptr @g
  call void @llvm.riscv.tt.push(i32 %v)
  %inc = add i32 %i, 1
  %done = icmp eq i32 %inc, %n
  br i1 %done, label %exit, label %body, !llvm.loop !0
exit:
  ret void
}

; A function which only pushes is not free of side effects, so calls to it stay.
define internal void @noinline_push() noinline {
  call void @llvm.riscv.tt.push(i32 5)
  ret void
}

; CHECK-LABEL: define {{.*}}void @calls(
; CHECK-COUNT-2: call {{.*}}@noinline_push(
; CHECK: ret void
define void @calls() {
  call void @noinline_push()
  call void @noinline_push()
  ret void
}

; A push may wait forever, so undefined behavior after it does not remove it.
; CHECK-LABEL: define {{.*}}void @before_unreachable(
; CHECK-NEXT: call void @llvm.riscv.tt.push(i32 1)
; CHECK-NEXT: unreachable
define void @before_unreachable() {
  call void @llvm.riscv.tt.push(i32 1)
  unreachable
}

; Every iteration pushes once, whether or not the loop is unrolled.
; CHECK-LABEL: define {{.*}}void @memset_like(
; CHECK: call void @llvm.riscv.tt.push(i32 0)
define void @memset_like() {
entry:
  br label %body
body:
  %i = phi i32 [ 0, %entry ], [ %inc, %body ]
  call void @llvm.riscv.tt.push(i32 0)
  %inc = add i32 %i, 1
  %done = icmp eq i32 %inc, 4
  br i1 %done, label %exit, label %body
exit:
  ret void
}

!0 = distinct !{!0, !1}
!1 = !{!"llvm.loop.unroll.disable"}
