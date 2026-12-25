; RUN: opt -S -passes=riscv-external-intrinsics < %s | FileCheck %s
; RUN: opt -S -passes='riscv-external-intrinsics<final>' < %s | FileCheck %s
; RUN: opt -S -O2 < %s | FileCheck %s --check-prefix=O2
; RUN: llc < %s | FileCheck %s --check-prefix=ASM
; RUN: llc -O0 < %s | FileCheck %s --check-prefix=ASM
; RUN: llc -enable-new-pm < %s | FileCheck %s --check-prefix=ASM

; Compilers for other languages can call an intrinsic that their own LLVM does
; not know as an external function with a reserved name.

target triple = "riscv32-unknown-unknown-elf"

; Dots become underscores in languages where names must be identifiers. Unused
; declarations do not matter, even if they are wrong.
declare i32 @__llvm_riscv_tt_grevi(i32, i32)
declare i32 @__llvm.riscv.tt.grevi(i32, i32)
declare void @__llvm_riscv_tt_push(i32)
declare void @__llvm_riscv_tt_push_const(i32)
declare void @__llvm_riscv_unused(ptr)

; CHECK-NOT: @__llvm

; CHECK-LABEL: define i32 @identifier(
; CHECK-NEXT:    %r = call i32 @llvm.riscv.tt.grevi(i32 %x, i32 5), !dbg
; CHECK-NEXT:    ret i32 %r
;
; ASM-LABEL: identifier:
; ASM: grevi a0, a0, 5
define i32 @identifier(i32 %x) #0 !dbg !4 {
  %r = call i32 @__llvm_riscv_tt_grevi(i32 noundef %x, i32 noundef 5) nounwind, !dbg !5
  ret i32 %r
}

; CHECK-LABEL: define i32 @dots(
; CHECK-NEXT:    %r = call i32 @llvm.riscv.tt.grevi(i32 %x, i32 6)
; CHECK-NEXT:    ret i32 %r
;
; ASM-LABEL: dots:
; ASM: grevi a0, a0, 6
define i32 @dots(i32 %x) #0 {
  %r = tail call i32 @__llvm.riscv.tt.grevi(i32 %x, i32 6)
  ret i32 %r
}

; CHECK-LABEL: define void @no_result(
; CHECK-NEXT:    call void @llvm.riscv.tt.push(i32 1)
; CHECK-NEXT:    call void @llvm.riscv.tt.push.const(i32 2)
;
; ASM-LABEL: no_result:
; ASM: .ttinsn 1
; ASM: .ttinsn 2
define void @no_result() #0 {
  call void @__llvm_riscv_tt_push(i32 1)
  call void @__llvm_riscv_tt_push_const(i32 2)
  ret void
}

; The optimizer sees the properties of the intrinsic.
; O2-LABEL: define {{.*}}void @unused_result(
; O2-NEXT:    ret void
define void @unused_result(i32 %x) #0 {
  %r = call i32 @__llvm_riscv_tt_grevi(i32 %x, i32 1)
  ret void
}

; CHECK-LABEL: define i32 @invoked(
; CHECK-NEXT:    %r = call i32 @llvm.riscv.tt.grevi(i32 %x, i32 2)
; CHECK-NEXT:    br label %ok
define i32 @invoked(i32 %x) #0 personality ptr null {
  %r = invoke i32 @__llvm_riscv_tt_grevi(i32 %x, i32 2) to label %ok unwind label %bad
ok:
  ret i32 %r
bad:
  %l = landingpad { ptr, i32 } cleanup
  unreachable
}

attributes #0 = { "target-cpu"="tt-bh-tensix" }

!llvm.dbg.cu = !{!0}
!llvm.module.flags = !{!3}
!0 = distinct !DICompileUnit(language: DW_LANG_C, file: !1, emissionKind: LineTablesOnly)
!1 = !DIFile(filename: "a.c", directory: "/")
!2 = !DISubroutineType(types: !{})
!3 = !{i32 2, !"Debug Info Version", i32 3}
!4 = distinct !DISubprogram(name: "identifier", file: !1, line: 1, type: !2, unit: !0, spFlags: DISPFlagDefinition)
!5 = !DILocation(line: 2, column: 3, scope: !4)
