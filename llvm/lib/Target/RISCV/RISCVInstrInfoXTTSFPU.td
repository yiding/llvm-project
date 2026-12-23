//===-- RISCVInstrInfoXTTSFPU.td ---------------------------*- tablegen -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// This file describes the instructions of the vector unit (SFPU) of
// Tenstorrent's Tensix coprocessor, as implemented by Blackhole:
// https://github.com/tenstorrent/tt-isa-documentation/tree/main/TensixTile/TensixCoprocessor
//
// Like all Tensix instructions they are pushed to the coprocessor by the RISC-V
// core, see TT_TTINSN. Each word can thus be written in two ways, for example
// "sfpnop" and ".ttinsn 0x8f000000". A word is disassembled by name if all of
// its bits are covered by the operands below, and as .ttinsn otherwise.
//
//===----------------------------------------------------------------------===//

//===----------------------------------------------------------------------===//
// Operands
//===----------------------------------------------------------------------===//

def SFPURegAsmOperand : AsmOperandClass {
  let Name = "SFPUReg";
  let RenderMethod = "addRegOperands";
  let PredicateMethod = "isSFPUReg";
  let ParserMethod = "parseSFPUReg";
  let DiagnosticType = "InvalidSFPUReg";
  let DiagnosticString = "register must be an SFPU register, L0 to L15";
}
def SFPUReg : RegisterOperand<SFPRAny> {
  let ParserMatchClass = SFPURegAsmOperand;
}

class SFPUImmAsmOperand<string kind, int width, int lo, int hi>
    : AsmOperandClass {
  let Name = "SFPU" # kind # "Imm" # width;
  let PredicateMethod = "isSFPUImm<" # lo # ", " # hi # ">";
  let RenderMethod = "addImmOperands";
  let DiagnosticType = "Invalid" # Name;
  let DiagnosticString =
      "immediate must be an integer in the range [" # lo # ", " # hi # "]";
}

// Most fields are printed as unsigned but can also be written as signed.
class SFPUUImm<int width>
    : Operand<i32>, TImmLeaf<i32, "return isUInt<" # width # ">(Imm);"> {
  let ParserMatchClass =
      SFPUImmAsmOperand<"U", width, !sub(0, !shl(1, !sub(width, 1))),
                        !sub(!shl(1, width), 1)>;
  let EncoderMethod = "getImmOpValue";
  let OperandType = "OPERAND_IMMEDIATE";
  let DecoderMethod = "decodeUImmOperand<" # width # ">";
}
class SFPUSImm<int width>
    : Operand<i32>, TImmLeaf<i32, "return isInt<" # width # ">(Imm);"> {
  let ParserMatchClass =
      SFPUImmAsmOperand<"S", width, !sub(0, !shl(1, !sub(width, 1))),
                        !sub(!shl(1, width), 1)>;
  let EncoderMethod = "getImmOpValue";
  let OperandType = "OPERAND_IMMEDIATE";
  let DecoderMethod = "decodeSImmOperand<" # width # ">";
}

def sfpu_uimm2  : SFPUUImm<2>;
def sfpu_uimm3  : SFPUUImm<3>;
def sfpu_uimm4  : SFPUUImm<4>;
def sfpu_uimm5  : SFPUUImm<5>;
def sfpu_uimm10 : SFPUUImm<10>;
def sfpu_uimm12 : SFPUUImm<12>;
def sfpu_simm12 : SFPUSImm<12>;
def sfpu_uimm13 : SFPUUImm<13>;
def sfpu_uimm16 : SFPUUImm<16>;

//===----------------------------------------------------------------------===//
// Instruction formats
//===----------------------------------------------------------------------===//

class SFPUInst<bits<8> opcode, dag outs, dag ins, string opcodestr,
               string argstr>
    : RVInst<outs, ins, opcodestr, argstr, [], InstFormatOther>,
      Sched<[WriteSTW]> {
  // The instruction as the coprocessor sees it.
  bits<32> Word;
  let Word{31-24} = opcode;
  let Word{23-0} = 0;

  let Inst{31-2} = Word{29-0};
  let Inst{1-0} = Word{31-30};

  let Predicates = [HasVendorXTTTensixBH];
  let DecoderNamespace = "XTTTensixBH";
  // This is for the RISC-V core, to which every instruction is a store.
  let hasSideEffects = 1;
  let mayLoad = 0;
  let mayStore = 1;
}

// No operands.
class SFPUInstNone<bits<8> opcode, string opcodestr>
    : SFPUInst<opcode, (outs), (ins), opcodestr, "">;

