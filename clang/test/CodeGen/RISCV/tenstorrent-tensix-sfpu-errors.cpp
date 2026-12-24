// RUN: not %clang -target riscv32-tt-elf -mcpu=tt-bh-tensix -O2 -g -S %s -o /dev/null 2>&1 | FileCheck %s
// RUN: not %clang -target riscv32-tt-elf -mcpu=tt-bh-tensix -O2 -S %s -o /dev/null 2>&1 | FileCheck %s
// RUN: not %clang -target riscv32-tt-elf -mcpu=tt-bh-tensix -O1 -S %s -o /dev/null 2>&1 | FileCheck %s
// RUN: not %clang -target riscv32-tt-elf -mcpu=tt-bh-tensix -O0 -S %s -o /dev/null 2>&1 | FileCheck %s --check-prefix=O0
// RUN: %clang -target riscv32-tt-elf -mcpu=tt-bh-tensix -O1 -S -DGOOD %s -o - | FileCheck %s --check-prefix=GOOD
// REQUIRES: riscv-registered-target

// The arguments of SFPU builtins are checked after inlining, because SFPI passes
// them through functions. An error still has to lead to the line of the user.

extern "C" {
__xtt_vector __builtin_rvtt_sfpreadlreg(unsigned) __attribute__((nothrow));
void __builtin_rvtt_sfpwritelreg(__xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpabs(__xtt_vector, unsigned) __attribute__((nothrow));
}

struct Vec {
  __xtt_vector V;
  static Vec get(unsigned Reg) { return {__builtin_rvtt_sfpreadlreg(Reg)}; }
  void put(unsigned Reg) const { __builtin_rvtt_sfpwritelreg(V, Reg); }
};

template <class T> static Vec abs(T V, unsigned Mode) {
  return {__builtin_rvtt_sfpabs(V.V, Mode)};
}

// GOOD-LABEL: _Z4goodv:
// GOOD: sfpabs L{{[0-9]}}, L{{[0-9]}}, 1
// GOOD: ret
void good() {
  int Mode = 0;
  for (int I = 0; I < 1; ++I)
    ++Mode;
  abs(Vec::get(0), Mode).put(1);
}

#ifndef GOOD
// CHECK: :[[#ABS:]]:11: error: argument 2 of '__builtin_rvtt_sfpabs' must be a constant, but its value is not known after inlining and optimization
// CHECK: :[[#@LINE+3]]:3: note: inlined by function 'runtime_mode
// O0-DAG: :11: error: SFPU code needs optimization, at least -O1: its values can only be kept in registers
void runtime_mode(unsigned Mode) {
  abs(Vec::get(0), Mode).put(1);
}

// CHECK: :[[#ABS]]:11: error: argument 2 of '__builtin_rvtt_sfpabs' is 7, which is not a valid modifier
// CHECK: :[[#@LINE+2]]:3: note: inlined by function 'bad_mode
void bad_mode() {
  abs(Vec::get(0), 7).put(1);
}

// CHECK: :[[#@LINE+4]]:3: error: argument 2 of '__builtin_rvtt_sfpwritelreg' is 9, which is not in the range [0, 7]
// CHECK-NOT: inlined by
// O0-DAG: :[[#@LINE+2]]:3: error: SFPU code needs optimization
void bad_register() {
  __builtin_rvtt_sfpwritelreg(Vec::get(0).V, 9);
}

// A value can't be passed to a function that isn't inlined.
// CHECK: :[[#@LINE+1]]:{{[0-9]+}}: error: SFPU values can't be loaded from or stored to memory, and must stay in registers
__attribute__((noinline)) Vec not_inline(Vec V) { return abs(V, 1); }
#endif
