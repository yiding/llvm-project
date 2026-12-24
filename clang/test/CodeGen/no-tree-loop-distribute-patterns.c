// RUN: %clang_cc1 -triple riscv32 -O2 -fno-tree-loop-distribute-patterns -emit-llvm -o - %s | FileCheck %s --check-prefixes=CHECK,NO
// RUN: %clang_cc1 -triple riscv32 -O2 -emit-llvm -o - %s | FileCheck %s --check-prefixes=CHECK,YES
// RUN: %clang --target=riscv32-unknown-elf -### -c %s -fno-tree-loop-distribute-patterns 2>&1 | FileCheck --check-prefix=DRIVER %s
// DRIVER: "-cc1"{{.*}} "-fno-tree-loop-distribute-patterns"

typedef __SIZE_TYPE__ size_t;
void *memset(void *, int, size_t);

// Loops don't become calls,
// CHECK-LABEL: define {{.*}} @loop(
// NO-NOT: @llvm.memset
// YES: @llvm.memset
// CHECK: ret void
void loop(int *p, int n) {
  for (int i = 0; i < n; ++i)
    p[i] = 0;
}

// but the builtins are still known.
// CHECK-LABEL: define {{.*}} @builtin(
// CHECK: store i32 0
// CHECK: ret void
void builtin(int *p) { memset(p, 0, 4); }

// The attributes make this work for link time optimization.
// NO: "no-builtin-memcpy" "no-builtin-memmove" "no-builtin-memset"
// YES-NOT: "no-builtin-mem
