; RUN: not llc -mtriple=riscv32 -mattr=+xtttensixbh -filetype=null < %s 2>&1 | FileCheck %s --implicit-check-not=error:
; RUN: not llc -O0 -mtriple=riscv32 -mattr=+xtttensixbh -filetype=null < %s 2>&1 | FileCheck %s --implicit-check-not=error:
; RUN: not llc -mtriple=riscv32 -mattr=+xtttensixbh,+v,+zvl1024b -filetype=null < %s 2>&1 | FileCheck %s --implicit-check-not=error:
; RUN: not opt -mtriple=riscv32 -mattr=+xtttensixbh -passes=riscv-check-sfpu -disable-output < %s 2>&1 | FileCheck %s --implicit-check-not=error:
; Without an SFPU these are ordinary vectors.
; RUN: sed /llvm.riscv.tt/d %s | llc -mtriple=riscv32 -mattr=+v,+zvl1024b -filetype=null

; SFPU values only work with the SFPU intrinsics. Every other operation is an
; error with the line in the source.

define void @operations(<32 x i1> %mask, float %s, i32 %n, ptr %p) !dbg !4 {
  %f = freeze <32 x float> poison
  %i = freeze <32 x i32> poison
; CHECK: error: kernel.cpp:11:5: in function operations {{.*}}: add is not supported for SFPU values: they need the SFPU functions (llvm.riscv.tt.sfp.*)
  %r11 = add <32 x i32> %i, %i, !dbg !11
; CHECK: error: kernel.cpp:12:5: in function operations {{.*}}: sub is not supported for SFPU values: they need the SFPU functions (llvm.riscv.tt.sfp.*)
  %r12 = sub <32 x i32> %i, %i, !dbg !12
; CHECK: error: kernel.cpp:13:5: in function operations {{.*}}: mul is not supported for SFPU values: they need the SFPU functions (llvm.riscv.tt.sfp.*)
  %r13 = mul <32 x i32> %i, %i, !dbg !13
; CHECK: error: kernel.cpp:14:5: in function operations {{.*}}: sdiv is not supported for SFPU values: they need the SFPU functions (llvm.riscv.tt.sfp.*)
  %r14 = sdiv <32 x i32> %i, %i, !dbg !14
; CHECK: error: kernel.cpp:15:5: in function operations {{.*}}: and is not supported for SFPU values: they need the SFPU functions (llvm.riscv.tt.sfp.*)
  %r15 = and <32 x i32> %i, %i, !dbg !15
; CHECK: error: kernel.cpp:16:5: in function operations {{.*}}: or is not supported for SFPU values: they need the SFPU functions (llvm.riscv.tt.sfp.*)
  %r16 = or <32 x i32> %i, %i, !dbg !16
; CHECK: error: kernel.cpp:17:5: in function operations {{.*}}: xor is not supported for SFPU values: they need the SFPU functions (llvm.riscv.tt.sfp.*)
  %r17 = xor <32 x i32> %i, %i, !dbg !17
; CHECK: error: kernel.cpp:18:5: in function operations {{.*}}: shl is not supported for SFPU values: they need the SFPU functions (llvm.riscv.tt.sfp.*)
  %r18 = shl <32 x i32> %i, %i, !dbg !18
; CHECK: error: kernel.cpp:19:5: in function operations {{.*}}: lshr is not supported for SFPU values: they need the SFPU functions (llvm.riscv.tt.sfp.*)
  %r19 = lshr <32 x i32> %i, %i, !dbg !19
; CHECK: error: kernel.cpp:20:5: in function operations {{.*}}: ashr is not supported for SFPU values: they need the SFPU functions (llvm.riscv.tt.sfp.*)
  %r20 = ashr <32 x i32> %i, %i, !dbg !20
; CHECK: error: kernel.cpp:21:5: in function operations {{.*}}: fadd is not supported for SFPU values: they need the SFPU functions (llvm.riscv.tt.sfp.*)
  %r21 = fadd <32 x float> %f, %f, !dbg !21
; CHECK: error: kernel.cpp:22:5: in function operations {{.*}}: fsub is not supported for SFPU values: they need the SFPU functions (llvm.riscv.tt.sfp.*)
  %r22 = fsub <32 x float> %f, %f, !dbg !22
; CHECK: error: kernel.cpp:23:5: in function operations {{.*}}: fmul is not supported for SFPU values: they need the SFPU functions (llvm.riscv.tt.sfp.*)
  %r23 = fmul <32 x float> %f, %f, !dbg !23
; CHECK: error: kernel.cpp:24:5: in function operations {{.*}}: fdiv is not supported for SFPU values: they need the SFPU functions (llvm.riscv.tt.sfp.*)
  %r24 = fdiv <32 x float> %f, %f, !dbg !24
; CHECK: error: kernel.cpp:25:5: in function operations {{.*}}: fneg is not supported for SFPU values: they need the SFPU functions (llvm.riscv.tt.sfp.*)
  %r25 = fneg <32 x float> %f, !dbg !25
; CHECK: error: kernel.cpp:26:5: in function operations {{.*}}: icmp is not supported for SFPU values: they need the SFPU functions (llvm.riscv.tt.sfp.*)
  %r26 = icmp slt <32 x i32> %i, %i, !dbg !26
; CHECK: error: kernel.cpp:27:5: in function operations {{.*}}: fcmp is not supported for SFPU values: they need the SFPU functions (llvm.riscv.tt.sfp.*)
  %r27 = fcmp olt <32 x float> %f, %f, !dbg !27
; CHECK: error: kernel.cpp:28:5: in function operations {{.*}}: sitofp is not supported for SFPU values: they need the SFPU functions (llvm.riscv.tt.sfp.*)
  %r28 = sitofp <32 x i32> %i to <32 x float>, !dbg !28
; CHECK: error: kernel.cpp:29:5: in function operations {{.*}}: fptosi is not supported for SFPU values: they need the SFPU functions (llvm.riscv.tt.sfp.*)
  %r29 = fptosi <32 x float> %f to <32 x i32>, !dbg !29
; CHECK: error: kernel.cpp:30:5: in function operations {{.*}}: trunc is not supported for SFPU values: they need the SFPU functions (llvm.riscv.tt.sfp.*)
  %r30 = trunc <32 x i32> %i to <32 x i8>, !dbg !30
; CHECK: error: kernel.cpp:31:5: in function operations {{.*}}: zext is not supported for SFPU values: they need the SFPU functions (llvm.riscv.tt.sfp.*)
  %r31 = zext <32 x i1> %mask to <32 x i32>, !dbg !31
; CHECK: error: kernel.cpp:32:5: in function operations {{.*}}: select with a condition for each lane is not supported for SFPU values: they need the SFPU functions (llvm.riscv.tt.sfp.*)
  %r32 = select <32 x i1> %mask, <32 x i32> %i, <32 x i32> %i, !dbg !32
; CHECK: error: kernel.cpp:33:5: in function operations {{.*}}: bitcast to or from another type is not supported for SFPU values: they need the SFPU functions (llvm.riscv.tt.sfp.*)
  %r33 = bitcast <32 x i32> %i to i1024, !dbg !33
; CHECK: error: kernel.cpp:34:5: in function operations {{.*}}: extractelement is not supported for SFPU values: they need the SFPU functions (llvm.riscv.tt.sfp.*)
  %r34 = extractelement <32 x i32> %i, i32 3, !dbg !34
; CHECK: error: kernel.cpp:35:5: in function operations {{.*}}: insertelement is not supported for SFPU values: they need the SFPU functions (llvm.riscv.tt.sfp.*)
  %r35 = insertelement <32 x float> %f, float %s, i32 %n, !dbg !35
; CHECK: error: kernel.cpp:36:5: in function operations {{.*}}: shufflevector is not supported for SFPU values: they need the SFPU functions (llvm.riscv.tt.sfp.*)
  %r36 = shufflevector <32 x i32> %i, <32 x i32> poison, <32 x i32> zeroinitializer, !dbg !36
; CHECK: error: kernel.cpp:37:5: in function operations {{.*}}: llvm.fma is not supported for SFPU values: they need the SFPU functions (llvm.riscv.tt.sfp.*)
  %r37 = call <32 x float> @llvm.fma(<32 x float> %f, <32 x float> %f, <32 x float> %f), !dbg !37
; CHECK: error: kernel.cpp:38:5: in function operations {{.*}}: llvm.fabs is not supported for SFPU values: they need the SFPU functions (llvm.riscv.tt.sfp.*)
  %r38 = call <32 x float> @llvm.fabs(<32 x float> %f), !dbg !38
; CHECK: error: kernel.cpp:39:5: in function operations {{.*}}: llvm.smax is not supported for SFPU values: they need the SFPU functions (llvm.riscv.tt.sfp.*)
  %r39 = call <32 x i32> @llvm.smax(<32 x i32> %i, <32 x i32> %i), !dbg !39
; CHECK: error: kernel.cpp:40:5: in function operations {{.*}}: llvm.vector.reduce.add is not supported for SFPU values: they need the SFPU functions (llvm.riscv.tt.sfp.*)
  %r40 = call i32 @llvm.vector.reduce.add(<32 x i32> %i), !dbg !40
; CHECK: error: kernel.cpp:41:5: in function operations {{.*}}: llvm.masked.store is not supported for SFPU values: they need the SFPU functions (llvm.riscv.tt.sfp.*)
  call void @llvm.masked.store(<32 x i32> %i, ptr %p, <32 x i1> %mask), !dbg !41
; CHECK: error: kernel.cpp:42:5: in function operations {{.*}}: a constant is not supported as an SFPU value, which has to be made by an SFPU function that loads it
  call void @llvm.riscv.tt.sfp.store(<32 x i32> zeroinitializer, i32 4, i32 7, i32 0), !dbg !42
; CHECK: error: kernel.cpp:43:5: in function operations {{.*}}: a constant is not supported as an SFPU value, which has to be made by an SFPU function that loads it
  call void @llvm.riscv.tt.sfp.store(<32 x float> bitcast (<32 x i32> splat (i32 1) to <32 x float>), i32 4, i32 7, i32 0), !dbg !43
; CHECK: error: kernel.cpp:44:5: in function operations {{.*}}: a constant is not supported as an SFPU value, which has to be made by an SFPU function that loads it
  %m = call <32 x i32> @llvm.riscv.tt.sfp.assign.lv(<32 x i32> %i, <32 x i32> <i32 1, i32 2, i32 0, i32 0, i32 0, i32 0, i32 0, i32 0, i32 0, i32 0, i32 0, i32 0, i32 0, i32 0, i32 0, i32 0, i32 0, i32 0, i32 0, i32 0, i32 0, i32 0, i32 0, i32 0, i32 0, i32 0, i32 0, i32 0, i32 0, i32 0, i32 0, i32 0>), !dbg !44
  ret void
}

