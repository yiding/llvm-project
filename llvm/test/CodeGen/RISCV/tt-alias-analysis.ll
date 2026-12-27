; RUN: opt -S -disable-output -passes=aa-eval -aa-pipeline=riscv-tt-aa -mtriple=riscv32 -mcpu=tt-bh \
; RUN:   -print-all-alias-modref-info %s 2>&1 | FileCheck %s --check-prefixes=CHECK,TT,ONLY
; RUN: opt -S -disable-output -passes=aa-eval -aa-pipeline=riscv-tt-aa -mtriple=riscv32 -mcpu=tt-bh-vector-tensix \
; RUN:   -print-all-alias-modref-info %s 2>&1 | FileCheck %s --check-prefixes=CHECK,TT,ONLY
; It is a part of the default pipeline.
; RUN: opt -S -disable-output -passes=aa-eval -mtriple=riscv32 -mcpu=tt-bh-tensix \
; RUN:   -print-all-alias-modref-info %s 2>&1 | FileCheck %s --check-prefixes=CHECK,TT

; No answers for other processors, also with the same instructions.
; RUN: opt -S -disable-output -passes=aa-eval -mtriple=riscv32 -mcpu=generic-rv32 \
; RUN:   -mattr=+xtttensixbh,+xttzbkb,+no-amo-on-local-data \
; RUN:   -print-all-alias-modref-info %s 2>&1 | FileCheck %s --check-prefixes=CHECK,OTHER
; RUN: opt -S -disable-output -passes=aa-eval -mtriple=riscv32 -mcpu=sifive-e31 \
; RUN:   -print-all-alias-modref-info %s 2>&1 | FileCheck %s --check-prefixes=CHECK,OTHER

; An access to a hardware register of Tenstorrent Blackhole doesn't touch
; variables, which are in the core's local data RAM. Each function has one access
; to each of the two, and the answer is in the line after the function's name.

target datalayout = "e-m:e-p:32:32-i64:64-n32-S32"

@internal = internal global i32 0
@defined = global i32 0
@constant = constant i32 7
@declared = external global i32
@table = external dso_local global [64 x i32]
@nosize = external global [0 x i32]
%opaque = type opaque
@unknown = external global %opaque
@weak = extern_weak global i32
@tls = thread_local global i32 0
@section = global i32 0, section ".l1_data"
@implicit = global i32 0 #1
@absolute = external global i32, !absolute_symbol !0
@regname = alias i32, inttoptr (i32 u0xFFE80034 to ptr)

;------------------------------------------------------------------------------
; Variables
;------------------------------------------------------------------------------

; CHECK-LABEL: Function: var_internal:
; TT-NEXT:    NoAlias:
; OTHER-NEXT: MayAlias:
define void @var_internal() {
  store volatile i32 0, ptr inttoptr (i32 u0xFFE80034 to ptr)
  store i32 0, ptr @internal
  ret void
}

; CHECK-LABEL: Function: var_defined:
; TT-NEXT:    NoAlias:
; OTHER-NEXT: MayAlias:
define void @var_defined() {
  store volatile i32 0, ptr inttoptr (i32 u0xFFE80034 to ptr)
  store i32 0, ptr @defined
  ret void
}

; CHECK-LABEL: Function: var_declared:
; TT-NEXT:    NoAlias:
; OTHER-NEXT: MayAlias:
define void @var_declared() {
  store volatile i32 0, ptr inttoptr (i32 u0xFFE80034 to ptr)
  store i32 0, ptr @declared
  ret void
}

; CHECK-LABEL: Function: var_constant:
; TT-NEXT:    NoAlias:
; OTHER-NEXT: MayAlias:
define void @var_constant() {
  store volatile i32 0, ptr inttoptr (i32 u0xFFE80034 to ptr)
  %v = load i32, ptr @constant
  ret void
}