// Only a modifier.
class SFPUInstMod<bits<8> opcode, string opcodestr>
    : SFPUInst<opcode, (outs), (ins sfpu_uimm4:$mod), opcodestr, "$mod"> {
  bits<4> mod;
  let Word{3-0} = mod;
}

// VD and VC, for example sfpnot.
class SFPUInstDC<bits<8> opcode, string opcodestr, dag outs = (outs SFPUReg:$vd),
                 dag ins = (ins SFPUReg:$vc), string argstr = "$vd, $vc">
    : SFPUInst<opcode, outs, ins, opcodestr, argstr> {
  bits<4> vd;
  bits<4> vc;
  let Word{11-8} = vc;
  let Word{7-4} = vd;
}

// VD, VC and a modifier, for example sfpmov.
class SFPUInstDCM<bits<8> opcode, string opcodestr>
    : SFPUInstDC<opcode, opcodestr, (outs SFPUReg:$vd),
                 (ins SFPUReg:$vc, sfpu_uimm4:$mod), "$vd, $vc, $mod"> {
  bits<4> mod;
  let Word{3-0} = mod;
}

// VD, VC, a 12-bit immediate and a modifier, for example sfpiadd.
class SFPUInstDCIM<bits<8> opcode, string opcodestr, Operand immty>
    : SFPUInstDC<opcode, opcodestr, (outs SFPUReg:$vd),
                 (ins SFPUReg:$vc, immty:$imm, sfpu_uimm4:$mod),
                 "$vd, $vc, $imm, $mod"> {
  bits<12> imm;
  bits<4> mod;
  let Word{23-12} = imm;
  let Word{3-0} = mod;
}

// VD, VB, VC and a modifier, for example sfpand and sfpadd.
class SFPUInstDBCM<bits<8> opcode, string opcodestr, bits<4> va = 0>
    : SFPUInst<opcode, (outs SFPUReg:$vd),
               (ins SFPUReg:$vb, SFPUReg:$vc, sfpu_uimm4:$mod), opcodestr,
               "$vd, $vb, $vc, $mod"> {
  bits<4> vd;
  bits<4> vb;
  bits<4> vc;
  bits<4> mod;
  let Word{19-16} = va;
  let Word{15-12} = vb;
  let Word{11-8} = vc;
  let Word{7-4} = vd;
  let Word{3-0} = mod;
}

// VD, VA, VB and a modifier with a fixed VC, for example sfpmul.
class SFPUInstDABM<bits<8> opcode, string opcodestr, bits<4> vc>
    : SFPUInst<opcode, (outs SFPUReg:$vd),
               (ins SFPUReg:$va, SFPUReg:$vb, sfpu_uimm4:$mod), opcodestr,
               "$vd, $va, $vb, $mod"> {
  bits<4> vd;
  bits<4> va;
  bits<4> vb;
  bits<4> mod;
  let Word{19-16} = va;
  let Word{15-12} = vb;
  let Word{11-8} = vc;
  let Word{7-4} = vd;
  let Word{3-0} = mod;
}

// VD, a 16-bit immediate and a modifier, for example sfpmuli.
class SFPUInstDIM<bits<8> opcode, string opcodestr>
    : SFPUInst<opcode, (outs SFPUReg:$vd),
               (ins SFPUReg:$vd_in, sfpu_uimm16:$imm, sfpu_uimm4:$mod),
               opcodestr, "$vd, $imm, $mod"> {
  bits<4> vd;
  bits<16> imm;
  bits<4> mod;
  let Word{23-8} = imm;
  let Word{7-4} = vd;
  let Word{3-0} = mod;
  let Constraints = "$vd = $vd_in";
}

// Two registers that are compared and might be written, a 4-bit immediate and a
// modifier. These are sfpgt and sfple.
class SFPUInstCmp<bits<8> opcode, string opcodestr>
    : SFPUInstDC<opcode, opcodestr, (outs),
                 (ins SFPUReg:$vd, SFPUReg:$vc, sfpu_uimm4:$imm,
                      sfpu_uimm4:$mod),
                 "$vd, $vc, $imm, $mod"> {
  bits<4> imm;
  bits<4> mod;
  let Word{15-12} = imm;
  let Word{3-0} = mod;
}

// Instructions that access Dst.
class SFPUInstDst<bits<8> opcode, dag outs, dag ins, string opcodestr>
    : SFPUInst<opcode, outs, ins, opcodestr, "$vd, $addr, $mod, $addrmode"> {
  bits<4> vd;
  bits<13> addr;
  bits<4> mod;
  bits<3> addrmode;
  let Word{23-20} = vd;
  let Word{19-16} = mod;
  let Word{15-13} = addrmode;
  let Word{12-0} = addr;
}

