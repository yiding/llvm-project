# RUN: not llvm-mc %s -triple=riscv32 -mattr=+xttzbkb 2>&1 | FileCheck %s
# RUN: not llvm-mc %s -triple=riscv32 -mattr=+zbkb 2>&1 \
# RUN:     | FileCheck --check-prefix=CHECK-NOEXT %s

# CHECK: :[[@LINE+1]]:15: error: immediate must be an integer in the range [0, 31]
grevi a0, a1, 32
# CHECK: :[[@LINE+1]]:15: error: immediate must be an integer in the range [0, 31]
grevi a0, a1, -1

# These are part of Zbkb, but not implemented.
# CHECK: :[[@LINE+1]]:1: error: instruction requires the following: 'Zbkb' (Bitmanip instructions for Cryptography){{$}}
packh a0, a1, a2
# CHECK: :[[@LINE+1]]:1: error: instruction requires the following: 'Zbkb' (Bitmanip instructions for Cryptography){{$}}
zip a0, a1
# CHECK: :[[@LINE+1]]:1: error: instruction requires the following: 'Zbkb' (Bitmanip instructions for Cryptography){{$}}
unzip a0, a1

# CHECK-NOEXT: :[[@LINE+1]]:1: error: instruction requires the following: 'XTTZbkb' (Tenstorrent Subset of Zbkb and grevi)
grevi a0, a1, 1
