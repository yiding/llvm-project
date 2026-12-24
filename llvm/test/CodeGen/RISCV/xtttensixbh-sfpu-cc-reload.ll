; RUN: llc -mtriple=riscv32 -mattr=+xtttensixbh -stop-after=riscv-sfpu-constants < %s | FileCheck %s

; The register allocator may load a constant again anywhere if that doesn't
; depend on the lane flags at that place. Then the use of $sfpcc is undef.

; No lanes are enabled while the constant is live, and only enabled lanes are
; used.
; CHECK-LABEL: name: narrower
; CHECK: PseudoSFPLI 1234, {{.*}}implicit undef $sfpcc
define void @narrower() nounwind {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.cc.load.v32i32(<32 x i32> poison, i32 4, i32 7, i32 0)
  %k = call <32 x i32> @llvm.riscv.tt.sfp.cc.splat.v32i32(<32 x i32> poison, i32 1234)
  %i = call <32 x i32> @llvm.riscv.tt.sfp.cc.and(<32 x i32> poison, <32 x i32> %a, <32 x i32> %k)
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %i, i32 4, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.cc.setcc.v32i32(<32 x i32> %a, i32 0)
  %r = call <32 x i32> @llvm.riscv.tt.sfp.cc.xor(<32 x i32> poison, <32 x i32> %a, <32 x i32> %k)
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %r, i32 4, i32 7, i32 2)
  call void @llvm.riscv.tt.sfp.cc.encc(i32 3, i32 10)
  ret void
}

; Loaded again before sfpencc, it would lack lanes that are used afterwards.
; CHECK-LABEL: name: wider
; CHECK: PseudoSFPLI 1234, {{.*}}implicit $sfpcc
define void @wider() nounwind {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.cc.load.v32i32(<32 x i32> poison, i32 4, i32 7, i32 0)
  %k = call <32 x i32> @llvm.riscv.tt.sfp.cc.splat.v32i32(<32 x i32> poison, i32 1234)
  call void @llvm.riscv.tt.sfp.cc.setcc.v32i32(<32 x i32> %a, i32 0)
  %i = call <32 x i32> @llvm.riscv.tt.sfp.cc.and(<32 x i32> poison, <32 x i32> %a, <32 x i32> %k)
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %i, i32 4, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.cc.encc(i32 3, i32 10)
  %r = call <32 x i32> @llvm.riscv.tt.sfp.cc.xor(<32 x i32> poison, <32 x i32> %a, <32 x i32> %k)
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %r, i32 4, i32 7, i32 2)
  ret void
}

; A store with modifier 10 also reads disabled lanes.
; CHECK-LABEL: name: all_lanes
; CHECK: PseudoSFPLI 1234, {{.*}}implicit $sfpcc
define void @all_lanes() nounwind {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.cc.load.v32i32(<32 x i32> poison, i32 4, i32 7, i32 0)
  %k = call <32 x i32> @llvm.riscv.tt.sfp.cc.splat.v32i32(<32 x i32> poison, i32 1234)
  call void @llvm.riscv.tt.sfp.cc.setcc.v32i32(<32 x i32> %a, i32 0)
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %k, i32 10, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.cc.encc(i32 3, i32 10)
  ret void
}
