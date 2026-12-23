//==- BuiltinsRISCVXTT.td - Tenstorrent Tensix Builtin database -*- C++ -*-==//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// This file defines the builtin functions for pushing instructions to the
// Tensix coprocessor. The names and signatures are those of the vendor GCC, as
// declared by tensix_builtins.def in Tenstorrent's SFPI library.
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