; CHECK-LABEL: Function: var_element:
; TT-NEXT:    NoAlias:
; OTHER-NEXT: MayAlias:
define void @var_element(i32 %i) {
  store volatile i32 0, ptr inttoptr (i32 u0xFFE80034 to ptr)
  %p = getelementptr [64 x i32], ptr @table, i32 0, i32 %i
  store i32 0, ptr %p
  ret void
}

; CHECK-LABEL: Function: var_select:
; TT-NEXT:    NoAlias:
; OTHER-NEXT: MayAlias:
define void @var_select(i1 %c) {
  store volatile i32 0, ptr inttoptr (i32 u0xFFE80034 to ptr)
  %p = select i1 %c, ptr @defined, ptr @table
  store i32 0, ptr %p
  ret void
}

; CHECK-LABEL: Function: var_other_order:
; TT-NEXT:    NoAlias:
; OTHER-NEXT: MayAlias:
define void @var_other_order() {
  store i32 0, ptr @defined
  store volatile i32 0, ptr inttoptr (i32 u0xFFE80034 to ptr)
  ret void
}

; CHECK-LABEL: Function: var_register_load:
; TT-NEXT:    NoAlias:
; OTHER-NEXT: MayAlias:
define void @var_register_load() {
  %r = load volatile i32, ptr inttoptr (i32 u0xFFE80034 to ptr)
  store i32 0, ptr @defined
  ret void
}

;------------------------------------------------------------------------------
; Not variables, or it isn't known where they are
;------------------------------------------------------------------------------

; Linker scripts give any address to such names, for example to the instruction
; buffer.
; CHECK-LABEL: Function: no_var_nosize:
; CHECK-NEXT: MayAlias:
define void @no_var_nosize(i32 %i) {
  store volatile i32 0, ptr inttoptr (i32 u0xFFE80034 to ptr)
  %p = getelementptr [0 x i32], ptr @nosize, i32 0, i32 %i
  store i32 0, ptr %p
  ret void
}

; CHECK-LABEL: Function: no_var_unknown:
; CHECK-NEXT: MayAlias:
define void @no_var_unknown() {
  store volatile i32 0, ptr inttoptr (i32 u0xFFE80034 to ptr)
  store i32 0, ptr @unknown
  ret void
}

; CHECK-LABEL: Function: no_var_weak:
; CHECK-NEXT: MayAlias:
define void @no_var_weak() {
  store volatile i32 0, ptr inttoptr (i32 u0xFFE80034 to ptr)
  store i32 0, ptr @weak
  ret void
}

; CHECK-LABEL: Function: no_var_tls:
; CHECK-NEXT: MayAlias:
define void @no_var_tls() {
  store volatile i32 0, ptr inttoptr (i32 u0xFFE80034 to ptr)
  store i32 0, ptr @tls
  ret void
}

; Variables in L1 have a section.
; CHECK-LABEL: Function: no_var_section:
; CHECK-NEXT: MayAlias:
define void @no_var_section() {
  store volatile i32 0, ptr inttoptr (i32 u0xFFE80034 to ptr)
  store i32 0, ptr @section
  ret void
}

; CHECK-LABEL: Function: no_var_implicit_section:
; CHECK-NEXT: MayAlias:
define void @no_var_implicit_section() {
  store volatile i32 0, ptr inttoptr (i32 u0xFFE80034 to ptr)
  store i32 0, ptr @implicit
  ret void
}

; CHECK-LABEL: Function: no_var_absolute:
; CHECK-NEXT: MayAlias:
define void @no_var_absolute() {
  store volatile i32 0, ptr inttoptr (i32 u0xFFE80034 to ptr)
  store i32 0, ptr @absolute
  ret void
}

; CHECK-LABEL: Function: no_var_argument:
; CHECK-NEXT: MayAlias:
define void @no_var_argument(ptr %p) {
  store volatile i32 0, ptr inttoptr (i32 u0xFFE80034 to ptr)
  store i32 0, ptr %p
  ret void
}

