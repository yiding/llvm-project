; RUN: llc -O3 -mtriple=riscv32 -mcpu=tt-bh-vector < %s \
; RUN:   | FileCheck %s --implicit-check-not=vset
; RUN: llc -O3 -mtriple=riscv32 -mcpu=tt-bh-tensix -mattr=+zve32f < %s \
; RUN:   | FileCheck %s --implicit-check-not=vset
; RUN: llc -O3 -mtriple=riscv32 -mcpu=tt-bh-vector -mattr=-no-implicit-vector \
; RUN:   < %s | FileCheck %s --check-prefix=VECTOR

;; Only use vectors where the program does.

; CHECK-LABEL: copy:
; CHECK: lw
; VECTOR-LABEL: copy:
; VECTOR: vsetivli
define void @copy(ptr noalias %a, ptr noalias %b) {
  call void @llvm.memcpy.p0.p0.i32(ptr align 4 %a, ptr align 4 %b, i32 32, i1 false)
  ret void
}

; CHECK-LABEL: clear:
; CHECK: sw zero
; VECTOR-LABEL: clear:
; VECTOR: vsetivli
define void @clear(ptr %a) {
  call void @llvm.memset.p0.i32(ptr align 4 %a, i8 0, i32 32, i1 false)
  ret void
}

; CHECK-LABEL: compare:
; CHECK: lw
; VECTOR-LABEL: compare:
; VECTOR: vsetivli
define i1 @compare(ptr %a, ptr %b) {
  %x = load i128, ptr %a, align 4
  %y = load i128, ptr %b, align 4
  %r = icmp eq i128 %x, %y
  ret i1 %r
}

; CHECK-LABEL: stores:
; CHECK-COUNT-4: sw
define void @stores(ptr %a) {
  %a1 = getelementptr i32, ptr %a, i32 1
  %a2 = getelementptr i32, ptr %a, i32 2
  %a3 = getelementptr i32, ptr %a, i32 3
  store i32 1, ptr %a, align 4
  store i32 2, ptr %a1, align 4
  store i32 3, ptr %a2, align 4
  store i32 4, ptr %a3, align 4
  ret void
}
