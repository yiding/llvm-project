//==- BuiltinsRISCVXTT.td - Tenstorrent Tensix Builtin database -*- C++ -*-==//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// This file defines the builtin functions for the Tensix coprocessor. The names
// and signatures are those of the vendor GCC, as declared by
// tensix_builtins.def in Tenstorrent's SFPI library.
//
//===----------------------------------------------------------------------===//

class RVTTBuiltin<string prototype> : RISCVBuiltin<prototype> {
  let Spellings = ["__builtin_rvtt_" # NAME];
}

let Features = "xtttensixbh,32bit", Attributes = [NoThrow] in {
// Instruction buffer, instruction word, flags, destination mask, source mask.
def ttinsn : RVTTBuiltin<"void(unsigned long int volatile *, unsigned int, _Constant unsigned int, _Constant unsigned int, _Constant unsigned int)">;

// Instruction buffer, length, instruction word, synth_opcode ID, start index,
// execute while recording, record.
def ttreplay : RVTTBuiltin<"void(unsigned long int volatile *, unsigned int, unsigned int, _Constant unsigned int, unsigned int, unsigned int, unsigned int)">;

// Counters to carry, Dst, SrcB and SrcA increments.
def ttincrwc : RVTTBuiltin<"void(int, int, int, int)">;
} // Features = "xtttensixbh,32bit", Attributes = [NoThrow]

// ID, value to add.
let Features = "xtttensixbh,32bit", Attributes = [NoThrow, Const] in
def synth_opcode : RVTTBuiltin<"unsigned int(_Constant unsigned int, _Constant unsigned int)">;

//===----------------------------------------------------------------------===//
// SFPU
//===----------------------------------------------------------------------===//

// The signatures are those of tensix_builtins.def, which declares all of these
// again. A value is __xtt_vector there, and two, four or eight values are
// __xtt_vector2, 4 and 8. These are vectors of unsigned int, see
// Sema::Initialize.
//
// Modifiers must be constants, but only after inlining and optimization. So
// they are checked in LLVM, see RISCVSFPUBuiltins.cpp. A builtin with an
// immediate that can also be known only at run time begins with the instruction
// buffer, and has an ID and the bits of the instruction after the immediate.
// These three are not used.
let Features = "xtttensixbh,32bit", Attributes = [NoThrow] in {
def lreg_pressure : RVTTBuiltin<"void(unsigned int)">;
def sfpxlogic : RVTTBuiltin<"unsigned int(unsigned int, unsigned int, unsigned int)">;
def sfpxpred : RVTTBuiltin<"unsigned int(unsigned int, unsigned int)">;
def sfpxcond : RVTTBuiltin<"unsigned int(unsigned int, unsigned int, unsigned int)">;
def sfpxcmp : RVTTBuiltin<"unsigned int(_Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int)">;
def sfpxloadi : RVTTBuiltin<"_Vector<32, unsigned int>(unsigned long int volatile *, unsigned int, unsigned int, unsigned int, int)">;
def sfpnop : RVTTBuiltin<"void()">;
def sfpreadlreg : RVTTBuiltin<"_Vector<32, unsigned int>(unsigned int)">;
def sfpwritelreg : RVTTBuiltin<"void(_Vector<32, unsigned int>, unsigned int)">;
def sfpnovalue : RVTTBuiltin<"_Vector<32, unsigned int>()">;
def sfpselect2 : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<64, unsigned int>, unsigned int)">;
def sfpselect4 : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<128, unsigned int>, unsigned int)">;
def sfpselect8 : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<256, unsigned int>, unsigned int)">;
def sfpconcat2 : RVTTBuiltin<"_Vector<64, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>)">;
def sfpsetcc : RVTTBuiltin<"void(_Vector<32, unsigned int>, unsigned int)">;
def sfpencc : RVTTBuiltin<"void(unsigned int, unsigned int)">;
def sfpcompc : RVTTBuiltin<"void()">;
def sfppushc : RVTTBuiltin<"void(unsigned int)">;
def sfppopc : RVTTBuiltin<"void(unsigned int)">;
def sfpassign : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>)">;
def sfpassign_lv : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>)">;
def sfploadi : RVTTBuiltin<"_Vector<32, unsigned int>(unsigned long int volatile *, unsigned int, unsigned int, unsigned int, unsigned int)">;
def sfploadi_lv : RVTTBuiltin<"_Vector<32, unsigned int>(unsigned long int volatile *, _Vector<32, unsigned int>, unsigned int, unsigned int, unsigned int, unsigned int)">;
def sfpmov : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, unsigned int)">;
def sfpmov_lv : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int)">;
def sfpexexp : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, unsigned int)">;
def sfpexexp_lv : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int)">;
def sfpexman : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, unsigned int)">;
def sfpexman_lv : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int)">;
def sfpabs : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, unsigned int)">;
def sfpabs_lv : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int)">;
def sfplz : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, unsigned int)">;
def sfplz_lv : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int)">;
def sfpand : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>)">;
def sfpand_lv : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>, _Vector<32, unsigned int>)">;
def sfpor : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>)">;
def sfpor_lv : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>, _Vector<32, unsigned int>)">;
def sfpxor : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>)">;
def sfpxor_lv : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>, _Vector<32, unsigned int>)">;
def sfpnot : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>)">;
def sfpnot_lv : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>)">;
def sfpshft_v : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int)">;
def sfpshft_v_lv : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int)">;
def sfpshft_i : RVTTBuiltin<"_Vector<32, unsigned int>(unsigned long int volatile *, _Vector<32, unsigned int>, unsigned int, unsigned int, unsigned int, unsigned int)">;
def sfpshft_i_lv : RVTTBuiltin<"_Vector<32, unsigned int>(unsigned long int volatile *, _Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int, unsigned int, unsigned int, unsigned int)">;
def sfplut : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>, _Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int)">;
def sfplutfp32_3r : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>, _Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int)">;
def sfplutfp32_6r : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>, _Vector<32, unsigned int>, _Vector<32, unsigned int>, _Vector<32, unsigned int>, _Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int)">;
def sfpswap : RVTTBuiltin<"_Vector<64, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int)">;
def sfptransp : RVTTBuiltin<"_Vector<256, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>, _Vector<32, unsigned int>, _Vector<32, unsigned int>, _Vector<32, unsigned int>, _Vector<32, unsigned int>, _Vector<32, unsigned int>, _Vector<32, unsigned int>)">;
def sfpshft2_copy4 : RVTTBuiltin<"_Vector<128, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int)">;
def sfpshft2_subvec_copy4 : RVTTBuiltin<"_Vector<128, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>, _Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int)">;
def sfpshft2_subvec_shfl1_copy4 : RVTTBuiltin<"_Vector<128, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>, _Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int)">;
def sfpshft2_subvec_shfl1 : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, unsigned int)">;
def sfpshft2_subvec_shfl1_lv : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int)">;
def sfpload : RVTTBuiltin<"_Vector<32, unsigned int>(unsigned long int volatile *, unsigned int, unsigned int, unsigned int, unsigned int, unsigned int)">;
def sfpload_lv : RVTTBuiltin<"_Vector<32, unsigned int>(unsigned long int volatile *, _Vector<32, unsigned int>, unsigned int, unsigned int, unsigned int, unsigned int, unsigned int)">;
def sfpstore : RVTTBuiltin<"void(unsigned long int volatile *, _Vector<32, unsigned int>, unsigned int, unsigned int, unsigned int, unsigned int, unsigned int)">;
def sfpiadd_v : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int)">;
def sfpiadd_v_lv : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int)">;
def sfpiadd_i : RVTTBuiltin<"_Vector<32, unsigned int>(unsigned long int volatile *, _Vector<32, unsigned int>, unsigned int, unsigned int, unsigned int, unsigned int)">;
def sfpiadd_i_lv : RVTTBuiltin<"_Vector<32, unsigned int>(unsigned long int volatile *, _Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int, unsigned int, unsigned int, unsigned int)">;
def sfpmul : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int)">;
def sfpmul_lv : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int)">;
def sfpmuli : RVTTBuiltin<"_Vector<32, unsigned int>(unsigned long int volatile *, _Vector<32, unsigned int>, unsigned int, unsigned int, unsigned int, unsigned int)">;
def sfpmuli_lv : RVTTBuiltin<"_Vector<32, unsigned int>(unsigned long int volatile *, _Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int, unsigned int, unsigned int, unsigned int)">;
def sfpadd : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int)">;
def sfpadd_lv : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int)">;
def sfpaddi : RVTTBuiltin<"_Vector<32, unsigned int>(unsigned long int volatile *, _Vector<32, unsigned int>, unsigned int, unsigned int, unsigned int, unsigned int)">;
def sfpaddi_lv : RVTTBuiltin<"_Vector<32, unsigned int>(unsigned long int volatile *, _Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int, unsigned int, unsigned int, unsigned int)">;
def sfpsetexp_v : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int)">;
def sfpsetexp_v_lv : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int)">;
def sfpsetexp_i : RVTTBuiltin<"_Vector<32, unsigned int>(unsigned long int volatile *, _Vector<32, unsigned int>, unsigned int, unsigned int, unsigned int, unsigned int)">;
def sfpsetexp_i_lv : RVTTBuiltin<"_Vector<32, unsigned int>(unsigned long int volatile *, _Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int, unsigned int, unsigned int, unsigned int)">;
def sfpsetman_v : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int)">;
def sfpsetman_v_lv : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int)">;
def sfpsetman_i : RVTTBuiltin<"_Vector<32, unsigned int>(unsigned long int volatile *, _Vector<32, unsigned int>, unsigned int, unsigned int, unsigned int, unsigned int)">;
def sfpsetman_i_lv : RVTTBuiltin<"_Vector<32, unsigned int>(unsigned long int volatile *, _Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int, unsigned int, unsigned int, unsigned int)">;
def sfpsetsgn_v : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int)">;
def sfpsetsgn_v_lv : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int)">;
def sfpsetsgn_i : RVTTBuiltin<"_Vector<32, unsigned int>(unsigned long int volatile *, _Vector<32, unsigned int>, unsigned int, unsigned int, unsigned int, unsigned int)">;
def sfpsetsgn_i_lv : RVTTBuiltin<"_Vector<32, unsigned int>(unsigned long int volatile *, _Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int, unsigned int, unsigned int, unsigned int)">;
def sfpmad : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int)">;
def sfpmad_lv : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>, _Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int)">;
def sfpdivp2 : RVTTBuiltin<"_Vector<32, unsigned int>(unsigned long int volatile *, _Vector<32, unsigned int>, unsigned int, unsigned int, unsigned int, unsigned int)">;
def sfpdivp2_lv : RVTTBuiltin<"_Vector<32, unsigned int>(unsigned long int volatile *, _Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int, unsigned int, unsigned int, unsigned int)">;
def sfpcast : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, unsigned int)">;
def sfpcast_lv : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int)">;
def sfpstochrnd : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, unsigned int, unsigned int)">;
def sfpstochrnd_lv : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int, unsigned int)">;
def sfpstochrnd_descale_v : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int, unsigned int)">;
def sfpstochrnd_descale_v_lv : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int, unsigned int)">;
def sfpstochrnd_descale_i : RVTTBuiltin<"_Vector<32, unsigned int>(unsigned long int volatile *, _Vector<32, unsigned int>, unsigned int, unsigned int, unsigned int, unsigned int, unsigned int)">;
def sfpstochrnd_descale_i_lv : RVTTBuiltin<"_Vector<32, unsigned int>(unsigned long int volatile *, _Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int, unsigned int, unsigned int, unsigned int, unsigned int)">;
def sfpreadconfig : RVTTBuiltin<"_Vector<32, unsigned int>(unsigned int)">;
def sfpreadconfig_lv : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, unsigned int)">;
def sfpwriteconfig_v : RVTTBuiltin<"void(_Vector<32, unsigned int>, unsigned int, unsigned int)">;
def sfpwriteconfig_i : RVTTBuiltin<"void(unsigned long int volatile *, unsigned int, unsigned int, unsigned int, unsigned int, unsigned int)">;
def sfpgt : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int)">;
def sfpgt_lv : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int)">;
def sfple : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int)">;
def sfple_lv : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int)">;
def sfpmul24 : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int)">;
def sfpmul24_lv : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int)">;
def sfparecip : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, unsigned int)">;
def sfparecip_lv : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int)">;
} // Features = "xtttensixbh,32bit", Attributes = [NoThrow]

