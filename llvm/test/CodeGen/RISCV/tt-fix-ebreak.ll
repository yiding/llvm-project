; RUN: llc -mtriple=riscv32 -mcpu=tt-bh -verify-machineinstrs < %s | FileCheck %s --check-prefixes=CHECK,FIX
; RUN: llc -mtriple=riscv32 -mcpu=tt-bh-tensix -verify-machineinstrs < %s | FileCheck %s --check-prefixes=CHECK,FIX
; RUN: llc -mtriple=riscv32 -mcpu=tt-bh -O0 -verify-machineinstrs < %s | FileCheck %s --check-prefixes=CHECK,FIX
; RUN: llc -mtriple=riscv32 -mcpu=tt-bh -global-isel -verify-machineinstrs < %s | FileCheck %s --check-prefixes=CHECK,FIX
; RUN: llc -mtriple=riscv32 -mattr=+tt-fix-ebreak -verify-machineinstrs < %s | FileCheck %s --check-prefixes=CHECK,FIX
; RUN: llc -mtriple=riscv32 -mcpu=tt-bh -mattr=-tt-fix-ebreak -verify-machineinstrs < %s | FileCheck %s --check-prefixes=CHECK,NOFIX
; RUN: llc -mtriple=riscv32 -mcpu=tt-bh -filetype=obj < %s | llvm-objdump -d --no-show-raw-insn - | FileCheck %s --check-prefix=OBJ

; A debugger can't resume a baby core safely if loads follow the ebreak.

define i32 @debugtrap(ptr %p) nounwind {
; CHECK-LABEL: debugtrap:
; CHECK:         ebreak
; FIX-COUNT-8:   nop
; CHECK-NOT:     nop
; CHECK:         lw a0, 0(a0)
; OBJ-LABEL: <debugtrap>:
; OBJ:         ebreak
; OBJ-COUNT-8: nop
; OBJ-NOT:     nop
; OBJ:         lw a0, 0x0(a0)
  call void @llvm.debugtrap()
  %v = load i32, ptr %p
  ret i32 %v
}

; Nothing resumes after a trap.
define void @trap() nounwind {
; CHECK-LABEL: trap:
; CHECK:         {{ebreak|unimp}}
; CHECK-NOT:     nop
; CHECK:         .size trap
  call void @llvm.trap()
  unreachable
}

define i32 @asm(ptr %p) nounwind {
; CHECK-LABEL: asm:
; CHECK:         #APP
; CHECK-NEXT:    ebreak
; FIX-COUNT-8:   nop
; CHECK-NOT:     nop
; CHECK:         #NO_APP
; CHECK:         lw a0, 0(a0)
; OBJ-LABEL: <asm>:
; OBJ:         ebreak
; OBJ-COUNT-8: nop
; OBJ-NOT:     nop
; OBJ:         lw a0, 0x0(a0)
  call void asm sideeffect "ebreak", ""()
  %v = load i32, ptr %p
  ret i32 %v
}

define i32 @asm_last(ptr %p) nounwind {
; CHECK-LABEL: asm_last:
; CHECK:         ebreak
; FIX-COUNT-8:   nop
; CHECK-NOT:     nop
; CHECK:         lw a0, 0(a0)
  call void asm sideeffect "li a1, 1; ebreak # stop here\0A\09", "~{x11}"()
  %v = load i32, ptr %p
  ret i32 %v
}

; What follows is the user's choice.
define i32 @asm_not_last(ptr %p) nounwind {
; CHECK-LABEL: asm_not_last:
; CHECK:         #NO_APP
; CHECK-NOT:     nop
; CHECK:         lw a0, 0(a0)
  call void asm sideeffect "ebreak\0Ali a1, 1", "~{x11}"()
  %v = load i32, ptr %p
  ret i32 %v
}

define i32 @asm_comment(ptr %p) nounwind {
; CHECK-LABEL: asm_comment:
; CHECK:         #NO_APP
; CHECK-NOT:     nop
; CHECK:         lw a0, 0(a0)
  call void asm sideeffect "li a1, 1 # ebreak", "~{x11}"()
  %v = load i32, ptr %p
  ret i32 %v
}

; The nops count for the range of branches: 116 times 36 bytes are more than the
; 4 KiB that a conditional branch can reach, 116 times 4 bytes are not.
define void @relax(i32 %a) nounwind {
; FIX-LABEL: relax:
; FIX:         {{beqz|bnez}} a0, .LBB
; FIX:         {{j|jump}} .LBB
; FIX:         ebreak
; NOFIX-LABEL: relax:
; NOFIX:         beqz a0, .LBB
; NOFIX-NOT:     {{j|jump}} .LBB
; NOFIX:         ebreak
  %c = icmp eq i32 %a, 0
  br i1 %c, label %end, label %body
body:
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  call void @llvm.debugtrap()
  call void asm sideeffect "ebreak", ""()
  br label %end
end:
  ret void
}
