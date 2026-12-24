; RUN: not llc -mtriple=riscv32 -mattr=+xtttensixbh -filetype=null < %s 2>&1 | FileCheck %s --implicit-check-not=error:

; The operations are often in functions of a library, so errors also tell where
; these were inlined.

; CHECK: error: lib.h:5:3: in function memory void (): SFPU values can't be loaded from or stored to memory, and must stay in registers (inlined at lib.h:9, kernel.cpp:19)
; CHECK: error: kernel.cpp:19:3: in function caller void (): SFPU values can't be passed to or returned from a function that is not inlined
; CHECK: error: kernel.cpp:19:3: in function callee void (ptr, <32 x i32>): SFPU values can't be passed to or returned from a function that is not inlined
; CHECK: error: lib.h:5:3: SFPU values can't be live across a call, as it can overwrite all SFPU registers (inlined at kernel.cpp:19) in function 'across_call'
; CHECK: error: kernel.cpp:19:3: in function caller void (): SFPU values can't be passed to or returned from a function that is not inlined
; CHECK: error: kernel.cpp:10:0: in function callee void (ptr, <32 x i32>): SFPU values can't be passed to or returned from a function that is not inlined
; CHECK: error: kernel.cpp:30:0: in function argument void (<32 x i32>): SFPU values can't be passed to or returned from a function that is not inlined

define void @memory() !dbg !4 {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load(i32 4, i32 7, i32 0), !dbg !12
  store <32 x i32> %a, ptr @x, !dbg !10
  ret void
}
@x = external global <32 x i32>

define void @across_call() !dbg !15 {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load(i32 4, i32 7, i32 0), !dbg !18
  call void @g(), !dbg !11
  call void @llvm.riscv.tt.sfp.store(<32 x i32> %a, i32 4, i32 7, i32 0), !dbg !18
  ret void
}
declare void @g()

; Some frontends pass and return large vectors in memory. What is wrong is the
; call, which has another error if a value is also passed directly.
define void @caller() !dbg !16 {
  %p = alloca <32 x i32>
  call void @callee(ptr %p, <32 x i32> poison), !dbg !20
  %a = load <32 x i32>, ptr %p, !dbg !20
  call void @llvm.riscv.tt.sfp.store(<32 x i32> %a, i32 4, i32 7, i32 0), !dbg !20
  ret void
}

define internal void @callee(ptr %p, <32 x i32> %b) !dbg !17 {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load(i32 4, i32 7, i32 0), !dbg !21
  store <32 x i32> %a, ptr %p, !dbg !21
  ret void
}

; An argument has no place, so the error has that of the function.
define void @argument(<32 x i32> %a) !dbg !7 {
  ret void
}

!llvm.dbg.cu = !{!0}
!llvm.module.flags = !{!2, !3}
!0 = distinct !DICompileUnit(language: DW_LANG_C_plus_plus, file: !1, isOptimized: true, emissionKind: FullDebug)
!1 = !DIFile(filename: "kernel.cpp", directory: "/")
!2 = !{i32 2, !"Dwarf Version", i32 5}
!3 = !{i32 2, !"Debug Info Version", i32 3}
!4 = distinct !DISubprogram(name: "kernel", scope: !1, file: !1, line: 10, scopeLine: 10, type: !8, unit: !0, spFlags: DISPFlagDefinition)
!5 = distinct !DISubprogram(name: "inner", scope: !6, file: !6, line: 4, type: !8, unit: !0, spFlags: DISPFlagDefinition)
!6 = !DIFile(filename: "lib.h", directory: "/")
!7 = distinct !DISubprogram(name: "argument", scope: !1, file: !1, line: 30, scopeLine: 30, type: !8, unit: !0, spFlags: DISPFlagDefinition)
!8 = !DISubroutineType(types: !9)
!9 = !{null}
!10 = !DILocation(line: 5, column: 3, scope: !5, inlinedAt: !13)
!11 = !DILocation(line: 5, column: 3, scope: !5, inlinedAt: !18)
!12 = distinct !DILocation(line: 19, column: 3, scope: !4)
!13 = distinct !DILocation(line: 9, column: 3, scope: !14, inlinedAt: !12)
!14 = distinct !DISubprogram(name: "outer", scope: !6, file: !6, line: 8, type: !8, unit: !0, spFlags: DISPFlagDefinition)
!15 = distinct !DISubprogram(name: "across_call", scope: !1, file: !1, line: 10, scopeLine: 10, type: !8, unit: !0, spFlags: DISPFlagDefinition)
!16 = distinct !DISubprogram(name: "caller", scope: !1, file: !1, line: 10, scopeLine: 10, type: !8, unit: !0, spFlags: DISPFlagDefinition)
!17 = distinct !DISubprogram(name: "callee", scope: !1, file: !1, line: 10, scopeLine: 10, type: !8, unit: !0, spFlags: DISPFlagDefinition)
!18 = distinct !DILocation(line: 19, column: 3, scope: !15)
!20 = !DILocation(line: 19, column: 3, scope: !16)
!21 = !DILocation(line: 19, column: 3, scope: !17)
