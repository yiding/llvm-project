# RUN: llvm-mc %s -triple=riscv32 -mattr=+xttzbkb -M no-aliases -show-encoding \
# RUN:     | FileCheck -check-prefixes=CHECK-ASM,CHECK-ASM-AND-OBJ %s
# RUN: llvm-mc -filetype=obj -triple=riscv32 -mattr=+xttzbkb < %s \
# RUN:     | llvm-objdump --no-print-imm-hex --mattr=+xttzbkb -M no-aliases -d -r - \
# RUN:     | FileCheck --check-prefix=CHECK-ASM-AND-OBJ %s
# RUN: llvm-mc -filetype=obj -triple=riscv32 -mattr=+xttzbkb,+zbb < %s \
# RUN:     | llvm-objdump --no-print-imm-hex --mattr=+xttzbkb,+zbb -d -r - \
# RUN:     | FileCheck --check-prefix=CHECK-ZBB %s

# CHECK-ASM-AND-OBJ: pack a0, a1, a2
# CHECK-ASM: encoding: [0x33,0xc5,0xc5,0x08]
pack a0, a1, a2

# CHECK-ASM-AND-OBJ: brev8 a0, a1
# CHECK-ASM: encoding: [0x13,0xd5,0x75,0x68]
brev8 a0, a1

# CHECK-ASM-AND-OBJ: grevi a0, a1, 0
# CHECK-ASM: encoding: [0x13,0xd5,0x05,0x68]
grevi a0, a1, 0

# CHECK-ASM-AND-OBJ: grevi a0, a1, 31
# CHECK-ASM: encoding: [0x13,0xd5,0xf5,0x69]
grevi a0, a1, 31

# grevi by 24 is rev8, but only disassembles as such if that is available.
# CHECK-ASM-AND-OBJ: grevi a0, a1, 24
# CHECK-ASM: encoding: [0x13,0xd5,0x85,0x69]
# CHECK-ZBB: rev8 a0, a1
grevi a0, a1, 24
