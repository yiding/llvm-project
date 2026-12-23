# RUN: llvm-mc %s -triple=riscv32 -mattr=+xtttensixbh -show-encoding \
# RUN:     | FileCheck -check-prefixes=CHECK-ASM,CHECK-ASM-AND-OBJ %s
# RUN: llvm-mc -filetype=obj -triple=riscv32 -mattr=+xtttensixbh < %s \
# RUN:     | llvm-objdump --no-print-imm-hex --mattr=+xtttensixbh -M no-aliases -d - \
# RUN:     | FileCheck --check-prefixes=CHECK-OBJ,CHECK-ASM-AND-OBJ %s

# The encoding is the value rotated left by two bits, so cover each possible
# value of the two bits which end up at the bottom.

# CHECK-ASM-AND-OBJ: .ttinsn 67108947
# CHECK-ASM: encoding: [0x4c,0x01,0x00,0x10]
.ttinsn 0x04000053

# This one is disassembled by its name.
# CHECK-ASM: .ttinsn 1879105536
# CHECK-OBJ: sfpload L0, 0, 0, 7
# CHECK-ASM: encoding: [0x01,0x80,0x03,0xc0]
.ttinsn 0x7000e000

# CHECK-ASM-AND-OBJ: .ttinsn 2147483649
# CHECK-ASM: encoding: [0x06,0x00,0x00,0x00]
.ttinsn 0x80000001

# Inline assembly passes constants with the top bit set as negative values.
# CHECK-ASM-AND-OBJ: .ttinsn 3221225471
# CHECK-ASM: encoding: [0xfe,0xff,0xff,0xff]
.ttinsn -1073741825

# Decoding stays in sync with the RISC-V instructions in between.
# CHECK-ASM-AND-OBJ: addi a0, a0, 1
addi a0, a0, 1

# CHECK-ASM-AND-OBJ: .ttinsn 0
# CHECK-ASM: encoding: [0x00,0x00,0x00,0x00]
.ttinsn 1 - 1
