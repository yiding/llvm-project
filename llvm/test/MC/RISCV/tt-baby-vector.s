# RUN: llvm-mc -triple=riscv32 -mcpu=tt-bh-vector -show-encoding --defsym OK=1 %s \
# RUN:   | FileCheck %s --check-prefix=OK
# RUN: not llvm-mc -triple=riscv32 -mcpu=tt-bh-vector %s 2>&1 \
# RUN:   | FileCheck %s --check-prefix=ERR --implicit-check-not=error:
# RUN: not llvm-mc -triple=riscv32 -mcpu=tt-bh %s 2>&1 \
# RUN:   | FileCheck %s --check-prefix=NOV
# RUN: llvm-mc -triple=riscv32 -mattr=+zve32f -show-encoding %s 2>&1 \
# RUN:   | FileCheck %s --check-prefix=OTHER

# OK: vfmacc.vv v8, v9, v10
# NOV: :[[@LINE+1]]:1: error: instruction requires
vfmacc.vv v8, v9, v10
# OK: vmul.vv v8, v9, v10
vmul.vv v8, v9, v10

.ifndef OK
# ERR: :[[@LINE+2]]:1: error: instruction requires
# OTHER: vdiv.vv v8, v9, v10
vdiv.vv v8, v9, v10
# ERR: :[[@LINE+1]]:1: error: instruction requires
vdivu.vx v8, v9, a0
# ERR: :[[@LINE+1]]:1: error: instruction requires
vrem.vv v8, v9, v10
# ERR: :[[@LINE+1]]:1: error: instruction requires
vremu.vv v8, v9, v10
# ERR: :[[@LINE+2]]:1: error: instruction requires
# OTHER: vfdiv.vv v8, v9, v10
vfdiv.vv v8, v9, v10
# ERR: :[[@LINE+1]]:1: error: instruction requires
vfrdiv.vf v8, v9, fa0
# ERR: :[[@LINE+1]]:1: error: instruction requires
vfsqrt.v v8, v9
# ERR: :[[@LINE+1]]:1: error: instruction requires
vfrsqrt7.v v8, v9
# ERR: :[[@LINE+1]]:1: error: instruction requires
vfrec7.v v8, v9
.endif
