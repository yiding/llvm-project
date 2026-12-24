// The integer types of Tenstorrent's GCC, which its libraries are built with.
// Other riscv32 CPUs are not affected.

// RUN: %clang_cc1 -E -dM -triple riscv32-unknown-elf -target-cpu tt-bh %s \
// RUN:   | FileCheck %s --check-prefixes=CHECK,TT
// RUN: %clang_cc1 -E -dM -triple riscv32-unknown-elf -target-cpu tt-bh-tensix \
// RUN:   %s | FileCheck %s --check-prefixes=CHECK,TT
// RUN: %clang_cc1 -E -dM -triple riscv32-unknown-elf -target-cpu \
// RUN:   tt-bh-vector-tensix %s | FileCheck %s --check-prefixes=CHECK,TT
// RUN: %clang_cc1 -E -dM -triple riscv32-unknown-elf %s \
// RUN:   | FileCheck %s --check-prefixes=CHECK,OTHER

// TT-DAG: #define __INT32_TYPE__ long int
// TT-DAG: #define __INT32_C(c) c##L
// TT-DAG: #define __INT32_MAX__ 2147483647L
// TT-DAG: #define __INT32_FMTd__ "ld"
// TT-DAG: #define __UINT32_TYPE__ long unsigned int
// TT-DAG: #define __UINT32_C(c) c##UL
// TT-DAG: #define __UINT32_MAX__ 4294967295UL
// TT-DAG: #define __INT_LEAST32_TYPE__ long int
// TT-DAG: #define __UINT_LEAST32_TYPE__ long unsigned int
// TT-DAG: #define __INT_FAST8_TYPE__ int
// TT-DAG: #define __INT_FAST16_TYPE__ int
// TT-DAG: #define __UINT_FAST16_TYPE__ unsigned int
// TT-DAG: #define __INT_FAST32_TYPE__ int
// TT-DAG: #define __UINT_FAST32_TYPE__ unsigned int
// TT-DAG: #define __CHAR32_TYPE__ long unsigned int

// OTHER-DAG: #define __INT32_TYPE__ int
// OTHER-DAG: #define __INT32_C(c) c{{$}}
// OTHER-DAG: #define __INT32_MAX__ 2147483647{{$}}
// OTHER-DAG: #define __UINT32_TYPE__ unsigned int
// OTHER-DAG: #define __INT_LEAST32_TYPE__ int
// OTHER-DAG: #define __INT_FAST8_TYPE__ signed char
// OTHER-DAG: #define __INT_FAST16_TYPE__ short
// OTHER-DAG: #define __INT_FAST32_TYPE__ int
// OTHER-DAG: #define __CHAR32_TYPE__ unsigned int

// CHECK-DAG: #define __INT8_TYPE__ signed char
// CHECK-DAG: #define __INT16_TYPE__ short
// CHECK-DAG: #define __INT64_TYPE__ long long int
// CHECK-DAG: #define __INTPTR_TYPE__ int
// CHECK-DAG: #define __SIZE_TYPE__ unsigned int
// CHECK-DAG: #define __PTRDIFF_TYPE__ int
// CHECK-DAG: #define __INTMAX_TYPE__ long long int
// CHECK-DAG: #define __INT_FAST64_TYPE__ long long int
