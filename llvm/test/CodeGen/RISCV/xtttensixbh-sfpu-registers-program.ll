; RUN: split-file %s %t
; RUN: llc -mtriple=riscv32 -mattr=+xtttensixbh -verify-machineinstrs < %t/program.ll | FileCheck %t/program.ll
; RUN: llc -mtriple=riscv32 -mattr=+xtttensixbh -verify-machineinstrs < %t/sfpu.ll | FileCheck %t/sfpu.ll
; RUN: llc -mtriple=riscv32 -mattr=+xtttensixbh -verify-machineinstrs < %t/phi.ll | FileCheck %t/phi.ll
; RUN: llc -mtriple=riscv32 -mattr=+xtttensixbh -verify-machineinstrs < %t/config.ll | FileCheck %t/config.ll
; RUN: llc -mtriple=riscv32 -mattr=+xtttensixbh -verify-machineinstrs < %t/indirect.ll | FileCheck %t/indirect.ll
; RUN: llc -mtriple=riscv32 -mattr=+xtttensixbh -verify-machineinstrs < %t/library.ll | FileCheck %t/library.ll

; If the module is the whole program, it shows whether mops, ttreplays and calls
; can need the content of named registers. L0 has a value first. Where it isn't
; needed, the load and store of the other value use L0, otherwise L1. After the
; end of a function that isn't _start it could be needed, so a word replaces it.

;--- program.ll
; None of them has something to do with the SFPU, except for a template.

; The first function is called before a word that can read registers, and
; nothing uses them after the last one.
define void @_start() nounwind {
; CHECK-LABEL: _start:
; CHECK: sfpload L0, 2, 3, 7
  call void @not_last()
  call void @llvm.riscv.tt.push(i32 1912922112) ; sfpstore L0, 0, 4, 7
  %a = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.writelreg.v32f32(<32 x float> %a, i32 0)
  %b = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 2)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %b, i32 3, i32 7, i32 2)
  call void @llvm.riscv.tt.push(i32 1895825408) ; sfploadi L0, 0, 0
  call void @last()
  ret void
}

; Nothing reads a register after the end of the program.
define void @last() noinline nounwind {
; CHECK-LABEL: last:
; CHECK: sfpload L0, 2, 3, 7
  %a = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.writelreg.v32f32(<32 x float> %a, i32 0)
  %b = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 2)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %b, i32 3, i32 7, i32 2)
  ret void
}

; But something can use the registers after this one.
define void @not_last() noinline nounwind {
; CHECK-LABEL: not_last:
; CHECK: sfpload L1, 2, 3, 7
  %a = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.writelreg.v32f32(<32 x float> %a, i32 0)
  %b = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 2)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %b, i32 3, i32 7, i32 2)
  ret void
}

define void @other() noinline nounwind {
  store volatile i32 33554432, ptr inttoptr (i32 -4718584 to ptr)
  call void @llvm.riscv.tt.push(i32 67174433) ; ttreplay 4, 2, 0, 1
  call void @llvm.riscv.tt.push(i32 33554432) ; ttnop
  call void @llvm.riscv.tt.push(i32 33554432) ; ttnop
  call void @llvm.riscv.tt.push(i32 25165824) ; ttmop 1, 0, 0
  ret void
}

define void @mop() nounwind {
; CHECK-LABEL: mop:
; CHECK: sfpload L0, 2, 3, 7
  %a = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.writelreg.v32f32(<32 x float> %a, i32 0)
  %b = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 2)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %b, i32 3, i32 7, i32 2)
  call void @llvm.riscv.tt.push(i32 25165824) ; ttmop 1, 0, 0
  call void @llvm.riscv.tt.push(i32 1895825408) ; sfploadi L0, 0, 0
  ret void
}

define void @replay() nounwind {
; CHECK-LABEL: replay:
; CHECK: sfpload L0, 2, 3, 7
  %a = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.writelreg.v32f32(<32 x float> %a, i32 0)
  %b = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 2)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %b, i32 3, i32 7, i32 2)
  call void @llvm.riscv.tt.push(i32 67174432) ; ttreplay 4, 2, 0, 0
  call void @llvm.riscv.tt.push(i32 1895825408) ; sfploadi L0, 0, 0
  ret void
}

define void @call() nounwind {
; CHECK-LABEL: call:
; CHECK: sfpload L0, 2, 3, 7
  %a = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.writelreg.v32f32(<32 x float> %a, i32 0)
  %b = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 2)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %b, i32 3, i32 7, i32 2)
  call void @other()
  call void @llvm.riscv.tt.push(i32 1895825408) ; sfploadi L0, 0, 0
  ret void
}

