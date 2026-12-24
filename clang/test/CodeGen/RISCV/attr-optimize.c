// RUN: %clang_cc1 -triple riscv32 -O2 -verify -emit-llvm -o - %s | FileCheck %s
// RUN: %clang_cc1 -triple x86_64 -O2 -verify=other -fsyntax-only %s

// CHECK: define {{.*}} @size({{.*}} #[[SIZE:[0-9]+]]
__attribute__((optimize("Os"))) int size(int x) { return x; } // other-warning {{unknown attribute 'optimize' ignored}}
// CHECK: define {{.*}} @noTables({{.*}} #[[NOTABLES:[0-9]+]]
__attribute__((noinline, optimize("no-jump-tables"))) int noTables(int x) { return x; } // other-warning {{unknown attribute 'optimize' ignored}}
// CHECK: define {{.*}} @both({{.*}} #[[BOTH:[0-9]+]]
[[gnu::optimize("-Os", "-fno-jump-tables")]] int both(int x) { return x; } // other-warning {{unknown attribute 'gnu::optimize' ignored}}
// CHECK: define {{.*}} @tables({{.*}} #[[TABLES:[0-9]+]]
__attribute__((optimize("jump-tables"))) int tables(int x) { return x; } // other-warning {{unknown attribute 'optimize' ignored}}
// CHECK: define {{.*}} @others({{.*}} #[[TABLES]]
__attribute__((optimize("O3", 2))) int others(int x) { return x; } // other-warning {{unknown attribute 'optimize' ignored}} \
  // expected-warning {{optimization option '"O3"' in attribute 'optimize' ignored}} expected-warning {{optimization option '2' in attribute 'optimize' ignored}}

__attribute__((optimize("Os"))) int variable; // expected-warning {{'optimize' attribute only applies to functions}} other-warning {{unknown attribute 'optimize' ignored}}

// CHECK: attributes #[[SIZE]] = {{{.*}} optsize
// CHECK-NOT: "no-jump-tables"
// CHECK: attributes #[[NOTABLES]] = {{{.*}}"no-jump-tables"="true"
// CHECK: attributes #[[BOTH]] = {{{.*}} optsize {{.*}}"no-jump-tables"="true"
