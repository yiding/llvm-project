; RUN: not llc -mtriple=riscv32 -mattr=+xtttensixbh -filetype=null < %s 2>&1 | FileCheck %s --implicit-check-not=error:
; RUN: not llc -mtriple=riscv32 -mattr=+xtttensixbh -enable-new-pm -filetype=null < %s 2>&1 | FileCheck %s --implicit-check-not=error:
; RUN: not llc -mtriple=riscv32 -mattr=+xtttensixbh -O0 -filetype=null < %s 2>&1 | FileCheck %s --implicit-check-not=error:

; Mistakes with masks.

; Operations that access state stay where they are, so all lanes have to be
; enabled there. This is what happens if a function with masks is called where
; C++ code has disabled lanes.
; CHECK: error: mask.h:5:3: in function mixed void (): an SFPU operation for all lanes (llvm.riscv.tt.sfp.load) can't be used here, because lanes may be disabled since the change of the lane flags at flags.h:7:9
define void @mixed() !dbg !5 {
  %l = call <32 x i32> @llvm.riscv.tt.sfp.cc.load.v32i32(<32 x i32> poison, i32 4, i32 7, i32 0), !dbg !9
  call void @llvm.riscv.tt.sfp.cc.setcc.v32i32(<32 x i32> %l, i32 0), !dbg !9
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load.v32i32(i32 4, i32 7, i32 0), !dbg !8
  %x = call <32 x i32> @llvm.riscv.tt.sfp.mask.cmp.i.v32i32(<32 x i32> %a, i32 0, i32 16), !dbg !8
  %r = call <32 x i32> @llvm.riscv.tt.sfp.mask.merge.v32i32(<32 x i32> %x, <32 x i32> %a, <32 x i32> %l), !dbg !8
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %r, i32 4, i32 7, i32 4), !dbg !8
  call void @llvm.riscv.tt.sfp.cc.encc(i32 3, i32 10), !dbg !9
  ret void, !dbg !8
}

; Without a mask in the function.
; CHECK: error: mask.h:5:3: in function mixed_load void (): an SFPU operation for all lanes (llvm.riscv.tt.sfp.load) can't be used here, because lanes may be disabled since the change of the lane flags at flags.h:7:9
define void @mixed_load() !dbg !10 {
  %l = call <32 x i32> @llvm.riscv.tt.sfp.cc.load.v32i32(<32 x i32> poison, i32 4, i32 7, i32 0), !dbg !12
  call void @llvm.riscv.tt.sfp.cc.setcc.v32i32(<32 x i32> %l, i32 0), !dbg !12
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load.v32i32(i32 4, i32 7, i32 0), !dbg !11
  call void @llvm.riscv.tt.sfp.cc.encc(i32 3, i32 10), !dbg !12
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %a, i32 4, i32 7, i32 4), !dbg !11
  ret void, !dbg !11
}

; The change is in another block.
; CHECK: error: mask.h:5:3: in function mixed_store void (i1): an SFPU operation for all lanes (llvm.riscv.tt.sfp.mask.store) can't be used here, because lanes may be disabled{{$}}
define void @mixed_store(i1 %c) !dbg !19 {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load.v32i32(i32 4, i32 7, i32 0), !dbg !20
  call void @llvm.riscv.tt.sfp.cc.setcc.v32i32(<32 x i32> %a, i32 0), !dbg !21
  br i1 %c, label %then, label %end, !dbg !21
then:
  %x = call <32 x i32> @llvm.riscv.tt.sfp.mask.cmp.i.v32i32(<32 x i32> %a, i32 0, i32 16), !dbg !20
  call void @llvm.riscv.tt.sfp.mask.store.v32i32(<32 x i32> %x, <32 x i32> %a, i32 4, i32 7, i32 2), !dbg !20
  br label %end, !dbg !20
end:
  call void @llvm.riscv.tt.sfp.cc.encc(i32 3, i32 10), !dbg !21
  ret void, !dbg !20
}

; CHECK: error: {{.*}}in function invalid_cmp void (): invalid comparison of SFPU values
define void @invalid_cmp() nounwind {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load.v32i32(i32 4, i32 7, i32 0)
  %x = call <32 x i32> @llvm.riscv.tt.sfp.mask.cmp.v32i32(<32 x i32> %a, <32 x i32> %a, i32 22)
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %x, i32 4, i32 7, i32 2)
  ret void
}

