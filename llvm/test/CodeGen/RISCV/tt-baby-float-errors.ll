; RUN: not llc -mtriple=riscv32 -mcpu=tt-bh -mattr=+f -filetype=null < %s 2>&1 \
; RUN:   | FileCheck %s

; CHECK: error: d.c:2:3: in function set_rounding void (): changing the rounding mode is not supported: this CPU always rounds to nearest
define void @set_rounding() !dbg !4 {
  call void @llvm.set.rounding(i32 0), !dbg !5
  ret void
}

; CHECK: error: {{.*}} in function set_rounding_unknown void (i32): changing the rounding mode is not supported
define void @set_rounding_unknown(i32 %mode) {
  call void @llvm.set.rounding(i32 %mode)
  ret void
}

; Inline assembly is checked too.
; CHECK: error: instruction requires the following: floating-point division and square root, which this CPU doesn't have
; CHECK: fdiv.s
define float @asm(float %a, float %b) {
  %r = call float asm "fdiv.s $0, $1, $2", "=f,f,f"(float %a, float %b)
  ret float %r
}

!llvm.dbg.cu = !{!0}
!llvm.module.flags = !{!3}
!0 = distinct !DICompileUnit(language: DW_LANG_C, file: !1, emissionKind: LineTablesOnly)
!1 = !DIFile(filename: "d.c", directory: "/")
!2 = !DISubroutineType(types: !{})
!3 = !{i32 2, !"Debug Info Version", i32 3}
!4 = distinct !DISubprogram(name: "set_rounding", file: !1, line: 1, type: !2, unit: !0, spFlags: DISPFlagDefinition)
!5 = !DILocation(line: 2, column: 3, scope: !4)
