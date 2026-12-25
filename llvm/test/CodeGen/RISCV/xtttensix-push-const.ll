; RUN: rm -rf %t && split-file %s %t
; RUN: llc -mtriple=riscv32 -mcpu=tt-bh-tensix -verify-machineinstrs < %t/ok.ll | FileCheck %t/ok.ll
; RUN: llc -mtriple=riscv32 -mcpu=tt-bh-tensix -verify-machineinstrs -O0 < %t/ok.ll | FileCheck %t/ok.ll
; RUN: llc -mtriple=riscv32 -mcpu=tt-bh-tensix -enable-new-pm < %t/ok.ll | FileCheck %t/ok.ll
; RUN: opt -O2 -mtriple=riscv32 -mcpu=tt-bh-tensix < %t/inlined.ll \
; RUN:   | llc -mtriple=riscv32 -mcpu=tt-bh-tensix | FileCheck %t/inlined.ll
; RUN: not llc -mtriple=riscv32 -mcpu=tt-bh-tensix -filetype=null < %t/errors.ll 2>&1 \
; RUN:   | FileCheck %t/errors.ll --implicit-check-not=error:
; RUN: not llc -mtriple=riscv32 -mcpu=tt-bh-tensix -filetype=null -O0 < %t/inlined.ll 2>&1 \
; RUN:   | FileCheck %t/inlined.ll --check-prefix=O0 --implicit-check-not=error:
; RUN: not --crash llc -mtriple=riscv32 -mcpu=tt-bh < %t/ok.ll 2>&1 \
; RUN:   | FileCheck %s --check-prefix=NOEXT

; llvm.riscv.tt.push.const pushes a word that has to be a constant in
; instruction selection.

; NOEXT: LLVM ERROR: Cannot select: intrinsic %llvm.riscv.tt.push.const

;--- ok.ll
; Both forms stay in order.
; CHECK-LABEL: constants:
; CHECK:       .ttinsn 1157627905
; CHECK-NEXT:  .ttinsn 1
; CHECK-NEXT:  .ttinsn 2147483649
; CHECK-NEXT:  .ttinsn 3221225471
; CHECK-NEXT:  ret
define void @constants() nounwind {
  call void @llvm.riscv.tt.push.const(i32 u0x45000001)
  call void @llvm.riscv.tt.push(i32 1)
  call void @llvm.riscv.tt.push.const(i32 u0x80000001)
  call void @llvm.riscv.tt.push.const(i32 u0xbfffffff)
  ret void
}

;--- inlined.ll
; The words become constants by inlining and by unrolling a loop.
; CHECK-LABEL: inlined:
; CHECK:       .ttinsn 939556864
; CHECK-NEXT:  .ttinsn 939524096
; CHECK-NEXT:  .ttinsn 939540480
; CHECK-NEXT:  ret
;
; Without optimization they don't.
; O0: error: {{.*}}in function skip void (i32): this instruction word has to be a constant, but is computed at run time because the code is compiled without optimization: use at least -O1, or write it as a constant{{$}}
define void @inlined() nounwind {
entry:
  call void @skip(i32 2)
  br label %body
body:
  %i = phi i32 [ 0, %entry ], [ %inc, %body ]
  call void @skip(i32 %i)
  %inc = add i32 %i, 1
  %done = icmp eq i32 %inc, 2
  br i1 %done, label %exit, label %body
exit:
  ret void
}

define internal void @skip(i32 %x) nounwind {
  %f = shl i32 %x, 14
  %w = or i32 %f, u0x38000000
  call void @llvm.riscv.tt.push.const(i32 %w)
  ret void
}

;--- errors.ll
; All of them are reported, with the place and where it was inlined, but
; each place only once. In a block, the last one comes first.
; CHECK:      error: kernel.cpp:20:3: in function kernel void (i32): this instruction word has to be a constant, but is still computed at run time {{.*}} from run time{{$}}
; CHECK:      error: lib.h:5:3: in function kernel void (i32): this instruction word has to be a constant, but is still computed at run time after optimization: inline the functions that its parts come through, write out loops that aren't unrolled, or use the push that allows words from run time (inlined at lib.h:9, kernel.cpp:19)
define void @kernel(i32 %x) nounwind !dbg !4 {
  call void @llvm.riscv.tt.push.const(i32 1), !dbg !11
  call void @llvm.riscv.tt.push.const(i32 %x), !dbg !10
  call void @llvm.riscv.tt.push.const(i32 %x), !dbg !10
  call void @llvm.riscv.tt.push(i32 %x), !dbg !11
  %w = add i32 %x, 1
  call void @llvm.riscv.tt.push.const(i32 %w), !dbg !11
  ret void
}

; A choice between two constants is not a constant.
; CHECK:      error: <unknown>:0:0: in function choice void (i1): this instruction word has to be a constant, but is still
define void @choice(i1 %c) nounwind {
  %w = select i1 %c, i32 5, i32 6
  call void @llvm.riscv.tt.push.const(i32 %w)
  ret void
}

; CHECK:      error: <unknown>:0:0: in function address void (): this instruction word has to be a constant, but is still
define void @address() nounwind {
  call void @llvm.riscv.tt.push.const(i32 ptrtoint (ptr @address to i32))
  ret void
}

; .ttinsn can't encode these.
; CHECK:      error: <unknown>:0:0: in function not_encodable void (): the word 0xffffffff is not a Tensix instruction, as its top two bits are both set
; CHECK:      error: <unknown>:0:0: in function not_encodable void (): the word 0xc0000000 is not a Tensix instruction, as its top two bits are both set
define void @not_encodable() nounwind {
  call void @llvm.riscv.tt.push.const(i32 u0xc0000000)
  call void @llvm.riscv.tt.push.const(i32 -1)
  ret void
}

; CHECK:      error: <unknown>:0:0: in function undefined void (): this instruction word is undefined, for example because of a shift by too many bits
define void @undefined() nounwind {
  call void @llvm.riscv.tt.push.const(i32 poison)
  ret void
}

; CHECK:      error: <unknown>:0:0: in function not_optimized void (i32): this instruction word has to be a constant, but is computed at run time because the code is compiled without optimization
define void @not_optimized(i32 %x) nounwind noinline optnone {
  call void @llvm.riscv.tt.push.const(i32 %x)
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
!8 = !DISubroutineType(types: !9)
!9 = !{null}
!10 = !DILocation(line: 5, column: 3, scope: !5, inlinedAt: !13)
!11 = !DILocation(line: 20, column: 3, scope: !4)
!12 = distinct !DILocation(line: 19, column: 3, scope: !4)
!13 = distinct !DILocation(line: 9, column: 3, scope: !14, inlinedAt: !12)
!14 = distinct !DISubprogram(name: "outer", scope: !6, file: !6, line: 8, type: !8, unit: !0, spFlags: DISPFlagDefinition)