; CHECK: error: {{.*}}in function invalid_cmp_i void (): invalid comparison of SFPU values
define void @invalid_cmp_i() nounwind {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load.v32i32(i32 4, i32 7, i32 0)
  %x = call <32 x i32> @llvm.riscv.tt.sfp.mask.cmp.i.v32i32(<32 x i32> %a, i32 5, i32 22)
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %x, i32 4, i32 7, i32 2)
  ret void
}

; CHECK: error: {{.*}}in function invalid_iadd void (): invalid modifier of an SFPU intrinsic
define void @invalid_iadd() nounwind {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load.v32i32(i32 4, i32 7, i32 0)
  %x = call { <32 x i32>, <32 x i32> } @llvm.riscv.tt.sfp.mask.iadd(<32 x i32> %a, <32 x i32> %a, i32 1)
  %r = extractvalue { <32 x i32>, <32 x i32> } %x, 1
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %r, i32 4, i32 7, i32 2)
  ret void
}

; CHECK: error: {{.*}}in function invalid_iadd_i void (): invalid modifier of an SFPU intrinsic
define void @invalid_iadd_i() nounwind {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load.v32i32(i32 4, i32 7, i32 0)
  %x = call { <32 x i32>, <32 x i32> } @llvm.riscv.tt.sfp.mask.iadd.i(<32 x i32> %a, i32 1, i32 5)
  %r = extractvalue { <32 x i32>, <32 x i32> } %x, 1
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %r, i32 4, i32 7, i32 2)
  ret void
}

; CHECK: error: {{.*}}in function invalid_lz void (): invalid modifier of an SFPU intrinsic
define void @invalid_lz() nounwind {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load.v32i32(i32 4, i32 7, i32 0)
  %x = call { <32 x i32>, <32 x i32> } @llvm.riscv.tt.sfp.mask.lz(<32 x i32> %a, i32 0)
  %r = extractvalue { <32 x i32>, <32 x i32> } %x, 1
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %r, i32 4, i32 7, i32 2)
  ret void
}

; CHECK: error: {{.*}}in function invalid_exexp void (): invalid modifier of an SFPU intrinsic
define void @invalid_exexp() nounwind {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load.v32i32(i32 4, i32 7, i32 0)
  %f = bitcast <32 x i32> %a to <32 x float>
  %x = call { <32 x i32>, <32 x i32> } @llvm.riscv.tt.sfp.mask.exexp(<32 x float> %f, i32 0)
  %r = extractvalue { <32 x i32>, <32 x i32> } %x, 1
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %r, i32 4, i32 7, i32 2)
  ret void
}

; CHECK: error: {{.*}}in function store_all_lanes void (): an SFPU store with modifier 10 can't have a mask, because it always stores all lanes
define void @store_all_lanes() nounwind {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load.v32i32(i32 4, i32 7, i32 0)
  %x = call <32 x i32> @llvm.riscv.tt.sfp.mask.cmp.i.v32i32(<32 x i32> %a, i32 0, i32 16)
  call void @llvm.riscv.tt.sfp.mask.store.v32i32(<32 x i32> %x, <32 x i32> %a, i32 10, i32 7, i32 2)
  ret void
}

; CHECK: error: {{.*}}in function word_store void (): SFPU lanes may be disabled here, because of an instruction word. In a function with masks, such instructions have to enable all lanes again before anything else that uses the SFPU
define void @word_store() nounwind {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load.v32i32(i32 4, i32 7, i32 0)
  %x = call <32 x i32> @llvm.riscv.tt.sfp.mask.cmp.i.v32i32(<32 x i32> %a, i32 0, i32 16)
  call void @llvm.riscv.tt.push(i32 2063597568)
  call void @llvm.riscv.tt.sfp.mask.store.v32i32(<32 x i32> %x, <32 x i32> %a, i32 4, i32 7, i32 2)
  call void @llvm.riscv.tt.push(i32 -1979699190)
  ret void
}

; CHECK: error: {{.*}}in function word_end void (): SFPU lanes may be disabled here, because of an instruction word. In a function with masks, such instructions have to enable all lanes again before anything else that uses the SFPU
define void @word_end() nounwind {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load.v32i32(i32 4, i32 7, i32 0)
  %x = call <32 x i32> @llvm.riscv.tt.sfp.mask.cmp.i.v32i32(<32 x i32> %a, i32 0, i32 16)
  call void @llvm.riscv.tt.sfp.mask.store.v32i32(<32 x i32> %x, <32 x i32> %a, i32 4, i32 7, i32 2)
  call void @llvm.riscv.tt.push(i32 -1962934272)
  ret void
}

