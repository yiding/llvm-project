// RUN: %clang_cc1 -triple riscv32 -target-cpu tt-bh-tensix -target-feature +xtttensixbh -O2 \
// RUN:   -emit-llvm %s -o - | FileCheck %s
// RUN: %clang_cc1 -triple riscv32 -target-cpu tt-bh-tensix -target-feature +xtttensixbh -x c++ \
// RUN:   -O2 -emit-llvm %s -o - | FileCheck %s

// All SFPU builtins of Blackhole, as SFPI's tensix_builtins.def declares them, each with the
// intrinsic that it becomes. V0 to V7 and OUT use registers by name, because that is all
// that is needed to have operands.

#ifdef __cplusplus
extern "C" {
#endif
unsigned __builtin_rvtt_sfpxlogic(unsigned, unsigned, unsigned) __attribute__((nothrow));
unsigned __builtin_rvtt_sfpxpred(unsigned, unsigned) __attribute__((nothrow));
unsigned __builtin_rvtt_sfpxcond(unsigned, unsigned, unsigned) __attribute__((nothrow));
unsigned __builtin_rvtt_sfpxcmp(__xtt_vector, __xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpxloadi(volatile unsigned long *, unsigned, unsigned, unsigned, signed) __attribute__((nothrow));
void __builtin_rvtt_sfpnop() __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpreadlreg(unsigned) __attribute__((nothrow));
void __builtin_rvtt_sfpwritelreg(__xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpnovalue() __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpselect2(__xtt_vector2, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpselect4(__xtt_vector4, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpselect8(__xtt_vector8, unsigned) __attribute__((nothrow));
__xtt_vector2 __builtin_rvtt_sfpconcat2(__xtt_vector, __xtt_vector) __attribute__((nothrow));
void __builtin_rvtt_sfpsetcc(__xtt_vector, unsigned) __attribute__((nothrow));
void __builtin_rvtt_sfpencc(unsigned, unsigned) __attribute__((nothrow));
void __builtin_rvtt_sfpcompc() __attribute__((nothrow));
void __builtin_rvtt_sfppushc(unsigned) __attribute__((nothrow));
void __builtin_rvtt_sfppopc(unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpassign(__xtt_vector) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpassign_lv(__xtt_vector, __xtt_vector) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfploadi(volatile unsigned long *, unsigned, unsigned, unsigned, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfploadi_lv(volatile unsigned long *, __xtt_vector, unsigned, unsigned, unsigned, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpmov(__xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpmov_lv(__xtt_vector, __xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpexexp(__xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpexexp_lv(__xtt_vector, __xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpexman(__xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpexman_lv(__xtt_vector, __xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpabs(__xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpabs_lv(__xtt_vector, __xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfplz(__xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfplz_lv(__xtt_vector, __xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpand(__xtt_vector, __xtt_vector) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpand_lv(__xtt_vector, __xtt_vector, __xtt_vector) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpor(__xtt_vector, __xtt_vector) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpor_lv(__xtt_vector, __xtt_vector, __xtt_vector) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpxor(__xtt_vector, __xtt_vector) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpxor_lv(__xtt_vector, __xtt_vector, __xtt_vector) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpnot(__xtt_vector) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpnot_lv(__xtt_vector, __xtt_vector) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpshft_v(__xtt_vector, __xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpshft_v_lv(__xtt_vector, __xtt_vector, __xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpshft_i(volatile unsigned long *, __xtt_vector, unsigned, unsigned, unsigned, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpshft_i_lv(volatile unsigned long *, __xtt_vector, __xtt_vector, unsigned, unsigned, unsigned, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfplut(__xtt_vector, __xtt_vector, __xtt_vector, __xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfplutfp32_3r(__xtt_vector, __xtt_vector, __xtt_vector, __xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfplutfp32_6r(__xtt_vector, __xtt_vector, __xtt_vector, __xtt_vector, __xtt_vector, __xtt_vector, __xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector2 __builtin_rvtt_sfpswap(__xtt_vector, __xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector8 __builtin_rvtt_sfptransp(__xtt_vector, __xtt_vector, __xtt_vector, __xtt_vector, __xtt_vector, __xtt_vector, __xtt_vector, __xtt_vector) __attribute__((nothrow));
__xtt_vector4 __builtin_rvtt_sfpshft2_copy4(__xtt_vector, __xtt_vector, __xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector4 __builtin_rvtt_sfpshft2_subvec_copy4(__xtt_vector, __xtt_vector, __xtt_vector, __xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector4 __builtin_rvtt_sfpshft2_subvec_shfl1_copy4(__xtt_vector, __xtt_vector, __xtt_vector, __xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpshft2_subvec_shfl1(__xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpshft2_subvec_shfl1_lv(__xtt_vector, __xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpload(volatile unsigned long *, unsigned, unsigned, unsigned, unsigned, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpload_lv(volatile unsigned long *, __xtt_vector, unsigned, unsigned, unsigned, unsigned, unsigned) __attribute__((nothrow));
void __builtin_rvtt_sfpstore(volatile unsigned long *, __xtt_vector, unsigned, unsigned, unsigned, unsigned, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpiadd_v(__xtt_vector, __xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpiadd_v_lv(__xtt_vector, __xtt_vector, __xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpiadd_i(volatile unsigned long *, __xtt_vector, unsigned, unsigned, unsigned, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpiadd_i_lv(volatile unsigned long *, __xtt_vector, __xtt_vector, unsigned, unsigned, unsigned, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpmul(__xtt_vector, __xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpmul_lv(__xtt_vector, __xtt_vector, __xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpmuli(volatile unsigned long *, __xtt_vector, unsigned, unsigned, unsigned, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpmuli_lv(volatile unsigned long *, __xtt_vector, __xtt_vector, unsigned, unsigned, unsigned, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpadd(__xtt_vector, __xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpadd_lv(__xtt_vector, __xtt_vector, __xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpaddi(volatile unsigned long *, __xtt_vector, unsigned, unsigned, unsigned, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpaddi_lv(volatile unsigned long *, __xtt_vector, __xtt_vector, unsigned, unsigned, unsigned, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpsetexp_v(__xtt_vector, __xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpsetexp_v_lv(__xtt_vector, __xtt_vector, __xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpsetexp_i(volatile unsigned long *, __xtt_vector, unsigned, unsigned, unsigned, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpsetexp_i_lv(volatile unsigned long *, __xtt_vector, __xtt_vector, unsigned, unsigned, unsigned, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpsetman_v(__xtt_vector, __xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpsetman_v_lv(__xtt_vector, __xtt_vector, __xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpsetman_i(volatile unsigned long *, __xtt_vector, unsigned, unsigned, unsigned, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpsetman_i_lv(volatile unsigned long *, __xtt_vector, __xtt_vector, unsigned, unsigned, unsigned, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpsetsgn_v(__xtt_vector, __xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpsetsgn_v_lv(__xtt_vector, __xtt_vector, __xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpsetsgn_i(volatile unsigned long *, __xtt_vector, unsigned, unsigned, unsigned, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpsetsgn_i_lv(volatile unsigned long *, __xtt_vector, __xtt_vector, unsigned, unsigned, unsigned, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpmad(__xtt_vector, __xtt_vector, __xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpmad_lv(__xtt_vector, __xtt_vector, __xtt_vector, __xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpdivp2(volatile unsigned long *, __xtt_vector, unsigned, unsigned, unsigned, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpdivp2_lv(volatile unsigned long *, __xtt_vector, __xtt_vector, unsigned, unsigned, unsigned, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpcast(__xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpcast_lv(__xtt_vector, __xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpstochrnd(__xtt_vector, unsigned, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpstochrnd_lv(__xtt_vector, __xtt_vector, unsigned, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpstochrnd_descale_v(__xtt_vector, __xtt_vector, unsigned, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpstochrnd_descale_v_lv(__xtt_vector, __xtt_vector, __xtt_vector, unsigned, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpstochrnd_descale_i(volatile unsigned long *, __xtt_vector, unsigned, unsigned, unsigned, unsigned, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpstochrnd_descale_i_lv(volatile unsigned long *, __xtt_vector, __xtt_vector, unsigned, unsigned, unsigned, unsigned, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpreadconfig(unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpreadconfig_lv(__xtt_vector, unsigned) __attribute__((nothrow));
void __builtin_rvtt_sfpwriteconfig_v(__xtt_vector, unsigned, unsigned) __attribute__((nothrow));
void __builtin_rvtt_sfpwriteconfig_i(volatile unsigned long *, unsigned, unsigned, unsigned, unsigned, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpgt(__xtt_vector, __xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpgt_lv(__xtt_vector, __xtt_vector, __xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfple(__xtt_vector, __xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfple_lv(__xtt_vector, __xtt_vector, __xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpmul24(__xtt_vector, __xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpmul24_lv(__xtt_vector, __xtt_vector, __xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfparecip(__xtt_vector, unsigned) __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfparecip_lv(__xtt_vector, __xtt_vector, unsigned) __attribute__((nothrow));

#define V0 __builtin_rvtt_sfpreadlreg(0)
#define V1 __builtin_rvtt_sfpreadlreg(1)
#define V2 __builtin_rvtt_sfpreadlreg(2)
#define V3 __builtin_rvtt_sfpreadlreg(3)
#define V4 __builtin_rvtt_sfpreadlreg(4)
#define V5 __builtin_rvtt_sfpreadlreg(5)
#define V6 __builtin_rvtt_sfpreadlreg(6)
#define V7 __builtin_rvtt_sfpreadlreg(7)
#define OUT(X) __builtin_rvtt_sfpwritelreg(X, 7)

extern volatile unsigned long buf[];

// CHECK-LABEL: @f(
void f(void) {
  // CHECK: tail call void @llvm.riscv.tt.sfp.nop()
  __builtin_rvtt_sfpnop();
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: tail call void @llvm.riscv.tt.sfp.cc.setcc.v32i32(<32 x i32> [[V0]], i32 4)
  __builtin_rvtt_sfpsetcc(V0, 4);
  // CHECK: tail call void @llvm.riscv.tt.sfp.cc.encc(i32 3, i32 10)
  __builtin_rvtt_sfpencc(10, 3);
  // CHECK: tail call void @llvm.riscv.tt.sfp.cc.compc()
  __builtin_rvtt_sfpcompc();
  // CHECK: tail call void @llvm.riscv.tt.sfp.cc.pushc(i32 0)
  __builtin_rvtt_sfppushc(0);
  // CHECK: tail call void @llvm.riscv.tt.sfp.cc.popc(i32 0)
  __builtin_rvtt_sfppopc(0);
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  OUT(__builtin_rvtt_sfpassign(V0));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.assign.lv.v32i32(<32 x i32> [[V0]], <32 x i32> [[V1]])
  OUT(__builtin_rvtt_sfpassign_lv(V0, V1));
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.loadi.v32i32(<32 x i32> poison, i32 0, i32 16256)
  OUT(__builtin_rvtt_sfploadi(buf, 0x3f80, 0, 0, 0));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.loadi.half.v32i32(<32 x i32> [[V0]], i32 8, i32 4660)
  OUT(__builtin_rvtt_sfploadi_lv(buf, V0, 0x1234, 0, 0, 8));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.mov.v32i32(<32 x i32> poison, <32 x i32> [[V0]], i32 1)
  OUT(__builtin_rvtt_sfpmov(V0, 1));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.mov.v32i32(<32 x i32> [[V0]], <32 x i32> [[V1]], i32 1)
  OUT(__builtin_rvtt_sfpmov_lv(V0, V1, 1));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[F0:%.*]] = bitcast <32 x i32> [[V0]] to <32 x float>
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.exexp(<32 x i32> poison, <32 x float> [[F0]], i32 1)
  OUT(__builtin_rvtt_sfpexexp(V0, 1));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: [[F1:%.*]] = bitcast <32 x i32> [[V1]] to <32 x float>
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.exexp(<32 x i32> [[V0]], <32 x float> [[F1]], i32 1)
  OUT(__builtin_rvtt_sfpexexp_lv(V0, V1, 1));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[F0:%.*]] = bitcast <32 x i32> [[V0]] to <32 x float>
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.exman(<32 x i32> poison, <32 x float> [[F0]], i32 1)
  OUT(__builtin_rvtt_sfpexman(V0, 1));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: [[F1:%.*]] = bitcast <32 x i32> [[V1]] to <32 x float>
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.exman(<32 x i32> [[V0]], <32 x float> [[F1]], i32 1)
  OUT(__builtin_rvtt_sfpexman_lv(V0, V1, 1));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.abs.v32i32(<32 x i32> poison, <32 x i32> [[V0]], i32 1)
  OUT(__builtin_rvtt_sfpabs(V0, 1));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.abs.v32i32(<32 x i32> [[V0]], <32 x i32> [[V1]], i32 1)
  OUT(__builtin_rvtt_sfpabs_lv(V0, V1, 1));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.lz(<32 x i32> poison, <32 x i32> [[V0]], i32 4)
  OUT(__builtin_rvtt_sfplz(V0, 4));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.lz(<32 x i32> [[V0]], <32 x i32> [[V1]], i32 4)
  OUT(__builtin_rvtt_sfplz_lv(V0, V1, 4));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.and(<32 x i32> poison, <32 x i32> [[V0]], <32 x i32> [[V1]])
  OUT(__builtin_rvtt_sfpand(V0, V1));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: [[V2:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 2)
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.and(<32 x i32> [[V0]], <32 x i32> [[V1]], <32 x i32> [[V2]])
  OUT(__builtin_rvtt_sfpand_lv(V0, V1, V2));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.or(<32 x i32> poison, <32 x i32> [[V0]], <32 x i32> [[V1]])
  OUT(__builtin_rvtt_sfpor(V0, V1));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: [[V2:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 2)
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.or(<32 x i32> [[V0]], <32 x i32> [[V1]], <32 x i32> [[V2]])
  OUT(__builtin_rvtt_sfpor_lv(V0, V1, V2));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.xor(<32 x i32> poison, <32 x i32> [[V0]], <32 x i32> [[V1]])
  OUT(__builtin_rvtt_sfpxor(V0, V1));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: [[V2:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 2)
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.xor(<32 x i32> [[V0]], <32 x i32> [[V1]], <32 x i32> [[V2]])
  OUT(__builtin_rvtt_sfpxor_lv(V0, V1, V2));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.not(<32 x i32> poison, <32 x i32> [[V0]])
  OUT(__builtin_rvtt_sfpnot(V0));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.not(<32 x i32> [[V0]], <32 x i32> [[V1]])
  OUT(__builtin_rvtt_sfpnot_lv(V0, V1));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.shft(<32 x i32> poison, <32 x i32> [[V0]], <32 x i32> [[V1]], i32 0)
  OUT(__builtin_rvtt_sfpshft_v(V0, V1, 0));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: [[V2:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 2)
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.shft(<32 x i32> [[V0]], <32 x i32> [[V1]], <32 x i32> [[V2]], i32 0)
  OUT(__builtin_rvtt_sfpshft_v_lv(V0, V1, V2, 0));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.shft.i(<32 x i32> poison, <32 x i32> [[V0]], i32 -3, i32 5)
  OUT(__builtin_rvtt_sfpshft_i(buf, V0, -3, 0, 0, 0));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.shft.i(<32 x i32> [[V0]], <32 x i32> [[V1]], i32 -3, i32 5)
  OUT(__builtin_rvtt_sfpshft_i_lv(buf, V0, V1, -3, 0, 0, 0));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: [[V2:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 2)
  // CHECK: [[V3:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 3)
  // CHECK: [[F3:%.*]] = bitcast <32 x i32> [[V3]] to <32 x float>
  // CHECK: tail call <32 x float> @llvm.riscv.tt.sfp.cc.lut(<32 x float> poison, <32 x i32> [[V0]], <32 x i32> [[V1]], <32 x i32> [[V2]], <32 x float> [[F3]], i32 4)
  OUT(__builtin_rvtt_sfplut(V0, V1, V2, V3, 4));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: [[V2:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 2)
  // CHECK: [[V3:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 3)
  // CHECK: [[V4:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 4)
  // CHECK: [[V5:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 5)
  // CHECK: [[V6:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 6)
  // CHECK: [[F6:%.*]] = bitcast <32 x i32> [[V6]] to <32 x float>
  // CHECK: tail call <32 x float> @llvm.riscv.tt.sfp.cc.lutfp32(<32 x float> poison, <32 x i32> [[V0]], <32 x i32> [[V1]], <32 x i32> [[V2]], <32 x i32> [[V3]], <32 x i32> [[V4]], <32 x i32> [[V5]], <32 x float> [[F6]], i32 2)
  OUT(__builtin_rvtt_sfplutfp32_6r(V0, V1, V2, V3, V4, V5, V6, 2));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: tail call { <32 x i32>, <32 x i32> } @llvm.riscv.tt.sfp.cc.swap.v32i32(<32 x i32> [[V0]], <32 x i32> [[V1]], i32 1)
  OUT(__builtin_rvtt_sfpselect2(__builtin_rvtt_sfpswap(V0, V1, 1), 1));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: [[V2:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 2)
  // CHECK: [[V3:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 3)
  // CHECK: [[V4:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 4)
  // CHECK: [[V5:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 5)
  // CHECK: [[V6:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 6)
  // CHECK: [[V7:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 7)
  // CHECK: tail call { <32 x i32>, <32 x i32>, <32 x i32>, <32 x i32>, <32 x i32>, <32 x i32>, <32 x i32>, <32 x i32> } @llvm.riscv.tt.sfp.cc.transp.v32i32(<32 x i32> [[V0]], <32 x i32> [[V1]], <32 x i32> [[V2]], <32 x i32> [[V3]], <32 x i32> [[V4]], <32 x i32> [[V5]], <32 x i32> [[V6]], <32 x i32> [[V7]])
  OUT(__builtin_rvtt_sfpselect8(__builtin_rvtt_sfptransp(V0, V1, V2, V3, V4, V5, V6, V7), 1));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: [[V2:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 2)
  // CHECK: tail call { <32 x i32>, <32 x i32>, <32 x i32>, <32 x i32> } @llvm.riscv.tt.sfp.cc.shft2.copy4.v32i32(<32 x i32> poison, <32 x i32> [[V0]], <32 x i32> [[V1]], <32 x i32> [[V2]], i32 0)
  OUT(__builtin_rvtt_sfpselect4(__builtin_rvtt_sfpshft2_copy4(V0, V1, V2, 0), 1));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: [[V2:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 2)
  // CHECK: [[V3:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 3)
  // CHECK: tail call { <32 x i32>, <32 x i32>, <32 x i32>, <32 x i32> } @llvm.riscv.tt.sfp.cc.shft2.copy4.v32i32(<32 x i32> [[V3]], <32 x i32> [[V0]], <32 x i32> [[V1]], <32 x i32> [[V2]], i32 1)
  OUT(__builtin_rvtt_sfpselect4(__builtin_rvtt_sfpshft2_subvec_copy4(V0, V1, V2, V3, 1), 1));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: [[V2:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 2)
  // CHECK: [[V3:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 3)
  // CHECK: tail call { <32 x i32>, <32 x i32>, <32 x i32>, <32 x i32> } @llvm.riscv.tt.sfp.cc.shft2.copy4.ror.v32i32(<32 x i32> [[V0]], <32 x i32> [[V1]], <32 x i32> [[V2]], <32 x i32> [[V3]], i32 2)
  OUT(__builtin_rvtt_sfpselect4(__builtin_rvtt_sfpshft2_subvec_shfl1_copy4(V0, V1, V2, V3, 2), 1));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.shft2.lanes.v32i32(<32 x i32> poison, <32 x i32> [[V0]], i32 3)
  OUT(__builtin_rvtt_sfpshft2_subvec_shfl1(V0, 3));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.shft2.lanes.v32i32(<32 x i32> [[V0]], <32 x i32> [[V1]], i32 3)
  OUT(__builtin_rvtt_sfpshft2_subvec_shfl1_lv(V0, V1, 3));
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.load.v32i32(<32 x i32> poison, i32 3, i32 7, i32 4)
  OUT(__builtin_rvtt_sfpload(buf, 4, 0, 0, 3, 7));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.load.v32i32(<32 x i32> [[V0]], i32 3, i32 7, i32 4)
  OUT(__builtin_rvtt_sfpload_lv(buf, V0, 4, 0, 0, 3, 7));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: tail call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> [[V0]], i32 12, i32 3, i32 6)
  __builtin_rvtt_sfpstore(buf, V0, 6, 0, 0, 12, 3);
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.iadd(<32 x i32> poison, <32 x i32> [[V1]], <32 x i32> [[V0]], i32 4)
  OUT(__builtin_rvtt_sfpiadd_v(V0, V1, 4));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: [[V2:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 2)
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.iadd(<32 x i32> [[V0]], <32 x i32> [[V2]], <32 x i32> [[V1]], i32 4)
  OUT(__builtin_rvtt_sfpiadd_v_lv(V0, V1, V2, 4));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.iadd.i(<32 x i32> poison, <32 x i32> [[V0]], i32 -5, i32 5)
  OUT(__builtin_rvtt_sfpiadd_i(buf, V0, -5, 0, 0, 4));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.iadd.i(<32 x i32> [[V0]], <32 x i32> [[V1]], i32 -5, i32 5)
  OUT(__builtin_rvtt_sfpiadd_i_lv(buf, V0, V1, -5, 0, 0, 4));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: [[F0:%.*]] = bitcast <32 x i32> [[V0]] to <32 x float>
  // CHECK: [[F1:%.*]] = bitcast <32 x i32> [[V1]] to <32 x float>
  // CHECK: tail call contract <32 x float> @llvm.riscv.tt.sfp.cc.mul(<32 x float> poison, <32 x float> [[F0]], <32 x float> [[F1]], i32 0)
  OUT(__builtin_rvtt_sfpmul(V0, V1, 0));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: [[V2:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 2)
  // CHECK: [[F1:%.*]] = bitcast <32 x i32> [[V1]] to <32 x float>
  // CHECK: [[F2:%.*]] = bitcast <32 x i32> [[V2]] to <32 x float>
  // CHECK: [[F0:%.*]] = bitcast <32 x i32> [[V0]] to <32 x float>
  // CHECK: tail call contract <32 x float> @llvm.riscv.tt.sfp.cc.mul(<32 x float> [[F0]], <32 x float> [[F1]], <32 x float> [[F2]], i32 0)
  OUT(__builtin_rvtt_sfpmul_lv(V0, V1, V2, 0));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[F0:%.*]] = bitcast <32 x i32> [[V0]] to <32 x float>
  // CHECK: tail call <32 x float> @llvm.riscv.tt.sfp.cc.muli(<32 x float> poison, <32 x float> [[F0]], i32 16256, i32 0)
  OUT(__builtin_rvtt_sfpmuli(buf, V0, 0x3f80, 0, 0, 0));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: [[F1:%.*]] = bitcast <32 x i32> [[V1]] to <32 x float>
  // CHECK: [[F0:%.*]] = bitcast <32 x i32> [[V0]] to <32 x float>
  // CHECK: tail call <32 x float> @llvm.riscv.tt.sfp.cc.muli(<32 x float> [[F0]], <32 x float> [[F1]], i32 16256, i32 0)
  OUT(__builtin_rvtt_sfpmuli_lv(buf, V0, V1, 0x3f80, 0, 0, 0));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: [[F0:%.*]] = bitcast <32 x i32> [[V0]] to <32 x float>
  // CHECK: [[F1:%.*]] = bitcast <32 x i32> [[V1]] to <32 x float>
  // CHECK: tail call contract <32 x float> @llvm.riscv.tt.sfp.cc.add(<32 x float> poison, <32 x float> [[F0]], <32 x float> [[F1]], i32 2)
  OUT(__builtin_rvtt_sfpadd(V0, V1, 2));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: [[V2:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 2)
  // CHECK: [[F1:%.*]] = bitcast <32 x i32> [[V1]] to <32 x float>
  // CHECK: [[F2:%.*]] = bitcast <32 x i32> [[V2]] to <32 x float>
  // CHECK: [[F0:%.*]] = bitcast <32 x i32> [[V0]] to <32 x float>
  // CHECK: tail call contract <32 x float> @llvm.riscv.tt.sfp.cc.add(<32 x float> [[F0]], <32 x float> [[F1]], <32 x float> [[F2]], i32 2)
  OUT(__builtin_rvtt_sfpadd_lv(V0, V1, V2, 2));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[F0:%.*]] = bitcast <32 x i32> [[V0]] to <32 x float>
  // CHECK: tail call <32 x float> @llvm.riscv.tt.sfp.cc.addi(<32 x float> poison, <32 x float> [[F0]], i32 49024, i32 0)
  OUT(__builtin_rvtt_sfpaddi(buf, V0, 0xbf80, 0, 0, 0));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: [[F1:%.*]] = bitcast <32 x i32> [[V1]] to <32 x float>
  // CHECK: [[F0:%.*]] = bitcast <32 x i32> [[V0]] to <32 x float>
  // CHECK: tail call <32 x float> @llvm.riscv.tt.sfp.cc.addi(<32 x float> [[F0]], <32 x float> [[F1]], i32 49024, i32 0)
  OUT(__builtin_rvtt_sfpaddi_lv(buf, V0, V1, 0xbf80, 0, 0, 0));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: [[F0:%.*]] = bitcast <32 x i32> [[V0]] to <32 x float>
  // CHECK: tail call <32 x float> @llvm.riscv.tt.sfp.cc.setexp(<32 x float> poison, <32 x float> [[F0]], <32 x i32> [[V1]], i32 2)
  OUT(__builtin_rvtt_sfpsetexp_v(V0, V1, 2));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: [[V2:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 2)
  // CHECK: [[F1:%.*]] = bitcast <32 x i32> [[V1]] to <32 x float>
  // CHECK: [[F0:%.*]] = bitcast <32 x i32> [[V0]] to <32 x float>
  // CHECK: tail call <32 x float> @llvm.riscv.tt.sfp.cc.setexp(<32 x float> [[F0]], <32 x float> [[F1]], <32 x i32> [[V2]], i32 2)
  OUT(__builtin_rvtt_sfpsetexp_v_lv(V0, V1, V2, 2));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[F0:%.*]] = bitcast <32 x i32> [[V0]] to <32 x float>
  // CHECK: tail call <32 x float> @llvm.riscv.tt.sfp.cc.setexp.i(<32 x float> poison, <32 x float> [[F0]], i32 127, i32 1)
  OUT(__builtin_rvtt_sfpsetexp_i(buf, V0, 127, 0, 0, 0));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: [[F1:%.*]] = bitcast <32 x i32> [[V1]] to <32 x float>
  // CHECK: [[F0:%.*]] = bitcast <32 x i32> [[V0]] to <32 x float>
  // CHECK: tail call <32 x float> @llvm.riscv.tt.sfp.cc.setexp.i(<32 x float> [[F0]], <32 x float> [[F1]], i32 127, i32 1)
  OUT(__builtin_rvtt_sfpsetexp_i_lv(buf, V0, V1, 127, 0, 0, 0));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: [[F0:%.*]] = bitcast <32 x i32> [[V0]] to <32 x float>
  // CHECK: tail call <32 x float> @llvm.riscv.tt.sfp.cc.setman(<32 x float> poison, <32 x float> [[F0]], <32 x i32> [[V1]], i32 0)
  OUT(__builtin_rvtt_sfpsetman_v(V0, V1, 0));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: [[V2:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 2)
  // CHECK: [[F1:%.*]] = bitcast <32 x i32> [[V1]] to <32 x float>
  // CHECK: [[F0:%.*]] = bitcast <32 x i32> [[V0]] to <32 x float>
  // CHECK: tail call <32 x float> @llvm.riscv.tt.sfp.cc.setman(<32 x float> [[F0]], <32 x float> [[F1]], <32 x i32> [[V2]], i32 0)
  OUT(__builtin_rvtt_sfpsetman_v_lv(V0, V1, V2, 0));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[F0:%.*]] = bitcast <32 x i32> [[V0]] to <32 x float>
  // CHECK: tail call <32 x float> @llvm.riscv.tt.sfp.cc.setman.i(<32 x float> poison, <32 x float> [[F0]], i32 1445, i32 1)
  OUT(__builtin_rvtt_sfpsetman_i(buf, V0, 0x5a5, 0, 0, 0));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: [[F1:%.*]] = bitcast <32 x i32> [[V1]] to <32 x float>
  // CHECK: [[F0:%.*]] = bitcast <32 x i32> [[V0]] to <32 x float>
  // CHECK: tail call <32 x float> @llvm.riscv.tt.sfp.cc.setman.i(<32 x float> [[F0]], <32 x float> [[F1]], i32 1445, i32 1)
  OUT(__builtin_rvtt_sfpsetman_i_lv(buf, V0, V1, 0x5a5, 0, 0, 0));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: [[F0:%.*]] = bitcast <32 x i32> [[V0]] to <32 x float>
  // CHECK: tail call <32 x float> @llvm.riscv.tt.sfp.cc.setsgn(<32 x float> poison, <32 x float> [[F0]], <32 x i32> [[V1]], i32 0)
  OUT(__builtin_rvtt_sfpsetsgn_v(V0, V1, 0));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: [[V2:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 2)
  // CHECK: [[F1:%.*]] = bitcast <32 x i32> [[V1]] to <32 x float>
  // CHECK: [[F0:%.*]] = bitcast <32 x i32> [[V0]] to <32 x float>
  // CHECK: tail call <32 x float> @llvm.riscv.tt.sfp.cc.setsgn(<32 x float> [[F0]], <32 x float> [[F1]], <32 x i32> [[V2]], i32 0)
  OUT(__builtin_rvtt_sfpsetsgn_v_lv(V0, V1, V2, 0));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[F0:%.*]] = bitcast <32 x i32> [[V0]] to <32 x float>
  // CHECK: tail call <32 x float> @llvm.riscv.tt.sfp.cc.setsgn.i(<32 x float> poison, <32 x float> [[F0]], i32 1, i32 1)
  OUT(__builtin_rvtt_sfpsetsgn_i(buf, V0, 1, 0, 0, 0));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: [[F1:%.*]] = bitcast <32 x i32> [[V1]] to <32 x float>
  // CHECK: [[F0:%.*]] = bitcast <32 x i32> [[V0]] to <32 x float>
  // CHECK: tail call <32 x float> @llvm.riscv.tt.sfp.cc.setsgn.i(<32 x float> [[F0]], <32 x float> [[F1]], i32 1, i32 1)
  OUT(__builtin_rvtt_sfpsetsgn_i_lv(buf, V0, V1, 1, 0, 0, 0));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: [[V2:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 2)
  // CHECK: [[F0:%.*]] = bitcast <32 x i32> [[V0]] to <32 x float>
  // CHECK: [[F1:%.*]] = bitcast <32 x i32> [[V1]] to <32 x float>
  // CHECK: [[F2:%.*]] = bitcast <32 x i32> [[V2]] to <32 x float>
  // CHECK: tail call <32 x float> @llvm.riscv.tt.sfp.cc.mad(<32 x float> poison, <32 x float> [[F0]], <32 x float> [[F1]], <32 x float> [[F2]], i32 1)
  OUT(__builtin_rvtt_sfpmad(V0, V1, V2, 1));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: [[V2:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 2)
  // CHECK: [[V3:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 3)
  // CHECK: [[F1:%.*]] = bitcast <32 x i32> [[V1]] to <32 x float>
  // CHECK: [[F2:%.*]] = bitcast <32 x i32> [[V2]] to <32 x float>
  // CHECK: [[F3:%.*]] = bitcast <32 x i32> [[V3]] to <32 x float>
  // CHECK: [[F0:%.*]] = bitcast <32 x i32> [[V0]] to <32 x float>
  // CHECK: tail call <32 x float> @llvm.riscv.tt.sfp.cc.mad(<32 x float> [[F0]], <32 x float> [[F1]], <32 x float> [[F2]], <32 x float> [[F3]], i32 1)
  OUT(__builtin_rvtt_sfpmad_lv(V0, V1, V2, V3, 1));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[F0:%.*]] = bitcast <32 x i32> [[V0]] to <32 x float>
  // CHECK: tail call <32 x float> @llvm.riscv.tt.sfp.cc.divp2(<32 x float> poison, <32 x float> [[F0]], i32 255, i32 1)
  OUT(__builtin_rvtt_sfpdivp2(buf, V0, -1, 0, 0, 1));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: [[F1:%.*]] = bitcast <32 x i32> [[V1]] to <32 x float>
  // CHECK: [[F0:%.*]] = bitcast <32 x i32> [[V0]] to <32 x float>
  // CHECK: tail call <32 x float> @llvm.riscv.tt.sfp.cc.divp2(<32 x float> [[F0]], <32 x float> [[F1]], i32 255, i32 1)
  OUT(__builtin_rvtt_sfpdivp2_lv(buf, V0, V1, -1, 0, 0, 1));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.cast.v32i32(<32 x i32> poison, <32 x i32> [[V0]], i32 3)
  OUT(__builtin_rvtt_sfpcast(V0, 3));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.cast.v32i32(<32 x i32> [[V0]], <32 x i32> [[V1]], i32 3)
  OUT(__builtin_rvtt_sfpcast_lv(V0, V1, 3));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[F0:%.*]] = bitcast <32 x i32> [[V0]] to <32 x float>
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.stochrnd.v32i32(<32 x i32> poison, <32 x float> [[F0]], i32 6, i32 0)
  OUT(__builtin_rvtt_sfpstochrnd(V0, 6, 0));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: [[F1:%.*]] = bitcast <32 x i32> [[V1]] to <32 x float>
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.stochrnd.v32i32(<32 x i32> [[V0]], <32 x float> [[F1]], i32 6, i32 0)
  OUT(__builtin_rvtt_sfpstochrnd_lv(V0, V1, 6, 0));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.stochrnd.descale.rand(<32 x i32> poison, <32 x i32> [[V0]], <32 x i32> [[V1]], i32 4, i32 1)
  OUT(__builtin_rvtt_sfpstochrnd_descale_v(V0, V1, 4, 1));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: [[V2:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 2)
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.stochrnd.descale.rand(<32 x i32> [[V0]], <32 x i32> [[V1]], <32 x i32> [[V2]], i32 4, i32 1)
  OUT(__builtin_rvtt_sfpstochrnd_descale_v_lv(V0, V1, V2, 4, 1));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.stochrnd.descale.i(<32 x i32> poison, <32 x i32> [[V0]], i32 7, i32 13, i32 0)
  OUT(__builtin_rvtt_sfpstochrnd_descale_i(buf, V0, 7, 0, 0, 5, 0));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.stochrnd.descale.i(<32 x i32> [[V0]], <32 x i32> [[V1]], i32 7, i32 13, i32 0)
  OUT(__builtin_rvtt_sfpstochrnd_descale_i_lv(buf, V0, V1, 7, 0, 0, 5, 0));
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.readconfig.v32i32(<32 x i32> poison, i32 15)
  OUT(__builtin_rvtt_sfpreadconfig(15));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.readconfig.v32i32(<32 x i32> [[V0]], i32 15)
  OUT(__builtin_rvtt_sfpreadconfig_lv(V0, 15));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: tail call void @llvm.riscv.tt.sfp.writeconfig.v32i32(<32 x i32> [[V0]], i32 14, i32 0)
  __builtin_rvtt_sfpwriteconfig_v(V0, 0, 14);
  // CHECK: tail call void @llvm.riscv.tt.sfp.writeconfig.i(i32 16256, i32 13, i32 1)
  __builtin_rvtt_sfpwriteconfig_i(buf, 0x3f80, 0, 0, 0, 13);
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.gt.v32i32(<32 x i32> poison, <32 x i32> [[V0]], <32 x i32> [[V1]], i32 8)
  OUT(__builtin_rvtt_sfpgt(V0, V1, 8));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: [[V2:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 2)
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.gt.v32i32(<32 x i32> [[V0]], <32 x i32> [[V1]], <32 x i32> [[V2]], i32 8)
  OUT(__builtin_rvtt_sfpgt_lv(V0, V1, V2, 8));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.le.v32i32(<32 x i32> poison, <32 x i32> [[V0]], <32 x i32> [[V1]], i32 8)
  OUT(__builtin_rvtt_sfple(V0, V1, 8));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: [[V2:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 2)
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.le.v32i32(<32 x i32> [[V0]], <32 x i32> [[V1]], <32 x i32> [[V2]], i32 8)
  OUT(__builtin_rvtt_sfple_lv(V0, V1, V2, 8));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.mul24(<32 x i32> poison, <32 x i32> [[V0]], <32 x i32> [[V1]], i32 1)
  OUT(__builtin_rvtt_sfpmul24(V0, V1, 1));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: [[V2:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 2)
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.mul24(<32 x i32> [[V0]], <32 x i32> [[V1]], <32 x i32> [[V2]], i32 1)
  OUT(__builtin_rvtt_sfpmul24_lv(V0, V1, V2, 1));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[F0:%.*]] = bitcast <32 x i32> [[V0]] to <32 x float>
  // CHECK: tail call <32 x float> @llvm.riscv.tt.sfp.cc.arecip(<32 x float> poison, <32 x float> [[F0]], i32 2)
  OUT(__builtin_rvtt_sfparecip(V0, 2));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: [[F1:%.*]] = bitcast <32 x i32> [[V1]] to <32 x float>
  // CHECK: [[F0:%.*]] = bitcast <32 x i32> [[V0]] to <32 x float>
  // CHECK: tail call <32 x float> @llvm.riscv.tt.sfp.cc.arecip(<32 x float> [[F0]], <32 x float> [[F1]], i32 2)
  OUT(__builtin_rvtt_sfparecip_lv(V0, V1, 2));
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.splat.v32i32(<32 x i32> poison, i32 100000)
  OUT(__builtin_rvtt_sfpxloadi(buf, 100000, 0, 0, 32 - 64));
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.loadi.v32i32(<32 x i32> poison, i32 2, i32 65531)
  OUT(__builtin_rvtt_sfpxloadi(buf, 0xfffb, 0, 0, -16));
  // CHECK: tail call <32 x i32> @llvm.riscv.tt.sfp.cc.loadi.v32i32(<32 x i32> poison, i32 4, i32 65531)
  OUT(__builtin_rvtt_sfpxloadi(buf, -5, 0, 0, 15));
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: tail call void @llvm.riscv.tt.sfp.writelreg.v32i32(<32 x i32> [[V1]], i32 7)
  OUT(__builtin_rvtt_sfpselect2(__builtin_rvtt_sfpconcat2(V0, V1), 1));
  // CHECK: tail call void @llvm.riscv.tt.sfp.writelreg.v32i32(<32 x i32> poison, i32 7)
  OUT(__builtin_rvtt_sfpnovalue());
  // CHECK: [[V0:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 0)
  // CHECK: [[V1:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 1)
  // CHECK: [[R2:%.*]] = tail call i32 @llvm.riscv.tt.sfp.cc.cmp.v32i32(<32 x i32> [[V0]], <32 x i32> [[V1]], i32 19)
  // CHECK: [[V2:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 2)
  // CHECK: [[V3:%.*]] = tail call <32 x i32> @llvm.riscv.tt.sfp.readlreg.v32i32(i32 3)
  // CHECK: [[R5:%.*]] = tail call i32 @llvm.riscv.tt.sfp.cc.cmp.v32i32(<32 x i32> [[V2]], <32 x i32> [[V3]], i32 48)
  // CHECK: [[R6:%.*]] = tail call i32 @llvm.riscv.tt.sfp.cc.logic(i32 [[R2]], i32 [[R5]], i32 1)
  // CHECK: tail call void @llvm.riscv.tt.sfp.cc.apply(i32 [[R6]])
  __builtin_rvtt_sfpxcond(0, 0, __builtin_rvtt_sfpxlogic(1, __builtin_rvtt_sfpxcmp(V0, V1, 0x13), __builtin_rvtt_sfpxcmp(V2, V3, 0x30)));
}
#ifdef __cplusplus
}
#endif