; The first word after the call reads the register, and the call leaves it alone.
; Only words use L1.
define void @across_call() nounwind {
; CHECK-LABEL: across_call:
; CHECK: sfpload L0, 0, 3, 7
; CHECK-NEXT: .ttinsn 1913970688
; CHECK-NEXT: call other
; CHECK-NEXT: .ttinsn 1912922112
  %a = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.writelreg.v32f32(<32 x float> %a, i32 0)
  call void @llvm.riscv.tt.push(i32 1913970688) ; sfpstore L1, 0, 4, 7
  call void @other()
  call void @llvm.riscv.tt.push(i32 1912922112) ; sfpstore L0, 0, 4, 7
  call void @llvm.riscv.tt.push(i32 1913970688) ; sfpstore L1, 0, 4, 7
  ret void
}

; The number of the result says that this instruction is only stored for
; sfploadmacro.
define void @template() nounwind {
; CHECK-LABEL: template:
; CHECK: sfpload L0, 2, 3, 7
  %a = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.writelreg.v32f32(<32 x float> %a, i32 0)
  call void @llvm.riscv.tt.push(i32 1912922112) ; sfpstore L0, 0, 4, 7
  %b = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 2)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %b, i32 3, i32 7, i32 2)
  call void @llvm.riscv.tt.push(i32 2214592720) ; sfpmad L13, L0, L0, L0, 0
  call void @llvm.riscv.tt.push(i32 1895825408) ; sfploadi L0, 0, 0
  ret void
}

; No template reads L1.
define void @macro() nounwind {
; CHECK-LABEL: macro:
; CHECK: sfpload L1, 2, 3, 7
  %a = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.writelreg.v32f32(<32 x float> %a, i32 0)
  call void @llvm.riscv.tt.sfp.writelreg.v32f32(<32 x float> %a, i32 1)
  %b = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 2)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %b, i32 3, i32 7, i32 2)
  call void @llvm.riscv.tt.push(i32 2468405248) ; sfploadmacro 0, L2, 0, 0, 7
  call void @llvm.riscv.tt.push(i32 1895825408) ; sfploadi L0, 0, 0
  call void @llvm.riscv.tt.push(i32 1896873984) ; sfploadi L1, 0, 0
  ret void
}

; The word after sfploadmacro reads the result of a template from L0, if that is
; possible.
define void @result() nounwind {
; CHECK-LABEL: result:
; CHECK: sfpload L1, 2, 3, 7
  %a = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.writelreg.v32f32(<32 x float> %a, i32 0)
  %c = call <32 x float> @llvm.riscv.tt.sfp.readlreg.v32f32(i32 0)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %c, i32 3, i32 7, i32 4)
  call void @llvm.riscv.tt.sfp.writelreg.v32f32(<32 x float> %c, i32 0)
  %b = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 2)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %b, i32 3, i32 7, i32 2)
  call void @llvm.riscv.tt.push(i32 2467356672) ; sfploadmacro 0, L1, 0, 0, 7
  call void @llvm.riscv.tt.push(i32 1912922112) ; sfpstore L0, 0, 4, 7
  ret void
}

;--- sfpu.ll
; The mop has an sfpstore, which is also recorded.

define void @_start() nounwind {
  ret void
}

define void @other() noinline nounwind {
  store volatile i32 1912922112, ptr inttoptr (i32 -4718584 to ptr)
  call void @llvm.riscv.tt.push(i32 67174417) ; ttreplay 4, 1, 0, 1
  call void @llvm.riscv.tt.push(i32 1912922112) ; sfpstore L0, 0, 4, 7
  call void @llvm.riscv.tt.push(i32 25165824) ; ttmop 1, 0, 0
  ret void
}

define void @mop() nounwind {
; CHECK-LABEL: mop:
; CHECK: sfpload L1, 2, 3, 7
  %a = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.writelreg.v32f32(<32 x float> %a, i32 0)
  %b = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 2)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %b, i32 3, i32 7, i32 2)
  call void @llvm.riscv.tt.push(i32 25165824) ; ttmop 1, 0, 0
  call void @llvm.riscv.tt.push(i32 1895825408) ; sfploadi L0, 0, 0
  ret void
}

define void @replay() nounwind {
; CHECK-LABEL: replay:
; CHECK: sfpload L1, 2, 3, 7
  %a = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.writelreg.v32f32(<32 x float> %a, i32 0)
  %b = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 2)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %b, i32 3, i32 7, i32 2)
  call void @llvm.riscv.tt.push(i32 67174432) ; ttreplay 4, 2, 0, 0
  call void @llvm.riscv.tt.push(i32 1895825408) ; sfploadi L0, 0, 0
  ret void
}