; CHECK: error: {{.*}}in function word_pop void (): SFPU lanes may be disabled here, because of an instruction word. In a function with masks, such instructions have to enable all lanes again before anything else that uses the SFPU
define void @word_pop() nounwind {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load.v32i32(i32 4, i32 7, i32 0)
  %x = call <32 x i32> @llvm.riscv.tt.sfp.mask.cmp.i.v32i32(<32 x i32> %a, i32 0, i32 16)
  call void @llvm.riscv.tt.sfp.mask.store.v32i32(<32 x i32> %x, <32 x i32> %a, i32 4, i32 7, i32 2)
  call void @llvm.riscv.tt.push(i32 2063597568)
  call void @llvm.riscv.tt.push(i32 -2030043136)
  call void @llvm.riscv.tt.push(i32 -1979699190)
  call void @llvm.riscv.tt.push(i32 -2013265920)
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %a, i32 4, i32 7, i32 4)
  call void @llvm.riscv.tt.push(i32 -1979699190)
  ret void
}

; CHECK: error: {{.*}}in function word_branch void (): SFPU lanes may be disabled here, because of an instruction word. In a function with masks, such instructions have to enable all lanes again before anything else that uses the SFPU
define void @word_branch() nounwind {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load.v32i32(i32 4, i32 7, i32 0)
  %x = call <32 x i32> @llvm.riscv.tt.sfp.mask.cmp.i.v32i32(<32 x i32> %a, i32 0, i32 16)
  call void @llvm.riscv.tt.sfp.mask.store.v32i32(<32 x i32> %x, <32 x i32> %a, i32 4, i32 7, i32 2)
  call void @llvm.riscv.tt.push(i32 2063597568)
  br label %end

end:
  call void @llvm.riscv.tt.push(i32 -1979699190)
  ret void
}

; CHECK: error: {{.*}}in function word_call void (): SFPU lanes may be disabled here, because of an instruction word. In a function with masks, such instructions have to enable all lanes again before anything else that uses the SFPU
define void @word_call() nounwind {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load.v32i32(i32 4, i32 7, i32 0)
  %x = call <32 x i32> @llvm.riscv.tt.sfp.mask.cmp.i.v32i32(<32 x i32> %a, i32 0, i32 16)
  call void @llvm.riscv.tt.sfp.mask.store.v32i32(<32 x i32> %x, <32 x i32> %a, i32 4, i32 7, i32 2)
  call void @llvm.riscv.tt.push(i32 2063597568)
  call void @f()
  call void @llvm.riscv.tt.push(i32 -1979699190)
  ret void
}
declare void @f()

; CHECK: error: mask.h:5:3: in function word_places void (): SFPU lanes may be disabled here, because of an instruction word at flags.h:7:9.
define void @word_places() !dbg !15 {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load.v32i32(i32 4, i32 7, i32 0), !dbg !16
  call void @llvm.riscv.tt.push(i32 2063597568), !dbg !17
  %r = call <32 x i32> @llvm.riscv.tt.sfp.mask.merge.v32i32(<32 x i32> %a, <32 x i32> %a, <32 x i32> %a), !dbg !16
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %r, i32 4, i32 7, i32 4), !dbg !16
  call void @llvm.riscv.tt.push(i32 -1979699190), !dbg !17
  ret void, !dbg !16
}

; These enable all lanes again in time.
define void @no_error_word() nounwind {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load.v32i32(i32 4, i32 7, i32 0)
  %x = call <32 x i32> @llvm.riscv.tt.sfp.mask.cmp.i.v32i32(<32 x i32> %a, i32 0, i32 16)
  call void @llvm.riscv.tt.sfp.mask.store.v32i32(<32 x i32> %x, <32 x i32> %a, i32 4, i32 7, i32 2)
  call void @llvm.riscv.tt.push(i32 2063597568)
  call void @llvm.riscv.tt.push(i32 -1979699190)
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %a, i32 4, i32 7, i32 4)
  call void @llvm.riscv.tt.push(i32 -2030043136)
  call void @llvm.riscv.tt.push(i32 2063597568)
  call void @llvm.riscv.tt.push(i32 -2013265920)
  call void @llvm.riscv.tt.sfp.mask.store.v32i32(<32 x i32> %x, <32 x i32> %a, i32 4, i32 7, i32 2)
  ret void
}

