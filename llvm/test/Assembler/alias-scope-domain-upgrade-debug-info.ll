; RUN: opt -S -passes=verify %s | FileCheck %s

; Upgrading debug info verifies the module, so alias scope domains without the
; "distinct from other domains" operand must be upgraded before that. The
; parser only verifies a module which has the "Debug Info Version" flag.

define i32 @f(ptr %p) {
; CHECK: load i32, ptr %p, align 4, !alias.scope [[SCOPES:![0-9]+]]
  %v = load i32, ptr %p, align 4, !alias.scope !0
  ret i32 %v
}

define void @g(ptr %p) {
; CHECK: store i32 0, ptr %p, align 4, !noalias [[SCOPES]]
  store i32 0, ptr %p, align 4, !noalias !0
  ret void
}

!llvm.module.flags = !{!3}

; CHECK-DAG: [[SCOPES]] = !{[[SCOPE:![0-9]+]]}
; CHECK-DAG: [[SCOPE]] = !{!"scope", [[DOMAIN:![0-9]+]]}
; CHECK-DAG: [[DOMAIN]] = !{!"domain", i1 false}
!0 = !{!1}
!1 = !{!"scope", !2}
!2 = !{!"domain"}
!3 = !{i32 2, !"Debug Info Version", i32 3}
