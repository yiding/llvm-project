; RUN: not llc -mtriple=riscv32 -mattr=+xtttensixbh -filetype=null < %s 2>&1 | FileCheck %s --implicit-check-not=error:
; RUN: not llc -mtriple=riscv32 -mattr=+xtttensixbh -regalloc=basic -filetype=null < %s 2>&1 | FileCheck %s --implicit-check-not=error:

; There is nowhere to spill to, so tell which line has too many values.

; CHECK: error: kernel.cpp:19:3: too many SFPU values live here (9, at most 8)
define void @nine() !dbg !4 {
  %v0 = call <32 x i32> @llvm.riscv.tt.sfp.load(i32 4, i32 7, i32 0), !dbg !100
  %v1 = call <32 x i32> @llvm.riscv.tt.sfp.load(i32 4, i32 7, i32 2), !dbg !101
  %v2 = call <32 x i32> @llvm.riscv.tt.sfp.load(i32 4, i32 7, i32 4), !dbg !102
  %v3 = call <32 x i32> @llvm.riscv.tt.sfp.load(i32 4, i32 7, i32 6), !dbg !103
  %v4 = call <32 x i32> @llvm.riscv.tt.sfp.load(i32 4, i32 7, i32 8), !dbg !104
  %v5 = call <32 x i32> @llvm.riscv.tt.sfp.load(i32 4, i32 7, i32 10), !dbg !105
  %v6 = call <32 x i32> @llvm.riscv.tt.sfp.load(i32 4, i32 7, i32 12), !dbg !106
  %v7 = call <32 x i32> @llvm.riscv.tt.sfp.load(i32 4, i32 7, i32 14), !dbg !107
  %v8 = call <32 x i32> @llvm.riscv.tt.sfp.load(i32 4, i32 7, i32 16), !dbg !108
  call void @llvm.riscv.tt.sfp.store(<32 x i32> %v0, i32 4, i32 7, i32 0), !dbg !120
  call void @llvm.riscv.tt.sfp.store(<32 x i32> %v1, i32 4, i32 7, i32 2), !dbg !121
  call void @llvm.riscv.tt.sfp.store(<32 x i32> %v2, i32 4, i32 7, i32 4), !dbg !122
  call void @llvm.riscv.tt.sfp.store(<32 x i32> %v3, i32 4, i32 7, i32 6), !dbg !123
  call void @llvm.riscv.tt.sfp.store(<32 x i32> %v4, i32 4, i32 7, i32 8), !dbg !124
  call void @llvm.riscv.tt.sfp.store(<32 x i32> %v5, i32 4, i32 7, i32 10), !dbg !125
  call void @llvm.riscv.tt.sfp.store(<32 x i32> %v6, i32 4, i32 7, i32 12), !dbg !126
  call void @llvm.riscv.tt.sfp.store(<32 x i32> %v7, i32 4, i32 7, i32 14), !dbg !127
  call void @llvm.riscv.tt.sfp.store(<32 x i32> %v8, i32 4, i32 7, i32 16), !dbg !128
  ret void
}

; CHECK: error: kernel.cpp:51:3: SFPU values can't be live across a call, as it can overwrite all SFPU registers
define void @across_call() !dbg !5 {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load(i32 4, i32 7, i32 0), !dbg !150
  call void @g(), !dbg !151
  call void @llvm.riscv.tt.sfp.store(<32 x i32> %a, i32 4, i32 7, i32 0), !dbg !152
  ret void
}
declare void @g()

!llvm.dbg.cu = !{!0}
!llvm.module.flags = !{!2, !3}
!0 = distinct !DICompileUnit(language: DW_LANG_C_plus_plus, file: !1, isOptimized: true, emissionKind: FullDebug)
!1 = !DIFile(filename: "kernel.cpp", directory: "/")
!2 = !{i32 2, !"Dwarf Version", i32 5}
!3 = !{i32 2, !"Debug Info Version", i32 3}
!4 = distinct !DISubprogram(name: "nine", scope: !1, file: !1, line: 10, type: !6, unit: !0, spFlags: DISPFlagDefinition)
!5 = distinct !DISubprogram(name: "across_call", scope: !1, file: !1, line: 49, type: !6, unit: !0, spFlags: DISPFlagDefinition)
!6 = !DISubroutineType(types: !7)
!7 = !{null}
!100 = !DILocation(line: 11, column: 3, scope: !4)
!101 = !DILocation(line: 12, column: 3, scope: !4)
!102 = !DILocation(line: 13, column: 3, scope: !4)
!103 = !DILocation(line: 14, column: 3, scope: !4)
!104 = !DILocation(line: 15, column: 3, scope: !4)
!105 = !DILocation(line: 16, column: 3, scope: !4)
!106 = !DILocation(line: 17, column: 3, scope: !4)
!107 = !DILocation(line: 18, column: 3, scope: !4)
!108 = !DILocation(line: 19, column: 3, scope: !4)
!120 = !DILocation(line: 31, column: 3, scope: !4)
!121 = !DILocation(line: 32, column: 3, scope: !4)
!122 = !DILocation(line: 33, column: 3, scope: !4)
!123 = !DILocation(line: 34, column: 3, scope: !4)
!124 = !DILocation(line: 35, column: 3, scope: !4)
!125 = !DILocation(line: 36, column: 3, scope: !4)
!126 = !DILocation(line: 37, column: 3, scope: !4)
!127 = !DILocation(line: 38, column: 3, scope: !4)
!128 = !DILocation(line: 39, column: 3, scope: !4)
!150 = !DILocation(line: 50, column: 3, scope: !5)
!151 = !DILocation(line: 51, column: 3, scope: !5)
!152 = !DILocation(line: 52, column: 3, scope: !5)
