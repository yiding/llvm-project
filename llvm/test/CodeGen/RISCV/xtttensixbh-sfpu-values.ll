; RUN: opt -S -mtriple=riscv32 -mattr=+xtttensixbh -passes=sroa < %s | llc -mtriple=riscv32 -mattr=+xtttensixbh -verify-machineinstrs | FileCheck %s --check-prefixes=CHECK,SCALAR
; RUN: opt -S -mtriple=riscv32 -mattr=+xtttensixbh -passes=sroa < %s | llc -mtriple=riscv32 -mattr=+xtttensixbh,+v,+zvl1024b -verify-machineinstrs | FileCheck %s --check-prefixes=CHECK,RVV

; What compilers do to move SFPU values around, without an operation on them.

; CHECK-LABEL: phi:
; CHECK: # %bb.0:
; CHECK-NEXT: andi a0, a0, 1
; CHECK-NEXT: beqz a0, .LBB{{[0-9]+}}_2
; CHECK: sfpload L0, 0, 4, 7
; CHECK-NEXT: sfpstore L0, 0, 4, 7
; CHECK-NEXT: ret
; CHECK-NEXT: .LBB{{[0-9]+}}_2:
; CHECK-NEXT: sfpload L0, 2, 4, 7
; CHECK-NEXT: sfpstore L0, 0, 4, 7
; CHECK-NEXT: ret
define void @phi(i1 %cond) nounwind {
  br i1 %cond, label %yes, label %no

yes:
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load(i32 4, i32 7, i32 0)
  br label %end

no:
  %b = call <32 x i32> @llvm.riscv.tt.sfp.load(i32 4, i32 7, i32 2)
  br label %end

end:
  %v = phi <32 x i32> [ %a, %yes ], [ %b, %no ]
  call void @llvm.riscv.tt.sfp.store(<32 x i32> %v, i32 4, i32 7, i32 0)
  ret void
}

; With a scalar condition this is a branch.
; CHECK-LABEL: select:
; CHECK: # %bb.0:
; CHECK-NEXT: sfpload L0, 0, 0, 7
; CHECK-NEXT: sfpload L1, 2, 0, 7
; CHECK-NEXT: andi a0, a0, 1
; CHECK-NEXT: bnez a0, .LBB{{[0-9]+}}_2
; CHECK: sfpmov L0, L1, 2
; CHECK-NEXT: .LBB{{[0-9]+}}_2:
; CHECK-NEXT: sfpstore L0, 0, 0, 7
; CHECK-NEXT: ret
define void @select(i1 %cond) nounwind {
  %a = call <32 x float> @llvm.riscv.tt.sfp.load(i32 0, i32 7, i32 0)
  %b = call <32 x float> @llvm.riscv.tt.sfp.load(i32 0, i32 7, i32 2)
  %s = select i1 %cond, <32 x float> %a, <32 x float> %b
  call void @llvm.riscv.tt.sfp.store(<32 x float> %s, i32 0, i32 7, i32 0)
  ret void
}

; CHECK-LABEL: bitcast:
; CHECK: # %bb.0:
; CHECK-NEXT: sfpload L0, 0, 4, 7
; CHECK-NEXT: sfpstore L0, 0, 0, 7
; CHECK-NEXT: ret
define void @bitcast() nounwind {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load(i32 4, i32 7, i32 0)
  %f = bitcast <32 x i32> %a to <32 x float>
  call void @llvm.riscv.tt.sfp.store(<32 x float> %f, i32 0, i32 7, i32 0)
  ret void
}

; CHECK-LABEL: undefined:
; CHECK: # %bb.0:
; CHECK-NEXT: sfpload L0, 0, 4, 7
; CHECK-NEXT: sfpmov L0, L0, 0
; CHECK-NEXT: sfpstore L0, 0, 4, 7
; CHECK-NEXT: sfpstore L0, 2, 4, 7
; CHECK-NEXT: ret
define void @undefined() nounwind {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load(i32 4, i32 7, i32 0)
  %m1 = call <32 x i32> @llvm.riscv.tt.sfp.assign.lv(<32 x i32> undef, <32 x i32> %a)
  %m2 = call <32 x i32> @llvm.riscv.tt.sfp.assign.lv(<32 x i32> poison, <32 x i32> %m1)
  %f = freeze <32 x i32> %m2
  call void @llvm.riscv.tt.sfp.store(<32 x i32> %f, i32 4, i32 7, i32 0)
  %u = freeze <32 x i32> poison
  call void @llvm.riscv.tt.sfp.store(<32 x i32> %u, i32 4, i32 7, i32 2)
  ret void
}

