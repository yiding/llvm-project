// RUN: %clang_cc1 -triple riscv32 -target-feature +xttzbkb -fsyntax-only -verify %s
// RUN: %clang_cc1 -triple riscv32 -target-feature +xttzbkb -S -verify=nozbkb -DFEATURES %s -o -
// RUN: %clang_cc1 -triple riscv32 -target-feature +zbkb -S -verify=noxttzbkb -DFEATURES %s -o -

#ifdef FEATURES
unsigned int grevi(unsigned int a) {
  return __builtin_riscv_grevi_32(a, 1); // noxttzbkb-error {{'__builtin_riscv_grevi_32' needs target feature xttzbkb,32bit}}
}

unsigned int zip(unsigned int a) {
  return __builtin_riscv_zip_32(a); // nozbkb-error {{'__builtin_riscv_zip_32' needs target feature zbkb,32bit}}
}
#else
unsigned int not_constant(unsigned int a, unsigned int b) {
  return __builtin_riscv_grevi_32(a, b); // expected-error {{argument to '__builtin_riscv_grevi_32' must be a constant integer}}
}

unsigned int out_of_range(unsigned int a) {
  return __builtin_riscv_grevi_32(a, 32); // expected-error {{argument value 32 is outside the valid range [0, 31]}}
}
#endif
