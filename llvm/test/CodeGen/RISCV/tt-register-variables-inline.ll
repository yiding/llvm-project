; RUN: opt -S -passes='cgscc(inline),function(early-cse<memssa>)' -mtriple=riscv32 -mcpu=tt-bh-tensix %s | FileCheck %s
; RUN: opt -S -passes='always-inline,function(early-cse<memssa>)' -mtriple=riscv32 -mcpu=tt-bh-tensix %s | FileCheck %s

; "no-tt-local-variables" doesn't prevent inlining, in both directions. The
; result has the attribute if one of the functions has it.

target datalayout = "e-m:e-p:32:32-i64:64-n32-S32"

@state = external global i32

define internal i32 @plain() alwaysinline {
  %a = load i32, ptr @state
  store volatile i32 5, ptr inttoptr (i32 u0xFFE80034 to ptr)
  %b = load i32, ptr @state
  %ab = add i32 %a, %b
  ret i32 %ab
}

define internal i32 @off() alwaysinline "no-tt-local-variables"="true" {
  %a = load i32, ptr @state
  store volatile i32 5, ptr inttoptr (i32 u0xFFE80034 to ptr)
  %b = load i32, ptr @state
  %ab = add i32 %a, %b
  ret i32 %ab
}

; CHECK: define i32 @plain_into_plain() #[[PLAIN:[0-9]+]] {
; CHECK-NEXT:  load i32, ptr @state
; CHECK-NEXT:  store volatile
; CHECK-NEXT:  add
define i32 @plain_into_plain() {
  %v = call i32 @plain()
  ret i32 %v
}

; CHECK: define i32 @plain_into_off() #[[OFF:[0-9]+]] {
; CHECK-NEXT:  load i32, ptr @state
; CHECK-NEXT:  store volatile
; CHECK-NEXT:  load i32, ptr @state
; CHECK-NEXT:  add
define i32 @plain_into_off() "no-tt-local-variables"="true" {
  %v = call i32 @plain()
  ret i32 %v
}

; The caller's own accesses are weaker then, too.
; CHECK: define i32 @off_into_plain() #[[OFF]] {
; CHECK-NEXT:  load i32, ptr @state
; CHECK-NEXT:  store volatile
; CHECK-NEXT:  load i32, ptr @state
; CHECK-NEXT:  add
; CHECK-NEXT:  store volatile
; CHECK-NEXT:  load i32, ptr @state
define i32 @off_into_plain() {
  %v = call i32 @off()
  store volatile i32 5, ptr inttoptr (i32 u0xFFE80034 to ptr)
  %b = load i32, ptr @state
  %w = add i32 %v, %b
  ret i32 %w
}

; CHECK-NOT: attributes #[[PLAIN]] = {{.*}}no-tt-local-variables
; CHECK: attributes #[[OFF]] = {{.*}}"no-tt-local-variables"="true"
