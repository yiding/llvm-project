; RUN: not llc -mtriple=riscv32 -mattr=+xtttensixbh,+zmmul -filetype=null < %s 2>&1 | FileCheck %s --implicit-check-not=error:
; RUN: not llc -mtriple=riscv32 -mattr=+xtttensixbh,+zmmul -enable-new-pm -filetype=null < %s 2>&1 | FileCheck %s --implicit-check-not=error:

; Mistakes with the lane flags. Functions start with all lanes enabled and an
; empty stack, and have to leave them like that.

; CHECK: error: {{.*}}in function return void (): SFPU lanes may be disabled at the end of the function
define void @return() nounwind {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.cc.load.v32i32(<32 x i32> poison, i32 4, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.cc.setcc.v32i32(<32 x i32> %a, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function return_stack void (): there are lane flags on the stack (sfppushc without sfppopc) at the end of the function
define void @return_stack() nounwind {
  call void @llvm.riscv.tt.sfp.cc.pushc(i32 0)
  ret void
}

; CHECK: error: {{.*}}in function early_return void (i1): there are lane flags on the stack (sfppushc without sfppopc) at the end of the function
define void @early_return(i1 %c) nounwind {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.cc.load.v32i32(<32 x i32> poison, i32 4, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.cc.pushc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.setcc.v32i32(<32 x i32> %a, i32 0)
  br i1 %c, label %early, label %end

early:
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %a, i32 4, i32 7, i32 0)
  ret void

end:
  call void @llvm.riscv.tt.sfp.cc.popc(i32 0)
  ret void
}

; CHECK: error: {{.*}}in function call void (): SFPU lanes may be disabled here, where a function is called that isn't inlined
define void @call() nounwind {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.cc.load.v32i32(<32 x i32> poison, i32 4, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.cc.setcc.v32i32(<32 x i32> %a, i32 0)
  call void @f()
  call void @llvm.riscv.tt.sfp.cc.encc(i32 3, i32 10)
  ret void
}

; CHECK: error: {{.*}}in function call_pointer void (ptr): SFPU lanes may be disabled here, where a function is called that isn't inlined
define void @call_pointer(ptr %p) nounwind {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.cc.load.v32i32(<32 x i32> poison, i32 4, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.cc.setcc.v32i32(<32 x i32> %a, i32 0)
  call void %p()
  call void @llvm.riscv.tt.sfp.cc.encc(i32 3, i32 10)
  ret void
}

; CHECK: error: {{.*}}in function call_stack void (): there are lane flags on the stack (sfppushc without sfppopc) here, where
define void @call_stack() nounwind {
  call void @llvm.riscv.tt.sfp.cc.pushc(i32 0)
  call void @f()
  call void @llvm.riscv.tt.sfp.cc.popc(i32 0)
  ret void
}

; What the compiler itself calls for scalar code doesn't use the SFPU.
define void @no_errors(i32 %x, i32 %y, float %z, ptr %p, ptr %q) nounwind {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.cc.load.v32i32(<32 x i32> poison, i32 4, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.cc.setcc.v32i32(<32 x i32> %a, i32 0)
  %m = mul i32 %x, %y
  %g = sitofp i32 %m to float
  %h = fdiv float %g, %z
  %d = udiv i32 %x, %y
  %i = fptosi float %h to i32
  %s = add i32 %i, %d
  store i32 %s, ptr %p
  call void @llvm.memcpy.p0.p0.i32(ptr %p, ptr %q, i32 400, i1 false)
  %r = call i32 @__mulsi3(i32 %x, i32 %d)
  store i32 %r, ptr %p
  call void @llvm.riscv.tt.sfp.cc.encc(i32 3, i32 10)
  call void @f()
  ret void
}

; Lanes don't matter for a function that doesn't return.
define void @no_error_trap(i1 %c) nounwind {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.cc.load.v32i32(<32 x i32> poison, i32 4, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.cc.pushc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.setcc.v32i32(<32 x i32> %a, i32 0)
  br i1 %c, label %bad, label %end

bad:
  call void @abort() noreturn
  unreachable

end:
  call void @llvm.riscv.tt.sfp.cc.popc(i32 0)
  ret void
}

; CHECK: error: {{.*}}in function pop void (): there are no lane flags on the stack for this (sfppopc without sfppushc)
define void @pop() nounwind {
  call void @llvm.riscv.tt.sfp.cc.popc(i32 0)
  ret void
}

; CHECK: error: {{.*}}in function pop_twice void (): there are no lane flags on the stack for this (sfppopc without sfppushc)
define void @pop_twice() nounwind {
  call void @llvm.riscv.tt.sfp.cc.pushc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.popc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.popc(i32 0)
  ret void
}

; CHECK: error: {{.*}}in function replace_top void (): there are no lane flags on the stack for this (sfppopc without sfppushc)
define void @replace_top() nounwind {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.cc.load.v32i32(<32 x i32> poison, i32 4, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.cc.setcc.v32i32(<32 x i32> %a, i32 0)
  call void @llvm.riscv.tt.sfp.cc.pushc(i32 5)
  call void @llvm.riscv.tt.sfp.cc.encc(i32 3, i32 10)
  ret void
}

; The stack has eight elements.
define void @eight() nounwind {
  call void @llvm.riscv.tt.sfp.cc.pushc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.pushc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.pushc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.pushc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.pushc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.pushc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.pushc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.pushc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.popc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.popc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.popc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.popc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.popc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.popc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.popc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.popc(i32 0)
  ret void
}

; CHECK: error: {{.*}}in function nine void (): too many SFPU conditions are nested here, as the stack for lane flags has 8 elements
define void @nine() nounwind {
  call void @llvm.riscv.tt.sfp.cc.pushc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.pushc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.pushc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.pushc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.pushc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.pushc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.pushc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.pushc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.pushc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.popc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.popc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.popc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.popc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.popc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.popc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.popc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.popc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.popc(i32 0)
  ret void
}

; Also after an instruction that isn't known.
; CHECK: error: {{.*}}in function nine_unknown void (i32): too many SFPU conditions are nested here, as the stack for lane flags has 8 elements
define void @nine_unknown(i32 %word) nounwind {
  call void @llvm.riscv.tt.push(i32 %word)
  call void @llvm.riscv.tt.sfp.cc.pushc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.pushc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.pushc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.pushc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.pushc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.pushc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.pushc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.pushc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.pushc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.popc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.popc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.popc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.popc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.popc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.popc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.popc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.popc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.popc(i32 0)
  ret void
}

; CHECK: error: {{.*}}in function branch void (i1): the number of lane flags on the stack (sfppushc without sfppopc) depends on the path to this place
define void @branch(i1 %c) nounwind {
  br i1 %c, label %then, label %end

then:
  call void @llvm.riscv.tt.sfp.cc.pushc(i32 0)
  br label %end

end:
  call void @llvm.riscv.tt.sfp.cc.popc(i32 0)
  ret void
}

; Every iteration pushes something.
; CHECK: error: {{.*}}in function loop void (i32): the number of lane flags on the stack (sfppushc without sfppopc) depends on the path to this place
define void @loop(i32 %n) nounwind {
  br label %loop

loop:
  %i = phi i32 [ 0, %0 ], [ %j, %loop ]
  %a = call <32 x i32> @llvm.riscv.tt.sfp.cc.load.v32i32(<32 x i32> poison, i32 4, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.cc.pushc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.setcc.v32i32(<32 x i32> %a, i32 0)
  %j = add i32 %i, 1
  %c = icmp eq i32 %j, %n
  br i1 %c, label %end, label %loop

end:
  call void @llvm.riscv.tt.sfp.cc.popc(i32 0)
  ret void
}

; Only wrong from the second iteration on.
; CHECK: error: {{.*}}in function loop_carried void (i32): SFPU lanes may be disabled here, where a function is called that isn't inlined
define void @loop_carried(i32 %n) nounwind {
  br label %loop

loop:
  %i = phi i32 [ 0, %0 ], [ %j, %loop ]
  call void @f()
  %a = call <32 x i32> @llvm.riscv.tt.sfp.cc.load.v32i32(<32 x i32> poison, i32 4, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.cc.setcc.v32i32(<32 x i32> %a, i32 0)
  %j = add i32 %i, 1
  %c = icmp eq i32 %j, %n
  br i1 %c, label %end, label %loop

end:
  call void @llvm.riscv.tt.sfp.cc.encc(i32 3, i32 10)
  ret void
}

; sfppushc as an instruction word.
; CHECK: error: {{.*}}in function word void (): there are lane flags on the stack (sfppushc without sfppopc) at the end of the function
define void @word() nounwind {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.cc.load.v32i32(<32 x i32> poison, i32 4, i32 7, i32 0)
  call void @llvm.riscv.tt.push(i32 -2030043136)
  ret void
}

; CHECK: error: {{.*}}in function word_store void (): there are lane flags on the stack (sfppushc without sfppopc) at the end of the function
define void @word_store() nounwind {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.cc.load.v32i32(<32 x i32> poison, i32 4, i32 7, i32 0)
  store volatile i32 -2030043136, ptr inttoptr (i32 -1835008 to ptr)
  ret void
}

; sfpcompc in inline assembly.
; CHECK: error: {{.*}}in function word_asm void (): SFPU lanes may be disabled at the end of the function
define void @word_asm() nounwind {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.cc.load.v32i32(<32 x i32> poison, i32 4, i32 7, i32 0)
  call void asm sideeffect ".ttinsn $0", "i"(i32 -1962934272)
  ret void
}

; An unknown operand, but another instruction.
; CHECK: error: {{.*}}in function word_operand void (i32): SFPU lanes may be disabled at the end of the function
define void @word_operand(i32 %x) nounwind {
  %w = or i32 %x, -1862270976
  %v = and i32 %w, -4096
  %a = call <32 x i32> @llvm.riscv.tt.sfp.cc.load.v32i32(<32 x i32> poison, i32 4, i32 7, i32 0)
  call void @llvm.riscv.tt.push(i32 %v)
  call void @llvm.riscv.tt.sfp.cc.setcc.v32i32(<32 x i32> %a, i32 0)
  ret void
}

; Unknown instructions could do everything that is missing here.
define void @no_error_unknown(i32 %w, i1 %c) nounwind {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.cc.load.v32i32(<32 x i32> poison, i32 4, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.cc.pushc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.setcc.v32i32(<32 x i32> %a, i32 0)
  call void @llvm.riscv.tt.push(i32 %w)
  call void @llvm.riscv.tt.sfp.cc.popc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.popc(i32 0)
  br i1 %c, label %then, label %end

then:
  call void asm sideeffect "sw a0, 0(a1)", ""()
  call void @llvm.riscv.tt.sfp.cc.pushc(i32 0)
  br label %end

end:
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %a, i32 4, i32 7, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function condition_phi void (i1): this SFPU condition can't be used, because it isn't known which comparisons it consists of. It has to be written in one place, and not depend on a branch
define void @condition_phi(i1 %c) nounwind {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.cc.load.v32i32(<32 x i32> poison, i32 4, i32 7, i32 0)
  %b = call <32 x i32> @llvm.riscv.tt.sfp.cc.load.v32i32(<32 x i32> poison, i32 4, i32 7, i32 2)
  br i1 %c, label %then, label %end

then:
  %x = call i32 @llvm.riscv.tt.sfp.cc.cmp.v32i32(<32 x i32> %a, <32 x i32> %b, i32 48)
  br label %end

end:
  %p = phi i32 [ 0, %0 ], [ %x, %then ]
  %y = call i32 @llvm.riscv.tt.sfp.cc.cmp.v32i32(<32 x i32> %b, <32 x i32> %a, i32 48)
  %t = call i32 @llvm.riscv.tt.sfp.cc.logic(i32 %p, i32 %y, i32 0)
  call void @llvm.riscv.tt.sfp.cc.pushc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.apply(i32 %t)
  call void @llvm.riscv.tt.sfp.cc.popc(i32 0)
  ret void
}

; CHECK: error: {{.*}}in function condition_argument void (i32): this SFPU condition can't be used, because it isn't known which comparisons it consists of. It has to be written in one place, and not depend on a branch
define void @condition_argument(i32 %x) nounwind {
  call void @llvm.riscv.tt.sfp.cc.pushc(i32 0)
  call void @llvm.riscv.tt.sfp.cc.apply(i32 %x)
  call void @llvm.riscv.tt.sfp.cc.popc(i32 0)
  ret void
}

; CHECK: error: {{.*}}in function invalid_encc_mod void (): invalid modifier of an SFPU intrinsic
define void @invalid_encc_mod() nounwind {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.cc.load.v32i32(<32 x i32> poison, i32 4, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.cc.setcc.v32i32(<32 x i32> %a, i32 0)
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %a, i32 4, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.cc.encc(i32 0, i32 4)
  ret void
}

; CHECK: error: {{.*}}in function invalid_iadd void (): this modifier of an SFPU intrinsic changes the lane flags, which needs another intrinsic (llvm.riscv.tt.sfp.cc.*.setcc)
define void @invalid_iadd() nounwind {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.cc.load.v32i32(<32 x i32> poison, i32 4, i32 7, i32 0)
  %b = call <32 x i32> @llvm.riscv.tt.sfp.cc.iadd(<32 x i32> poison, <32 x i32> %a, <32 x i32> %a, i32 0)
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %b, i32 4, i32 7, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function invalid_iadd_setcc void (): invalid modifier of an SFPU intrinsic
define void @invalid_iadd_setcc() nounwind {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.cc.load.v32i32(<32 x i32> poison, i32 4, i32 7, i32 0)
  %b = call <32 x i32> @llvm.riscv.tt.sfp.cc.iadd.setcc(<32 x i32> poison, <32 x i32> %a, <32 x i32> %a, i32 4)
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %b, i32 4, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.cc.encc(i32 3, i32 10)
  ret void
}

; CHECK: error: {{.*}}in function invalid_setcc void (): invalid modifier of an SFPU intrinsic
define void @invalid_setcc() nounwind {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.cc.load.v32i32(<32 x i32> poison, i32 4, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.cc.setcc.v32i32(<32 x i32> %a, i32 3)
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %a, i32 4, i32 7, i32 0)
  call void @llvm.riscv.tt.sfp.cc.encc(i32 3, i32 10)
  ret void
}

declare void @f()
declare void @abort()
declare i32 @__mulsi3(i32, i32)
