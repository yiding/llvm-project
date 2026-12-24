// RUN: %clang_cc1 -triple riscv32-unknown-elf -target-cpu tt-bh -std=c++17 -emit-llvm -o - %s | FileCheck %s

// The names are those of Tenstorrent's GCC.

#define L1 __attribute__((rvtt_l1_ptr))
#define REG __attribute__((rvtt_reg_ptr))
typedef __UINT32_TYPE__ uint32_t;

// CHECK-DAG: define {{.*}} @_Z5plainPm(
void plain(uint32_t *) {}
// CHECK-DAG: define {{.*}} @_Z2l1U11rvtt_l1_ptrPm(
void l1(uint32_t L1 *) {}
// CHECK-DAG: define {{.*}} @_Z3regU12rvtt_reg_ptrPVm(
void reg(volatile uint32_t REG *) {}
// CHECK-DAG: define {{.*}} @_Z4bothU12rvtt_reg_ptrU11rvtt_l1_ptrPm(
void both(uint32_t L1 *REG p) {}
// CHECK-DAG: define {{.*}} @_Z5outerU11rvtt_l1_ptrPPm(
void outer(uint32_t L1 **) {}
// CHECK-DAG: define {{.*}} @_Z5innerPU11rvtt_l1_ptrPm(
void inner(uint32_t *L1 *) {}
// CHECK-DAG: define {{.*}} @_Z10constInnerPU11rvtt_l1_ptrKPm(
void constInner(uint32_t *const L1 *) {}
// Substitutions are per type.
// CHECK-DAG: define {{.*}} @_Z5substU11rvtt_l1_ptrPmS0_S_U12rvtt_reg_ptrS_(
void subst(uint32_t L1 *, uint32_t L1 *, uint32_t *, uint32_t REG *) {}
// CHECK-DAG: define {{.*}} @_Z3refRU11rvtt_l1_ptrPm(
void ref(uint32_t *L1 &) {}
struct S {
  uint32_t *L1 member(char L1 *);
};
// CHECK-DAG: define {{.*}} @_ZN1S6memberEU11rvtt_l1_ptrPc(
uint32_t *L1 S::member(char L1 *) { return nullptr; }

template <class T> void t(T) {}
// CHECK-DAG: define {{.*}} @_Z1tIPmEvT_(
template void t<uint32_t *>(uint32_t *);
// CHECK-DAG: define {{.*}} @_Z1tIU11rvtt_l1_ptrPmEvT_(
template void t<uint32_t L1 *>(uint32_t L1 *);
