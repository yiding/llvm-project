; RUN: not llc -O0 -mtriple=riscv32 -mcpu=tt-bh-vector -filetype=null < %s 2>&1 \
; RUN:   | FileCheck %s --implicit-check-not=error:
; RUN: not llc -O3 -mtriple=riscv32 -mcpu=tt-bh-vector -filetype=null < %s 2>&1 \
; RUN:   | FileCheck %s --implicit-check-not=error:
; RUN: not llc -mtriple=riscv32 -mcpu=tt-bh-tensix -mattr=+zve32f \
; RUN:   -filetype=null < %s 2>&1 | FileCheck %s --implicit-check-not=error:
; RUN: not llc -global-isel -global-isel-abort=2 -mtriple=riscv32 \
; RUN:   -mcpu=tt-bh-vector -filetype=null < %s 2>&1 \
; RUN:   | FileCheck %s --implicit-check-not=error:

; RUN: not opt -mtriple=riscv32 -mcpu=tt-bh-vector -passes=riscv-check-vector-ops \
; RUN:   -disable-output < %s 2>&1 | FileCheck %s --check-prefix=OPT

; OPT: error: kernel.cpp:7:3: in function location {{.*}}: vfdiv is not supported: this CPU has no instruction for it

;; Report vector operations that need an instruction which RISCV T2 in Tenstorrent
;; Blackhole does not have.

; CHECK: error: kernel.cpp:7:3: in function location {{.*}}: vfdiv is not supported: this CPU has no instruction for it
define <vscale x 2 x float> @location(<vscale x 2 x float> %a, <vscale x 2 x float> %b, i32 %vl) !dbg !4 {
  %r = call <vscale x 2 x float> @llvm.riscv.vfdiv.nxv2f32.nxv2f32.i32(<vscale x 2 x float> poison, <vscale x 2 x float> %a, <vscale x 2 x float> %b, i32 7, i32 %vl), !dbg !5
  ret <vscale x 2 x float> %r
}

; CHECK: error: {{.*}} in function intrinsics_f {{.*}}: vfrdiv is not supported
; CHECK: error: {{.*}} in function intrinsics_f {{.*}}: vfsqrt is not supported
; CHECK: error: {{.*}} in function intrinsics_f {{.*}}: vfrsqrt7 is not supported
; CHECK: error: {{.*}} in function intrinsics_f {{.*}}: vfrec7 is not supported
define <vscale x 2 x float> @intrinsics_f(<vscale x 2 x float> %a, float %s, <vscale x 2 x i1> %m, i32 %vl) {
  %b = call <vscale x 2 x float> @llvm.riscv.vfrdiv.nxv2f32.f32.i32(<vscale x 2 x float> poison, <vscale x 2 x float> %a, float %s, i32 7, i32 %vl)
  %c = call <vscale x 2 x float> @llvm.riscv.vfsqrt.mask.nxv2f32.i32(<vscale x 2 x float> %a, <vscale x 2 x float> %b, <vscale x 2 x i1> %m, i32 7, i32 %vl, i32 0)
  %d = call <vscale x 2 x float> @llvm.riscv.vfrsqrt7.nxv2f32.i32(<vscale x 2 x float> poison, <vscale x 2 x float> %c, i32 %vl)
  %e = call <vscale x 2 x float> @llvm.riscv.vfrec7.nxv2f32.i32(<vscale x 2 x float> poison, <vscale x 2 x float> %d, i32 7, i32 %vl)
  ret <vscale x 2 x float> %e
}

; CHECK: error: {{.*}} in function intrinsics_i {{.*}}: vdiv is not supported
; CHECK: error: {{.*}} in function intrinsics_i {{.*}}: vdivu is not supported
; CHECK: error: {{.*}} in function intrinsics_i {{.*}}: vrem is not supported
; CHECK: error: {{.*}} in function intrinsics_i {{.*}}: vremu is not supported
define <vscale x 2 x i32> @intrinsics_i(<vscale x 2 x i32> %a, i32 %s, <vscale x 2 x i1> %m, i32 %vl) {
  %b = call <vscale x 2 x i32> @llvm.riscv.vdiv.nxv2i32.i32.i32(<vscale x 2 x i32> poison, <vscale x 2 x i32> %a, i32 %s, i32 %vl)
  %c = call <vscale x 2 x i32> @llvm.riscv.vdivu.mask.nxv2i32.nxv2i32.i32(<vscale x 2 x i32> %a, <vscale x 2 x i32> %b, <vscale x 2 x i32> %a, <vscale x 2 x i1> %m, i32 %vl, i32 0)
  %d = call <vscale x 2 x i32> @llvm.riscv.vrem.nxv2i32.nxv2i32.i32(<vscale x 2 x i32> poison, <vscale x 2 x i32> %c, <vscale x 2 x i32> %a, i32 %vl)
  %e = call <vscale x 2 x i32> @llvm.riscv.vremu.nxv2i32.i32.i32(<vscale x 2 x i32> poison, <vscale x 2 x i32> %d, i32 %s, i32 %vl)
  ret <vscale x 2 x i32> %e
}

; CHECK: error: {{.*}} in function scalable_i {{.*}}: srem of scalable vectors is not supported: this CPU has no instruction for it
define <vscale x 2 x i32> @scalable_i(<vscale x 2 x i32> %a, <vscale x 2 x i32> %b) {
  %r = srem <vscale x 2 x i32> %a, %b
  ret <vscale x 2 x i32> %r
}

