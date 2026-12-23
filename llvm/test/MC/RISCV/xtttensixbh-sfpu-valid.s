# RUN: llvm-mc %s -triple=riscv32 -mattr=+xtttensixbh -show-encoding \
# RUN:     | FileCheck -check-prefixes=CHECK-ASM,CHECK-ASM-AND-OBJ %s
# RUN: llvm-mc -filetype=obj -triple=riscv32 -mattr=+xtttensixbh < %s \
# RUN:     | llvm-objdump --no-print-imm-hex --mattr=+xtttensixbh -M no-aliases -d - \
# RUN:     | FileCheck --check-prefixes=CHECK-OBJ,CHECK-ASM-AND-OBJ %s

# CHECK-ASM-AND-OBJ: sfpload L3, 8190, 4, 7
# CHECK-ASM: encoding: [0xf9,0xff,0xd3,0xc0]
sfpload L3, 8190, 4, 7

# CHECK-ASM-AND-OBJ: sfpload L15, 0, 0, 0
# CHECK-ASM: encoding: [0x01,0x00,0xc0,0xc3]
sfpload L15, 0, 0, 0

# CHECK-ASM-AND-OBJ: sfploadi L1, 65535, 2
# CHECK-ASM: encoding: [0xfd,0xff,0x4b,0xc4]
sfploadi L1, 65535, 2

# CHECK-ASM-AND-OBJ: sfpstore L11, 26, 4, 7
# CHECK-ASM: encoding: [0x69,0x80,0xd3,0xca]
sfpstore L11, 26, 4, 7

# CHECK-ASM-AND-OBJ: sfplut L4, 4
# CHECK-ASM: encoding: [0x01,0x00,0x10,0xcd]
sfplut L4, 4

# CHECK-ASM-AND-OBJ: sfpmuli L2, 16256, 0
# CHECK-ASM: encoding: [0x81,0x00,0xfe,0xd0]
sfpmuli L2, 16256, 0

# CHECK-ASM-AND-OBJ: sfpaddi L7, 48960, 1
# CHECK-ASM: encoding: [0xc5,0x01,0xfd,0xd6]
sfpaddi L7, 48960, 1

# CHECK-ASM-AND-OBJ: sfpdivp2 L1, L2, -2048, 1
# CHECK-ASM: encoding: [0x45,0x08,0x00,0xda]
sfpdivp2 L1, L2, -2048, 1

# CHECK-ASM-AND-OBJ: sfpexexp L3, L4, 10
# CHECK-ASM: encoding: [0xe9,0x10,0x00,0xdc]
sfpexexp L3, L4, 10

# CHECK-ASM-AND-OBJ: sfpexman L5, L6, 1
# CHECK-ASM: encoding: [0x45,0x19,0x00,0xe0]
sfpexman L5, L6, 1

# CHECK-ASM-AND-OBJ: sfpiadd L1, L2, 2047, 5
# CHECK-ASM: encoding: [0x55,0xc8,0xff,0xe5]
sfpiadd L1, L2, 2047, 5

# CHECK-ASM-AND-OBJ: sfpiadd L0, L9, 0, 6
# CHECK-ASM: encoding: [0x19,0x24,0x00,0xe4]
sfpiadd L0, L9, 0, 6

# CHECK-ASM-AND-OBJ: sfpshft L6, L7, -31, 1
# CHECK-ASM: encoding: [0x85,0x5d,0xf8,0xeb]
sfpshft L6, L7, -31, 1

# CHECK-ASM-AND-OBJ: sfpsetcc L3, 4095, 6
# CHECK-ASM: encoding: [0x19,0xcc,0xff,0xef]
sfpsetcc L3, 4095, 6

# CHECK-ASM-AND-OBJ: sfpmov L0, L12, 2
# CHECK-ASM: encoding: [0x09,0x30,0x00,0xf0]
sfpmov L0, L12, 2