; CHECK-LABEL: Function: no_var_l1:
; CHECK-NEXT: MayAlias:
define void @no_var_l1() {
  store volatile i32 0, ptr inttoptr (i32 u0xFFE80034 to ptr)
  store i32 0, ptr inttoptr (i32 u0x00100000 to ptr)
  ret void
}

; All objects have to be variables.
; CHECK-LABEL: Function: no_var_select:
; CHECK-NEXT: MayAlias:
define void @no_var_select(i1 %c, ptr %l1) {
  store volatile i32 0, ptr inttoptr (i32 u0xFFE80034 to ptr)
  %p = select i1 %c, ptr @defined, ptr %l1
  store i32 0, ptr %p
  ret void
}

; CHECK-LABEL: Function: no_var_integer:
; CHECK-NEXT: MayAlias:
define void @no_var_integer(i32 %i) {
  store volatile i32 0, ptr inttoptr (i32 u0xFFE80034 to ptr)
  %a = ptrtoint ptr @defined to i32
  %b = add i32 %a, %i
  %p = inttoptr i32 %b to ptr
  store i32 0, ptr %p
  ret void
}

; Stack slots would be right too, but nothing was seen to gain from it.
; CHECK-LABEL: Function: no_var_escaped_slot:
; CHECK-NEXT: MayAlias:
define void @no_var_escaped_slot() {
  %p = alloca i32
  call void @capture(ptr %p)
  store volatile i32 0, ptr inttoptr (i32 u0xFFE80034 to ptr)
  store i32 0, ptr %p
  ret void
}

;------------------------------------------------------------------------------
; Which registers
;------------------------------------------------------------------------------

; CHECK-LABEL: Function: reg_noc_to_mop_first:
; TT-NEXT:    NoAlias:
; OTHER-NEXT: MayAlias:
define void @reg_noc_to_mop_first() {
  store volatile i32 0, ptr inttoptr (i32 u0xFFB20000 to ptr)
  store i32 0, ptr @defined
  ret void
}

; CHECK-LABEL: Function: reg_noc_to_mop_last:
; TT-NEXT:    NoAlias:
; OTHER-NEXT: MayAlias:
define void @reg_noc_to_mop_last() {
  store volatile i32 0, ptr inttoptr (i32 u0xFFB8FFFC to ptr)
  store i32 0, ptr @defined
  ret void
}

; CHECK-LABEL: Function: reg_gprs_to_config_first:
; TT-NEXT:    NoAlias:
; OTHER-NEXT: MayAlias:
define void @reg_gprs_to_config_first() {
  store volatile i32 0, ptr inttoptr (i32 u0xFFE00000 to ptr)
  store i32 0, ptr @defined
  ret void
}

; CHECK-LABEL: Function: reg_gprs_to_config_last:
; TT-NEXT:    NoAlias:
; OTHER-NEXT: MayAlias:
define void @reg_gprs_to_config_last() {
  store volatile i32 0, ptr inttoptr (i32 u0xFFEFFFFC to ptr)
  store i32 0, ptr @defined
  ret void
}

; The variables themselves.
; CHECK-LABEL: Function: no_reg_local_ram:
; CHECK-NEXT: MayAlias:
define void @no_reg_local_ram() {
  store volatile i32 0, ptr inttoptr (i32 u0xFFB00000 to ptr)
  store i32 0, ptr @defined
  ret void
}

; Only left out because nothing gains from them.
; CHECK-LABEL: Function: no_reg_tdma:
; CHECK-NEXT: MayAlias:
define void @no_reg_tdma() {
  store volatile i32 0, ptr inttoptr (i32 u0xFFB11000 to ptr)
  store i32 0, ptr @defined
  ret void
}

; These can have effects on variables.
; CHECK-LABEL: Function: no_reg_debug:
; CHECK-NEXT: MayAlias:
define void @no_reg_debug() {
  store volatile i32 0, ptr inttoptr (i32 u0xFFB12000 to ptr)
  store i32 0, ptr @defined
  ret void
}