; CHECK: error: {{.*}} in function minsize {{.*}}: udiv of scalable vectors is not supported
define <vscale x 2 x i32> @minsize(<vscale x 2 x i32> %a) minsize optsize {
  %r = udiv <vscale x 2 x i32> %a, splat (i32 10)
  ret <vscale x 2 x i32> %r
}

; CHECK: error: {{.*}} in function scalable_f {{.*}}: fdiv of scalable vectors is not supported
; CHECK: error: {{.*}} in function scalable_f {{.*}}: llvm.sqrt of scalable vectors is not supported
; CHECK: error: {{.*}} in function scalable_f {{.*}}: llvm.fma of scalable vectors is not supported
define <vscale x 2 x float> @scalable_f(<vscale x 2 x float> %a, <vscale x 2 x float> %b) {
  %c = fdiv fast <vscale x 2 x float> %a, %b
  %d = call <vscale x 2 x float> @llvm.sqrt.nxv2f32(<vscale x 2 x float> %c)
  %e = call <vscale x 2 x float> @llvm.fma.nxv2f32(<vscale x 2 x float> %a, <vscale x 2 x float> %b, <vscale x 2 x float> %d)
  ret <vscale x 2 x float> %e
}

; CHECK: error: {{.*}} in function vp {{.*}}: vp.udiv is not supported
define <4 x i32> @vp(<4 x i32> %a, <4 x i32> %b, <4 x i1> %m, i32 %vl) {
  %r = call <4 x i32> @llvm.vp.udiv.v4i32(<4 x i32> %a, <4 x i32> %b, <4 x i1> %m, i32 %vl)
  ret <4 x i32> %r
}

;; With SEW 64 or a fraction of a register that can't hold an element, vsetvli
;; returns an unpredictable value.
; CHECK: error: {{.*}} in function vsetvli {{.*}}: vsetvli is not supported for this element size and LMUL
; CHECK-NOT: in function vsetvli_ok
define i32 @vsetvli(i32 %avl) {
  %r = call i32 @llvm.riscv.vsetvli.i32(i32 %avl, i32 3, i32 0)
  ret i32 %r
}

define i32 @vsetvli_ok(i32 %avl) {
  %r = call i32 @llvm.riscv.vsetvli.i32(i32 %avl, i32 0, i32 6)
  ret i32 %r
}

; CHECK: error: {{.*}} in function segment {{.*}}: segment access is not supported for this element size and LMUL
; CHECK: error: {{.*}} in function segment_store {{.*}}: segment access is not supported for this element size and LMUL
; CHECK-NOT: in function segment_ok
define target("riscv.vector.tuple", <vscale x 8 x i8>, 2) @segment(ptr %p, i32 %vl) {
  %r = call target("riscv.vector.tuple", <vscale x 8 x i8>, 2) @llvm.riscv.vlseg2.triscv.vector.tuple_nxv8i8_2t.p0.i32(target("riscv.vector.tuple", <vscale x 8 x i8>, 2) poison, ptr %p, i32 %vl, i32 6)
  ret target("riscv.vector.tuple", <vscale x 8 x i8>, 2) %r
}

define void @segment_store(target("riscv.vector.tuple", <vscale x 8 x i8>, 2) %v, ptr %p, i32 %vl) {
  call void @llvm.riscv.vsseg2.triscv.vector.tuple_nxv8i8_2t.p0.i32(target("riscv.vector.tuple", <vscale x 8 x i8>, 2) %v, ptr %p, i32 %vl, i32 6)
  ret void
}

define target("riscv.vector.tuple", <vscale x 8 x i8>, 2) @segment_ok(ptr %p, i32 %vl) {
  %r = call target("riscv.vector.tuple", <vscale x 8 x i8>, 2) @llvm.riscv.vlseg2.triscv.vector.tuple_nxv8i8_2t.p0.i32(target("riscv.vector.tuple", <vscale x 8 x i8>, 2) poison, ptr %p, i32 %vl, i32 5)
  ret target("riscv.vector.tuple", <vscale x 8 x i8>, 2) %r
}

; CHECK: error: {{.*}} in function rounding {{.*}}: this rounding mode is not supported: this CPU always rounds to nearest
define <vscale x 2 x float> @rounding(<vscale x 2 x float> %a, <vscale x 2 x float> %b, i32 %vl) {
  %r = call <vscale x 2 x float> @llvm.riscv.vfadd.nxv2f32.nxv2f32.i32(<vscale x 2 x float> poison, <vscale x 2 x float> %a, <vscale x 2 x float> %b, i32 1, i32 %vl)
  ret <vscale x 2 x float> %r
}

!llvm.dbg.cu = !{!0}
!llvm.module.flags = !{!2, !3}
!0 = distinct !DICompileUnit(language: DW_LANG_C_plus_plus, file: !1, emissionKind: FullDebug)
!1 = !DIFile(filename: "kernel.cpp", directory: "/")
!2 = !{i32 2, !"Debug Info Version", i32 3}
!3 = !{i32 2, !"Dwarf Version", i32 4}
!4 = distinct !DISubprogram(name: "location", file: !1, line: 5, type: !DISubroutineType(types: !{}), unit: !0, spFlags: DISPFlagDefinition)
!5 = !DILocation(line: 7, column: 3, scope: !4)
