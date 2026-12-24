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

; Several results, run-time immediates, and named registers.

%pair = type { <32 x float>, <32 x float> }
declare void @__llvm_riscv_tt_sfp_load_v32f32(ptr sret(<32 x float>), i32, i32, i32)
declare void @__llvm_riscv_tt_sfp_swap_v32f32(ptr sret(%pair), ptr, ptr, i32)
declare void @__llvm_riscv_tt_sfp_readlreg_v32f32(ptr sret(<32 x float>), i32)
declare void @__llvm_riscv_tt_sfp_writelreg_v32f32(ptr, i32)
declare void @__llvm_riscv_tt_sfp_writeconfig_i(i32, i32, i32)
declare void @__llvm_riscv_tt_sfp_nop()

; CHECK-LABEL: g:
; CHECK:       # %bb.0:
; CHECK-NEXT:    sfpconfig 15, 256, 1
; CHECK-NEXT:    slli a0, a0, 19
; CHECK-NEXT:    srli a0, a0, 19
; CHECK-NEXT:    lui a1, 1048128
; CHECK-NEXT:    lui a2, 459070 # sfpload L1, 0, 3, 7, with immediate a0
; CHECK-NEXT:    add a2, a2, a0
; CHECK-NEXT:    sw a2, 0(a1)
; CHECK-NEXT:    sfpswap L1, L0, 1
; CHECK-NEXT:    sfpnop
; CHECK-NEXT:    ret
define void @g(i32 %x) nounwind {
  %a = alloca <32 x float>
  %b = alloca <32 x float>
  %r = alloca %pair
  call void @__llvm_riscv_tt_sfp_writeconfig_i(i32 256, i32 15, i32 1)
  call void @__llvm_riscv_tt_sfp_load_v32f32(ptr sret(<32 x float>) %a, i32 3, i32 7, i32 %x)
  call void @__llvm_riscv_tt_sfp_readlreg_v32f32(ptr sret(<32 x float>) %b, i32 0)
  call void @__llvm_riscv_tt_sfp_swap_v32f32(ptr sret(%pair) %r, ptr %a, ptr %b, i32 1)
  %max = getelementptr %pair, ptr %r, i32 0, i32 1
  call void @__llvm_riscv_tt_sfp_nop()
  call void @__llvm_riscv_tt_sfp_writelreg_v32f32(ptr %max, i32 0)
  ret void
}

declare void @__llvm_riscv_tt_sfp_cc_load_v32i32(ptr sret(<32 x i32>), ptr, i32, i32, i32)
declare i32 @__llvm_riscv_tt_sfp_cc_cmp_v32i32(ptr, ptr, i32)
declare i32 @__llvm_riscv_tt_sfp_cc_logic(i32, i32, i32)
declare void @__llvm_riscv_tt_sfp_cc_apply(i32)
declare void @__llvm_riscv_tt_sfp_cc_pushc(i32)
declare void @__llvm_riscv_tt_sfp_cc_popc(i32)
declare void @__llvm_riscv_tt_sfp_cc_compc()
declare void @__llvm_riscv_tt_sfp_cc_iadd(ptr sret(<32 x i32>), ptr, ptr, ptr, i32)

; Those that depend on the lane flags.
; CHECK-LABEL: flags:
; CHECK:       # %bb.0:
; CHECK-NEXT:    sfpload L0, 0, 4, 7
; CHECK-NEXT:    sfpload L1, 2, 4, 7
; CHECK-NEXT:    sfpgt L0, L1, 0, 1
; CHECK-NEXT:    sfpcompc
; CHECK-NEXT:    sfpiadd L0, L1, 0, 4
; CHECK-NEXT:    sfpencc 3, 10
; CHECK-NEXT:    sfpstore L0, 0, 4, 7
; CHECK-NEXT:    ret
define void @flags() nounwind {
  %old = alloca <32 x i32>
  %a = alloca <32 x i32>
  %b = alloca <32 x i32>
  %r = alloca <32 x i32>
  call void @__llvm_riscv_tt_sfp_cc_load_v32i32(ptr sret(<32 x i32>) %a, ptr %old, i32 4, i32 7, i32 0)
  call void @__llvm_riscv_tt_sfp_cc_load_v32i32(ptr sret(<32 x i32>) %b, ptr %old, i32 4, i32 7, i32 2)
  call void @__llvm_riscv_tt_sfp_cc_pushc(i32 0)
  %c = call i32 @__llvm_riscv_tt_sfp_cc_cmp_v32i32(ptr %a, ptr %b, i32 53)
  %n = call i32 @__llvm_riscv_tt_sfp_cc_logic(i32 %c, i32 %c, i32 2)
  call void @__llvm_riscv_tt_sfp_cc_apply(i32 %n)
  call void @__llvm_riscv_tt_sfp_cc_compc()
  call void @__llvm_riscv_tt_sfp_cc_iadd(ptr sret(<32 x i32>) %r, ptr %a, ptr %a, ptr %b, i32 4)
  call void @__llvm_riscv_tt_sfp_cc_popc(i32 0)
  %rv = load <32 x i32>, ptr %r
  store <32 x i32> %rv, ptr %a
  call void @__llvm_riscv_tt_sfp_store_v32i32(ptr %a, i32 4, i32 7, i32 0)
  ret void
}

; Julia returns a structure of equal types as an array, and one with a single
; field stays a structure or array.
declare [2 x <32 x i32>] @__llvm_riscv_tt_sfp_swap_v32i32([1 x <32 x i32>], <32 x i32>, i32)
declare { [1 x <32 x i32>] } @__llvm_riscv_tt_sfp_not(<32 x i32>)