; CHECK-LABEL: Function: no_reg_interrupts:
; CHECK-NEXT: MayAlias:
define void @no_reg_interrupts() {
  store volatile i32 0, ptr inttoptr (i32 u0xFFB13000 to ptr)
  store i32 0, ptr @defined
  ret void
}

; The same memory at the address where others can reach it.
; CHECK-LABEL: Function: no_reg_local_ram_again:
; CHECK-NEXT: MayAlias:
define void @no_reg_local_ram_again() {
  store volatile i32 0, ptr inttoptr (i32 u0xFFB14000 to ptr)
  store i32 0, ptr @defined
  ret void
}

; CHECK-LABEL: Function: no_reg_below_noc:
; CHECK-NEXT: MayAlias:
define void @no_reg_below_noc() {
  store volatile i32 0, ptr inttoptr (i32 u0xFFB1FFFC to ptr)
  store i32 0, ptr @defined
  ret void
}

; CHECK-LABEL: Function: no_reg_ethernet:
; CHECK-NEXT: MayAlias:
define void @no_reg_ethernet() {
  store volatile i32 0, ptr inttoptr (i32 u0xFFB90000 to ptr)
  store i32 0, ptr @defined
  ret void
}

; CHECK-LABEL: Function: no_reg_dst:
; CHECK-NEXT: MayAlias:
define void @no_reg_dst() {
  store volatile i32 0, ptr inttoptr (i32 u0xFFBD8000 to ptr)
  store i32 0, ptr @defined
  ret void
}

; CHECK-LABEL: Function: no_reg_below_gprs:
; CHECK-NEXT: MayAlias:
define void @no_reg_below_gprs() {
  store volatile i32 0, ptr inttoptr (i32 u0xFFDFFFFC to ptr)
  store i32 0, ptr @defined
  ret void
}

; CHECK-LABEL: Function: no_reg_above_config:
; CHECK-NEXT: MayAlias:
define void @no_reg_above_config() {
  store volatile i32 0, ptr inttoptr (i32 u0xFFF00000 to ptr)
  store i32 0, ptr @defined
  ret void
}

;------------------------------------------------------------------------------
; Addresses which are not a single constant
;------------------------------------------------------------------------------

; CHECK-LABEL: Function: addr_select:
; TT-NEXT:    NoAlias:
; OTHER-NEXT: MayAlias:
define void @addr_select(i1 %c) {
  %base = select i1 %c, ptr inttoptr (i32 u0xFFEF0000 to ptr), ptr inttoptr (i32 u0xFFEF0380 to ptr)
  store volatile i32 0, ptr %base
  store i32 0, ptr @defined
  ret void
}

; A register or something else.
; CHECK-LABEL: Function: addr_select_l1:
; CHECK-NEXT: MayAlias:
define void @addr_select_l1(i1 %c) {
  %base = select i1 %c, ptr inttoptr (i32 u0xFFEF0000 to ptr), ptr inttoptr (i32 u0x00100000 to ptr)
  store volatile i32 0, ptr %base
  store i32 0, ptr @defined
  ret void
}

; CHECK-LABEL: Function: addr_select_unknown:
; CHECK-NEXT: MayAlias:
define void @addr_select_unknown(i1 %c, ptr %l1) {
  %base = select i1 %c, ptr inttoptr (i32 u0xFFEF0000 to ptr), ptr %l1
  store volatile i32 0, ptr %base
  store i32 0, ptr @defined
  ret void
}

; CHECK-LABEL: Function: addr_select_variable:
; CHECK-NEXT: MayAlias:
define void @addr_select_variable(i1 %c) {
  %base = select i1 %c, ptr inttoptr (i32 u0xFFEF0000 to ptr), ptr @defined
  store volatile i32 0, ptr %base
  store i32 0, ptr @defined
  ret void
}

