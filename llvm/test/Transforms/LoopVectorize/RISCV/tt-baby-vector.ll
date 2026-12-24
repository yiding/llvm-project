; RUN: opt -mtriple=riscv32 -mcpu=tt-bh-vector -passes='default<O3>' -S < %s \
; RUN:   | FileCheck %s
; RUN: opt -mtriple=riscv32 -mcpu=tt-bh-tensix -mattr=+zve32f \
; RUN:   -passes='default<O3>' -S < %s | FileCheck %s
; RUN: opt -mtriple=riscv32 -mcpu=tt-bh-vector -mattr=-no-implicit-vector \
; RUN:   -passes='default<O3>' -S < %s | FileCheck %s --check-prefix=VECTOR

;; Neither the loop nor the SLP vectorizer uses vectors for Tenstorrent's baby
;; cores.

; CHECK-LABEL: define {{.*}}@loop(
; CHECK-NOT: x i32>
; CHECK-LABEL: define {{.*}}@slp(
; CHECK-NOT: x i32>
; VECTOR-LABEL: define {{.*}}@loop(
; VECTOR: x i32>
; VECTOR-LABEL: define {{.*}}@slp(
; VECTOR: x i32>
define void @loop(ptr noalias %a, ptr noalias %b, i32 %n) {
entry:
  br label %body
body:
  %i = phi i32 [ 0, %entry ], [ %next, %body ]
  %p = getelementptr i32, ptr %a, i32 %i
  %q = getelementptr i32, ptr %b, i32 %i
  %x = load i32, ptr %p, align 4
  %y = load i32, ptr %q, align 4
  %z = mul i32 %x, %y
  store i32 %z, ptr %p, align 4
  %next = add nuw nsw i32 %i, 1
  %c = icmp ult i32 %next, %n
  br i1 %c, label %body, label %end
end:
  ret void
}

define void @slp(ptr noalias %a, ptr noalias %b) {
  %b1 = getelementptr i32, ptr %b, i32 1
  %b2 = getelementptr i32, ptr %b, i32 2
  %b3 = getelementptr i32, ptr %b, i32 3
  %x0 = load i32, ptr %b, align 4
  %x1 = load i32, ptr %b1, align 4
  %x2 = load i32, ptr %b2, align 4
  %x3 = load i32, ptr %b3, align 4
  %y0 = mul i32 %x0, %x0
  %y1 = mul i32 %x1, %x1
  %y2 = mul i32 %x2, %x2
  %y3 = mul i32 %x3, %x3
  %a1 = getelementptr i32, ptr %a, i32 1
  %a2 = getelementptr i32, ptr %a, i32 2
  %a3 = getelementptr i32, ptr %a, i32 3
  store i32 %y0, ptr %a, align 4
  store i32 %y1, ptr %a1, align 4
  store i32 %y2, ptr %a2, align 4
  store i32 %y3, ptr %a3, align 4
  ret void
}