; CHECK-LABEL: elements:
; CHECK:       # %bb.0:
; CHECK-NEXT:    sfpload L0, 0, 4, 7
; CHECK-NEXT:    sfpload L1, 2, 4, 7
; CHECK-NEXT:    sfpswap L0, L1, 1
; CHECK-NEXT:    sfpnot L1, L1
; CHECK-NEXT:    sfpstore L0, 4, 4, 7
; CHECK-NEXT:    sfpstore L1, 6, 4, 7
; CHECK-NEXT:    ret
define void @elements() nounwind {
  %a = call <32 x i32> @llvm.riscv.tt.sfp.load.v32i32(i32 4, i32 7, i32 0)
  %b = call <32 x i32> @llvm.riscv.tt.sfp.load.v32i32(i32 4, i32 7, i32 2)
  %s = insertvalue [1 x <32 x i32>] poison, <32 x i32> %a, 0
  %r = call [2 x <32 x i32>] @__llvm_riscv_tt_sfp_swap_v32i32([1 x <32 x i32>] %s, <32 x i32> %b, i32 1)
  %x = extractvalue [2 x <32 x i32>] %r, 0
  %y = extractvalue [2 x <32 x i32>] %r, 1
  %n = call { [1 x <32 x i32>] } @__llvm_riscv_tt_sfp_not(<32 x i32> %y)
  %z = extractvalue { [1 x <32 x i32>] } %n, 0, 0
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %x, i32 4, i32 7, i32 4)
  call void @llvm.riscv.tt.sfp.store.v32i32(<32 x i32> %z, i32 4, i32 7, i32 6)
  ret void
}

declare void @__llvm_riscv_tt_sfp_mask_cmp_i_v32i32(ptr sret(<32 x i32>), ptr, i32, i32)
declare void @__llvm_riscv_tt_sfp_mask_cmp_v32i32(ptr sret(<32 x i32>), ptr, ptr, i32)
declare void @__llvm_riscv_tt_sfp_mask_and(ptr sret(<32 x i32>), ptr, ptr)
declare void @__llvm_riscv_tt_sfp_mask_not(ptr sret(<32 x i32>), ptr)
declare void @__llvm_riscv_tt_sfp_mask_merge_v32i32(ptr sret(<32 x i32>), ptr, ptr, ptr)
declare void @__llvm_riscv_tt_sfp_mask_iadd(ptr sret({ <32 x i32>, <32 x i32> }), ptr, ptr, i32)
declare void @__llvm_riscv_tt_sfp_mask_store_v32i32(ptr, ptr, i32, i32, i32)

; Those with explicit masks. A mask is passed like any other vector.
; CHECK-LABEL: masks:
; CHECK:       # %bb.0:
; CHECK-NEXT:    sfpload L0, 0, 4, 7
; CHECK-NEXT:    sfpload L1, 2, 4, 7
; CHECK-NEXT:    sfpsetcc L0, 0, 0
; CHECK-NEXT:    sfpgt L1, L0, 0, 1
; CHECK-NEXT:    sfpmov L2, L0, 2
; CHECK-NEXT:    sfpmov L2, L1, 0
; CHECK-NEXT:    sfpiadd L2, L0, 0, 6
; CHECK-NEXT:    sfpcompc
; CHECK-NEXT:    sfpstore L1, 0, 4, 7
; CHECK-NEXT:    sfpencc 3, 10
; CHECK-NEXT:    sfpstore L2, 2, 4, 7
; CHECK-NEXT:    ret
define void @masks() nounwind {
  %a = alloca <32 x i32>
  %b = alloca <32 x i32>
  %x = alloca <32 x i32>
  %y = alloca <32 x i32>
  %xy = alloca <32 x i32>
  %n = alloca <32 x i32>
  %s = alloca { <32 x i32>, <32 x i32> }
  %r = alloca <32 x i32>
  call void @__llvm_riscv_tt_sfp_load_v32i32(ptr sret(<32 x i32>) %a, i32 4, i32 7, i32 0)
  call void @__llvm_riscv_tt_sfp_load_v32i32(ptr sret(<32 x i32>) %b, i32 4, i32 7, i32 2)
  call void @__llvm_riscv_tt_sfp_mask_cmp_i_v32i32(ptr sret(<32 x i32>) %x, ptr %a, i32 0, i32 16)
  call void @__llvm_riscv_tt_sfp_mask_cmp_v32i32(ptr sret(<32 x i32>) %y, ptr %a, ptr %b, i32 48)
  call void @__llvm_riscv_tt_sfp_mask_and(ptr sret(<32 x i32>) %xy, ptr %x, ptr %y)
  call void @__llvm_riscv_tt_sfp_mask_iadd(ptr sret({ <32 x i32>, <32 x i32> }) %s, ptr %a, ptr %b, i32 2)
  call void @__llvm_riscv_tt_sfp_mask_merge_v32i32(ptr sret(<32 x i32>) %r, ptr %xy, ptr %s, ptr %a)
  call void @__llvm_riscv_tt_sfp_mask_not(ptr sret(<32 x i32>) %n, ptr %xy)
  call void @__llvm_riscv_tt_sfp_mask_store_v32i32(ptr %n, ptr %b, i32 4, i32 7, i32 0)
  call void @__llvm_riscv_tt_sfp_store_v32i32(ptr %r, i32 4, i32 7, i32 2)
  ret void
}
