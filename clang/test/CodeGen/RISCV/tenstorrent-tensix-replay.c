// REQUIRES: riscv-registered-target
// RUN: %clang_cc1 -triple riscv32 -target-feature +xtttensixbh -emit-llvm -o - %s \
// RUN:   | FileCheck %s --check-prefix=DEFAULT
// RUN: %clang_cc1 -triple riscv32 -target-feature +xtttensixbh -mtt-tensix-replay-buffer-size=0 \
// RUN:   -emit-llvm -o - %s | FileCheck %s --check-prefix=OFF
// RUN: %clang_cc1 -triple riscv32 -target-feature +xtttensixbh -mtt-tensix-replay-buffer-size=32 \
// RUN:   -emit-llvm -o - %s | FileCheck %s --check-prefix=ALL

// How much of the replay buffer the compiler can use is an attribute, so that
// it isn't lost with LTO.

// DEFAULT-NOT: tt-tensix-replay-buffer-size
// OFF: "tt-tensix-replay-buffer-size"="0"
// ALL: "tt-tensix-replay-buffer-size"="32"
void __builtin_rvtt_ttinsn(volatile unsigned long *, unsigned, unsigned, unsigned, unsigned) __attribute__((nothrow));

void f(void) {}

// RUN: %clang_cc1 -triple riscv32 -target-feature +xtttensixbh -O2 -S -o - %s \
// RUN:   | FileCheck %s --check-prefix=ASM
// RUN: %clang_cc1 -triple riscv32 -target-feature +xtttensixbh -mtt-tensix-replay-buffer-size=0 \
// RUN:   -O2 -S -o - %s | FileCheck %s --check-prefix=ASM-OFF

// ASM-LABEL: sfpu:
// ASM: .ttinsn 67108915
// ASM-COUNT-3: .ttinsn 22
// ASM-NEXT: .ttinsn 67108912
// ASM-NEXT: .ttinsn 67108912
// ASM-NOT: .ttinsn
// ASM-OFF-LABEL: sfpu:
// ASM-OFF-NOT: .ttinsn 67
void sfpu(void) {
#pragma clang loop unroll(full)
  for (int i = 0; i < 3; ++i) {
    __builtin_rvtt_ttinsn(0, 0x84000120, 0, 0, 0);
    __builtin_rvtt_ttinsn(0, 0x84001120, 0, 0, 0);
    __builtin_rvtt_ttinsn(0, 0x84002120, 0, 0, 0);
  }
}
