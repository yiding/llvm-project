; RUN: not llc -mtriple=riscv32 -mcpu=tt-bh -filetype=null < %s 2>&1 \
; RUN:   | FileCheck %s --implicit-check-not=error:
; RUN: not llc -mtriple=riscv32 -mcpu=tt-bh -O0 -filetype=null < %s 2>&1 \
; RUN:   | FileCheck %s --implicit-check-not=error:
; RUN: not llc -mtriple=riscv32 -mattr=+v,+zvl1024b -filetype=null < %s 2>&1 \
; RUN:   | FileCheck %s --implicit-check-not=error:

; The SFPU functions on a CPU that has no SFPU. Functions that don't use them
; are not affected, even if they use the same types.

; CHECK: error: a.cc:7:3: in function f void (): the SFPU functions (llvm.riscv.tt.sfp.*) need a CPU with an SFPU, like tt-bh-tensix
define void @f() !dbg !4 {
  %a = call <32 x float> @llvm.riscv.tt.sfp.load(i32 3, i32 7, i32 0), !dbg !7
  %b = call { <32 x float>, <32 x float> } @llvm.riscv.tt.sfp.swap(<32 x float> %a, <32 x float> %a, i32 1), !dbg !7
  %c = extractvalue { <32 x float>, <32 x float> } %b, 1, !dbg !7
  call void @llvm.riscv.tt.sfp.store(<32 x float> %c, i32 3, i32 7, i32 0), !dbg !7
  ret void, !dbg !7
}

; CHECK: error: {{.*}}in function g void (): the SFPU functions
define void @g() {
  call void @llvm.riscv.tt.sfp.nop()
  ret void
}

define void @h(ptr %p) {
  %a = load <32 x float>, ptr %p
  %b = fadd <32 x float> %a, %a
  store <32 x float> %b, ptr %p
  ret void
}

!llvm.dbg.cu = !{!0}
!llvm.module.flags = !{!2, !3}
!0 = distinct !DICompileUnit(language: DW_LANG_C_plus_plus, file: !1, emissionKind: FullDebug)
!1 = !DIFile(filename: "a.cc", directory: "/")
!2 = !{i32 7, !"Dwarf Version", i32 5}
!3 = !{i32 2, !"Debug Info Version", i32 3}
!4 = distinct !DISubprogram(name: "f", file: !1, line: 6, type: !5, unit: !0, spFlags: DISPFlagDefinition)
!5 = !DISubroutineType(types: !6)
!6 = !{null}
!7 = !DILocation(line: 7, column: 3, scope: !4)
