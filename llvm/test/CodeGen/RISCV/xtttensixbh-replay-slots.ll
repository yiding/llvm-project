; RUN: rm -rf %t && split-file %s %t
; RUN: opt -mtriple=riscv32 -mattr=+xtttensixbh -passes=riscv-replay-slots -S < %t/free.ll | FileCheck %t/free.ll
; RUN: opt -mtriple=riscv32 -mattr=+xtttensixbh -passes=riscv-replay-slots -riscv-sfpu-replay-slots=32 -S < %t/free.ll | FileCheck %t/free.ll --check-prefix=ALL
; RUN: opt -mtriple=riscv32 -mattr=+xtttensixbh -passes=riscv-replay-slots -riscv-sfpu-replay-slots=0 -S < %t/free.ll | FileCheck %t/free.ll --check-prefix=OFF
; RUN: opt -mtriple=riscv32 -passes=riscv-replay-slots -S < %t/free.ll | FileCheck %t/free.ll --check-prefix=OFF
; RUN: opt -mtriple=riscv32 -mattr=+xtttensixbh -passes=riscv-replay-slots -S < %t/used.ll | FileCheck %t/used.ll
; RUN: sed -E 's/tt[.]push[(]i32 ([0-9u])/tt.push.const(i32 \1/' %t/used.ll \
; RUN:   | opt -mtriple=riscv32 -mattr=+xtttensixbh -passes=riscv-replay-slots -S | FileCheck %t/used.ll
; RUN: opt -mtriple=riscv32 -mattr=+xtttensixbh -passes=riscv-replay-slots -S < %t/runtime.ll | FileCheck %t/runtime.ll
; RUN: opt -mtriple=riscv32 -mattr=+xtttensixbh -passes=riscv-replay-slots -S < %t/closed.ll | FileCheck %t/closed.ll
; RUN: opt -mtriple=riscv32 -mattr=+xtttensixbh -passes=riscv-replay-slots -S < %t/operands.ll | FileCheck %t/operands.ll
; RUN: opt -mtriple=riscv32 -mattr=+xtttensixbh -passes=riscv-replay-slots -riscv-sfpu-replay-slots=32 -S < %t/forms.ll | FileCheck %t/forms.ll
; RUN: opt -mtriple=riscv32 -mattr=+xtttensixbh -passes=riscv-replay-slots -S < %t/mop.ll | FileCheck %t/mop.ll