!llvm.dbg.cu = !{!0}
!llvm.module.flags = !{!2, !3}
!0 = distinct !DICompileUnit(language: DW_LANG_C_plus_plus, file: !1, isOptimized: true, emissionKind: FullDebug)
!1 = !DIFile(filename: "kernel.cpp", directory: "/")
!2 = !{i32 2, !"Dwarf Version", i32 5}
!3 = !{i32 2, !"Debug Info Version", i32 3}
!4 = distinct !DISubprogram(name: "operations", scope: !1, file: !1, line: 10, type: !5, unit: !0, spFlags: DISPFlagDefinition)
!5 = !DISubroutineType(types: !6)
!6 = !{null}
!11 = !DILocation(line: 11, column: 5, scope: !4)
!12 = !DILocation(line: 12, column: 5, scope: !4)
!13 = !DILocation(line: 13, column: 5, scope: !4)
!14 = !DILocation(line: 14, column: 5, scope: !4)
!15 = !DILocation(line: 15, column: 5, scope: !4)
!16 = !DILocation(line: 16, column: 5, scope: !4)
!17 = !DILocation(line: 17, column: 5, scope: !4)
!18 = !DILocation(line: 18, column: 5, scope: !4)
!19 = !DILocation(line: 19, column: 5, scope: !4)
!20 = !DILocation(line: 20, column: 5, scope: !4)
!21 = !DILocation(line: 21, column: 5, scope: !4)
!22 = !DILocation(line: 22, column: 5, scope: !4)
!23 = !DILocation(line: 23, column: 5, scope: !4)
!24 = !DILocation(line: 24, column: 5, scope: !4)
!25 = !DILocation(line: 25, column: 5, scope: !4)
!26 = !DILocation(line: 26, column: 5, scope: !4)
!27 = !DILocation(line: 27, column: 5, scope: !4)
!28 = !DILocation(line: 28, column: 5, scope: !4)
!29 = !DILocation(line: 29, column: 5, scope: !4)
!30 = !DILocation(line: 30, column: 5, scope: !4)
!31 = !DILocation(line: 31, column: 5, scope: !4)
!32 = !DILocation(line: 32, column: 5, scope: !4)
!33 = !DILocation(line: 33, column: 5, scope: !4)
!34 = !DILocation(line: 34, column: 5, scope: !4)
!35 = !DILocation(line: 35, column: 5, scope: !4)
!36 = !DILocation(line: 36, column: 5, scope: !4)
!37 = !DILocation(line: 37, column: 5, scope: !4)
!38 = !DILocation(line: 38, column: 5, scope: !4)
!39 = !DILocation(line: 39, column: 5, scope: !4)
!40 = !DILocation(line: 40, column: 5, scope: !4)
!41 = !DILocation(line: 41, column: 5, scope: !4)
!42 = !DILocation(line: 42, column: 5, scope: !4)
!43 = !DILocation(line: 43, column: 5, scope: !4)
!44 = !DILocation(line: 44, column: 5, scope: !4)
