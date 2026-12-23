// RUN: %clang --target=riscv32-unknown-elf -march=rv32i -E -dM %s -o - \
// RUN:   | FileCheck --check-prefix=NONE %s
// NONE-NOT: __riscv_xtt

// RUN: %clang --target=riscv32-unknown-elf -mcpu=tt-bh -E -dM %s -o - \
// RUN:   | FileCheck --check-prefix=BH --implicit-check-not=__riscv_xtt %s
// BH: #define __riscv_xttzbkb 1000000{{$}}

// RUN: %clang --target=riscv32-unknown-elf -mcpu=tt-bh-tensix -E -dM %s -o - \
// RUN:   | FileCheck --check-prefix=BH-TENSIX --implicit-check-not=__riscv_xtt %s
// BH-TENSIX: #define __riscv_xtttensixbh 1000000{{$}}
// BH-TENSIX: #define __riscv_xttzbkb 1000000{{$}}
