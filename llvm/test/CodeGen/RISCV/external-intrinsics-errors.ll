; RUN: not opt -S -passes='riscv-external-intrinsics<final>' < %s 2>&1 | FileCheck %s
; RUN: not llc -filetype=null < %s 2>&1 | FileCheck %s

; Mistakes which do not depend on optimization are found by the first run.
; RUN: not opt -passes=riscv-external-intrinsics -disable-output < %s 2>&1 | FileCheck %s --check-prefix=EARLY
; EARLY: unknown intrinsic
; EARLY-NOT: argument 2 must be a constant

target triple = "riscv32-unknown-unknown-elf"

declare i32 @__llvm_riscv_tt_grevi(i32, i32)
declare i32 @__llvm.riscv.tt.grevi(i32, ptr)
declare i32 @__llvm_riscv_tt_no_such(i32)
declare i32 @__llvm_riscv_brev8_i32(i64)
declare i32 @__llvm_riscv_brev8(i32)
declare i32 @__llvm_riscv_brev8_x7(i32)
declare void @__llvm_riscv_brev8_v32f32(ptr, ptr)
declare i32 @"__llvm.riscv.tt.push"(i32)
declare void @__llvm_riscv_tt_push(i32, ...)

; CHECK: error: b.c:7:3: in function variable i32 (i32, i32): cannot use '__llvm_riscv_tt_grevi' as the intrinsic 'llvm.riscv.tt.grevi': argument 2 must be a constant, but its value is not known at compile time
define i32 @variable(i32 %x, i32 %c) #0 !dbg !4 {
  %r = call i32 @__llvm_riscv_tt_grevi(i32 %x, i32 %c), !dbg !5
  ret i32 %r
}

; CHECK: in function out_of_range i32 (i32): cannot use '__llvm_riscv_tt_grevi' as the intrinsic 'llvm.riscv.tt.grevi': argument 2 is 32, which is not in the range [0,32)
define i32 @out_of_range(i32 %x) #0 {
  %r = call i32 @__llvm_riscv_tt_grevi(i32 %x, i32 32)
  ret i32 %r
}

; CHECK: in function constant_in_memory i32 (i32, ptr): cannot use '__llvm.riscv.tt.grevi' as the intrinsic 'llvm.riscv.tt.grevi': argument 2 must be a constant and cannot be passed as ptr
define i32 @constant_in_memory(i32 %x, ptr %p) #0 {
  %r = call i32 @__llvm.riscv.tt.grevi(i32 %x, ptr %p)
  ret i32 %r
}

; This is only reported once.
; CHECK: in function unknown i32 (i32): cannot use '__llvm_riscv_tt_no_such' as the intrinsic 'llvm.riscv.tt.no.such': unknown intrinsic
; CHECK-NOT: no_such
define i32 @unknown(i32 %x) #0 {
  %r = call i32 @__llvm_riscv_tt_no_such(i32 %x)
  %s = call i32 @__llvm_riscv_tt_no_such(i32 %r)
  ret i32 %s
}

; CHECK: in function wrong_type i32 (i64): cannot use '__llvm_riscv_brev8_i32' as the intrinsic 'llvm.riscv.brev8.i32': declared as 'i32 (i64)', but the intrinsic is 'i32 (i32)'
define i32 @wrong_type(i64 %x) #0 {
  %r = call i32 @__llvm_riscv_brev8_i32(i64 %x)
  ret i32 %r
}

; CHECK: in function no_suffix {{.*}}: the name needs 1 type suffix, but has 0
define i32 @no_suffix(i32 %x) #0 {
  %r = call i32 @__llvm_riscv_brev8(i32 %x)
  ret i32 %r
}

; CHECK: in function bad_suffix {{.*}}: unknown type at '.x7' in the name
define i32 @bad_suffix(i32 %x) #0 {
  %r = call i32 @__llvm_riscv_brev8_x7(i32 %x)
  ret i32 %r
}

; CHECK: in function invalid_overload {{.*}}: invalid overload types:
define void @invalid_overload(ptr %x) #0 {
  call void @__llvm_riscv_brev8_v32f32(ptr %x, ptr %x)
  ret void
}

; CHECK: in function wrong_result {{.*}}: declared as 'i32 (i32)', but the intrinsic is 'void (i32)'
define i32 @wrong_result(i32 %x) #0 {
  %r = call i32 @"__llvm.riscv.tt.push"(i32 %x)
  ret i32 %r
}

; CHECK: in function variadic {{.*}}: declared as 'void (i32, ...)', but the intrinsic is 'void (i32)'
define void @variadic(i32 %x) #0 {
  call void (i32, ...) @__llvm_riscv_tt_push(i32 %x)
  ret void
}

attributes #0 = { "target-cpu"="tt-bh-tensix" }

!llvm.dbg.cu = !{!0}
!llvm.module.flags = !{!3}
!0 = distinct !DICompileUnit(language: DW_LANG_C, file: !1, emissionKind: LineTablesOnly)
!1 = !DIFile(filename: "b.c", directory: "/")
!2 = !DISubroutineType(types: !{})
!3 = !{i32 2, !"Debug Info Version", i32 3}
!4 = distinct !DISubprogram(name: "variable", file: !1, line: 6, type: !2, unit: !0, spFlags: DISPFlagDefinition)
!5 = !DILocation(line: 7, column: 3, scope: !4)
