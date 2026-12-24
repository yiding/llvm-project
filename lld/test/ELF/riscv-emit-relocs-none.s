# REQUIRES: riscv
## Relocations that are dropped while scanning leave unused entries behind.
## They should have an offset in the section.
# RUN: llvm-mc -filetype=obj -triple=riscv32 -mattr=+relax %s -o %t.o
# RUN: ld.lld --emit-relocs -Ttext=0x10000 %t.o -o %t
# RUN: llvm-readobj -r %t | FileCheck %s

# CHECK:      Section {{.*}} .rela.text {
# CHECK-NEXT:   0x10004 R_RISCV_JAL f
# CHECK-NEXT:   0x10004 R_RISCV_RELAX
# CHECK-NEXT:   0x10004 R_RISCV_NONE
# CHECK-NEXT: }

.globl _start, f
_start:
  .reloc ., R_RISCV_NONE
  nop
  jal f
f:
  ret
