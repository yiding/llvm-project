; RUN: split-file %s %t
; RUN: not llc -mtriple=riscv32 -mcpu=tt-bh -filetype=null < %t/errors.ll 2>&1 | FileCheck %t/errors.ll --implicit-check-not=error:
; RUN: not llc -mtriple=riscv32 -mcpu=tt-bh -filetype=null < %t/interrupt.ll 2>&1 | FileCheck %t/interrupt.ll --implicit-check-not=error:
; RUN: llc -mtriple=riscv32 -mcpu=tt-bh -mattr=-no-amo-on-local-data < %t/errors.ll | FileCheck %t/errors.ll --check-prefix=OFF
; RUN: llc -mtriple=riscv32 -mcpu=tt-bh -mattr=-no-amo-on-local-data < %t/interrupt.ll | FileCheck %t/interrupt.ll --check-prefix=OFF

;--- errors.ll
@elsewhere = external global i32
@word = global i32 0

; CHECK: error: {{.*}}: in function declared i32 (): atomic operation on 'elsewhere' is not supported: it is not defined here, and probably in the core's local data memory, where atomic instructions hang the core. If it isn't, give the declaration a section
; OFF-LABEL: declared:
; OFF: amoadd.w
define i32 @declared() {
  %r = atomicrmw add ptr @elsewhere, i32 1 monotonic
  ret i32 %r
}

; CHECK: error: {{.*}}: in function either i32 (i1, ptr): atomic operation on either 'word' or an unknown address is not supported: the former is in the core's local data memory, where atomic instructions hang the core
; OFF-LABEL: either:
; OFF: amoadd.w
define i32 @either(i1 %c, ptr %q) {
  %p = select i1 %c, ptr @word, ptr %q
  %r = atomicrmw add ptr %p, i32 1 monotonic
  ret i32 %r
}

;; Loads and stores work on all memory.
define i32 @load() {
  %r = load atomic i32, ptr @elsewhere acquire, align 4
  ret i32 %r
}

;--- interrupt.ll
@word = global i32 0

define void @handler() "interrupt"="machine" {
  ret void
}

; CHECK: error: d.c:7:3: in function add i32 (): atomic operation on 'word' is not supported in a program with interrupt handlers: it is in the core's local data memory, where atomic instructions hang the core
; OFF-LABEL: add:
; OFF: amoadd.w
define i32 @add() !dbg !4 {
  %r = atomicrmw add ptr @word, i32 1 monotonic, !dbg !5
  ret i32 %r, !dbg !5
}

!llvm.dbg.cu = !{!0}
!llvm.module.flags = !{!2}
!0 = distinct !DICompileUnit(language: DW_LANG_C11, file: !1, emissionKind: FullDebug)
!1 = !DIFile(filename: "d.c", directory: "/")
!2 = !{i32 2, !"Debug Info Version", i32 3}
!3 = !DISubroutineType(types: !{null})
!4 = distinct !DISubprogram(name: "add", file: !1, line: 6, type: !3, unit: !0, spFlags: DISPFlagDefinition)
!5 = !DILocation(line: 7, column: 3, scope: !4)
