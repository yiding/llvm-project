// tt-metal reads and writes byte arrays through uint32_t pointers. The cores have
// no misaligned accesses, so variables get the alignment that GCC gives them.

// RUN: %clang_cc1 -triple riscv32-unknown-elf -target-cpu tt-bh -std=c++17 -emit-llvm -o - %s | FileCheck %s --check-prefixes=CHECK,TT
// RUN: %clang_cc1 -triple riscv32-unknown-elf -std=c++17 -emit-llvm -o - %s | FileCheck %s --check-prefixes=CHECK,OTHER

// TT-DAG: @bytes = global [20 x i8] zeroinitializer, align 4
// OTHER-DAG: @bytes = global [20 x i8] zeroinitializer, align 1
unsigned char bytes[20];
// TT-DAG: @shorts = global [3 x i16] zeroinitializer, align 4
// OTHER-DAG: @shorts = global [3 x i16] zeroinitializer, align 2
short shorts[3];
struct S { char c[5]; };
// TT-DAG: @object = global %struct.S zeroinitializer, align 4
S object;
// TT-DAG: @shared = linkonce_odr global [6 x i8] zeroinitializer, comdat, align 4
inline char shared[6];
// TT-DAG: @.str = private unnamed_addr constant [7 x i8] c"string\00", align 4
// OTHER-DAG: @.str = private unnamed_addr constant [7 x i8] c"string\00", align 1
const char *string() { return "string"; }

// Not where another compiler may have chosen the alignment, or the program asks for one.
// CHECK-DAG: @elsewhere = external global [8 x i8], align 1
extern char elsewhere[8];
// CHECK-DAG: @asked = global [8 x i8] zeroinitializer, align 2
__attribute__((aligned(2))) char asked[8];
// CHECK-DAG: @scalar = global i8 0, align 1
char scalar;
static_assert(alignof(S) == 1 && __alignof__(bytes) == 1);

void use(void *, void *);
// CHECK-LABEL: define {{.*}} @_Z6localsv(
void locals() {
  // TT: alloca [5 x i8], align 4
  // OTHER: alloca [5 x i8], align 1
  // CHECK: alloca i8, align 1
  char array[5], c;
  use(array, &c);
  elsewhere[0] = shared[0];
}