; The sum of constants is known, whatever the getelementptr says.
; CHECK-LABEL: Function: addr_constant_offset:
; TT-NEXT:    NoAlias:
; OTHER-NEXT: MayAlias:
define void @addr_constant_offset(i1 %c) {
  %base = select i1 %c, ptr inttoptr (i32 u0xFFEF0000 to ptr), ptr inttoptr (i32 u0xFFEF0380 to ptr)
  %p = getelementptr i8, ptr %base, i32 380
  store volatile i32 0, ptr %p
  store i32 0, ptr @defined
  ret void
}

; CHECK-LABEL: Function: addr_constant_offset_down:
; TT-NEXT:    NoAlias:
; OTHER-NEXT: MayAlias:
define void @addr_constant_offset_down(i1 %c) {
  %base = select i1 %c, ptr inttoptr (i32 u0xFFEF0000 to ptr), ptr inttoptr (i32 u0xFFEF0380 to ptr)
  %p = getelementptr i8, ptr %base, i32 -380
  store volatile i32 0, ptr %p
  store i32 0, ptr @defined
  ret void
}

; 0xFFEF0000 - 0x3F0000 is 0xFFB00000. The other side is in local RAM too.
; BasicAA has an answer of its own for some offsets from an unknown object, here
; and for two more below.
; CHECK-LABEL: Function: addr_constant_offset_leaves:
; ONLY-NEXT: MayAlias:
define void @addr_constant_offset_leaves(i1 %c) {
  %base = select i1 %c, ptr inttoptr (i32 u0xFFEF0000 to ptr), ptr inttoptr (i32 u0xFFEF0380 to ptr)
  %p = getelementptr i8, ptr %base, i32 -4128768
  store volatile i32 0, ptr %p
  store i32 0, ptr @defined
  ret void
}

; From a base outside into the registers.
; CHECK-LABEL: Function: addr_constant_offset_enters:
; TT-NEXT:    NoAlias:
; OTHER-NEXT: MayAlias:
define void @addr_constant_offset_enters(i1 %c) {
  %base = select i1 %c, ptr inttoptr (i32 u0xFFB1FF00 to ptr), ptr inttoptr (i32 u0xFFB1FE00 to ptr)
  %p = getelementptr i8, ptr %base, i32 512
  store volatile i32 0, ptr %p
  store i32 0, ptr @defined
  ret void
}

; CHECK-LABEL: Function: addr_constant_offset_wraps:
; ONLY-NEXT: MayAlias:
define void @addr_constant_offset_wraps(i1 %c) {
  %base = select i1 %c, ptr inttoptr (i32 u0xFFEF0000 to ptr), ptr inttoptr (i32 u0xFFEF0380 to ptr)
  %p = getelementptr nuw i8, ptr %base, i32 2097152
  store volatile i32 0, ptr %p
  store i32 0, ptr @defined
  ret void
}

; With an index from run time, the address has to stay above that of the base.
; CHECK-LABEL: Function: addr_index:
; TT-NEXT:    NoAlias:
; OTHER-NEXT: MayAlias:
define void @addr_index(i32 %i) {
  %p = getelementptr inbounds nuw i32, ptr inttoptr (i32 u0xFFEF0000 to ptr), i32 %i
  store volatile i32 0, ptr %p
  store i32 0, ptr @defined
  ret void
}

; CHECK-LABEL: Function: addr_index_nuw:
; TT-NEXT:    NoAlias:
; OTHER-NEXT: MayAlias:
define void @addr_index_nuw(i32 %i) {
  %p = getelementptr nuw i32, ptr inttoptr (i32 u0xFFEF0000 to ptr), i32 %i
  store volatile i32 0, ptr %p
  store i32 0, ptr @defined
  ret void
}

; This allows negative indices.
; CHECK-LABEL: Function: addr_index_inbounds:
; CHECK-NEXT: MayAlias:
define void @addr_index_inbounds(i32 %i) {
  %p = getelementptr inbounds i32, ptr inttoptr (i32 u0xFFEF0000 to ptr), i32 %i
  store volatile i32 0, ptr %p
  store i32 0, ptr @defined
  ret void
}

