; RUN: not llc -mtriple=riscv32 -mattr=+xtttensixbh -filetype=null < %s 2>&1 | FileCheck %s --implicit-check-not=error:
; RUN: not llc -mtriple=riscv32 -mattr=+xtttensixbh -O0 -filetype=null < %s 2>&1 | FileCheck %s --implicit-check-not=error:

; Operations for all lanes can't be used in a function where lanes may be
; disabled. The usual reason is inlining, so mention both places.

; CHECK: error: all.h:5:3: in function mixed void (): an SFPU operation for all lanes (llvm.riscv.tt.sfp.load) can't be in the same function as one that depends on the lane flags (llvm.riscv.tt.sfp.cc.load at masked.h:7:9)
define void @mixed() !dbg !5 {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load(i32 4, i32 7, i32 0), !dbg !8
  %b = call <32 x i32> @llvm.riscv.tt.sfp.cc.load(<32 x i32> poison, i32 4, i32 7, i32 0), !dbg !9
  call void @llvm.riscv.tt.sfp.store(<32 x i32> %a, i32 4, i32 7, i32 2), !dbg !8
  call void @llvm.riscv.tt.sfp.store(<32 x i32> %b, i32 4, i32 7, i32 4), !dbg !9
  ret void, !dbg !8
}

; CHECK: error: <unknown>:0:0: in function unknown void (): an SFPU operation for all lanes (llvm.riscv.tt.sfp.splat) can't be in the same function as one that depends on the lane flags (llvm.riscv.tt.sfp.cc.pushc)
define void @unknown() {
  call void @llvm.riscv.tt.sfp.cc.pushc(i32 0)
  %a = call <32 x i32> @llvm.riscv.tt.sfp.splat(i32 1)
  call void @llvm.riscv.tt.sfp.store(<32 x i32> %a, i32 4, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.cc.popc(i32 0)
  ret void
}

; Stores, configuration and these are the same for both.
define void @neutral() {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.readlreg(i32 9)
  call void @llvm.riscv.tt.sfp.nop()
  call void @llvm.riscv.tt.sfp.cc.setcc(<32 x i32> %a, i32 0)
  call void @llvm.riscv.tt.sfp.store(<32 x i32> %a, i32 4, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.cc.encc(i32 3, i32 10)
  ret void
}

!llvm.dbg.cu = !{!0}
!llvm.module.flags = !{!3, !4}
!0 = distinct !DICompileUnit(language: DW_LANG_C_plus_plus, file: !1, isOptimized: true, emissionKind: FullDebug)
!1 = !DIFile(filename: "test.cpp", directory: "/")
!2 = !DIFile(filename: "all.h", directory: "/")
!3 = !{i32 7, !"Dwarf Version", i32 4}
!4 = !{i32 2, !"Debug Info Version", i32 3}
!5 = distinct !DISubprogram(name: "mixed", file: !1, line: 1, type: !6, unit: !0, spFlags: DISPFlagDefinition)
!6 = !DISubroutineType(types: !7)
!7 = !{null}
!8 = !DILocation(line: 5, column: 3, scope: !10)
!9 = !DILocation(line: 7, column: 9, scope: !11)
!10 = !DILexicalBlockFile(scope: !5, file: !2, discriminator: 0)
!11 = !DILexicalBlockFile(scope: !5, file: !12, discriminator: 0)
!12 = !DIFile(filename: "masked.h", directory: "/")
