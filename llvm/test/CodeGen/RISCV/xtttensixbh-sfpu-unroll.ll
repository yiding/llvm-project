; RUN: opt -mtriple=riscv32 -mattr=+xtttensixbh -passes='loop(riscv-unroll-sfpu)' -S < %s | FileCheck %s
; RUN: opt -mtriple=riscv32 -mattr=+xtttensixbh -passes='loop(riscv-unroll-sfpu,loop-unroll-full)' -S < %s | FileCheck %s --check-prefix=UNROLL

; SFPI ends nested conditions with a loop. How many conditions are open has to be
; known at every instruction, so it is always unrolled.

; CHECK-LABEL: @pop(
; CHECK: br i1 {{.*}}, !llvm.loop [[FULL:![0-9]+]]
; UNROLL-LABEL: @pop(
; UNROLL-COUNT-3: call void @llvm.riscv.tt.sfp.cc.popc(i32 0)
; UNROLL-NOT: popc
; UNROLL: ret void
define void @pop() {
entry:
  call void @llvm.riscv.tt.sfp.cc.pushc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.pushc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.pushc(i32 0)
  br label %loop

loop:
  %i = phi i32 [ 0, %entry ], [ %next, %loop ]
  call void @llvm.riscv.tt.sfp.cc.popc(i32 0)
  %next = add nuw nsw i32 %i, 1
  %more = icmp ult i32 %next, 3
  br i1 %more, label %loop, label %exit, !llvm.loop !0

exit:
  ret void
}

; A complete condition in a loop is fine.
; CHECK-LABEL: @balanced(
; CHECK: br i1 {{.*}}, !llvm.loop [[OTHER:![0-9]+]]
; UNROLL-LABEL: @balanced(
; UNROLL-COUNT-1: call void @llvm.riscv.tt.sfp.cc.popc(i32 0)
; UNROLL-NOT: popc
; UNROLL: ret void
define void @balanced() {
entry:
  br label %loop

loop:
  %i = phi i32 [ 0, %entry ], [ %next, %loop ]
  call void @llvm.riscv.tt.sfp.cc.pushc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.popc(i32 0)
  %next = add nuw nsw i32 %i, 1
  %more = icmp ult i32 %next, 3
  br i1 %more, label %loop, label %exit, !llvm.loop !0

exit:
  ret void
}

; CHECK: [[FULL]] = distinct !{[[FULL]], [[MUSTPROGRESS:![0-9]+]], [[COMPLETE:![0-9]+]]}
; CHECK: [[MUSTPROGRESS]] = !{!"llvm.loop.mustprogress"}
; CHECK: [[COMPLETE]] = !{!"llvm.loop.unroll.full"}
; CHECK: [[OTHER]] = distinct !{[[OTHER]], [[MUSTPROGRESS]], [[DISABLE:![0-9]+]]}
; CHECK: [[DISABLE]] = !{!"llvm.loop.unroll.disable"}
!0 = distinct !{!0, !1, !2}
!1 = !{!"llvm.loop.mustprogress"}
!2 = !{!"llvm.loop.unroll.disable"}
