# RUN: not llvm-mc %s -triple=riscv32 -mattr=+xtttensixbh 2>&1 | FileCheck %s
# RUN: not llvm-mc %s -triple=riscv32 2>&1 \
# RUN:     | FileCheck --check-prefix=CHECK-NOEXT %s

# CHECK-NOEXT: :[[@LINE+3]]:1: error: '.ttinsn' requires a Tenstorrent Tensix extension, such as 'xtttensixbh'

# CHECK: :[[@LINE+1]]:9: error: value is not a Tensix instruction, as its top two bits are both set
.ttinsn 0xc0000000
# CHECK: :[[@LINE+1]]:9: error: value is not a Tensix instruction, as its top two bits are both set
.ttinsn -1
# CHECK: :[[@LINE+1]]:9: error: value does not fit into 32 bits
.ttinsn 0x100000000
# CHECK: :[[@LINE+1]]:9: error: expected absolute expression
.ttinsn foo
# CHECK: :[[@LINE+1]]:11: error: expected newline
.ttinsn 1 2
