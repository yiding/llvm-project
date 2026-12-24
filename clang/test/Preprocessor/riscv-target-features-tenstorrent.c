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

// The cores have no fdiv and fsqrt, and floating-point registers don't change
// the calling convention.
// RUN: %clang --target=riscv32-unknown-elf -mcpu=tt-bh -march=rv32imf -E -dM %s \
// RUN:   -o - | FileCheck --check-prefix=FLOAT \
// RUN:   --implicit-check-not=__riscv_fdiv --implicit-check-not=__riscv_fsqrt \
// RUN:   --implicit-check-not=__riscv_float_abi_single %s
// RUN: %clang_cc1 -triple riscv32 -target-cpu tt-bh -target-feature +f -E -dM \
// RUN:   %s -o - | FileCheck --check-prefix=FLOAT \
// RUN:   --implicit-check-not=__riscv_fdiv --implicit-check-not=__riscv_fsqrt \
// RUN:   --implicit-check-not=__riscv_float_abi_single %s
// FLOAT-DAG: #define __riscv_flen 32
// FLOAT-DAG: #define __riscv_float_abi_soft 1