; These slots are empty.
define void @replay_nothing() nounwind {
; CHECK-LABEL: replay_nothing:
; CHECK: sfpload L0, 2, 3, 7
  %a = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.writelreg.v32f32(<32 x float> %a, i32 0)
  %b = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 2)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %b, i32 3, i32 7, i32 2)
  call void @llvm.riscv.tt.push(i32 67239968) ; ttreplay 8, 2, 0, 0
  call void @llvm.riscv.tt.push(i32 1895825408) ; sfploadi L0, 0, 0
  ret void
}

define void @call() nounwind {
; CHECK-LABEL: call:
; CHECK: sfpload L1, 2, 3, 7
  %a = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.writelreg.v32f32(<32 x float> %a, i32 0)
  %b = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 2)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %b, i32 3, i32 7, i32 2)
  call void @other()
  call void @llvm.riscv.tt.push(i32 1895825408) ; sfploadi L0, 0, 0
  ret void
}

;--- phi.ll
; The configuration of the mop is written through one of two pointers.

define void @_start() nounwind {
  ret void
}

define void @other(i1 %p) nounwind {
  %q = select i1 %p, ptr inttoptr (i32 -4718584 to ptr), ptr inttoptr (i32 65536 to ptr)
  store volatile i32 1912922112, ptr %q
  ret void
}

define void @mop() nounwind {
; CHECK-LABEL: mop:
; CHECK: sfpload L1, 2, 3, 7
  %a = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.writelreg.v32f32(<32 x float> %a, i32 0)
  %b = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 2)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %b, i32 3, i32 7, i32 2)
  call void @llvm.riscv.tt.push(i32 25165824) ; ttmop 1, 0, 0
  call void @llvm.riscv.tt.push(i32 1895825408) ; sfploadi L0, 0, 0
  ret void
}

;--- config.ll
; Here the sfpconfig says that instructions with such a number are executed. Another
; one stores the content of L0 as a template.

define void @_start() nounwind {
  call void @llvm.riscv.tt.push(i32 2432697073) ; sfpconfig 15, 2, 1
  call void @llvm.riscv.tt.push(i32 2432696336) ; sfpconfig 1, 0, 0
  ret void
}

; The number of the result says that this instruction is only stored for
; sfploadmacro.
define void @template() nounwind {
; CHECK-LABEL: template:
; CHECK: sfpload L1, 2, 3, 7
  %a = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.writelreg.v32f32(<32 x float> %a, i32 0)
  call void @llvm.riscv.tt.push(i32 1912922112) ; sfpstore L0, 0, 4, 7
  %b = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 2)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %b, i32 3, i32 7, i32 2)
  call void @llvm.riscv.tt.push(i32 2214592720) ; sfpmad L13, L0, L0, L0, 0
  call void @llvm.riscv.tt.push(i32 1895825408) ; sfploadi L0, 0, 0
  ret void
}

; No template reads L1.
define void @macro() nounwind {
; CHECK-LABEL: macro:
; CHECK: sfpload L2, 2, 3, 7
  %a = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.writelreg.v32f32(<32 x float> %a, i32 0)
  call void @llvm.riscv.tt.sfp.writelreg.v32f32(<32 x float> %a, i32 1)
  %b = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 2)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %b, i32 3, i32 7, i32 2)
  call void @llvm.riscv.tt.push(i32 2468405248) ; sfploadmacro 0, L2, 0, 0, 7
  call void @llvm.riscv.tt.push(i32 1895825408) ; sfploadi L0, 0, 0
  call void @llvm.riscv.tt.push(i32 1896873984) ; sfploadi L1, 0, 0
  ret void
}

;--- indirect.ll
; L7 has the number of the register for the result of this template.

define void @_start() nounwind {
  call void @llvm.riscv.tt.push(i32 2214592728) ; sfpmad L13, L0, L0, L0, 8
  ret void
}

; The word after sfploadmacro reads the result of a template from L0, if that is
; possible.
define void @result() nounwind {
; CHECK-LABEL: result:
; CHECK: sfpload L0, 2, 3, 7
  %a = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.writelreg.v32f32(<32 x float> %a, i32 0)
  %c = call <32 x float> @llvm.riscv.tt.sfp.readlreg.v32f32(i32 0)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %c, i32 3, i32 7, i32 4)
  call void @llvm.riscv.tt.sfp.writelreg.v32f32(<32 x float> %c, i32 0)
  %b = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 2)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %b, i32 3, i32 7, i32 2)
  call void @llvm.riscv.tt.push(i32 2467356672) ; sfploadmacro 0, L1, 0, 0, 7
  call void @llvm.riscv.tt.push(i32 1912922112) ; sfpstore L0, 0, 4, 7
  ret void
}

