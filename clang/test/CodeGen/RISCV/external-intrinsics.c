// REQUIRES: riscv-registered-target
// RUN: %clang_cc1 -triple riscv32 -target-cpu tt-bh -emit-llvm -o - %s | FileCheck %s
// RUN: %clang_cc1 -triple riscv32 -target-cpu tt-bh -O2 -emit-llvm -o - %s | FileCheck %s
// RUN: not %clang_cc1 -triple riscv32 -target-cpu tt-bh -O2 -S \
// RUN:   -debug-info-kind=line-tables-only -DERROR -o /dev/null %s 2>&1 \
// RUN:   | FileCheck %s --check-prefix=ERROR

// The backend turns external functions with reserved names into intrinsics.

unsigned __llvm_riscv_tt_grevi(unsigned x, unsigned control);

// CHECK-LABEL: define dso_local {{.*}}i32 @f(
// CHECK: call i32 @llvm.riscv.tt.grevi(i32 {{.*}}, i32 5)
unsigned f(unsigned x) { return __llvm_riscv_tt_grevi(x, 5); }

#ifdef ERROR
unsigned g(unsigned x, unsigned control) {
  // ERROR: :[[@LINE+1]]:{{[0-9]+}}: error: cannot use '__llvm_riscv_tt_grevi' as the intrinsic 'llvm.riscv.tt.grevi': argument 2 must be a constant
  return __llvm_riscv_tt_grevi(x, control);
}
#endif
