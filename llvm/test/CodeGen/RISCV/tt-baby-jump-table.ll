; RUN: llc -mtriple=riscv32 -mcpu=tt-bh -verify-machineinstrs < %s | FileCheck %s
; RUN: llc -mtriple=riscv32 -mcpu=tt-bh -global-isel -verify-machineinstrs < %s | FileCheck %s
; RUN: llc -mtriple=riscv32 -mattr=+m < %s | FileCheck --check-prefix=GENERIC %s

; The code can be moved without its data, so the table has no addresses in it, and
; no distances between the code and the table.
define void @f(i32 %x, ptr %p) {
; CHECK-LABEL: f:
; CHECK:         lui [[HI:a[0-9]+]], %hi(.LJTI0_0)
; CHECK:         lw [[OFFSET:a[0-9]+]], {{.*}}({{a[0-9]+}})
; CHECK:         addi [[BASE:a[0-9]+]], {{a[0-9]+}}, %lo(f)
; CHECK:         add [[TARGET:a[0-9]+]], {{.*}}
; CHECK:         jr [[TARGET]]
; CHECK:       .LJTI0_0:
; CHECK-NEXT:    .word .LBB0_{{[0-9]+}}-f
; CHECK-NEXT:    .word .LBB0_{{[0-9]+}}-f
; CHECK-NOT:     .LJTI0_0{{$}}
; GENERIC:     .LJTI0_0:
; GENERIC-NEXT:  .word .LBB0_{{[0-9]+}}{{$}}
entry:
  switch i32 %x, label %exit [
    i32 0, label %a
    i32 1, label %b
    i32 2, label %c
    i32 3, label %d
    i32 4, label %e
  ]
a:
  store volatile i32 5, ptr %p
  br label %exit
b:
  store volatile i32 7, ptr %p
  br label %exit
c:
  store volatile i32 1, ptr %p
  br label %exit
d:
  store volatile i32 9, ptr %p
  br label %exit
e:
  store volatile i32 2, ptr %p
  br label %exit
exit:
  ret void
}