# CHECK-ASM-AND-OBJ: sfpabs L1, L2, 1
# CHECK-ASM: encoding: [0x45,0x08,0x00,0xf4]
sfpabs L1, L2, 1

# CHECK-ASM-AND-OBJ: sfpand L1, L2, L3, 1
# CHECK-ASM: encoding: [0x45,0x8c,0x00,0xf8]
sfpand L1, L2, L3, 1

# CHECK-ASM-AND-OBJ: sfpor L4, L5, L6, 0
# CHECK-ASM: encoding: [0x01,0x59,0x01,0xfc]
sfpor L4, L5, L6, 0

# CHECK-ASM-AND-OBJ: sfpnot L7, L8
# CHECK-ASM: encoding: [0xc2,0x21,0x00,0x00]
sfpnot L7, L8

# CHECK-ASM-AND-OBJ: sfplz L1, L2, 4
# CHECK-ASM: encoding: [0x52,0x08,0x00,0x04]
sfplz L1, L2, 4

# CHECK-ASM-AND-OBJ: sfpsetexp L1, L2, 127, 1
# CHECK-ASM: encoding: [0x46,0xc8,0x1f,0x08]
sfpsetexp L1, L2, 127, 1

# CHECK-ASM-AND-OBJ: sfpsetman L3, L4, 4095, 1
# CHECK-ASM: encoding: [0xc6,0xd0,0xff,0x0f]
sfpsetman L3, L4, 4095, 1

# CHECK-ASM-AND-OBJ: sfpmad L1, L2, L3, L4, 3
# CHECK-ASM: encoding: [0x4e,0xd0,0x08,0x10]
sfpmad L1, L2, L3, L4, 3

# CHECK-ASM-AND-OBJ: sfpmad L5, L6, L7, L15, 12
# CHECK-ASM: encoding: [0x72,0xfd,0x19,0x10]
sfpmad L5, L6, L7, L15, 12

# CHECK-ASM-AND-OBJ: sfpadd L2, L3, L11, 2
# CHECK-ASM: encoding: [0x8a,0xec,0x28,0x14]
sfpadd L2, L3, L11, 2

# CHECK-ASM-AND-OBJ: sfpmul L1, L2, L3, 0
# CHECK-ASM: encoding: [0x42,0xe4,0x08,0x18]
sfpmul L1, L2, L3, 0

# CHECK-ASM-AND-OBJ: sfppushc 0
# CHECK-ASM: encoding: [0x02,0x00,0x00,0x1c]
sfppushc 0

# CHECK-ASM-AND-OBJ: sfppopc 13
# CHECK-ASM: encoding: [0x36,0x00,0x00,0x20]
sfppopc 13

# CHECK-ASM-AND-OBJ: sfpsetsgn L5, L6, 1, 1
# CHECK-ASM: encoding: [0x46,0x59,0x00,0x24]
sfpsetsgn L5, L6, 1, 1

# CHECK-ASM-AND-OBJ: sfpencc 3, 10
# CHECK-ASM: encoding: [0x2a,0xc0,0x00,0x28]
sfpencc 3, 10

# CHECK-ASM-AND-OBJ: sfpcompc
# CHECK-ASM: encoding: [0x02,0x00,0x00,0x2c]
sfpcompc

# CHECK-ASM-AND-OBJ: sfptransp
# CHECK-ASM: encoding: [0x02,0x00,0x00,0x30]
sfptransp

# CHECK-ASM-AND-OBJ: sfpxor L1, L14
# CHECK-ASM: encoding: [0x42,0x38,0x00,0x34]
sfpxor L1, L14

# CHECK-ASM-AND-OBJ: sfpstochrnd L1, L2, L3, 31, 13, 3
# CHECK-ASM: encoding: [0x76,0x8c,0xfc,0x39]
sfpstochrnd L1, L2, L3, 31, 13, 3

# CHECK-ASM-AND-OBJ: sfpnop
# CHECK-ASM: encoding: [0x02,0x00,0x00,0x3c]
sfpnop

