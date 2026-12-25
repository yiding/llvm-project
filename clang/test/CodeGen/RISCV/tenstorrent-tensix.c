// RUN: %clang_cc1 -triple riscv32 -target-feature +xtttensixbh -O2 -emit-llvm %s -o - \
// RUN:   | FileCheck %s
// RUN: %clang_cc1 -triple riscv32 -target-feature +xtttensixbh -O2 -S %s -o - \
// RUN:   | FileCheck %s --check-prefix=ASM
// RUN: %clang_cc1 -triple riscv32 -target-feature +xtttensixbh -x c++ -O2 -S %s -o - \
// RUN:   | FileCheck %s --check-prefix=ASM
// RUN: %clang_cc1 -triple riscv32 -target-feature +xtttensixbh -O0 -S %s -o /dev/null

#if !__has_builtin(__builtin_rvtt_ttinsn) || \
    !__has_builtin(__builtin_rvtt_ttreplay) || \
    !__has_builtin(__builtin_rvtt_ttincrwc) || \
    !__has_builtin(__builtin_rvtt_synth_opcode)
#error "missing builtins"
#endif

#ifdef __cplusplus
extern "C" {
#endif

// tensix_builtins.def declares the builtins again.
unsigned __builtin_rvtt_synth_opcode(unsigned, unsigned) __attribute__((nothrow));
void __builtin_rvtt_ttinsn(volatile unsigned long *, unsigned, unsigned, unsigned, unsigned) __attribute__((nothrow));
void __builtin_rvtt_ttreplay(volatile unsigned long *, unsigned, unsigned, unsigned, unsigned, unsigned, unsigned) __attribute__((nothrow));
void __builtin_rvtt_ttincrwc(signed, signed, signed, signed) __attribute__((nothrow));

extern volatile unsigned long buf[];

// CHECK-LABEL: @insn(
// CHECK-NEXT: entry:
// CHECK-NEXT: tail call void @llvm.riscv.tt.push.const(i32 1157627905)
// CHECK-NEXT: tail call void @llvm.riscv.tt.push(i32 1157627906)
// CHECK-NEXT: tail call void @llvm.riscv.tt.push(i32 %x)
// CHECK-NEXT: ret void
// ASM-LABEL: insn:
// ASM: .ttinsn 1157627905
// ASM: .ttinsn 1157627906
// ASM: sw a0, 0(
// ASM-NEXT: ret
void insn(unsigned x) {
  __builtin_rvtt_ttinsn(0, 0x45000001, 0, 0, 0);
  __builtin_rvtt_ttinsn(buf, 0x45000002, 3, 0xffff, 0xffff);
  __builtin_rvtt_ttinsn(buf, x, 0, 0, 0);
}

// Without a buffer, the word has to be a constant, but it may become one by
// inlining.
#ifdef __OPTIMIZE__
static inline __attribute__((always_inline)) void skip(unsigned n) {
  __builtin_rvtt_ttinsn(0, 0x38000000 | n << 14, 0, 0, 0);
}
// CHECK-LABEL: @insn_inlined(
// CHECK-NEXT: entry:
// CHECK-NEXT: tail call void @llvm.riscv.tt.push.const(i32 939556864)
// CHECK-NEXT: ret void
void insn_inlined(void) { skip(2); }
#endif

// The arguments are constant only after inlining.
static inline __attribute__((always_inline)) void
record(unsigned start, unsigned length, unsigned exec) {
  __builtin_rvtt_ttreplay(buf, length, 0, 0, start, exec, 1);
}

// 0x04010080, 0x04010083, 0x04000201
// CHECK-LABEL: @replay(
// CHECK-NEXT: entry:
// CHECK-NEXT: tail call void @llvm.riscv.tt.push(i32 67174528)
// CHECK-NEXT: tail call void @llvm.riscv.tt.push(i32 67174531)
// CHECK-NEXT: tail call void @llvm.riscv.tt.push(i32 67109377)
// CHECK-NEXT: ret void
void replay(void) {
  __builtin_rvtt_ttreplay(0, 8, 0, 0, 4, 0, 0);
  record(4, 8, 1);
  record(0, 32, 0);
}

// CHECK-LABEL: @replay_length(
// CHECK-NEXT: entry:
// CHECK-NEXT: [[SHL:%.*]] = shl i32 %n, 4
// CHECK-NEXT: [[AND:%.*]] = and i32 [[SHL]], 1008
// CHECK-NEXT: [[WORD:%.*]] = or disjoint i32 [[AND]], 67174400
// CHECK-NEXT: tail call void @llvm.riscv.tt.push(i32 [[WORD]])
// CHECK-NEXT: ret void
void replay_length(unsigned n) {
  __builtin_rvtt_ttreplay(buf, n, 0, 0, 4, 0, 0);
}

// The caller makes the word itself.
// CHECK-LABEL: @replay_synth(
// CHECK-NEXT: entry:
// CHECK-NEXT: [[SHL:%.*]] = shl i32 %n, 4
// CHECK-NEXT: [[AND:%.*]] = and i32 [[SHL]], 1008
// CHECK-NEXT: [[WORD:%.*]] = or disjoint i32 [[AND]], 67174400
// CHECK-NEXT: tail call void @llvm.riscv.tt.push(i32 [[WORD]])
// CHECK-NEXT: ret void
void replay_synth(unsigned n) {
  unsigned op = __builtin_rvtt_synth_opcode(1, 0) + ((n << 4) & 0x3f0);
  __builtin_rvtt_ttreplay(buf, n, op, 1, 4, 0, 0);
}

// 0x38008000, 0x38048d00, 0x38fc0000, 0x380021c0
// CHECK-LABEL: @incrwc(
// CHECK-NEXT: entry:
// CHECK-NEXT: tail call void @llvm.riscv.tt.push(i32 939556864)
// CHECK-NEXT: tail call void @llvm.riscv.tt.push(i32 939822336)
// CHECK-NEXT: tail call void @llvm.riscv.tt.push(i32 956039168)
// CHECK-NEXT: tail call void @llvm.riscv.tt.push(i32 939532736)
// CHECK-NEXT: ret void
void incrwc(void) {
  __builtin_rvtt_ttincrwc(0, 2, 0, 0);
  __builtin_rvtt_ttincrwc(1, 2, 3, 4);
  __builtin_rvtt_ttincrwc(-1, 0, 0, 0);
  __builtin_rvtt_ttincrwc(0, 0, -8, 7);
}

#ifdef __cplusplus
}
#endif
