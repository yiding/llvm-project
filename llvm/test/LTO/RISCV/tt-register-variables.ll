; RUN: split-file %s %t
; RUN: opt -module-summary %t/a.ll -o %t/a.bc
; RUN: opt -module-summary %t/b.ll -o %t/b.bc
; RUN: llvm-lto2 run %t/a.bc %t/b.bc -unified-lto=full -mcpu=tt-bh -save-temps -o %t/tt \
; RUN:   -r %t/a.bc,kernel,plx -r %t/a.bc,size, -r %t/a.bc,sum,plx -r %t/a.bc,push, \
; RUN:   -r %t/b.bc,push,pl
; RUN: llvm-dis %t/tt.0.4.opt.bc -o - | FileCheck %s

; The rule about registers and variables of Tenstorrent Blackhole works in link
; time optimization, for variables of this module and of others (firmware), and
; when the address of the register comes from another file.

; CHECK-LABEL: define {{.*}}void @kernel(
; CHECK-DAG:     load i32, ptr @size
; CHECK:       loop:
; CHECK-NOT:     load
; CHECK-COUNT-2: store volatile i32
; CHECK-NOT:     load
; CHECK:         ret void

;--- a.ll
target datalayout = "e-m:e-p:32:32-i64:64-n32-S128"
target triple = "riscv32-unknown-elf"

@size = external dso_local global i32
@sum = dso_local global i32 0

define dso_local void @kernel(i32 %n) {
entry:
  br label %loop
loop:
  %i = phi i32 [ 0, %entry ], [ %next, %loop ]
  %s = load i32, ptr @size
  %sum = load i32, ptr @sum
  %t = add i32 %s, %sum
  store i32 %t, ptr @sum
  call void @push(i32 %t)
  %next = add i32 %i, 1
  %done = icmp eq i32 %next, %n
  br i1 %done, label %exit, label %loop
exit:
  ret void
}

declare dso_local void @push(i32)

!llvm.module.flags = !{!0}
!0 = !{i32 1, !"UnifiedLTO", i32 1}

;--- b.ll
target datalayout = "e-m:e-p:32:32-i64:64-n32-S128"
target triple = "riscv32-unknown-elf"

define dso_local void @push(i32 %w) {
  store volatile i32 %w, ptr inttoptr (i32 u0xFFE80034 to ptr)
  store volatile i32 0, ptr inttoptr (i32 u0xFFEF0000 to ptr)
  ret void
}

!llvm.module.flags = !{!0}
!0 = !{i32 1, !"UnifiedLTO", i32 1}
