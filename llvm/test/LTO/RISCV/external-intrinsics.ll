; RUN: rm -rf %t && split-file %s %t
; RUN: llvm-as %t/lib.ll -o %t/lib.bc
; RUN: llvm-as %t/main.ll -o %t/main.bc
; RUN: llvm-lto2 run %t/lib.bc %t/main.bc -o %t/full -save-temps \
; RUN:   -r %t/lib.bc,grev,pl -r %t/lib.bc,__llvm_riscv_tt_grevi, \
; RUN:   -r %t/main.bc,grev, -r %t/main.bc,main,plx
; RUN: llvm-dis %t/full.0.4.opt.bc -o - | FileCheck %s
; RUN: opt -module-summary %t/lib.ll -o %t/lib-thin.bc
; RUN: opt -module-summary %t/main.ll -o %t/main-thin.bc
; RUN: not llvm-lto2 run %t/lib-thin.bc %t/main-thin.bc -o %t/thin -save-temps \
; RUN:   -r %t/lib-thin.bc,grev,pl -r %t/lib-thin.bc,__llvm_riscv_tt_grevi, \
; RUN:   -r %t/main-thin.bc,grev, -r %t/main-thin.bc,main,plx \
; RUN:   2>&1 | FileCheck %s --check-prefix=THIN
; RUN: llvm-dis %t/thin.2.4.opt.bc -o - | FileCheck %s

;; An external function that stands for an intrinsic is a call to the intrinsic
;; after LTO, here with a constant operand that is only known by inlining a
;; function from another module.

; CHECK-LABEL: define {{.*}}i32 @main(
; CHECK: call i32 @llvm.riscv.tt.grevi(i32 %x, i32 5)

;; ThinLTO also generates code for the function in the module that defines it,
;; because it is not internal.
; THIN: in function grev i32 (i32, i32): cannot use '__llvm_riscv_tt_grevi' as the intrinsic 'llvm.riscv.tt.grevi': argument 2 must be a constant

;--- lib.ll
target datalayout = "e-m:e-p:32:32-i64:64-n32-S128"
target triple = "riscv32-unknown-unknown-elf"

declare i32 @__llvm_riscv_tt_grevi(i32, i32)

define i32 @grev(i32 %x, i32 %control) alwaysinline "target-cpu"="tt-bh" {
  %r = call i32 @__llvm_riscv_tt_grevi(i32 %x, i32 %control)
  ret i32 %r
}

;--- main.ll
target datalayout = "e-m:e-p:32:32-i64:64-n32-S128"
target triple = "riscv32-unknown-unknown-elf"

declare i32 @grev(i32, i32)

define i32 @main(i32 %x) "target-cpu"="tt-bh" {
  %r = call i32 @grev(i32 %x, i32 5)
  ret i32 %r
}