; In these, a function is added to free.ll that takes all slots away.
; RUN: cat %t/free.ll %t/any-word.ll | opt -mtriple=riscv32 -mattr=+xtttensixbh -passes=riscv-replay-slots -S \
; RUN:   -pass-remarks-missed=riscv-replay-slots 2>&1 | FileCheck %t/free.ll --check-prefixes=OFF,WORD
; RUN: cat %t/free.ll %t/any-word-pointer.ll | opt -mtriple=riscv32 -mattr=+xtttensixbh -passes=riscv-replay-slots -S \
; RUN:   -pass-remarks-missed=riscv-replay-slots 2>&1 | FileCheck %t/free.ll --check-prefixes=OFF,WORD
; RUN: cat %t/free.ll %t/bytes.ll | opt -mtriple=riscv32 -mattr=+xtttensixbh -passes=riscv-replay-slots -S \
; RUN:   -pass-remarks-missed=riscv-replay-slots 2>&1 | FileCheck %t/free.ll --check-prefixes=OFF,WORD
; RUN: cat %t/free.ll %t/memcpy.ll | opt -mtriple=riscv32 -mattr=+xtttensixbh -passes=riscv-replay-slots -S \
; RUN:   -pass-remarks-missed=riscv-replay-slots 2>&1 | FileCheck %t/free.ll --check-prefixes=OFF,WORD
; RUN: cat %t/free.ll %t/asm.ll | opt -mtriple=riscv32 -mattr=+xtttensixbh -passes=riscv-replay-slots -S \
; RUN:   -pass-remarks-missed=riscv-replay-slots 2>&1 | FileCheck %t/free.ll --check-prefixes=OFF,ASM
; RUN: cat %t/free.ll %t/external.ll | opt -mtriple=riscv32 -mattr=+xtttensixbh -passes=riscv-replay-slots -S \
; RUN:   -pass-remarks-missed=riscv-replay-slots 2>&1 | FileCheck %t/free.ll --check-prefixes=OFF,CALL
; RUN: cat %t/free.ll %t/weak.ll | opt -mtriple=riscv32 -mattr=+xtttensixbh -passes=riscv-replay-slots -S \
; RUN:   -pass-remarks-missed=riscv-replay-slots 2>&1 | FileCheck %t/free.ll --check-prefixes=OFF,CALL
; RUN: cat %t/free.ll %t/indirect.ll | opt -mtriple=riscv32 -mattr=+xtttensixbh -passes=riscv-replay-slots -S \
; RUN:   -pass-remarks-missed=riscv-replay-slots 2>&1 | FileCheck %t/free.ll --check-prefixes=OFF,CALL
; RUN: cat %t/free.ll %t/open-call.ll | opt -mtriple=riscv32 -mattr=+xtttensixbh -passes=riscv-replay-slots -S \
; RUN:   -pass-remarks-missed=riscv-replay-slots 2>&1 | FileCheck %t/free.ll --check-prefixes=OFF,OPENCALL
; RUN: cat %t/free.ll %t/open-return.ll | opt -mtriple=riscv32 -mattr=+xtttensixbh -passes=riscv-replay-slots -S \
; RUN:   -pass-remarks-missed=riscv-replay-slots 2>&1 | FileCheck %t/free.ll --check-prefixes=OFF,OPENRETURN
; RUN: cat %t/free.ll %t/open-loop.ll | opt -mtriple=riscv32 -mattr=+xtttensixbh -passes=riscv-replay-slots -S \
; RUN:   -pass-remarks-missed=riscv-replay-slots 2>&1 | FileCheck %t/free.ll --check-prefixes=OFF,OPENRETURN
; RUN: cat %t/free.ll %t/passed-buffer.ll | opt -mtriple=riscv32 -mattr=+xtttensixbh -passes=riscv-replay-slots -S \
; RUN:   -pass-remarks-missed=riscv-replay-slots 2>&1 | FileCheck %t/free.ll --check-prefixes=OFF,PASSED
; RUN: cat %t/free.ll %t/wide-pointer.ll | opt -mtriple=riscv32 -mattr=+xtttensixbh -passes=riscv-replay-slots -S \
; RUN:   -pass-remarks-missed=riscv-replay-slots 2>&1 | FileCheck %t/free.ll --check-prefixes=OFF,WORD
; RUN: cat %t/free.ll %t/atomic-pointer.ll | opt -mtriple=riscv32 -mattr=+xtttensixbh -passes=riscv-replay-slots -S \
; RUN:   -pass-remarks-missed=riscv-replay-slots 2>&1 | FileCheck %t/free.ll --check-prefixes=OFF,WORD
; RUN: cat %t/free.ll %t/mop-word.ll | opt -mtriple=riscv32 -mattr=+xtttensixbh -passes=riscv-replay-slots -S \
; RUN:   -pass-remarks-missed=riscv-replay-slots 2>&1 | FileCheck %t/free.ll --check-prefixes=OFF,MOP
; RUN: cat %t/free.ll %t/mop-index.ll | opt -mtriple=riscv32 -mattr=+xtttensixbh -passes=riscv-replay-slots -S \
; RUN:   -pass-remarks-missed=riscv-replay-slots 2>&1 | FileCheck %t/free.ll --check-prefixes=OFF,MOP
; RUN: cat %t/free.ll %t/mop-pair.ll | opt -mtriple=riscv32 -mattr=+xtttensixbh -passes=riscv-replay-slots -S \
; RUN:   -pass-remarks-missed=riscv-replay-slots 2>&1 | FileCheck %t/free.ll --check-prefixes=OFF,MOP
; RUN: cat %t/free.ll %t/mop-memcpy.ll | opt -mtriple=riscv32 -mattr=+xtttensixbh -passes=riscv-replay-slots -S \
; RUN:   -pass-remarks-missed=riscv-replay-slots 2>&1 | FileCheck %t/free.ll --check-prefixes=OFF,MOP
; RUN: cat %t/free.ll %t/mop-phi.ll | opt -mtriple=riscv32 -mattr=+xtttensixbh -passes=riscv-replay-slots -S \
; RUN:   -pass-remarks-missed=riscv-replay-slots 2>&1 | FileCheck %t/free.ll --check-prefixes=OFF,MOP
; RUN: cat %t/free.ll %t/mop-asm.ll | opt -mtriple=riscv32 -mattr=+xtttensixbh -passes=riscv-replay-slots -S \
; RUN:   -pass-remarks-missed=riscv-replay-slots 2>&1 | FileCheck %t/free.ll --check-prefixes=OFF,ASM
; RUN: cat %t/free.ll %t/mop-record.ll | opt -mtriple=riscv32 -mattr=+xtttensixbh -passes=riscv-replay-slots -S \
; RUN:   -pass-remarks-missed=riscv-replay-slots 2>&1 | FileCheck %t/free.ll --check-prefixes=OFF,MOPRECORD
; RUN: cat %t/free.ll %t/mop-passed.ll | opt -mtriple=riscv32 -mattr=+xtttensixbh -passes=riscv-replay-slots -S \
; RUN:   -pass-remarks-missed=riscv-replay-slots 2>&1 | FileCheck %t/free.ll --check-prefixes=OFF,MOPPASSED
; RUN: cat %t/free.ll %t/mop-stored.ll | opt -mtriple=riscv32 -mattr=+xtttensixbh -passes=riscv-replay-slots -S \
; RUN:   -pass-remarks-missed=riscv-replay-slots 2>&1 | FileCheck %t/free.ll --check-prefixes=OFF,MOPSTORED

