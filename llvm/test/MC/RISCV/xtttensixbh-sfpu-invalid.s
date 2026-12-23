# RUN: not llvm-mc -triple=riscv32 -mattr=+xtttensixbh %s 2>&1 | FileCheck %s
# RUN: not llvm-mc -triple=riscv32 %s 2>&1 | FileCheck %s --check-prefix=NOEXT

# NOEXT: :[[#@LINE+1]]:1: error: instruction requires the following: 'XTTTensixBH' (Tenstorrent Blackhole Tensix Instructions){{$}}
sfpnop

# CHECK: :[[#@LINE+1]]:9: error: register must be an SFPU register, L0 to L15
sfpmov  L16, L0, 0
# CHECK: :[[#@LINE+1]]:8: error: register must be an SFPU register, L0 to L15
sfpmov a0, L0, 0
# CHECK: :[[#@LINE+1]]:16: error: immediate must be an integer in the range [-8, 15]
sfpmov L0, L1, 16
# CHECK: :[[#@LINE+1]]:17: error: immediate must be an integer in the range [-2048, 4095]
sfpiadd L0, L1, 4096, 1
# CHECK: :[[#@LINE+1]]:13: error: immediate must be an integer in the range [-4096, 8191]
sfpload L0, 8192, 0, 0
# CHECK: :[[#@LINE+1]]:19: error: immediate must be an integer in the range [-4, 7]
sfpload L0, 0, 0, 8
# CHECK: :[[#@LINE+1]]:14: error: immediate must be an integer in the range [-32768, 65535]
sfploadi L0, 65536, 0
# CHECK: :[[#@LINE+1]]:12: error: register must be an SFPU register, L0 to L15
sfpmad L0, 1, L2, L3, 0
# CHECK: :[[#@LINE+1]]:22: error: too few operands for instruction
sfpmad L0, L1, L2, L3
# CHECK: :[[#@LINE+1]]:8: error: unexpected extra operand for instruction
sfpnop L0
# CHECK: :[[#@LINE+1]]:17: error: register must be an SFPU register, L0 to L7
sfploadmacro 0, L8, 0, 0, 0
# CHECK: :[[#@LINE+1]]:21: error: address must be odd for L4 to L7 and even for L0 to L3
sfploadmacro 0, L4, 0, 0, 0
# CHECK: :[[#@LINE+1]]:8: error: register must be an SFPU register, L0 to L15
sfpmov l0, L1, 0
