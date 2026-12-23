; RUN: not llc -mtriple=riscv32 -mcpu=tt-bh -filetype=null < %s 2>&1 | FileCheck %s
; RUN: not llc -mtriple=riscv32 -mcpu=tt-bh -filetype=null -O0 < %s 2>&1 | FileCheck %s
; RUN: not llc -mtriple=riscv32 -mcpu=tt-bh -filetype=null -enable-new-pm < %s 2>&1 | FileCheck %s
; RUN: llc -mtriple=riscv32 -mcpu=tt-bh -mattr=-no-atomic-libcalls < %s | FileCheck %s --check-prefix=LIBCALL

; The baby cores share memory with other cores and have AMOs, but no lr/sc or
; compare-and-swap. Library functions for the rest could not be correct, so using
; it is an error, unless the user asks for the usual calls.

; CHECK: error: d.c:7:3: in function cmpxchg i32 (ptr, i32, i32): atomic compare-and-swap is not supported: this CPU has no instruction for it, and it cannot be emulated correctly while other cores use the same memory
; LIBCALL: call __sync_val_compare_and_swap_4
define i32 @cmpxchg(ptr %p, i32 %a, i32 %b) !dbg !4 {
  %r = cmpxchg ptr %p, i32 %a, i32 %b seq_cst seq_cst, !dbg !5
  %v = extractvalue { i32, i1 } %r, 0
  ret i32 %v
}

;; One error is enough for several operations from the same place, as from the
;; memory orderings of compare_exchange in Rust.
; CHECK-EMPTY:
; CHECK-NEXT: in function cmpxchg_twice i32 (ptr, i32, i32): atomic compare-and-swap is not supported
define i32 @cmpxchg_twice(ptr %p, i32 %a, i32 %b) !dbg !6 {
  %r = cmpxchg ptr %p, i32 %a, i32 %b seq_cst seq_cst, !dbg !7
  %s = cmpxchg ptr %p, i32 %b, i32 %a acquire acquire, !dbg !7
  %v = extractvalue { i32, i1 } %s, 0
  ret i32 %v
}

; CHECK-EMPTY:
; CHECK-NEXT: in function nand i32 (ptr, i32): atomic nand of 4 bytes is not supported
; LIBCALL: call __sync_fetch_and_nand_4
define i32 @nand(ptr %p, i32 %a) {
  %r = atomicrmw nand ptr %p, i32 %a monotonic
  ret i32 %r
}

; CHECK: in function add8 i8 (ptr, i8): atomic add of 1 byte is not supported
; LIBCALL: call __sync_fetch_and_add_1
define i8 @add8(ptr %p, i8 %a) {
  %r = atomicrmw add ptr %p, i8 %a monotonic
  ret i8 %r
}

; CHECK: in function max16 i16 (ptr, i16): atomic max of 2 bytes is not supported
; LIBCALL: call __sync_fetch_and_max_2
define i16 @max16(ptr %p, i16 %a) {
  %r = atomicrmw max ptr %p, i16 %a monotonic
  ret i16 %r
}

; CHECK: in function xchg8 i8 (ptr, i8): atomic xchg of 1 byte is not supported
; LIBCALL: call __sync_lock_test_and_set_1
define i8 @xchg8(ptr %p, i8 %a) {
  %r = atomicrmw xchg ptr %p, i8 %a monotonic
  ret i8 %r
}

; CHECK: in function fadd float (ptr, float): atomic fadd of 4 bytes is not supported
; LIBCALL: call __sync_val_compare_and_swap_4
define float @fadd(ptr %p, float %a) {
  %r = atomicrmw fadd ptr %p, float %a monotonic
  ret float %r
}

; CHECK: in function load64 i64 (ptr): atomic load of 8 bytes is not supported
; LIBCALL: call __atomic_load_8
define i64 @load64(ptr %p) {
  %r = load atomic i64, ptr %p monotonic, align 8
  ret i64 %r
}

; CHECK: in function store64 void (ptr, i64): atomic store of 8 bytes is not supported
; LIBCALL: __atomic_store_8
define void @store64(ptr %p, i64 %a) {
  store atomic i64 %a, ptr %p release, align 8
  ret void
}

; CHECK: in function add64 i64 (ptr, i64): atomic operation of 8 bytes is not supported
; LIBCALL: call __atomic_fetch_add_8
define i64 @add64(ptr %p, i64 %a) {
  %r = atomicrmw add ptr %p, i64 %a monotonic
  ret i64 %r
}

; CHECK: in function misaligned i32 (ptr): misaligned atomic load is not supported
; LIBCALL: call __atomic_load
define i32 @misaligned(ptr %p) {
  %r = load atomic i32, ptr %p monotonic, align 2
  ret i32 %r
}

!llvm.dbg.cu = !{!0}
!llvm.module.flags = !{!3}
!0 = distinct !DICompileUnit(language: DW_LANG_C, file: !1, emissionKind: LineTablesOnly)
!1 = !DIFile(filename: "d.c", directory: "/")
!2 = !DISubroutineType(types: !{})
!3 = !{i32 2, !"Debug Info Version", i32 3}
!4 = distinct !DISubprogram(name: "cmpxchg", file: !1, line: 6, type: !2, unit: !0, spFlags: DISPFlagDefinition)
!5 = !DILocation(line: 7, column: 3, scope: !4)
!6 = distinct !DISubprogram(name: "cmpxchg_twice", file: !1, line: 9, type: !2, unit: !0, spFlags: DISPFlagDefinition)
!7 = !DILocation(line: 10, column: 3, scope: !6)
