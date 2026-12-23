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
// The definitions come in pairs. SFP* is the instruction for the assembler and
// disassembler, with the operands that are visible there. PseudoSFP* is used
// for code generation and also describes which registers are really read and
// written. As an instruction leaves lanes that are not enabled unchanged, all
// of them have a $passthru operand which holds the previous value of $vd, or is
// undefined if that doesn't matter.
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
// The modifier of an sfpiadd that adds registers.
def sfpu_iadd_add : TImmLeaf<i32, "return Imm == 4;">;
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
  Instruction Instr = !cast<Instruction>(NAME); // Used as a key.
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

def SFPUBaseInstrsTable : GenericTable {
  let FilterClass = "SFPUInst";
  let CppTypeName = "SFPUBaseInstr";
  let Fields = ["Instr"];
  let PrimaryKey = ["Instr"];
  let PrimaryKeyName = "getSFPUBaseInstr";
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

//===----------------------------------------------------------------------===//
// Pseudo-instructions
//===----------------------------------------------------------------------===//

// PseudoSFP<x> has the operands of SFP<x>, and in addition $passthru as its
// first one unless SFP<x> has a tied operand itself.
class SFPUPseudo<dag outs, dag ins>
    : Pseudo<outs, ins, []>, Sched<[WriteSTW]> {
  Pseudo Pseudo = !cast<Pseudo>(NAME); // Used as a key.
  Instruction BaseInstr = !cast<Instruction>(!subst("PseudoSFP", "SFP", NAME));
  let Predicates = [HasVendorXTTTensixBH];
  let hasSideEffects = 0;
  let mayLoad = 0;
  let mayStore = 0;
}

def SFPUPseudosTable : GenericTable {
  let FilterClass = "SFPUPseudo";
  let CppTypeName = "SFPUPseudoInfo";
  let Fields = ["Pseudo", "BaseInstr"];
  let PrimaryKey = ["Pseudo"];
  let PrimaryKeyName = "getSFPUPseudoInfo";
}

class SFPUPseudoMerge<dag inputs>
    : SFPUPseudo<(outs SFPR:$vd), !con((ins SFPR:$passthru), inputs)> {
  let Constraints = "$vd = $passthru";
}

// The coprocessor's state isn't described by memory operands, and accesses to
// Dst can also move the counters used by later ones. So keep them in order.
let mayLoad = 1, mayStore = 1 in {
def PseudoSFPLOAD
    : SFPUPseudoMerge<(ins sfpu_uimm13:$addr, sfpu_uimm4:$mod,
                           sfpu_uimm3:$addrmode)>;
def PseudoSFPSTORE
    : SFPUPseudo<(outs), (ins SFPRAny:$vd, sfpu_uimm13:$addr, sfpu_uimm4:$mod,
                              sfpu_uimm3:$addrmode)>;
} // mayLoad = 1, mayStore = 1

def PseudoSFPLOADI
    : SFPUPseudoMerge<(ins sfpu_uimm16:$imm, sfpu_uimm4:$mod)>;

// Only half of the register is written, so VD is also an input.
let Constraints = "$vd = $vd_in" in
def PseudoSFPLOADI_HALF
    : SFPUPseudo<(outs SFPR:$vd), (ins SFPR:$vd_in, sfpu_uimm16:$imm,
                                       sfpu_uimm4:$mod)> {
  let BaseInstr = SFPLOADI;
}

def PseudoSFPMAD
    : SFPUPseudoMerge<(ins SFPRAny:$va, SFPRAny:$vb, SFPRAny:$vc,
                           sfpu_uimm4:$mod)>;
def PseudoSFPADD
    : SFPUPseudoMerge<(ins SFPRAny:$vb, SFPRAny:$vc, sfpu_uimm4:$mod)>;
def PseudoSFPMUL
    : SFPUPseudoMerge<(ins SFPRAny:$va, SFPRAny:$vb, sfpu_uimm4:$mod)>;

def PseudoSFPAND
    : SFPUPseudoMerge<(ins SFPRAny:$vb, SFPRAny:$vc, sfpu_uimm4:$mod)>;
def PseudoSFPOR
    : SFPUPseudoMerge<(ins SFPRAny:$vb, SFPRAny:$vc, sfpu_uimm4:$mod)>;
def PseudoSFPMOV : SFPUPseudoMerge<(ins SFPRAny:$vc, sfpu_uimm4:$mod)>;

// Here VD is also an input, so a lane that isn't enabled keeps that input.
let isCommutable = 1, Constraints = "$vd = $vd_in" in {
// VD = VC +/- VD. Only commutable for additions.
def PseudoSFPIADD
    : SFPUPseudo<(outs SFPR:$vd), (ins SFPR:$vd_in, SFPRAny:$vc,
                                       sfpu_simm12:$imm, sfpu_uimm4:$mod)>;
def PseudoSFPXOR
    : SFPUPseudo<(outs SFPR:$vd), (ins SFPR:$vd_in, SFPRAny:$vc)>;
}
// VD = VC + immediate
def PseudoSFPIADD_I : SFPUPseudoMerge<(ins SFPRAny:$vc, sfpu_simm12:$imm,
                                           sfpu_uimm4:$mod)> {
  let BaseInstr = SFPIADD;
}

// Set all lanes to a 32-bit constant, with one or two sfploadi.
let Predicates = [HasVendorXTTTensixBH], hasSideEffects = 0, mayLoad = 0,
    mayStore = 0, isReMaterializable = 1, isMoveImm = 1, Size = 8 in
def PseudoSFPLI : Pseudo<(outs SFPR:$vd), (ins i32imm:$imm), []>,
                  Sched<[WriteSTW]>;
// The same, but only in lanes that are enabled.
let Predicates = [HasVendorXTTTensixBH], hasSideEffects = 0, mayLoad = 0,
    mayStore = 0, Size = 8, Constraints = "$vd = $passthru" in
def PseudoSFPLI_MERGE
    : Pseudo<(outs SFPR:$vd), (ins SFPR:$passthru, i32imm:$imm), []>,
      Sched<[WriteSTW]>;

class SFPUPat<dag pattern, dag result> : Pat<pattern, result> {
  let Predicates = [HasVendorXTTTensixBH];
}

let Predicates = [HasVendorXTTTensixBH] in
// v32f32 is converted to v32i32 first.
defm Select_SFPR : SelectCC_GPR_rrirr<SFPR, v32i32>;

//===----------------------------------------------------------------------===//
// Patterns
//===----------------------------------------------------------------------===//

// Only intrinsics are selected. There are no patterns for generic operations on
// purpose, see IntrinsicsRISCVXTTSFPU.td.

// All lanes are the constant with these bits. Made from loadi and loadi.half.
def riscv_sfpu_li : RVSDNode<"SFPU_LI", SDTypeProfile<1, 1, [SDTCisVec<0>,
                                                             SDTCisVT<1, i32>]>>;

// (old, new), the new value in enabled lanes and the old one in others.
def riscv_sfpu_assign_lv
    : RVSDNode<"SFPU_ASSIGN_LV", SDTypeProfile<1, 2, [SDTCisVec<0>,
                                                      SDTCisSameAs<0, 1>,
                                                      SDTCisSameAs<0, 2>]>>;

// Any SFPU value. Uses L8 to L11 for the constants they hold.
def sfpusrc_i : ComplexPattern<v32i32, 1, "selectSFPUSrc">;
def sfpusrc_f : ComplexPattern<v32f32, 1, "selectSFPUSrc">;

// The patterns below also match an operation that is merged into a previous
// value with assign.lv, as that is what the instruction does by itself.

class SFPUOneUse<dag ops, dag frag>
    : PatFrag<ops, frag, [{ return RISCVSFPU::isMergedNearby(N); }]>;

// sfpload also has a chain, so count the uses of its value.
def sfpu_load_oneuse
    : PatFrag<(ops node:$mod, node:$addrmode, node:$addr),
              (int_riscv_tt_sfp_load node:$mod, node:$addrmode, node:$addr),
              [{ return RISCVSFPU::isMergedNearby(N); }]>;
def sfpu_loadi_oneuse
    : SFPUOneUse<(ops node:$mod, node:$imm),
                 (int_riscv_tt_sfp_loadi node:$mod, node:$imm)>;
def sfpu_mov_oneuse : SFPUOneUse<(ops node:$vc, node:$mod),
                                 (int_riscv_tt_sfp_mov node:$vc, node:$mod)>;
def sfpu_loadi_half_oneuse
    : SFPUOneUse<(ops node:$old, node:$mod, node:$imm),
                 (int_riscv_tt_sfp_loadi_half node:$old, node:$mod, node:$imm)>;
// A constant that isn't in one of the registers L8 to L11.
def sfpu_li_oneuse : PatFrag<(ops node:$imm), (riscv_sfpu_li node:$imm), [{
  return RISCVSFPU::isMergedNearby(N) &&
         !RISCVSFPU::getConstantReg(N->getConstantOperandVal(0));
}]>;

foreach vt = [v32i32, v32f32] in {
defvar src = !if(!eq(vt, v32i32), sfpusrc_i, sfpusrc_f);
def : SFPUPat<(vt (riscv_sfpu_li timm:$imm)), (PseudoSFPLI timm:$imm)>;

def : SFPUPat<(vt (int_riscv_tt_sfp_load sfpu_uimm4:$mod, sfpu_uimm3:$addrmode,
                                     sfpu_uimm13:$addr)),
          (PseudoSFPLOAD (vt (IMPLICIT_DEF)), $addr, $mod, $addrmode)>;
def : SFPUPat<(int_riscv_tt_sfp_store (vt (src vt:$vd)), sfpu_uimm4:$mod,
                                  sfpu_uimm3:$addrmode, sfpu_uimm13:$addr),
          (PseudoSFPSTORE $vd, $addr, $mod, $addrmode)>;
def : SFPUPat<(vt (int_riscv_tt_sfp_loadi sfpu_uimm4:$mod, sfpu_uimm16:$imm)),
          (PseudoSFPLOADI (vt (IMPLICIT_DEF)), $imm, $mod)>;
// This writes only half of the register, so the old value isn't a passthru.
def : SFPUPat<(vt (int_riscv_tt_sfp_loadi_half (vt SFPR:$old), sfpu_uimm4:$mod,
                                               sfpu_uimm16:$imm)),
              (PseudoSFPLOADI_HALF $old, $imm, $mod)>;
def : SFPUPat<(vt (int_riscv_tt_sfp_mov (vt (src vt:$vc)), sfpu_uimm4:$mod)),
          (PseudoSFPMOV (vt (IMPLICIT_DEF)), $vc, $mod)>;
def : SFPUPat<(vt (riscv_sfpu_assign_lv (vt SFPR:$old), (vt (src vt:$vc)))),
          (PseudoSFPMOV $old, $vc, 0)>;
let AddedComplexity = 20 in {
def : SFPUPat<(vt (riscv_sfpu_assign_lv (vt SFPR:$old),
                                        (sfpu_li_oneuse timm:$imm))),
              (PseudoSFPLI_MERGE $old, timm:$imm)>;
def : SFPUPat<(vt (riscv_sfpu_assign_lv (vt SFPR:$old),
                                        (sfpu_load_oneuse
                                             sfpu_uimm4:$mod,
                                             sfpu_uimm3:$addrmode,
                                             sfpu_uimm13:$addr))),
              (PseudoSFPLOAD $old, $addr, $mod, $addrmode)>;
def : SFPUPat<(vt (riscv_sfpu_assign_lv (vt SFPR:$old),
                                        (sfpu_loadi_oneuse
                                             sfpu_uimm4:$mod,
                                             sfpu_uimm16:$imm))),
              (PseudoSFPLOADI $old, $imm, $mod)>;
def : SFPUPat<(vt (riscv_sfpu_assign_lv (vt SFPR:$old),
                                        (sfpu_loadi_half_oneuse
                                             (vt SFPR:$old), sfpu_uimm4:$mod,
                                             sfpu_uimm16:$imm))),
              (PseudoSFPLOADI_HALF $old, $imm, $mod)>;
def : SFPUPat<(vt (riscv_sfpu_assign_lv (vt SFPR:$old),
                                        (sfpu_mov_oneuse (vt (src vt:$vc)),
                                                         sfpu_uimm4:$mod))),
              (PseudoSFPMOV $old, $vc, $mod)>;
}
}

def : SFPUPat<(v32i32 (bitconvert (v32f32 SFPR:$v))), (v32i32 SFPR:$v)>;
def : SFPUPat<(v32f32 (bitconvert (v32i32 SFPR:$v))), (v32f32 SFPR:$v)>;

// Two inputs and a separate output.
multiclass SFPUBinPat<ValueType vt, ComplexPattern src, SDPatternOperator op,
                      SFPUPseudo inst, int mod> {
  def _oneuse : SFPUOneUse<(ops node:$a, node:$b), (op node:$a, node:$b)>;
  def : SFPUPat<(vt (op (vt (src vt:$a)), (vt (src vt:$b)))),
            (inst (vt (IMPLICIT_DEF)), $a, $b, mod)>;
  def : SFPUPat<(vt (riscv_sfpu_assign_lv (vt SFPR:$old),
                               (!cast<PatFrag>(NAME # "_oneuse")
                                    (vt (src vt:$a)),
                                    (vt (src vt:$b))))),
            (inst $old, $a, $b, mod)>;
}

// The same with a modifier as the last operand of an intrinsic.
multiclass SFPUBinModPat<ValueType vt, ComplexPattern src, Intrinsic op,
                         SFPUPseudo inst> {
  def _oneuse : SFPUOneUse<(ops node:$a, node:$b, node:$mod),
                           (op node:$a, node:$b, node:$mod)>;
  def : SFPUPat<(vt (op (vt (src vt:$a)), (vt (src vt:$b)),
                    sfpu_uimm4:$mod)),
            (inst (vt (IMPLICIT_DEF)), $a, $b, $mod)>;
  def : SFPUPat<(vt (riscv_sfpu_assign_lv (vt SFPR:$old),
                               (!cast<PatFrag>(NAME # "_oneuse")
                                    (vt (src vt:$a)),
                                    (vt (src vt:$b)), sfpu_uimm4:$mod))),
            (inst $old, $a, $b, $mod)>;
}

defm sfpu_mul : SFPUBinModPat<v32f32, sfpusrc_f, int_riscv_tt_sfp_mul,
                               PseudoSFPMUL>;
defm sfpu_add : SFPUBinModPat<v32f32, sfpusrc_f, int_riscv_tt_sfp_add,
                               PseudoSFPADD>;

def sfpu_mad_oneuse
    : SFPUOneUse<(ops node:$a, node:$b, node:$c, node:$mod),
                 (int_riscv_tt_sfp_mad node:$a, node:$b, node:$c, node:$mod)>;
def : SFPUPat<(v32f32 (int_riscv_tt_sfp_mad (v32f32 (sfpusrc_f v32f32:$a)),
                                        (v32f32 (sfpusrc_f v32f32:$b)),
                                        (v32f32 (sfpusrc_f v32f32:$c)),
                                        sfpu_uimm4:$mod)),
          (PseudoSFPMAD (v32f32 (IMPLICIT_DEF)), $a, $b, $c, $mod)>;
def : SFPUPat<(v32f32 (riscv_sfpu_assign_lv (v32f32 SFPR:$old),
                                 (sfpu_mad_oneuse
                                      (v32f32 (sfpusrc_f v32f32:$a)),
                                      (v32f32 (sfpusrc_f v32f32:$b)),
                                      (v32f32 (sfpusrc_f v32f32:$c)),
                                      sfpu_uimm4:$mod))),
          (PseudoSFPMAD $old, $a, $b, $c, $mod)>;

// Bitwise operations. Modifier 1 is for an output that differs from the inputs.
defm sfpu_and : SFPUBinPat<v32i32, sfpusrc_i, int_riscv_tt_sfp_and,
                           PseudoSFPAND, 1>;
defm sfpu_or : SFPUBinPat<v32i32, sfpusrc_i, int_riscv_tt_sfp_or, PseudoSFPOR,
                          1>;

// Operations that overwrite an input. They can only be merged into that input.
def sfpu_xor_oneuse : SFPUOneUse<(ops node:$a, node:$b),
                                 (int_riscv_tt_sfp_xor node:$a, node:$b)>;
def : SFPUPat<(v32i32 (int_riscv_tt_sfp_xor (v32i32 (sfpusrc_i v32i32:$vc)),
                                           (v32i32 SFPR:$vd))),
          (PseudoSFPXOR $vd, $vc)>;
def : SFPUPat<(v32i32 (riscv_sfpu_assign_lv (v32i32 SFPR:$vd),
                                 (sfpu_xor_oneuse
                                      (v32i32 (sfpusrc_i v32i32:$vc)),
                                      (v32i32 SFPR:$vd)))),
          (PseudoSFPXOR $vd, $vc)>;

// Modifier 4 is an addition that leaves the lane flags unchanged, 6 is the same
// for a subtraction and 5 for an immediate.
def sfpu_iadd_oneuse
    : SFPUOneUse<(ops node:$a, node:$b, node:$mod),
                 (int_riscv_tt_sfp_iadd node:$a, node:$b, node:$mod)>;
def : SFPUPat<(v32i32 (int_riscv_tt_sfp_iadd (v32i32 (sfpusrc_i v32i32:$vc)),
                                         (v32i32 SFPR:$vd), sfpu_uimm4:$mod)),
          (PseudoSFPIADD $vd, $vc, 0, $mod)>;
def : SFPUPat<(v32i32 (riscv_sfpu_assign_lv (v32i32 SFPR:$vd),
                                 (sfpu_iadd_oneuse
                                      (v32i32 (sfpusrc_i v32i32:$vc)),
                                      (v32i32 SFPR:$vd), sfpu_uimm4:$mod))),
          (PseudoSFPIADD $vd, $vc, 0, $mod)>;

def : SFPUPat<(v32i32 (riscv_sfpu_assign_lv (v32i32 SFPR:$vd),
                                 (sfpu_iadd_oneuse
                                      (v32i32 SFPR:$vd),
                                      (v32i32 (sfpusrc_i v32i32:$vc)),
                                      sfpu_iadd_add:$mod))),
          (PseudoSFPIADD $vd, $vc, 0, $mod)>;

def : SFPUPat<(v32i32 (int_riscv_tt_sfp_iadd_i (v32i32 SFPR:$vc), sfpu_simm12:$imm,
                                           sfpu_uimm4:$mod)),
          (PseudoSFPIADD_I (v32i32 (IMPLICIT_DEF)), $vc, $imm, $mod)>;
def sfpu_iadd_i_oneuse
    : SFPUOneUse<(ops node:$vc, node:$imm, node:$mod),
                 (int_riscv_tt_sfp_iadd_i node:$vc, node:$imm, node:$mod)>;
let AddedComplexity = 20 in
def : SFPUPat<(v32i32 (riscv_sfpu_assign_lv (v32i32 SFPR:$old),
                                 (sfpu_iadd_i_oneuse (v32i32 SFPR:$vc),
                                                     sfpu_simm12:$imm,
                                                     sfpu_uimm4:$mod))),
          (PseudoSFPIADD_I $old, $vc, $imm, $mod)>;