; A variable as clang and rustc make it, also in a structure and with another
; type.
; CHECK-LABEL: stack_slot:
; CHECK: # %bb.0:
; CHECK-NEXT: sfpload L0, 0, 4, 7
; CHECK-NEXT: andi a0, a0, 1
; CHECK-NEXT: beqz a0, .LBB{{[0-9]+}}_2
; CHECK: sfpload L0, 2, 0, 7
; CHECK-NEXT: .LBB{{[0-9]+}}_2:
; CHECK-NEXT: sfpstore L0, 0, 4, 7
; CHECK-NEXT: ret
define void @stack_slot(i1 %cond) nounwind {
  %v = alloca { i32, <32 x i32> }, align 128
  %p = getelementptr { i32, <32 x i32> }, ptr %v, i32 0, i32 1
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load(i32 4, i32 7, i32 0)
  store <32 x i32> %a, ptr %p
  br i1 %cond, label %yes, label %end

yes:
  %b = call <32 x float> @llvm.riscv.tt.sfp.load(i32 0, i32 7, i32 2)
  store <32 x float> %b, ptr %p
  br label %end

end:
  %c = load <32 x i32>, ptr %p
  call void @llvm.riscv.tt.sfp.store(<32 x i32> %c, i32 4, i32 7, i32 0)
  ret void
}

; 128 bytes of memory are not necessarily for the SFPU. These are ordinary
; copies, which must not use it.
; CHECK-LABEL: copy_words:
; CHECK-NOT: sfp
; CHECK: ret
define void @copy_words(ptr %p, ptr %q, ptr %r) nounwind {
  %a = load <32 x i32>, ptr %p
  store <32 x i32> %a, ptr %q
  store <32 x i32> %a, ptr %r
  ret void
}

; CHECK-LABEL: copy_unaligned_floats:
; CHECK-NOT: sfp
; CHECK-COUNT-64: lhu
; CHECK-NOT: sfp
; CHECK: ret
define void @copy_unaligned_floats(ptr noalias %p, ptr noalias %q) nounwind {
  %a = load <32 x float>, ptr %p, align 2
  store <32 x float> %a, ptr %q, align 2
  ret void
}

; CHECK-LABEL: store_constant:
; CHECK-NOT: sfp
; SCALAR-COUNT-32: sw a1
; CHECK-NOT: sfp
; CHECK: ret
define void @store_constant(ptr %p) nounwind {
  store <32 x i32> splat (i32 7), ptr %p
  ret void
}

; This would be split into two SFPU values.
; CHECK-LABEL: store_larger_constant:
; CHECK-NOT: sfp
; SCALAR-COUNT-48: sw a1
; CHECK-NOT: sfp
; CHECK: ret
define void @store_larger_constant(ptr %p) nounwind {
  store <48 x i32> splat (i32 7), ptr %p
  ret void
}

; CHECK-LABEL: memcpy:
; CHECK-NOT: sfp
; SCALAR-COUNT-32: lw
; CHECK-NOT: sfp
; CHECK: ret
define void @memcpy(ptr %p, ptr %q) nounwind {
  call void @llvm.memcpy.inline(ptr align 4 %p, ptr align 4 %q, i32 128, i1 false)
  ret void
}

; Other vectors aren't SFPU values, and don't become ones when they are
; legalized.
; CHECK-LABEL: other_vectors:
; CHECK-NOT: sfp
; SCALAR-COUNT-32: sb
; RVV: vadd.vi
; CHECK-NOT: sfp
; CHECK: ret
define void @other_vectors(ptr %p, ptr %q) nounwind {
  %a = load <4 x i32>, ptr %p
  %b = add <4 x i32> %a, splat (i32 1)
  store <4 x i32> %b, ptr %p
  %c = load <32 x i8>, ptr %q
  %d = add <32 x i8> %c, splat (i8 1)
  store <32 x i8> %d, ptr %q
  ret void
}

; CHECK-LABEL: other_vectors_compare:
; CHECK-NOT: sfp
; CHECK: ret
define void @other_vectors_compare(ptr %p, ptr %q) nounwind {
  %a = load <32 x i16>, ptr %p
  %b = load <32 x i16>, ptr %q
  %c = icmp slt <32 x i16> %a, %b
  %d = select <32 x i1> %c, <32 x i16> %a, <32 x i16> %b
  store <32 x i16> %d, ptr %p
  ret void
}

; CHECK-LABEL: other_vectors_odd:
; CHECK-NOT: sfp
; CHECK: ret
define void @other_vectors_odd(ptr %p) nounwind {
  %a = load <3 x i32>, ptr %p
  %b = mul <3 x i32> %a, %a
  store <3 x i32> %b, ptr %p
  %c = load <31 x i16>, ptr %p
  %d = xor <31 x i16> %c, splat (i16 5)
  store <31 x i16> %d, ptr %p
  ret void
}
