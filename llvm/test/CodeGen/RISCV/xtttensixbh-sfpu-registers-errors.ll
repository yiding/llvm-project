; RUN: not llc -mtriple=riscv32 -mattr=+xtttensixbh -filetype=null < %s 2>&1 \
; RUN:   | FileCheck %s --implicit-check-not=error:

; Uses of named registers that contradict each other.

; L0 is reserved for a value, but the assembly says that it destroys it.
; CHECK: error: {{.*}}the value of L0 can't stay in this register, because it is also needed for another value in function 'clobber'
define void @clobber() {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load(i32 4, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.writelreg(<32 x i32> %a, i32 0)
  call void asm sideeffect "", "~{L0}"()
  %b = call <32 x i32> @llvm.riscv.tt.sfp.readlreg(i32 0)
  call void @llvm.riscv.tt.sfp.store(<32 x i32> %b, i32 4, i32 7, i32 0)
  ret void
}

; There is no register left for another value.
; CHECK: error: {{.*}}too many SFPU values live here (9, at most 8) in function 'all_reserved'
define void @all_reserved() {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load(i32 4, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.writelreg(<32 x i32> %a, i32 0)
  call void @llvm.riscv.tt.sfp.writelreg(<32 x i32> %a, i32 1)
  call void @llvm.riscv.tt.sfp.writelreg(<32 x i32> %a, i32 2)
  call void @llvm.riscv.tt.sfp.writelreg(<32 x i32> %a, i32 3)
  call void @llvm.riscv.tt.sfp.writelreg(<32 x i32> %a, i32 4)
  call void @llvm.riscv.tt.sfp.writelreg(<32 x i32> %a, i32 5)
  call void @llvm.riscv.tt.sfp.writelreg(<32 x i32> %a, i32 6)
  call void @llvm.riscv.tt.sfp.writelreg(<32 x i32> %a, i32 7)
  call void @llvm.riscv.tt.push(i32 1157627905)
  %b = call <32 x i32> @llvm.riscv.tt.sfp.load(i32 4, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.store(<32 x i32> %b, i32 4, i32 7, i32 0)
  ret void
}
