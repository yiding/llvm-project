; RUN: llc -mtriple=riscv32 -mcpu=tt-bh-tensix < %s | FileCheck %s
; RUN: llc -mtriple=riscv32 -mcpu=tt-bh-tensix -filetype=obj < %s \
; RUN:   | llvm-objdump --no-print-imm-hex --mcpu=tt-bh-tensix -d - | FileCheck %s --check-prefix=OBJ
; RUN: not llc -mtriple=riscv32 -mcpu=tt-bh -filetype=obj < %s 2>&1 \
; RUN:   | FileCheck %s --check-prefix=NOEXT

; NOEXT: error: '.ttinsn' requires a Tenstorrent Tensix extension

; Kernels push Tensix instructions through inline assembly, where constants with
; the top bit set are negative.
define void @push() nounwind {
; CHECK-LABEL: push:
; CHECK: .ttinsn 67108947
; CHECK: .ttinsn 2382364672
; CHECK: ret
; OBJ: 1000014c .ttinsn 67108947
; OBJ: 38000002 sfpstochrnd L0, L0, L0, 0, 0, 0
; OBJ: ret
  call void asm sideeffect ".ttinsn $0", "i"(i32 67108947)
  call void asm sideeffect ".ttinsn $0", "i"(i32 -1912602624)
  ret void
}