;--- free.ll
; Nothing uses the buffer. Slots 0 to 15 are free.
; WORD: remark: {{.*}} the replay buffer isn't used for repeated instructions: this could push any instruction
; MOP: remark: {{.*}} this could put any instruction into a mop
; MOPPASSED: remark: {{.*}} the address of the configuration of mops is passed to a function
; MOPSTORED: remark: {{.*}} the address of the configuration of mops is stored
; MOPRECORD: remark: {{.*}} a mop could record the instructions after it
; ASM: remark: {{.*}} this inline assembly isn't understood
; CALL: remark: {{.*}} this function could use the replay buffer
; OPENCALL: remark: {{.*}} the instructions of this function could be recorded by the program
; OPENRETURN: remark: {{.*}} the caller's instructions could be recorded by the program
; PASSED: remark: {{.*}} the address of the instruction buffer is passed to a function
; CHECK: define void @word() [[FREE:#[0-9]+]]
; CHECK: define void @intrinsic({{.*}}) [[FREE]]
; CHECK: define void @no_push({{.*}}) [[NOTHING:#[0-9]+]]
; CHECK: define void @no_optimization() [[OPTNONE:#[0-9]+]]
; CHECK: define void @interrupt() [[INTERRUPT:#[0-9]+]]
; CHECK: define void @less() [[LESS:#[0-9]+]]
; CHECK: define void @more() [[MORE:#[0-9]+]]
; CHECK: define void @none() [[NONE:#[0-9]+]]
; CHECK-DAG: attributes [[FREE]] = {{{.*}} "riscv-tt-replay-slots"="65535"
; CHECK-DAG: attributes [[NOTHING]] = { "target-features"="+xtttensixbh" }
; CHECK-DAG: attributes [[OPTNONE]] = { noinline optnone "target-features"="+xtttensixbh" }
; CHECK-DAG: attributes [[INTERRUPT]] = { "interrupt"="machine" "target-features"="+xtttensixbh" }
; CHECK-DAG: attributes [[LESS]] = {{{.*}} "riscv-tt-replay-slots"="255" {{.*}}"tt-tensix-replay-buffer-size"="8" }
; CHECK-DAG: attributes [[MORE]] = {{{.*}} "riscv-tt-replay-slots"="4294967295" {{.*}}"tt-tensix-replay-buffer-size"="32" }
; CHECK-DAG: attributes [[NONE]] = { "target-features"="+xtttensixbh" "tt-tensix-replay-buffer-size"="0" }
; ALL: define void @word() [[FREE:#[0-9]+]]
; ALL: attributes [[FREE]] = {{{.*}} "riscv-tt-replay-slots"="4294967295"
; OFF-NOT: "riscv-tt-replay-slots"
define void @word() {
  call void @llvm.riscv.tt.push(i32 u0x84000120)
  ret void
}
define void @intrinsic(ptr %p) {
  %v = call <32 x i32> @llvm.riscv.tt.sfp.loadi(i32 1, i32 2)
  store i32 u0x84000120, ptr %p
  ret void
}
define void @no_push(ptr %p) {
  store i32 u0x84000120, ptr %p
  ret void
}
define void @no_optimization() noinline optnone {
  call void @llvm.riscv.tt.push(i32 u0x84000120)
  ret void
}
define void @interrupt() "interrupt"="machine" {
  call void @llvm.riscv.tt.push(i32 u0x84000120)
  ret void
}
define void @less() "tt-tensix-replay-buffer-size"="8" {
  call void @llvm.riscv.tt.push(i32 u0x84000120)
  ret void
}
define void @more() "tt-tensix-replay-buffer-size"="32" {
  call void @llvm.riscv.tt.push(i32 u0x84000120)
  ret void
}
define void @none() "tt-tensix-replay-buffer-size"="0" {
  call void @llvm.riscv.tt.push(i32 u0x84000120)
  ret void
}
@__instrn_buffer = external global [0 x i32]

;--- used.ll
; Other functions use slots 2 and 3 (a recording), 8 or 9 (played, with a start
; that isn't a constant), and 10 (inline assembly). Words for a mop have slots 5
; (stored), 11 (one of two values), 12 (passed to a function), 13 (returned), and
; 14 (in a variable).
; CHECK: define void @kernel() [[SOME:#[0-9]+]]
; CHECK: define void @record() [[RECORD:#[0-9]+]]
; CHECK: attributes [[SOME]] = { "riscv-tt-replay-slots"="32979"
; CHECK: attributes [[RECORD]] = { "riscv-tt-replay-recording"="2" "riscv-tt-replay-slots"="32979"
@__instrn_buffer = external global [0 x i32]
define void @kernel() {
  call void @llvm.riscv.tt.push(i32 u0x84000120)
  call void @memcpy(ptr null, ptr null, i32 4)
  %r = call i32 @__divsi3(i32 1, i32 1)
  ret void
}
define void @record() {
  call void @llvm.riscv.tt.push(i32 u0x04008021)
  call void @llvm.riscv.tt.push(i32 u0x84000120)
  call void @llvm.riscv.tt.push(i32 u0x84000120)
  ret void
}
define void @mop_template(ptr %p) {
  store i32 u0x04014010, ptr %p
  ret void
}
define internal i32 @mop_words(i1 %c, i32 %w, ptr %p) noinline {
  %v = select i1 %c, i32 u0x0402c010, i32 u0x84000120
  store i32 %v, ptr %p
  store i32 %w, ptr %p
  ret i32 u0x04034010
}
define i32 @pass_mop_word(i1 %c, ptr %p) {
  %w = call i32 @mop_words(i1 %c, i32 u0x04030010, ptr %p)
  ret i32 %w
}
@mop_data = constant { i32, [2 x i32] } { i32 1, [2 x i32] [i32 u0x02000000, i32 u0x04038010] }
; As in the C library.
define void @no_coprocessor(ptr %p, i32 %w) "target-features"="-xtttensixbh" {
  store i32 %w, ptr %p
  ret void
}
define void @play(i32 %n) {
  %b = and i32 %n, 1
  %s = shl i32 %b, 14
  %w = or disjoint i32 %s, u0x04020010
  store volatile i32 %w, ptr @__instrn_buffer
  ret void
}
define void @assembly() {
  call void asm sideeffect ".ttinsn 67272720", ""()
  ret void
}
declare void @memcpy(ptr, ptr, i32)
declare i32 @__divsi3(i32, i32)

;--- runtime.ll
; The length of the recording isn't known, but it is less than 4, from slot 0.
; It isn't known what it records in its own function.
; CHECK: define void @kernel() [[SOME:#[0-9]+]]
; CHECK: define void @record(i32 %n) [[NOTHING:#[0-9]+]]
; CHECK-DAG: attributes [[NOTHING]] = { "target-features"="+xtttensixbh" }
; CHECK-DAG: attributes [[SOME]] = {{{.*}} "riscv-tt-replay-slots"="65528"
define void @kernel() {
  call void @llvm.riscv.tt.push(i32 u0x84000120)
  ret void
}
define void @record(i32 %n) {
  %b = and i32 %n, 1
  %l = shl i32 %b, 5
  %w = or disjoint i32 %l, u0x04000011
  call void @llvm.riscv.tt.push(i32 %w)
  call void @llvm.riscv.tt.push(i32 u0x84000120)
  call void @llvm.riscv.tt.push(i32 u0x84000120)
  call void @llvm.riscv.tt.push(i32 u0x84000120)
  ret void
}

;--- operands.ll
; The opcode is known if operands that aren't are added to it, also after
; instcombine has made an or of the addition.
; CHECK: define void @add(i32 %n) [[ALL:#[0-9]+]]
; CHECK: define void @or(i32 %n) [[ALL]]
; CHECK: attributes [[ALL]] = {{{.*}} "riscv-tt-replay-slots"="65535"
define void @add(i32 %n) {
  %a = shl nuw nsw i32 %n, 2
  %w = add nuw nsw i32 %a, u0x100ec000
  call void @llvm.riscv.tt.push(i32 %w)
  ret void
}
define void @or(i32 %n) {
  %a = shl nuw nsw i32 %n, 2
  %b = or disjoint i32 %a, u0x100ec000
  %w = add nuw nsw i32 %b, %n
  call void @llvm.riscv.tt.push(i32 %w)
  ret void
}

;--- closed.ll
; The recording is finished before the call and return on all paths.
; CHECK: define void @f(i1 %c) [[SOME:#[0-9]+]]
; CHECK: attributes [[SOME]] = {{{.*}} "riscv-tt-replay-slots"="65532"
define void @f(i1 %c) {
  br i1 %c, label %a, label %b
a:
  call void @llvm.riscv.tt.push(i32 u0x04000021)
  call void @llvm.riscv.tt.push(i32 u0x84000120)
  br label %b
b:
  call void @llvm.riscv.tt.push(i32 u0x84000120)
  call void @f(i1 0)
  ret void
}

;--- any-word.ll
define void @any(i32 %w) {
  call void @llvm.riscv.tt.push(i32 %w)
  ret void
}
;--- any-word-pointer.ll
define void @any(i32 %w, ptr %p) {
  store volatile i32 %w, ptr %p
  ret void
}
;--- bytes.ll
define void @any(i8 %b) {
  store volatile i8 %b, ptr @__instrn_buffer
  ret void
}
;--- memcpy.ll
define void @any(ptr %p) {
  call void @llvm.memcpy.p0.p0.i32(ptr @__instrn_buffer, ptr %p, i32 4, i1 true)
  ret void
}
;--- asm.ll
define void @any() {
  call void asm sideeffect "unknown_macro", ""()
  ret void
}
;--- external.ll
declare void @g()
define void @any() {
  call void @g()
  ret void
}
;--- weak.ll
define weak void @g() {
  ret void
}
define void @any() {
  call void @g()
  ret void
}
;--- indirect.ll
define void @any(ptr %f) {
  call void %f()
  ret void
}
;--- open-call.ll
define void @any() {
  call void @llvm.riscv.tt.push(i32 u0x04000021)
  call void @word()
  call void @word()
  ret void
}
;--- open-return.ll
define void @any() {
  call void @llvm.riscv.tt.push(i32 u0x04000021)
  call void @llvm.riscv.tt.push(i32 u0x84000120)
  ret void
}
;--- open-loop.ll
define void @any(i1 %c) {
  br label %loop
loop:
  br i1 %c, label %exit, label %latch
latch:
  call void @llvm.riscv.tt.push(i32 u0x04000011)
  br label %loop
exit:
  ret void
}
;--- passed-buffer.ll
define void @any() {
  call void @word(ptr @__instrn_buffer)
  ret void
}
;--- mop.ll
; The numbers of iterations can be anything. The instructions are known, and one
; plays a slot from 1 to 3.
; CHECK: define void @kernel() [[SOME:#[0-9]+]]
; CHECK: attributes [[SOME]] = {{{.*}} "riscv-tt-replay-slots"="65521"
define void @kernel() {
  call void @llvm.riscv.tt.push(i32 u0x84000120)
  ret void
}
define void @mop(i32 %outer, i32 %inner, i1 %c) {
  store volatile i32 %outer, ptr inttoptr (i32 u0xffb80000 to ptr)
  store volatile i32 %inner, ptr getelementptr (i8, ptr inttoptr (i32 u0xffb80000 to ptr), i32 4)
  store volatile i32 u0x02000000, ptr inttoptr (i32 u0xffb80008 to ptr)
  %w = select i1 %c, i32 u0x04004010, i32 u0x0400c010
  store volatile i32 %w, ptr getelementptr (i8, ptr inttoptr (i32 u0xffb80000 to ptr), i32 32)
  store volatile i32 %outer, ptr inttoptr (i32 u0xffb80024 to ptr)
  %f = and i32 %inner, u0xffffff
  %x = or disjoint i32 %f, u0x37000000
  store volatile i32 %x, ptr inttoptr (i32 u0xffb8000c to ptr)
  ret void
}

;--- forms.ll
; Each ttreplay plays another slot, 0 to 25. None is pushed here.
; CHECK: define void @kernel() [[SOME:#[0-9]+]]
; CHECK: attributes [[SOME]] = {{{.*}} "riscv-tt-replay-slots"="4227858432"
define void @kernel() {
  call void @llvm.riscv.tt.push(i32 u0x84000120)
  ret void
}
define void @store_i64(ptr %p) {
  store i64 u0x0200000004000010, ptr %p
  store i64 u0x0400401002000000, ptr %p
  ret void
}
define void @store_aggregate(ptr %p) {
  store [2 x i32] [i32 u0x02000000, i32 u0x04008010], ptr %p
  store { i8, i32 } { i8 1, i32 u0x0400c010 }, ptr %p
  store <2 x i32> <i32 u0x02000000, i32 u0x04010010>, ptr %p
  store float bitcast (i32 u0x04014010 to float), ptr %p
  ret void
}
; Like constants from Rust.
@bytes = private constant <{ [8 x i8] }> <{ [8 x i8] c"\00\00\00\02\10\80\01\04" }>
@packed = private constant <{ i8, [4 x i8], ptr }> <{ i8 1, [4 x i8] c"\10\c0\01\04", ptr @bytes }>
@unaligned = private constant [9 x i8] c"\01\01\01\10\00\06\04\01\01"
@halves = private constant { i16, i16 } { i16 u0x0010, i16 u0x0402 }
@variable = internal global [2 x i64] [i64 0, i64 u0x0402401000000000]
@alias = alias i64, ptr @variable
define void @store_bytes(ptr %p) {
  %p1 = getelementptr i8, ptr %p, i32 1
  %p2 = getelementptr i8, ptr %p, i32 2
  %p3 = getelementptr i8, ptr %p, i32 3
  %p4 = getelementptr i8, ptr %p, i32 4
  %p6 = getelementptr i8, ptr %p, i32 6
  store i8 4, ptr %p3
  store i8 2, ptr %p2
  store i8 128, ptr %p1
  store i8 16, ptr %p
  store i16 u0xc010, ptr %p4
  store i16 u0x0402, ptr %p6
  ret void
}
define internal void @take({ i32, i32 } %s, i64 %t, [2 x i32] %u) noinline {
  ret void
}
define void @pass(i32 %n) {
  %s0 = insertvalue { i32, i32 } poison, i32 %n, 0
  %s = insertvalue { i32, i32 } %s0, i32 u0x04030010, 1
  call void @take({ i32, i32 } %s, i64 u0x0403401000000000, [2 x i32] [i32 u0x04038010, i32 0])
  ret void
}
define i64 @return_i64() {
  ret i64 u0x0403c01000000001
}
define { i32, i32 } @return_pair() {
  ret { i32, i32 } { i32 1, i32 u0x04040010 }
}
define i64 @phi_i64(i1 %c) {
  br i1 %c, label %a, label %b
a:
  br label %b
b:
  %r = phi i64 [ 0, %0 ], [ u0x0404401000000000, %a ]
  ret i64 %r
}
define <2 x i32> @vector(<2 x i32> %x) {
  %r = or disjoint <2 x i32> %x, <i32 0, i32 u0x04064010>
  ret <2 x i32> %r
}
; The other word isn't known.
define i64 @merge(i32 %n) {
  %z = zext i32 %n to i64
  %r = or disjoint i64 %z, u0x0404801000000000
  %h = shl i64 %z, 32
  %s = or disjoint i64 %h, 67420176
  %t = select i1 true, i64 %r, i64 %s
  ret i64 %t
}
; Fields can come from anywhere. Here, only what doesn't matter isn't known.
define void @fields(i32 %n, ptr %p) {
  %x = and i32 %n, u0xff000000
  %o = or i32 %x, u0x04050010
  %a = add i32 %x, u0x04054010
  %e = xor i32 %x, u0x04058010
  %s = sub i32 u0x0405c010, %x
  store i32 %o, ptr %p
  store i32 %a, ptr %p
  store i32 %e, ptr %p
  store i32 %s, ptr %p
  ret void
}

;--- wide-pointer.ll
define void @any(i64 %w, ptr %p) {
  store volatile i64 %w, ptr %p
  ret void
}
;--- atomic-pointer.ll
define void @any(i32 %w, ptr %p) {
  store atomic i32 %w, ptr %p unordered, align 4
  ret void
}
;--- mop-word.ll
define void @any(i32 %w) {
  store volatile i32 %w, ptr inttoptr (i32 u0xffb80008 to ptr)
  ret void
}
;--- mop-index.ll
define void @any(i32 %w, i32 %i) {
  %p = getelementptr i32, ptr inttoptr (i32 u0xffb80000 to ptr), i32 %i
  store volatile i32 %w, ptr %p
  ret void
}
;--- mop-pair.ll
define void @any(i64 %w) {
  store volatile i64 %w, ptr inttoptr (i32 u0xffb80004 to ptr)
  ret void
}
;--- mop-memcpy.ll
define void @any(ptr %p) {
  call void @llvm.memcpy.p0.p0.i32(ptr inttoptr (i32 u0xffb80000 to ptr), ptr %p, i32 36, i1 true)
  ret void
}
;--- mop-phi.ll
define void @any(i1 %c, ptr %p) {
  br i1 %c, label %a, label %b
a:
  %l = load i32, ptr %p
  br label %b
b:
  %w = phi i32 [ u0x02000000, %0 ], [ %l, %a ]
  store volatile i32 %w, ptr inttoptr (i32 u0xffb80014 to ptr)
  ret void
}
;--- mop-passed.ll
define internal void @store(ptr %p, i32 %w) {
  store i32 %w, ptr %p
  ret void
}
define void @any(i32 %w) {
  call void @store(ptr inttoptr (i32 u0xffb80000 to ptr), i32 %w)
  ret void
}
;--- mop-stored.ll
define void @any(ptr %p) {
  store ptr inttoptr (i32 u0xffb80000 to ptr), ptr %p
  ret void
}
;--- mop-asm.ll
define void @any(i32 %w) {
  call void asm sideeffect "sw $1, ($0)", "r,r"(ptr inttoptr (i32 u0xffb80014 to ptr), i32 %w)
  ret void
}
;--- mop-record.ll
define void @any() {
  store volatile i32 u0x04000043, ptr inttoptr (i32 u0xffb80020 to ptr)
  ret void
}
