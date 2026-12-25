// RUN: not %clang_cc1 -triple riscv32 -target-feature +xtttensixbh -O2 -debug-info-kind=line-directives-only -S %s -o /dev/null 2>&1 \
// RUN:   | FileCheck %s --implicit-check-not=error:
// RUN: not %clang_cc1 -triple riscv32 -target-feature +xtttensixbh -O0 -S %s -o /dev/null 2>&1 \
// RUN:   | FileCheck %s --check-prefix=O0 --implicit-check-not=error:

// Without an instruction buffer, as in tt-metal's TTI_* macros, a word has to be
// a constant after optimization.

extern volatile unsigned long buf[];

static inline __attribute__((always_inline)) void skip(unsigned n) {
  __builtin_rvtt_ttinsn(0, 0x38000000 | n << 14, 0, 0, 0);
}

// CHECK: tenstorrent-tensix-errors.c:[[#@LINE+4]]:3: error: this instruction word has to be a constant, but is still computed at run time after optimization
// O0: tenstorrent-tensix-errors.c:[[#@LINE+3]]:3: error: this instruction word has to be a constant, but is computed at run time because the code is compiled without optimization
void word(unsigned x) {
  __builtin_rvtt_ttinsn(0, 0x45000001, 0, 0, 0);
  __builtin_rvtt_ttinsn(0, x, 0, 0, 0);
  __builtin_rvtt_ttinsn(buf, x, 0, 0, 0);
}

// CHECK: tenstorrent-tensix-errors.c:[[#@LINE-11]]:3: error: this instruction word has to be a constant, {{.*}} (inlined at {{.*}}tenstorrent-tensix-errors.c:[[#@LINE+5]])
// O0: tenstorrent-tensix-errors.c:[[#@LINE-12]]:3: error: this instruction word has to be a constant
// O0: tenstorrent-tensix-errors.c:[[#@LINE-13]]:3: error: this instruction word has to be a constant
void inlined(unsigned x) {
  skip(2);
  skip(x);
}
