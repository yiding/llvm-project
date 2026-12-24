; RUN: not llc -mtriple=riscv32 -mattr=+xtttensixbh -filetype=null < %s 2>&1 | FileCheck %s --implicit-check-not=error:

; A builtin of TT's compiler that couldn't become an operation.

; CHECK: error: {{.*}}in function not_known {{.*}}: argument 2 of '__builtin_rvtt_sfpabs' must be a constant, but its value is not known after inlining and optimization
define void @not_known(i32 %mod) {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load(i32 4, i32 7, i32 0)
  %r = call <32 x i32> (metadata, ...) @llvm.riscv.tt.sfp.builtin.v32i32(metadata !"sfpabs", <32 x i32> %a, i32 %mod)
  call void @llvm.riscv.tt.sfp.store(<32 x i32> %r, i32 4, i32 7, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function not_valid {{.*}}: argument 2 of '__builtin_rvtt_sfpabs' is 2, which is not a valid modifier
define void @not_valid() {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load(i32 4, i32 7, i32 0)
  %r = call <32 x i32> (metadata, ...) @llvm.riscv.tt.sfp.builtin.v32i32(metadata !"sfpabs", <32 x i32> %a, i32 2)
  call void @llvm.riscv.tt.sfp.store(<32 x i32> %r, i32 4, i32 7, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function not_in_range {{.*}}: argument 2 of '__builtin_rvtt_sfpwritelreg' is 9, which is not in the range [0, 7]
define void @not_in_range() {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load(i32 4, i32 7, i32 0)
  call void (metadata, ...) @llvm.riscv.tt.sfp.builtin.void(metadata !"sfpwritelreg", <32 x i32> %a, i32 9)
  ret void
}

; CHECK: error: {{.*}}in function no_name {{.*}}: unknown SFPU builtin 'sfpother'
define void @no_name() {
  call void (metadata, ...) @llvm.riscv.tt.sfp.builtin.void(metadata !"sfpother")
  ret void
}

; CHECK: error: {{.*}}in function no_arguments {{.*}}: wrong arguments for '__builtin_rvtt_sfpwritelreg'
define void @no_arguments() {
  call void (metadata, ...) @llvm.riscv.tt.sfp.builtin.void(metadata !"sfpwritelreg")
  ret void
}

; CHECK: error: {{.*}}in function wrong_type {{.*}}: wrong arguments for '__builtin_rvtt_sfpmul'
define void @wrong_type() {
  %a = call <32 x float> @llvm.riscv.tt.sfp.load.v32f32(i32 3, i32 7, i32 0)
  %r = call <32 x i32> (metadata, ...) @llvm.riscv.tt.sfp.builtin.v32i32(metadata !"sfpmul", <32 x float> %a, <32 x float> %a, i32 0)
  call void @llvm.riscv.tt.sfp.store(<32 x i32> %r, i32 4, i32 7, i32 0)
  ret void
}

; CHECK: error: {{.*}}in function wrong_result {{.*}}: wrong type for the result of '__builtin_rvtt_sfpabs'
define void @wrong_result() {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load(i32 4, i32 7, i32 0)
  %r = call <64 x i32> (metadata, ...) @llvm.riscv.tt.sfp.builtin.v64i32(metadata !"sfpabs", <32 x i32> %a, i32 0)
  ret void
}

; The tuple of a builtin with several results isn't a value of its own.
; CHECK: error: {{.*}}in function tuple_used {{.*}}: the results of an SFPU operation can only be used by the builtins that select one of them
define void @tuple_used(ptr %p) {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load(i32 4, i32 7, i32 0)
  %r = call <64 x i32> (metadata, ...) @llvm.riscv.tt.sfp.builtin.v64i32(metadata !"sfpconcat2", <32 x i32> %a, <32 x i32> %a)
  store <64 x i32> %r, ptr %p
  ret void
}