; CHECK-LABEL: Function: addr_index_plain:
; CHECK-NEXT: MayAlias:
define void @addr_index_plain(i32 %i) {
  %p = getelementptr i32, ptr inttoptr (i32 u0xFFEF0000 to ptr), i32 %i
  store volatile i32 0, ptr %p
  store i32 0, ptr @defined
  ret void
}

; The index can reach the registers from the base, but nothing says that it does.
; CHECK-LABEL: Function: addr_index_enters:
; CHECK-NEXT: MayAlias:
define void @addr_index_enters(i32 %i) {
  %p = getelementptr inbounds nuw i32, ptr inttoptr (i32 u0xFFB1FF00 to ptr), i32 %i
  store volatile i32 0, ptr %p
  store i32 0, ptr @defined
  ret void
}

; CHECK-LABEL: Function: addr_index_enters_from_variables:
; CHECK-NEXT: MayAlias:
define void @addr_index_enters_from_variables(i32 %i) {
  %p = getelementptr inbounds nuw i32, ptr inttoptr (i32 u0xFFB00000 to ptr), i32 %i
  store volatile i32 0, ptr %p
  store i32 0, ptr @defined
  ret void
}

; CHECK-LABEL: Function: addr_index_then_offset:
; TT-NEXT:    NoAlias:
; OTHER-NEXT: MayAlias:
define void @addr_index_then_offset(i32 %i) {
  %q = getelementptr inbounds nuw i32, ptr inttoptr (i32 u0xFFEF0000 to ptr), i32 %i
  %p = getelementptr inbounds nuw i8, ptr %q, i32 16
  store volatile i32 0, ptr %p
  store i32 0, ptr @defined
  ret void
}

; CHECK-LABEL: Function: addr_index_then_plain_offset:
; CHECK-NEXT: MayAlias:
define void @addr_index_then_plain_offset(i32 %i) {
  %q = getelementptr inbounds nuw i32, ptr inttoptr (i32 u0xFFEF0000 to ptr), i32 %i
  %p = getelementptr inbounds i8, ptr %q, i32 -16
  store volatile i32 0, ptr %p
  store i32 0, ptr @defined
  ret void
}

; CHECK-LABEL: Function: addr_offset_then_index:
; TT-NEXT:    NoAlias:
; OTHER-NEXT: MayAlias:
define void @addr_offset_then_index(i1 %c, i32 %i) {
  %base = select i1 %c, ptr inttoptr (i32 u0xFFEF0000 to ptr), ptr inttoptr (i32 u0xFFEF0380 to ptr)
  %q = getelementptr inbounds nuw i8, ptr %base, i32 16
  %p = getelementptr inbounds nuw i32, ptr %q, i32 %i
  store volatile i32 0, ptr %p
  store i32 0, ptr @defined
  ret void
}

; CHECK-LABEL: Function: addr_plain_offset_then_index:
; ONLY-NEXT: MayAlias:
define void @addr_plain_offset_then_index(i1 %c, i32 %i) {
  %base = select i1 %c, ptr inttoptr (i32 u0xFFEF0000 to ptr), ptr inttoptr (i32 u0xFFEF0380 to ptr)
  %q = getelementptr i8, ptr %base, i32 -4128768
  %p = getelementptr inbounds nuw i32, ptr %q, i32 %i
  store volatile i32 0, ptr %p
  store i32 0, ptr @defined
  ret void
}

; CHECK-LABEL: Function: addr_integer:
; CHECK-NEXT: MayAlias:
define void @addr_integer(i32 %i) {
  %a = add i32 %i, u0xFFEF0000
  %p = inttoptr i32 %a to ptr
  store volatile i32 0, ptr %p
  store i32 0, ptr @defined
  ret void
}

