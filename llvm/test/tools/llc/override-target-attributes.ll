; REQUIRES: riscv-registered-target

;; By default, function attributes take precedence over -mcpu.
; RUN: llc -mtriple=riscv32 -mcpu=tt-bh < %s | FileCheck %s --check-prefix=DEFAULT
; RUN: llc -mtriple=riscv32 -mcpu=tt-bh -override-target-attributes < %s \
; RUN:   | FileCheck %s --check-prefix=OVERRIDE
; RUN: llc -mtriple=riscv32 -mcpu=tt-bh -mattr=-zbb -override-target-attributes < %s \
; RUN:   | FileCheck %s --check-prefix=MATTR
; RUN: not llc -mtriple=riscv32 -override-target-attributes < %s 2>&1 \
; RUN:   | FileCheck %s --check-prefix=ERROR

; ERROR: -override-target-attributes requires -mcpu

define i32 @f(i32 %a, i32 %b) #0 {
; DEFAULT-LABEL: f:
; DEFAULT: not a1, a1
; DEFAULT-NEXT: and a0, a0, a1
; OVERRIDE-LABEL: f:
; OVERRIDE: andn a0, a0, a1
; MATTR-LABEL: f:
; MATTR: not a1, a1
; MATTR-NEXT: and a0, a0, a1
  %n = xor i32 %b, -1
  %r = and i32 %a, %n
  ret i32 %r
}

attributes #0 = { nounwind "target-cpu"="generic-rv32" "target-features"="+m,-zbb" }
