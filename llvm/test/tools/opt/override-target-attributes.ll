; REQUIRES: riscv-registered-target
; RUN: opt -S -mcpu=tt-bh < %s | FileCheck %s --check-prefix=DEFAULT
; RUN: opt -S -mcpu=tt-bh -override-target-attributes < %s | FileCheck %s --check-prefix=CPU
; RUN: opt -S -mcpu=tt-bh -mattr=+relax -mtune=generic-rv32 -override-target-attributes < %s \
; RUN:   | FileCheck %s --check-prefix=ALL
; RUN: not opt -S -mattr=+relax -override-target-attributes < %s 2>&1 | FileCheck %s --check-prefix=ERROR

; ERROR: -override-target-attributes requires -mcpu

target triple = "riscv32-unknown-elf"

; DEFAULT-DAG: attributes #0 = { noinline "keep"="1" "target-cpu"="generic-rv32" "target-features"="+m,+zbs" "tune-cpu"="rocket" }
; DEFAULT-DAG: attributes #1 = { "target-cpu"="tt-bh" }

; CPU-DAG: attributes #0 = { noinline "keep"="1" "target-cpu"="tt-bh" }
; CPU-DAG: attributes #1 = { "target-cpu"="tt-bh" }

; ALL-DAG: attributes #0 = { noinline "keep"="1" "target-cpu"="tt-bh" "target-features"="+relax" "tune-cpu"="generic-rv32" }
; ALL-DAG: attributes #1 = { "target-cpu"="tt-bh" "target-features"="+relax" "tune-cpu"="generic-rv32" }

define void @f() #0 {
  ret void
}

define void @g() {
  ret void
}

attributes #0 = { noinline "keep"="1" "target-cpu"="generic-rv32" "target-features"="+m,+zbs" "tune-cpu"="rocket" }