# CHECK-ASM-AND-OBJ: sfpcast L2, L3, 1
# CHECK-ASM: encoding: [0x86,0x0c,0x00,0x40]
sfpcast L2, L3, 1

# CHECK-ASM-AND-OBJ: sfpconfig 15, 43690, 1
# CHECK-ASM: encoding: [0xc6,0xab,0xaa,0x46]
sfpconfig 15, 43690, 1

# CHECK-ASM-AND-OBJ: sfpswap L1, L2, 1
# CHECK-ASM: encoding: [0x46,0x08,0x00,0x48]
sfpswap L1, L2, 1

# CHECK-ASM-AND-OBJ: sfploadmacro 3, L6, 1023, 4, 7
# CHECK-ASM: encoding: [0xfe,0x8f,0x93,0x4f]
sfploadmacro 3, L6, 1023, 4, 7

# CHECK-ASM-AND-OBJ: sfploadmacro 0, L3, 0, 0, 0
# CHECK-ASM: encoding: [0x02,0x00,0xc0,0x4c]
sfploadmacro 0, L3, 0, 0, 0

# CHECK-ASM-AND-OBJ: sfpshft2 L1, L2, 4095, 5
# CHECK-ASM: encoding: [0x56,0xc8,0xff,0x53]
sfpshft2 L1, L2, 4095, 5

# CHECK-ASM-AND-OBJ: sfplutfp32 L6, 10
# CHECK-ASM: encoding: [0xaa,0x01,0x00,0x54]
sfplutfp32 L6, 10

# CHECK-ASM-AND-OBJ: sfple L1, L2, 15, 8
# CHECK-ASM: encoding: [0x62,0xc8,0x03,0x58]
sfple L1, L2, 15, 8

# CHECK-ASM-AND-OBJ: sfpgt L3, L4, 0, 1
# CHECK-ASM: encoding: [0xc6,0x10,0x00,0x5c]
sfpgt L3, L4, 0, 1

# CHECK-ASM-AND-OBJ: sfpmul24 L1, L2, L3, 1
# CHECK-ASM: encoding: [0x46,0xe4,0x08,0x60]
sfpmul24 L1, L2, L3, 1

# CHECK-ASM-AND-OBJ: sfparecip L1, L2, 2
# CHECK-ASM: encoding: [0x4a,0x08,0x00,0x64]
sfparecip L1, L2, 2

# Immediates can be written as signed or unsigned, whichever way they are printed.
# CHECK-ASM: sfpiadd L1, L2, 4095, 5
# CHECK-OBJ: sfpiadd L1, L2, -1, 5
sfpiadd L1, L2, 4095, 5
# CHECK-ASM: sfploadi L1, -1, 4
# CHECK-OBJ: sfploadi L1, 65535, 4
sfploadi L1, -1, 4
# CHECK-ASM-AND-OBJ: sfpsetexp L1, L2, 4095, 1
sfpsetexp L1, L2, 0xfff, 1

# The same instruction as a word.
# CHECK-ASM: .ttinsn 2214736163
# CHECK-OBJ: sfpmad L2, L2, L3, L1, 3
.ttinsn 0x84023123

# Words that can't be written with the operands of the instruction. These are
# sfpnop with an operand, sfpmul with a VC that isn't L9, sfpadd with a VA that
# isn't L10, and an opcode that isn't used.
# CHECK-ASM-AND-OBJ: .ttinsn 2399141889
.ttinsn 0x8f000001
# CHECK-ASM-AND-OBJ: .ttinsn 2248222736
.ttinsn 0x86012810
# CHECK-ASM-AND-OBJ: .ttinsn 2231445776
.ttinsn 0x85012910
# CHECK-ASM-AND-OBJ: .ttinsn 2583691264
.ttinsn 0x9a000000

# These names are only registers in SFPU instructions.
# CHECK-OBJ: jal zero, {{.*}} <L1>
# CHECK-ASM: j L1
L1:
j L1
