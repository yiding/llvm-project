// REQUIRES: riscv-registered-target
// RUN: %clang --target=riscv32 -mcpu=tt-bh-tensix --print-enabled-extensions | FileCheck %s

// CHECK: Extensions enabled for the given RISC-V target
// CHECK-EMPTY:
// CHECK-NEXT:     Name                 Version   Description
// CHECK-NEXT:     i                    2.1       'I' (Base Integer Instruction Set)
// CHECK-NEXT:     m                    2.0       'M' (Integer Multiplication and Division)
// CHECK-NEXT:     zicsr                2.0       'Zicsr' (CSRs)
// CHECK-NEXT:     zihintpause          2.0       'Zihintpause' (Pause Hint)
// CHECK-NEXT:     zmmul                1.0       'Zmmul' (Integer Multiplication)
// CHECK-NEXT:     zaamo                1.0       'Zaamo' (Atomic Memory Operations)
// CHECK-NEXT:     zba                  1.0       'Zba' (Address Generation Instructions)
// CHECK-NEXT:     zbb                  1.0       'Zbb' (Basic Bit-Manipulation)
// CHECK-NEXT:     xtttensixbh          1.0       'XTTTensixBH' (Tenstorrent Blackhole Tensix Instructions)
// CHECK-NEXT:     xttzbkb              1.0       'XTTZbkb' (Tenstorrent Subset of Zbkb and grevi)
// CHECK-EMPTY:
// CHECK-NEXT: Experimental extensions
// CHECK-EMPTY:
// CHECK-NEXT: ISA String: rv32i2p1_m2p0_zicsr2p0_zihintpause2p0_zmmul1p0_zaamo1p0_zba1p0_zbb1p0_xtttensixbh1p0_xttzbkb1p0