//===----------------------------------------------------------------------===//
// Instructions
//===----------------------------------------------------------------------===//

def SFPLOAD : SFPUInstDst<0x70, (outs SFPUReg:$vd),
                          (ins sfpu_uimm13:$addr, sfpu_uimm4:$mod,
                               sfpu_uimm3:$addrmode),
                          "sfpload">;
def SFPSTORE : SFPUInstDst<0x72, (outs),
                           (ins SFPUReg:$vd, sfpu_uimm13:$addr, sfpu_uimm4:$mod,
                                sfpu_uimm3:$addrmode),
                           "sfpstore">;

def SFPLOADI : SFPUInst<0x71, (outs SFPUReg:$vd),
                        (ins sfpu_uimm16:$imm, sfpu_uimm4:$mod), "sfploadi",
                        "$vd, $imm, $mod"> {
  bits<4> vd;
  bits<16> imm;
  bits<4> mod;
  let Word{23-20} = vd;
  let Word{19-16} = mod;
  let Word{15-0} = imm;
}

// Like sfpload, but also starts a sequence of previously configured
// instructions. Only L0 to L7 can be written. Bit 2 of the register shares its
// place with the lowest bit of the address.
def SFPLOADMACRO
    : SFPUInst<0x93, (outs),
               (ins sfpu_uimm2:$sequence, SFPUReg:$vd, sfpu_uimm10:$addr,
                    sfpu_uimm4:$mod, sfpu_uimm3:$addrmode),
               "sfploadmacro", "$sequence, $vd, $addr, $mod, $addrmode"> {
  bits<2> sequence;
  bits<4> vd;
  bits<10> addr;
  bits<4> mod;
  bits<3> addrmode;
  let Word{23-22} = sequence;
  let Word{21-20} = vd{1-0};
  let Word{19-16} = mod;
  let Word{15-13} = addrmode;
  let Word{9-0} = addr;
  let DecoderMethod = "decodeSFPLOADMACRO";
}

def SFPLUT : SFPUInst<0x73, (outs SFPUReg:$vd), (ins sfpu_uimm4:$mod), "sfplut",
                      "$vd, $mod"> {
  bits<4> vd;
  bits<4> mod;
  let Word{23-20} = vd;
  let Word{19-16} = mod;
}
def SFPLUTFP32 : SFPUInst<0x95, (outs SFPUReg:$vd), (ins sfpu_uimm4:$mod),
                          "sfplutfp32", "$vd, $mod"> {
  bits<4> vd;
  bits<4> mod;
  let Word{7-4} = vd;
  let Word{3-0} = mod;
}

def SFPMULI   : SFPUInstDIM<0x74, "sfpmuli">;
def SFPADDI   : SFPUInstDIM<0x75, "sfpaddi">;
def SFPMAD : SFPUInst<0x84, (outs SFPUReg:$vd),
                      (ins SFPUReg:$va, SFPUReg:$vb, SFPUReg:$vc,
                           sfpu_uimm4:$mod),
                      "sfpmad", "$vd, $va, $vb, $vc, $mod"> {
  bits<4> vd;
  bits<4> va;
  bits<4> vb;
  bits<4> vc;
  bits<4> mod;
  let Word{19-16} = va;
  let Word{15-12} = vb;
  let Word{11-8} = vc;
  let Word{7-4} = vd;
  let Word{3-0} = mod;
}
// These are sfpmad with a multiplication by L10 (1.0) or an addition of L9 (0).
def SFPADD    : SFPUInstDBCM<0x85, "sfpadd", /*va=*/10>;
def SFPMUL    : SFPUInstDABM<0x86, "sfpmul", /*vc=*/9>;
def SFPMUL24  : SFPUInstDABM<0x98, "sfpmul24", /*vc=*/9>;

def SFPAND    : SFPUInstDBCM<0x7e, "sfpand">;
def SFPOR     : SFPUInstDBCM<0x7f, "sfpor">;
def SFPNOT    : SFPUInstDC<0x80, "sfpnot">;

def SFPDIVP2  : SFPUInstDCIM<0x76, "sfpdivp2", sfpu_simm12>;
def SFPSETCC : SFPUInst<0x7b, (outs),
                        (ins SFPUReg:$vc, sfpu_uimm12:$imm, sfpu_uimm4:$mod),
                        "sfpsetcc", "$vc, $imm, $mod"> {
  bits<4> vc;
  bits<12> imm;
  bits<4> mod;
  let Word{23-12} = imm;
  let Word{11-8} = vc;
  let Word{3-0} = mod;
}
def SFPSHFT2  : SFPUInstDCIM<0x94, "sfpshft2", sfpu_uimm12>;