; This one is before the sfploadmacro.
define void @before() nounwind {
; CHECK-LABEL: before:
; CHECK: sfpload L1, 2, 3, 7
  %a = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.writelreg.v32f32(<32 x float> %a, i32 0)
  %c = call <32 x float> @llvm.riscv.tt.sfp.readlreg.v32f32(i32 0)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %c, i32 3, i32 7, i32 4)
  call void @llvm.riscv.tt.sfp.writelreg.v32f32(<32 x float> %c, i32 0)
  %b = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 2)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %b, i32 3, i32 7, i32 2)
  call void @llvm.riscv.tt.push(i32 1912922112) ; sfpstore L0, 0, 4, 7
  call void @llvm.riscv.tt.push(i32 2467356672) ; sfploadmacro 0, L1, 0, 0, 7
  ret void
}

; This value could be for both words.
define void @by_name() nounwind {
; CHECK-LABEL: by_name:
; CHECK: sfpload L1, 2, 3, 7
  %a = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.writelreg.v32f32(<32 x float> %a, i32 0)
  call void @llvm.riscv.tt.push(i32 1912922112) ; sfpstore L0, 0, 4, 7
  %b = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 2)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %b, i32 3, i32 7, i32 2)
  call void @llvm.riscv.tt.push(i32 2467356672) ; sfploadmacro 0, L1, 0, 0, 7
  call void @llvm.riscv.tt.push(i32 1912922112) ; sfpstore L0, 0, 4, 7
  ret void
}

;--- library.ll
; This isn't the whole program.

define void @other() noinline nounwind {
  store volatile i32 33554432, ptr inttoptr (i32 -4718584 to ptr)
  call void @llvm.riscv.tt.push(i32 67174433) ; ttreplay 4, 2, 0, 1
  call void @llvm.riscv.tt.push(i32 33554432) ; ttnop
  call void @llvm.riscv.tt.push(i32 33554432) ; ttnop
  call void @llvm.riscv.tt.push(i32 25165824) ; ttmop 1, 0, 0
  ret void
}

define void @mop() nounwind {
; CHECK-LABEL: mop:
; CHECK: sfpload L1, 2, 3, 7
  %a = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.writelreg.v32f32(<32 x float> %a, i32 0)
  %b = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 2)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %b, i32 3, i32 7, i32 2)
  call void @llvm.riscv.tt.push(i32 25165824) ; ttmop 1, 0, 0
  call void @llvm.riscv.tt.push(i32 1895825408) ; sfploadi L0, 0, 0
  ret void
}

define void @replay() nounwind {
; CHECK-LABEL: replay:
; CHECK: sfpload L1, 2, 3, 7
  %a = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.writelreg.v32f32(<32 x float> %a, i32 0)
  %b = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 2)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %b, i32 3, i32 7, i32 2)
  call void @llvm.riscv.tt.push(i32 67174432) ; ttreplay 4, 2, 0, 0
  call void @llvm.riscv.tt.push(i32 1895825408) ; sfploadi L0, 0, 0
  ret void
}

define void @call() nounwind {
; CHECK-LABEL: call:
; CHECK: sfpload L1, 2, 3, 7
  %a = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.writelreg.v32f32(<32 x float> %a, i32 0)
  %b = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 2)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %b, i32 3, i32 7, i32 2)
  call void @other()
  call void @llvm.riscv.tt.push(i32 1895825408) ; sfploadi L0, 0, 0
  ret void
}

; The number of the result says that this instruction is only stored for
; sfploadmacro.
define void @template() nounwind {
; CHECK-LABEL: template:
; CHECK: sfpload L1, 2, 3, 7
  %a = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.writelreg.v32f32(<32 x float> %a, i32 0)
  call void @llvm.riscv.tt.push(i32 1912922112) ; sfpstore L0, 0, 4, 7
  %b = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 2)
  call void @llvm.riscv.tt.sfp.store.v32f32(<32 x float> %b, i32 3, i32 7, i32 2)
  call void @llvm.riscv.tt.push(i32 2214592720) ; sfpmad L13, L0, L0, L0, 0
  call void @llvm.riscv.tt.push(i32 1895825408) ; sfploadi L0, 0, 0
  ret void
}