; CHECK-LABEL: Function: addr_loop:
; TT-NEXT:    NoAlias:
; OTHER-NEXT: MayAlias:
define void @addr_loop(ptr %end) {
entry:
  br label %loop
loop:
  %p = phi ptr [ inttoptr (i32 u0xFFEF0000 to ptr), %entry ], [ %next, %loop ]
  store volatile i32 0, ptr %p
  store i32 0, ptr @defined
  %next = getelementptr inbounds nuw i32, ptr %p, i32 1
  %done = icmp eq ptr %next, %end
  br i1 %done, label %exit, label %loop
exit:
  ret void
}

; CHECK-LABEL: Function: addr_loop_inbounds:
; CHECK-NEXT: MayAlias:
define void @addr_loop_inbounds(ptr %end) {
entry:
  br label %loop
loop:
  %p = phi ptr [ inttoptr (i32 u0xFFEF0000 to ptr), %entry ], [ %next, %loop ]
  store volatile i32 0, ptr %p
  store i32 0, ptr @defined
  %next = getelementptr inbounds i32, ptr %p, i32 1
  %done = icmp eq ptr %next, %end
  br i1 %done, label %exit, label %loop
exit:
  ret void
}

; CHECK-LABEL: Function: addr_loop_below:
; CHECK-NEXT: MayAlias:
define void @addr_loop_below(ptr %end) {
entry:
  br label %loop
loop:
  %p = phi ptr [ inttoptr (i32 u0xFFB1FF00 to ptr), %entry ], [ %next, %loop ]
  store volatile i32 0, ptr %p
  store i32 0, ptr @defined
  %next = getelementptr inbounds nuw i32, ptr %p, i32 1
  %done = icmp eq ptr %next, %end
  br i1 %done, label %exit, label %loop
exit:
  ret void
}

; CHECK-LABEL: Function: addr_loop_or_l1:
; CHECK-NEXT: MayAlias:
define void @addr_loop_or_l1(i1 %c, ptr %l1, ptr %end) {
start:
  br i1 %c, label %entry, label %loop
entry:
  br label %loop
loop:
  %p = phi ptr [ inttoptr (i32 u0xFFEF0000 to ptr), %entry ], [ %l1, %start ], [ %next, %loop ]
  store volatile i32 0, ptr %p
  store i32 0, ptr @defined
  %next = getelementptr inbounds nuw i32, ptr %p, i32 1
  %done = icmp eq ptr %next, %end
  br i1 %done, label %exit, label %loop
exit:
  ret void
}

; Not needed by any program.
; CHECK-LABEL: Function: addr_name:
; CHECK-NEXT: MayAlias:
define void @addr_name() {
  store volatile i32 0, ptr @regname
  store i32 0, ptr @defined
  ret void
}

;------------------------------------------------------------------------------
; The attribute
;------------------------------------------------------------------------------

; CHECK-LABEL: Function: attribute:
; CHECK-NEXT: MayAlias:
define void @attribute() "no-tt-local-variables"="true" {
  store volatile i32 0, ptr inttoptr (i32 u0xFFE80034 to ptr)
  store i32 0, ptr @defined
  ret void
}

; CHECK-LABEL: Function: attribute_false:
; TT-NEXT:    NoAlias:
; OTHER-NEXT: MayAlias:
define void @attribute_false() "no-tt-local-variables"="false" {
  store volatile i32 0, ptr inttoptr (i32 u0xFFE80034 to ptr)
  store i32 0, ptr @defined
  ret void
}

; Each function is for its own processor.
; CHECK-LABEL: Function: cpu_attribute:
; CHECK-NEXT: MayAlias:
define void @cpu_attribute() "target-cpu"="generic-rv32" {
  store volatile i32 0, ptr inttoptr (i32 u0xFFE80034 to ptr)
  store i32 0, ptr @defined
  ret void
}

declare void @capture(ptr)

attributes #1 = { "bss-section"=".l1_bss" }

!0 = !{i32 u0xFFE40000, i32 u0xFFE40004}
