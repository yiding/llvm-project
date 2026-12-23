// RUN: %clang_cc1 -triple riscv32 -target-feature +xtttensixbh -fsyntax-only -verify %s
// RUN: %clang_cc1 -triple riscv32 -target-feature +xttzbkb -fsyntax-only -verify=noext %s

#if !__has_builtin(__builtin_rvtt_synth_opcode)
// noext-no-diagnostics
#else

void insn(volatile unsigned long *b, unsigned x) {
  __builtin_rvtt_ttinsn(0, x, 0, 0, 0);
  __builtin_rvtt_ttinsn(b, x, 3, 0xffff, 0xffff);
  __builtin_rvtt_ttinsn(b, 0, 4, 0, 0);       // expected-error {{argument value 4 is outside the valid range [0, 3]}}
  __builtin_rvtt_ttinsn(b, 0, 0, 0x10000, 0); // expected-error {{argument value 65536 is outside the valid range [0, 65535]}}
  __builtin_rvtt_ttinsn(b, 0, 0, 0, 0x10000); // expected-error {{argument value 65536 is outside the valid range [0, 65535]}}
  __builtin_rvtt_ttinsn(b, 0, x, 0, 0);       // expected-error {{argument to '__builtin_rvtt_ttinsn' must be a constant integer}}
  __builtin_rvtt_ttinsn(b, 0, 0, x, 0);       // expected-error {{argument to '__builtin_rvtt_ttinsn' must be a constant integer}}
  __builtin_rvtt_ttinsn(b, 0, 0, 0, x);       // expected-error {{argument to '__builtin_rvtt_ttinsn' must be a constant integer}}
}

void replay(volatile unsigned long *b, unsigned x) {
  __builtin_rvtt_ttreplay(b, x, 0, 0, x, x, x);
  __builtin_rvtt_ttreplay(b, 32, x, 1, 31, 1, 1);
  __builtin_rvtt_ttreplay(b, 0, 0, 0, 0, 0, 0);  // expected-error {{argument value 0 is outside the valid range [1, 32]}}
  __builtin_rvtt_ttreplay(b, 33, 0, 0, 0, 0, 0); // expected-error {{argument value 33 is outside the valid range [1, 32]}}
  __builtin_rvtt_ttreplay(b, 1, 0, x, 0, 0, 0);  // expected-error {{argument to '__builtin_rvtt_ttreplay' must be a constant integer}}
  __builtin_rvtt_ttreplay(b, 1, 0, 0, 32, 0, 0); // expected-error {{argument value 32 is outside the valid range [0, 31]}}
  __builtin_rvtt_ttreplay(b, 1, 0, 0, 0, 2, 0);  // expected-error {{argument value 2 is outside the valid range [0, 1]}}
  __builtin_rvtt_ttreplay(b, 1, 0, 0, 0, 0, 2);  // expected-error {{argument value 2 is outside the valid range [0, 1]}}
}

void incrwc(int x) {
  __builtin_rvtt_ttincrwc(x, x, x, x);
  __builtin_rvtt_ttincrwc(-32, -8, -8, -8);
  __builtin_rvtt_ttincrwc(31, 7, 7, 7);
  __builtin_rvtt_ttincrwc(32, 0, 0, 0); // expected-error {{argument value 32 is outside the valid range [-32, 31]}}
  __builtin_rvtt_ttincrwc(0, 8, 0, 0);  // expected-error {{argument value 8 is outside the valid range [-8, 7]}}
  __builtin_rvtt_ttincrwc(0, 0, -9, 0); // expected-error {{argument value -9 is outside the valid range [-8, 7]}}
  __builtin_rvtt_ttincrwc(0, 0, 0, 8);  // expected-error {{argument value 8 is outside the valid range [-8, 7]}}
}

unsigned synth_opcode(unsigned x) {
  __builtin_rvtt_synth_opcode(x, 0); // expected-error {{argument to '__builtin_rvtt_synth_opcode' must be a constant integer}}
  __builtin_rvtt_synth_opcode(1, x); // expected-error {{argument to '__builtin_rvtt_synth_opcode' must be a constant integer}}
  return __builtin_rvtt_synth_opcode(1, 2);
}

#endif
