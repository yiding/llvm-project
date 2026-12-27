// REQUIRES: riscv-registered-target
// RUN: %clang_cc1 -triple riscv32 -target-cpu tt-bh -target-feature +32bit -emit-llvm -o - %s \
// RUN:   | FileCheck %s --check-prefix=DEFAULT
// RUN: %clang_cc1 -triple riscv32 -target-cpu tt-bh -target-feature +32bit -mno-tt-local-variables \
// RUN:   -emit-llvm -o - %s | FileCheck %s --check-prefix=OFF
// RUN: %clang_cc1 -triple riscv32 -target-cpu tt-bh -target-feature +32bit -O2 -emit-llvm -o - %s \
// RUN:   | FileCheck %s --check-prefixes=OPT,OPT-DEFAULT
// RUN: %clang_cc1 -triple riscv32 -target-cpu tt-bh -target-feature +32bit -O2 -mno-tt-local-variables \
// RUN:   -emit-llvm -o - %s | FileCheck %s --check-prefixes=OPT,OPT-OFF
// RUN: %clang_cc1 -triple riscv32 -target-cpu sifive-e31 -target-feature +32bit -O2 \
// RUN:   -emit-llvm -o - %s | FileCheck %s --check-prefixes=OPT,OPT-OFF

// Whether registers can overlap with variables is an attribute, so that it isn't
// lost with LTO.

// DEFAULT-NOT: tt-local-variables
// OFF: "no-tt-local-variables"="true"

extern unsigned state;

// OPT-LABEL: @again(
// OPT: load i32, ptr @state
// OPT: store volatile i32 1, ptr inttoptr
// OPT-DEFAULT-NOT: load
// OPT-OFF: load i32, ptr @state
// OPT: ret i32
unsigned again(void) {
  unsigned a = state;
  *(volatile unsigned *)0xFFE80034 = 1;
  return a + state;
}

// Names of addresses have no size.
// OPT-LABEL: @buffer(
// OPT: load i32, ptr @__instrn_buffer
// OPT: store volatile i32 1, ptr inttoptr
// OPT: load i32, ptr @__instrn_buffer
extern unsigned __instrn_buffer[];
unsigned buffer(void) {
  unsigned a = __instrn_buffer[0];
  *(volatile unsigned *)0xFFE40000 = 1;
  return a + __instrn_buffer[0];
}
