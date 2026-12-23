; RUN: not llc -filetype=null < %s 2>&1 | FileCheck %s

; An intrinsic has no address.

target triple = "riscv32-unknown-unknown-elf"

declare i32 @__llvm_riscv_tt_grevi(i32, i32)
declare void @__llvm_riscv_tt_push(i32)

; CHECK: in function address ptr (): cannot use '__llvm_riscv_tt_grevi' as the intrinsic 'llvm.riscv.tt.grevi': it can only be called directly
define ptr @address() {
  ret ptr @__llvm_riscv_tt_grevi
}

; CHECK: cannot use '__llvm_riscv_tt_push' as the intrinsic 'llvm.riscv.tt.push': it can only be called directly
@table = global ptr @__llvm_riscv_tt_push
