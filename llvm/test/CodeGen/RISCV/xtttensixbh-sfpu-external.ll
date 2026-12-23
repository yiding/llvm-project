; RUN: opt -S -O2 -mtriple=riscv32 -mattr=+xtttensixbh < %s | llc -mtriple=riscv32 -mattr=+xtttensixbh -verify-machineinstrs | FileCheck %s
; RUN: sed 's/i32 7, i32 9$/i32 8, i32 9/' %s | not opt -mtriple=riscv32 -mattr=+xtttensixbh -passes='riscv-external-intrinsics<final>' -disable-output 2>&1 | FileCheck %s --check-prefix=RANGE

; The SFPU intrinsics by their external names, for languages with their own
; LLVM. Here with vectors passed in memory, as C ABIs do.

declare void @__llvm_riscv_tt_sfp_load_v32i32(ptr sret(<32 x i32>), i32, i32, i32)
declare void @__llvm_riscv_tt_sfp_loadi_v32i32(ptr sret(<32 x i32>), i32, i32)
declare void @__llvm_riscv_tt_sfp_loadi_half_v32i32(ptr sret(<32 x i32>), ptr, i32, i32)
declare void @__llvm_riscv_tt_sfp_iadd_i(ptr sret(<32 x i32>), ptr, i32, i32)
declare void @__llvm_riscv_tt_sfp_assign_lv_v32i32(ptr sret(<32 x i32>), ptr, ptr)
declare void @__llvm_riscv_tt_sfp_store_v32i32(ptr, i32, i32, i32)

; RANGE: in function f {{.*}}: cannot use '__llvm_riscv_tt_sfp_load_v32i32' as the intrinsic 'llvm.riscv.tt.sfp.load.v32i32': argument 3 is 8, which is not in the range [0,8)

; CHECK-LABEL: f:
; CHECK:       # %bb.0:
; CHECK-NEXT:    sfpload L0, 9, 4, 7
; CHECK-NEXT:    sfpiadd L0, L0, 5, 5
; CHECK-NEXT:    sfploadi L0, 22136, 2
; CHECK-NEXT:    sfploadi L0, 4660, 8
; CHECK-NEXT:    sfpstore L0, 0, 4, 7
; CHECK-NEXT:    ret
define void @f() nounwind {
  %a = alloca <32 x i32>
  %b = alloca <32 x i32>
  %lo = alloca <32 x i32>
  %c = alloca <32 x i32>
  %r = alloca <32 x i32>
  call void @__llvm_riscv_tt_sfp_load_v32i32(ptr sret(<32 x i32>) %a, i32 4,
    i32 7, i32 9
  )
  call void @__llvm_riscv_tt_sfp_iadd_i(ptr sret(<32 x i32>) %b, ptr %a, i32 5, i32 5)
  call void @__llvm_riscv_tt_sfp_loadi_v32i32(ptr sret(<32 x i32>) %lo, i32 2, i32 22136)
  call void @__llvm_riscv_tt_sfp_loadi_half_v32i32(ptr sret(<32 x i32>) %c, ptr %lo, i32 8, i32 4660)
  call void @__llvm_riscv_tt_sfp_assign_lv_v32i32(ptr sret(<32 x i32>) %r, ptr %b, ptr %c)
  call void @__llvm_riscv_tt_sfp_store_v32i32(ptr %r, i32 4, i32 7, i32 0)
  ret void
}