// These can read VD, depending on the modifier.
let Constraints = "$vd = $vd_in" in {
class SFPUInstRMW<bits<8> opcode, string opcodestr, Operand immty>
    : SFPUInstDCIM<opcode, opcodestr, immty> {
  let InOperandList = (ins SFPUReg:$vd_in, SFPUReg:$vc, immty:$imm,
                           sfpu_uimm4:$mod);
}
def SFPIADD   : SFPUInstRMW<0x79, "sfpiadd", sfpu_simm12>;
def SFPSHFT   : SFPUInstRMW<0x7a, "sfpshft", sfpu_simm12>;
def SFPSETEXP : SFPUInstRMW<0x82, "sfpsetexp", sfpu_uimm12>;
def SFPSETMAN : SFPUInstRMW<0x83, "sfpsetman", sfpu_uimm12>;
def SFPSETSGN : SFPUInstRMW<0x89, "sfpsetsgn", sfpu_uimm12>;
def SFPXOR    : SFPUInstDC<0x8d, "sfpxor", (outs SFPUReg:$vd),
                           (ins SFPUReg:$vd_in, SFPUReg:$vc)>;
} // Constraints = "$vd = $vd_in"

def SFPSWAP : SFPUInstDC<0x92, "sfpswap", (outs SFPUReg:$vd, SFPUReg:$vc),
                         (ins SFPUReg:$vd_in, SFPUReg:$vc_in, sfpu_uimm4:$mod),
                         "$vd, $vc, $mod"> {
  bits<4> mod;
  let Word{3-0} = mod;
  let Constraints = "$vd = $vd_in, $vc = $vc_in";
}

def SFPEXEXP  : SFPUInstDCM<0x77, "sfpexexp">;
def SFPEXMAN  : SFPUInstDCM<0x78, "sfpexman">;
def SFPMOV    : SFPUInstDCM<0x7c, "sfpmov">;
def SFPABS    : SFPUInstDCM<0x7d, "sfpabs">;
def SFPLZ     : SFPUInstDCM<0x81, "sfplz">;
def SFPCAST   : SFPUInstDCM<0x90, "sfpcast">;
def SFPARECIP : SFPUInstDCM<0x99, "sfparecip">;

def SFPSTOCHRND
    : SFPUInst<0x8e, (outs SFPUReg:$vd),
               (ins SFPUReg:$vb, SFPUReg:$vc, sfpu_uimm5:$imm, sfpu_uimm4:$mod,
                    sfpu_uimm2:$rnd),
               "sfpstochrnd", "$vd, $vb, $vc, $imm, $mod, $rnd"> {
  bits<4> vd;
  bits<4> vb;
  bits<4> vc;
  bits<5> imm;
  bits<4> mod;
  bits<2> rnd;
  let Word{22-21} = rnd;
  let Word{20-16} = imm;
  let Word{15-12} = vb;
  let Word{11-8} = vc;
  let Word{7-4} = vd;
  let Word{3-0} = mod;
}

def SFPLE     : SFPUInstCmp<0x96, "sfple">;
def SFPGT     : SFPUInstCmp<0x97, "sfpgt">;

def SFPENCC : SFPUInst<0x8a, (outs), (ins sfpu_uimm12:$imm, sfpu_uimm4:$mod),
                       "sfpencc", "$imm, $mod"> {
  bits<12> imm;
  bits<4> mod;
  let Word{23-12} = imm;
  let Word{3-0} = mod;
}
def SFPPUSHC  : SFPUInstMod<0x87, "sfppushc">;
def SFPPOPC   : SFPUInstMod<0x88, "sfppopc">;
def SFPCOMPC  : SFPUInstNone<0x8b, "sfpcompc">;

def SFPTRANSP : SFPUInstNone<0x8c, "sfptransp">;
def SFPNOP    : SFPUInstNone<0x8f, "sfpnop">;

// Writes the configuration, or L11 to L14, from L0 or an immediate.
def SFPCONFIG : SFPUInst<0x91, (outs),
                         (ins sfpu_uimm4:$dest, sfpu_uimm16:$imm,
                              sfpu_uimm4:$mod),
                         "sfpconfig", "$dest, $imm, $mod"> {
  bits<4> dest;
  bits<16> imm;
  bits<4> mod;
  let Word{23-8} = imm;
  let Word{7-4} = dest;
  let Word{3-0} = mod;
}
