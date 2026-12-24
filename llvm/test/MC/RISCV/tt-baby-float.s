# RUN: llvm-mc -triple=riscv32 -mcpu=tt-bh -mattr=+zfh -show-encoding --defsym OK=1 %s \
# RUN:   | FileCheck %s --check-prefix=OK
# RUN: not llvm-mc -triple=riscv32 -mcpu=tt-bh -mattr=+zfh %s 2>&1 \
# RUN:   | FileCheck %s --check-prefix=ERR --implicit-check-not=error:
# RUN: llvm-mc -triple=riscv32 -mattr=+zfh -show-encoding %s 2>&1 \
# RUN:   | FileCheck %s --check-prefix=OTHER

# OK: fmadd.s fa0, fa1, fa2, fa3
fmadd.s fa0, fa1, fa2, fa3
# OK: fcvt.w.h a0, fa0, rne
fcvt.w.h a0, fa0, rne

.ifndef OK
# ERR: :[[@LINE+2]]:1: error: instruction requires the following: floating-point division and square root, which this CPU doesn't have
# OTHER: fdiv.s fa0, fa1, fa2
fdiv.s fa0, fa1, fa2
# ERR: :[[@LINE+1]]:1: error: instruction requires
fsqrt.s fa0, fa1
# ERR: :[[@LINE+1]]:1: error: instruction requires
fdiv.h fa0, fa1, fa2
# ERR: :[[@LINE+1]]:1: error: instruction requires
fsqrt.h fa0, fa1
.endif
