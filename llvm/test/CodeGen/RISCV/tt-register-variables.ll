; RUN: opt -S -passes='default<O2>' -mtriple=riscv32 -mcpu=tt-bh-tensix %s | FileCheck %s --check-prefixes=CHECK,TT
; RUN: opt -S -passes='default<O2>' -mtriple=riscv32 -mcpu=generic-rv32 -mattr=+xtttensixbh %s | FileCheck %s --check-prefixes=CHECK,OTHER

; Queries can be counted, and answered up to a certain one.
; RUN: opt -S -passes='default<O2>' -mtriple=riscv32 -mcpu=tt-bh-tensix -debug-counter=riscv-tt-aa=1000000 %s \
; RUN:   | FileCheck %s --check-prefixes=CHECK,OTHER

; Variables don't have to be loaded again after a store to a register of
; Tenstorrent Blackhole. Everything visible to the hardware stays.

target datalayout = "e-m:e-p:32:32-i64:64-n32-S32"

@tile_size = external global i32
@state = external global i32
@__instrn_buffer = external global [0 x i32]
@l1 = external global i32, section ".l1_data"

;------------------------------------------------------------------------------
; What gets better
;------------------------------------------------------------------------------

; Loads leave a loop with stores to the semaphore and the configuration, whose
; bank depends on a variable, and with a push to the coprocessor.
define void @hoist(i32 %n) {
; CHECK-LABEL: define {{.*}}void @hoist(
; TT:        load i32, ptr @state
; TT:        load i32, ptr @tile_size
; TT:      loop:
; TT-NOT:    load i32
; OTHER:   loop:
; OTHER:     load i32, ptr @tile_size
; CHECK:     store volatile i32 {{.*}}
; CHECK:     call void @llvm.riscv.tt.push
; CHECK:     store volatile i32 0, ptr inttoptr
; TT-NOT:    load i32
; CHECK:     br i1
entry:
  br label %loop
loop:
  %i = phi i32 [ 0, %entry ], [ %next, %loop ]
  %s = load i32, ptr @state
  %z = icmp eq i32 %s, 0
  %cfg = select i1 %z, ptr inttoptr (i32 u0xFFEF0000 to ptr), ptr inttoptr (i32 u0xFFEF0380 to ptr)
  %reg = getelementptr inbounds nuw i8, ptr %cfg, i32 124
  %size = load i32, ptr @tile_size
  %address = mul i32 %size, %i
  store volatile i32 %address, ptr %reg
  call void @llvm.riscv.tt.push(i32 %address)
  store volatile i32 0, ptr inttoptr (i32 u0xFFE80034 to ptr)
  %next = add i32 %i, 1
  %done = icmp eq i32 %next, %n
  br i1 %done, label %exit, label %loop
exit:
  ret void
}

; Only the second store can be seen by anyone.
define void @overwritten() {
; CHECK-LABEL: define {{.*}}void @overwritten(
; OTHER-NEXT:  store i32 1, ptr @state
; CHECK-NEXT:  load volatile i32, ptr inttoptr
; CHECK-NEXT:  store volatile i32 5, ptr inttoptr
; CHECK-NEXT:  store i32 2, ptr @state
; CHECK-NEXT:  ret void
  store i32 1, ptr @state
  %r = load volatile i32, ptr inttoptr (i32 u0xFFE80038 to ptr)
  store volatile i32 5, ptr inttoptr (i32 u0xFFE80034 to ptr)
  store i32 2, ptr @state
  ret void
}

;------------------------------------------------------------------------------
; Volatile accesses keep their number, size and order
;------------------------------------------------------------------------------

define i32 @volatile_order() {
; CHECK-LABEL: define {{.*}}i32 @volatile_order(
; CHECK-NEXT:  store volatile i32 0, ptr inttoptr (i32 -1572812 to ptr)
; CHECK-NEXT:  store volatile i32 0, ptr inttoptr (i32 -1572812 to ptr)
; CHECK-NEXT:  %a = load volatile i32, ptr @state
; CHECK-NEXT:  store volatile i16 1, ptr inttoptr (i32 -1114112 to ptr)
; CHECK-NEXT:  %b = load volatile i32, ptr @state
; CHECK-NEXT:  %c = load volatile i32, ptr inttoptr (i32 -1572812 to ptr)
; CHECK-NEXT:  %d = load volatile i32, ptr inttoptr (i32 -1572812 to ptr)
; CHECK-NEXT:  store volatile i32 7, ptr @state
; CHECK-NEXT:  tail call void @llvm.riscv.tt.push(i32 9)
; CHECK-NEXT:  store volatile i8 2, ptr inttoptr (i32 -1114112 to ptr)
; CHECK-NEXT:  store volatile i32 8, ptr @state
; CHECK-NEXT:  tail call void @llvm.riscv.tt.push(i32 9)
  store volatile i32 0, ptr inttoptr (i32 u0xFFE80034 to ptr)
  store volatile i32 0, ptr inttoptr (i32 u0xFFE80034 to ptr)
  %a = load volatile i32, ptr @state
  store volatile i16 1, ptr inttoptr (i32 u0xFFEF0000 to ptr)
  %b = load volatile i32, ptr @state
  %c = load volatile i32, ptr inttoptr (i32 u0xFFE80034 to ptr)
  %d = load volatile i32, ptr inttoptr (i32 u0xFFE80034 to ptr)
  store volatile i32 7, ptr @state
  call void @llvm.riscv.tt.push(i32 9)
  store volatile i8 2, ptr inttoptr (i32 u0xFFEF0000 to ptr)
  store volatile i32 8, ptr @state
  call void @llvm.riscv.tt.push(i32 9)
  %ab = add i32 %a, %b
  %abc = add i32 %ab, %c
  %abcd = add i32 %abc, %d
  ret i32 %abcd
}

; A poll reads its register again and again, but not the variable.
define i32 @poll() {
; CHECK-LABEL: define {{.*}}i32 @poll(
; TT:          load i32, ptr @state
; CHECK:     loop:
; OTHER:       load i32, ptr @state
; CHECK:       load volatile i32, ptr inttoptr
; TT-NOT:      load i32
; CHECK:       br i1
entry:
  br label %loop
loop:
  store volatile i32 1, ptr inttoptr (i32 u0xFFE80034 to ptr)
  %limit = load i32, ptr @state
  %v = load volatile i32, ptr inttoptr (i32 u0xFFE80038 to ptr)
  %done = icmp ult i32 %v, %limit
  br i1 %done, label %exit, label %loop
exit:
  ret i32 %v
}

;------------------------------------------------------------------------------
; What stays
;------------------------------------------------------------------------------

; Stores to a variable which someone reads afterwards.
define i32 @store_read_here(i1 %c) {
; CHECK-LABEL: define {{.*}}i32 @store_read_here(
; CHECK-NEXT:  store i32 1, ptr @state
; CHECK-NEXT:  store volatile i32 5, ptr inttoptr
; OTHER-NEXT:  load i32, ptr @state
; CHECK-NEXT:  tail call void @read()
; CHECK-NEXT:  store i32 2, ptr @state
; TT-NEXT:     ret i32 1
  store i32 1, ptr @state
  store volatile i32 5, ptr inttoptr (i32 u0xFFE80034 to ptr)
  %v = load i32, ptr @state
  call void @read()
  store i32 2, ptr @state
  ret i32 %v
}

define i32 @store_read_on_one_path(i1 %c) {
; CHECK-LABEL: define {{.*}}i32 @store_read_on_one_path(
; CHECK-NEXT:  store i32 1, ptr @state
; CHECK-NEXT:  store volatile i32 5, ptr inttoptr
; CHECK-NEXT:  br i1 %c
  store i32 1, ptr @state
  store volatile i32 5, ptr inttoptr (i32 u0xFFE80034 to ptr)
  br i1 %c, label %a, label %b
a:
  call void @read()
  br label %b
b:
  store i32 2, ptr @state
  ret i32 0
}

define void @store_before_return() {
; CHECK-LABEL: define {{.*}}void @store_before_return(
; CHECK-DAG:   store i32 1, ptr @state
; CHECK-DAG:   store volatile i32 5, ptr inttoptr
; CHECK:       ret void
  store i32 1, ptr @state
  store volatile i32 5, ptr inttoptr (i32 u0xFFE80034 to ptr)
  ret void
}

define void @store_before_fence() {
; CHECK-LABEL: define {{.*}}void @store_before_fence(
; CHECK-NEXT:  store i32 1, ptr @state
; CHECK-NEXT:  fence seq_cst
; CHECK-NEXT:  store volatile i32 5, ptr inttoptr
; CHECK-NEXT:  fence seq_cst
; CHECK-NEXT:  store i32 2, ptr @state
; CHECK-NEXT:  ret void
  store i32 1, ptr @state
  fence seq_cst
  store volatile i32 5, ptr inttoptr (i32 u0xFFE80034 to ptr)
  fence seq_cst
  store i32 2, ptr @state
  ret void
}

define i32 @store_before_asm() {
; CHECK-LABEL: define {{.*}}i32 @store_before_asm(
; CHECK-NEXT:  store i32 1, ptr @state
; CHECK-NEXT:  store volatile i32 5, ptr inttoptr
; CHECK-NEXT:  tail call void asm sideeffect "", "~{memory}"()
; CHECK-NEXT:  %v = load i32, ptr @state
; CHECK-NEXT:  store i32 2, ptr @state
; CHECK-NEXT:  ret i32 %v
  store i32 1, ptr @state
  store volatile i32 5, ptr inttoptr (i32 u0xFFE80034 to ptr)
  call void asm sideeffect "", "~{memory}"()
  %v = load i32, ptr @state
  store i32 2, ptr @state
  ret i32 %v
}

; An address which is a register or something else.
define i32 @fused_address(i1 %c, ptr %l1) {
; CHECK-LABEL: define {{.*}}i32 @fused_address(
; CHECK:       load i32, ptr @state
; CHECK:       store volatile i32 5, ptr %p
; CHECK-NEXT:  %b = load i32, ptr @state
  %p = select i1 %c, ptr inttoptr (i32 u0xFFE80034 to ptr), ptr %l1
  %a = load i32, ptr @state
  store volatile i32 5, ptr %p
  %b = load i32, ptr @state
  %ab = add i32 %a, %b
  ret i32 %ab
}

; The instruction buffer has a name.
define i32 @instruction_buffer() {
; CHECK-LABEL: define {{.*}}i32 @instruction_buffer(
; CHECK-NEXT:  store i32 1, ptr @__instrn_buffer
; CHECK-NEXT:  store volatile i32 5, ptr inttoptr (i32 -1835008 to ptr)
; CHECK-NEXT:  %b = load i32, ptr @__instrn_buffer
; CHECK-NEXT:  store i32 2, ptr @__instrn_buffer
; CHECK-NEXT:  ret i32 %b
  store i32 1, ptr @__instrn_buffer
  store volatile i32 5, ptr inttoptr (i32 u0xFFE40000 to ptr)
  %b = load i32, ptr @__instrn_buffer
  store i32 2, ptr @__instrn_buffer
  ret i32 %b
}

; What the coprocessor and the NoC read when a register tells them to.
define i32 @l1_data(ptr %p) {
; CHECK-LABEL: define {{.*}}i32 @l1_data(
; CHECK-NEXT:  store i32 1, ptr @l1
; CHECK-NEXT:  store i32 1, ptr %p
; CHECK-NEXT:  store i32 1, ptr inttoptr (i32 1048576 to ptr)
; CHECK-NEXT:  store volatile i32 5, ptr inttoptr
; CHECK-NEXT:  load i32, ptr @l1
; CHECK-NEXT:  load i32, ptr %p
; CHECK-NEXT:  load i32, ptr inttoptr
; CHECK-NEXT:  store i32 2, ptr @l1
; CHECK-NEXT:  store i32 2, ptr %p
; CHECK-NEXT:  store i32 2, ptr inttoptr
  store i32 1, ptr @l1
  store i32 1, ptr %p
  store i32 1, ptr inttoptr (i32 u0x100000 to ptr)
  store volatile i32 5, ptr inttoptr (i32 u0xFFE80034 to ptr)
  %a = load i32, ptr @l1
  %b = load i32, ptr %p
  %c = load i32, ptr inttoptr (i32 u0x100000 to ptr)
  store i32 2, ptr @l1
  store i32 2, ptr %p
  store i32 2, ptr inttoptr (i32 u0x100000 to ptr)
  %ab = add i32 %a, %b
  %abc = add i32 %ab, %c
  ret i32 %abc
}

declare void @read()
declare void @llvm.riscv.tt.push(i32)