; Masks are only changed by intrinsics. This is the same for all SFPU values.
; CHECK: error: {{.*}}in function generic_and void (): and is not supported for SFPU values: they need the SFPU functions (llvm.riscv.tt.sfp.*)
define void @generic_and() nounwind {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load.v32i32(i32 4, i32 7, i32 0)
  %x = call <32 x i32> @llvm.riscv.tt.sfp.mask.cmp.i.v32i32(<32 x i32> %a, i32 0, i32 16)
  %r = and <32 x i32> %x, %a
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %r, i32 4, i32 7, i32 2)
  ret void
}

; CHECK: error: {{.*}}in function generic_not void (): xor is not supported for SFPU values: they need the SFPU functions (llvm.riscv.tt.sfp.*)
define void @generic_not() nounwind {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load.v32i32(i32 4, i32 7, i32 0)
  %x = call <32 x i32> @llvm.riscv.tt.sfp.mask.cmp.i.v32i32(<32 x i32> %a, i32 0, i32 16)
  %r = xor <32 x i32> %x, splat (i32 -1)
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %r, i32 4, i32 7, i32 2)
  ret void
}

; CHECK: error: {{.*}}in function generic_select void (): icmp is not supported for SFPU values: they need the SFPU functions (llvm.riscv.tt.sfp.*)
; CHECK: error: {{.*}}in function generic_select void (): select with a condition for each lane is not supported for SFPU values: they need the SFPU functions (llvm.riscv.tt.sfp.*)
define void @generic_select() nounwind {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load.v32i32(i32 4, i32 7, i32 0)
  %x = call <32 x i32> @llvm.riscv.tt.sfp.mask.cmp.i.v32i32(<32 x i32> %a, i32 0, i32 16)
  %c = icmp ne <32 x i32> %x, zeroinitializer
  %r = select <32 x i1> %c, <32 x i32> %x, <32 x i32> %a
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %r, i32 4, i32 7, i32 2)
  ret void
}

!llvm.dbg.cu = !{!0}
!llvm.module.flags = !{!3, !4}
!0 = distinct !DICompileUnit(language: DW_LANG_C_plus_plus, file: !1, isOptimized: true, emissionKind: FullDebug)
!1 = !DIFile(filename: "mask.h", directory: "/")
!2 = !DIFile(filename: "flags.h", directory: "/")
!3 = !{i32 2, !"Debug Info Version", i32 3}
!4 = !{i32 7, !"Dwarf Version", i32 4}
!5 = distinct !DISubprogram(name: "mixed", file: !1, line: 4, type: !6, unit: !0, spFlags: DISPFlagDefinition)
!6 = !DISubroutineType(types: !7)
!7 = !{null}
!8 = !DILocation(line: 5, column: 3, scope: !5)
!9 = !DILocation(line: 7, column: 9, scope: !13)
!10 = distinct !DISubprogram(name: "mixed_merge", file: !1, line: 4, type: !6, unit: !0, spFlags: DISPFlagDefinition)
!11 = !DILocation(line: 5, column: 3, scope: !10)
!12 = !DILocation(line: 7, column: 9, scope: !14)
!13 = !DILexicalBlockFile(scope: !5, file: !2, discriminator: 0)
!14 = !DILexicalBlockFile(scope: !10, file: !2, discriminator: 0)
!15 = distinct !DISubprogram(name: "word_places", file: !1, line: 4, type: !6, unit: !0, spFlags: DISPFlagDefinition)
!16 = !DILocation(line: 5, column: 3, scope: !15)
!17 = !DILocation(line: 7, column: 9, scope: !18)
!18 = !DILexicalBlockFile(scope: !15, file: !2, discriminator: 0)
!19 = distinct !DISubprogram(name: "mixed_builtin", file: !1, line: 4, type: !6, unit: !0, spFlags: DISPFlagDefinition)
!20 = !DILocation(line: 5, column: 3, scope: !19)
!21 = !DILocation(line: 7, column: 9, scope: !22)
!22 = !DILexicalBlockFile(scope: !19, file: !2, discriminator: 0)
