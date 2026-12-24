// REQUIRES: riscv-registered-target
// RUN: %clang_cc1 -triple riscv32 -target-cpu tt-bh-vector \
// RUN:   -target-feature +zve32f -target-feature +zvl128b \
// RUN:   -debug-info-kind=line-tables-only -emit-obj -o /dev/null -verify %s
// RUN: %clang_cc1 -triple riscv32 -target-cpu tt-bh-vector -O2 \
// RUN:   -target-feature +zve32f -target-feature +zvl128b \
// RUN:   -debug-info-kind=line-tables-only -emit-obj -o /dev/null -verify %s

// Intrinsics for instructions that RISCV T2 in Tenstorrent Blackhole does not
// have are errors with a location.

#include <riscv_vector.h>

vint32m1_t divide(vint32m1_t a, vint32m1_t b, size_t vl) {
  return __riscv_vdiv_vv_i32m1(a, b, vl); // expected-error {{vdiv is not supported: this CPU has no instruction for it}}
}

vfloat32m1_t square_root(vfloat32m1_t a, size_t vl) {
  return __riscv_vfsqrt_v_f32m1(a, vl); // expected-error {{vfsqrt is not supported: this CPU has no instruction for it}}
}

vfloat32m1_t round_down(vfloat32m1_t a, vfloat32m1_t b, size_t vl) {
  return __riscv_vfadd_vv_f32m1_rm(a, b, __RISCV_FRM_RDN, vl); // expected-error {{this rounding mode is not supported: this CPU always rounds to nearest}}
}

vfloat32m1_t round_nearest(vfloat32m1_t a, vfloat32m1_t b, size_t vl) {
  return __riscv_vfadd_vv_f32m1_rm(a, b, __RISCV_FRM_RNE, vl);
}

vint32m1_t to_int(vfloat32m1_t a, size_t vl) {
  return __riscv_vfcvt_rtz_x_f_v_i32m1(a, vl);
}