// Only on Quasar, which isn't supported. Using one of these is an error.
let Features = "xtttensixqsr,32bit", Attributes = [NoThrow] in {
def sfpbankdone : RVTTBuiltin<"void(unsigned int, unsigned int, unsigned int)">;
def sfplutfp32 : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, unsigned int)">;
def sfploadsrcs : RVTTBuiltin<"_Vector<32, unsigned int>(unsigned long int volatile *, unsigned int, unsigned int, unsigned int, unsigned int, unsigned int, unsigned int)">;
def sfploadsrcs_lv : RVTTBuiltin<"_Vector<32, unsigned int>(unsigned long int volatile *, _Vector<32, unsigned int>, unsigned int, unsigned int, unsigned int, unsigned int, unsigned int, unsigned int)">;
def sfpstoresrcs : RVTTBuiltin<"void(unsigned long int volatile *, _Vector<32, unsigned int>, unsigned int, unsigned int, unsigned int, unsigned int, unsigned int, unsigned int)">;
def sfpnonlinear : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, unsigned int)">;
def sfpnonlinear_lv : RVTTBuiltin<"_Vector<32, unsigned int>(_Vector<32, unsigned int>, _Vector<32, unsigned int>, unsigned int)">;
} // Features = "xtttensixqsr,32bit", Attributes = [NoThrow]
