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
// Registers that an instruction uses implicitly are operands of the pseudo-
// instruction with a register class like SFPR0, for L0.
//
// PseudoSFP*_RT is the same instruction with an immediate that is only known at
// run time. The core has to add it to the rest of the instruction and store
// that to the instruction buffer, but this is only visible in the AsmPrinter.
// Until then it is the instruction it will become, with the same operands
// except for:
// - $imm, a GPR with the immediate, already at its place in the instruction
// - $buf, a GPR with the address of the instruction buffer
// - $tmp, a GPR that is overwritten
//
// Which lanes are enabled is modelled as the reserved register SFPCC. Pseudo-
// instructions that change the flags define it. All other SFPU instructions read
// it, but that only matters in functions where something changes the flags. So
// RISCVSFPU::addLaneFlagOperands adds these uses after instruction selection.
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
  let UseNamedOperandTable = 1;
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

// PseudoSFP<x> has the operands of SFP<x> by name. If HasPassthru is set, its
// first input is $passthru.
class SFPUPseudo<dag outs, dag ins>
    : Pseudo<outs, ins, []>, Sched<[WriteSTW]> {
  Pseudo Pseudo = !cast<Pseudo>(NAME); // Used as a key.
  Instruction BaseInstr = !cast<Instruction>(!subst("PseudoSFP", "SFP", NAME));
  bit HasPassthru = 0;
  let Predicates = [HasVendorXTTTensixBH];
  let UseNamedOperandTable = 1;
  let hasSideEffects = 0;
  let mayLoad = 0;
  let mayStore = 0;
}

def SFPUPseudosTable : GenericTable {
  let FilterClass = "SFPUPseudo";
  let CppTypeName = "SFPUPseudoInfo";
  let Fields = ["Pseudo", "BaseInstr", "HasPassthru"];
  let PrimaryKey = ["Pseudo"];
  let PrimaryKeyName = "getSFPUPseudoInfo";
}

class SFPUPseudoMerge<dag inputs>
    : SFPUPseudo<(outs SFPR:$vd), !con((ins SFPR:$passthru), inputs)> {
  let Constraints = "$vd = $passthru";
  let HasPassthru = 1;
}

// An instruction whose immediate can be known only at run time. The operands of
// each are results, first, the immediate and last. If tied isn't empty it is
// the name of the first input, which is the same register as $vd.
multiclass SFPUPseudoImm<Instruction base, dag results, dag first,
                         Operand immty, dag last, string tied = ""> {
  let BaseInstr = base, HasPassthru = !eq(tied, "$passthru") in {
  let Constraints = !if(!empty(tied), "", "$vd = " # tied) in
  def "" : SFPUPseudo<results, !con(first, (ins immty:$imm), last)>;
  let Constraints = "@earlyclobber $tmp"
                    # !if(!empty(tied), "", ", $vd = " # tied),
      Size = 16 in
  def _RT : SFPUPseudo<!con(results, (outs GPR:$tmp)),
                       !con(first, (ins GPR:$imm), last, (ins GPR:$buf))>;
  }
}
multiclass SFPUPseudoImmMerge<Instruction base, dag first, Operand immty,
                              dag last>
    : SFPUPseudoImm<base, (outs SFPR:$vd), !con((ins SFPR:$passthru), first),
                    immty, last, "$passthru">;

// The coprocessor's state isn't described by memory operands, and accesses to
// Dst can also move the counters used by later ones. So keep them in order.
let mayLoad = 1, mayStore = 1 in {
defm PseudoSFPLOAD
    : SFPUPseudoImmMerge<SFPLOAD, (ins), sfpu_uimm13,
                         (ins sfpu_uimm4:$mod, sfpu_uimm3:$addrmode)>;
// Only half of the register is written, so VD is also an input.
defm PseudoSFPLOAD_HALF
    : SFPUPseudoImm<SFPLOAD, (outs SFPR:$vd), (ins SFPR:$vd_in), sfpu_uimm13,
                    (ins sfpu_uimm4:$mod, sfpu_uimm3:$addrmode), "$vd_in">;
defm PseudoSFPSTORE
    : SFPUPseudoImm<SFPSTORE, (outs), (ins SFPRStore:$vd), sfpu_uimm13,
                    (ins sfpu_uimm4:$mod, sfpu_uimm3:$addrmode)>;
} // mayLoad = 1, mayStore = 1

defm PseudoSFPLOADI
    : SFPUPseudoImmMerge<SFPLOADI, (ins), sfpu_uimm16, (ins sfpu_uimm4:$mod)>;
defm PseudoSFPLOADI_HALF
    : SFPUPseudoImm<SFPLOADI, (outs SFPR:$vd), (ins SFPR:$vd_in), sfpu_uimm16,
                    (ins sfpu_uimm4:$mod), "$vd_in">;

def PseudoSFPMAD
    : SFPUPseudoMerge<(ins SFPRAny:$va, SFPRAny:$vb, SFPRAny:$vc,
                           sfpu_uimm4:$mod)>;
def PseudoSFPADD
    : SFPUPseudoMerge<(ins SFPRAny:$vb, SFPRAny:$vc, sfpu_uimm4:$mod)>;
def PseudoSFPMUL
    : SFPUPseudoMerge<(ins SFPRAny:$va, SFPRAny:$vb, sfpu_uimm4:$mod)>;
def PseudoSFPMUL24
    : SFPUPseudoMerge<(ins SFPRAny:$va, SFPRAny:$vb, sfpu_uimm4:$mod)>;

def PseudoSFPAND
    : SFPUPseudoMerge<(ins SFPRAny:$vb, SFPRAny:$vc, sfpu_uimm4:$mod)>;
def PseudoSFPOR
    : SFPUPseudoMerge<(ins SFPRAny:$vb, SFPRAny:$vc, sfpu_uimm4:$mod)>;
def PseudoSFPNOT : SFPUPseudoMerge<(ins SFPRAny:$vc)>;

foreach op = ["MOV", "ABS", "LZ", "EXEXP", "EXMAN", "CAST", "ARECIP"] in
def PseudoSFP # op : SFPUPseudoMerge<(ins SFPRAny:$vc, sfpu_uimm4:$mod)>;
// This also reads L0, although the assembler has no operand for that.
def PseudoSFPARECIP_COND
    : SFPUPseudoMerge<(ins SFPRAny:$vc, SFPR0:$l0, sfpu_uimm4:$mod)> {
  let BaseInstr = SFPARECIP;
}

// Here VD is also an input, so a lane that isn't enabled keeps that input.
let Constraints = "$vd = $vd_in" in {
let isCommutable = 1 in {
// VD = VC +/- VD. Only commutable for additions.
def PseudoSFPIADD
    : SFPUPseudo<(outs SFPR:$vd), (ins SFPR:$vd_in, SFPRAny:$vc,
                                       sfpu_simm12:$imm, sfpu_uimm4:$mod)>;
def PseudoSFPXOR
    : SFPUPseudo<(outs SFPR:$vd), (ins SFPR:$vd_in, SFPRAny:$vc)>;
}
// The same where it matters which input a disabled lane keeps. Other tied
// instructions don't need this, as only those above can swap their inputs.
def PseudoSFPIADD_MERGE
    : SFPUPseudo<(outs SFPR:$vd), (ins SFPR:$vd_in, SFPRAny:$vc,
                                       sfpu_simm12:$imm, sfpu_uimm4:$mod)> {
  let BaseInstr = SFPIADD;
}
def PseudoSFPXOR_MERGE
    : SFPUPseudo<(outs SFPR:$vd), (ins SFPR:$vd_in, SFPRAny:$vc)> {
  let BaseInstr = SFPXOR;
}
foreach op = ["SHFT", "SETEXP", "SETMAN", "SETSGN", "GT", "LE"] in
def PseudoSFP # op
    : SFPUPseudo<(outs SFPR:$vd), (ins SFPR:$vd_in, SFPRAny:$vc,
                                       sfpu_uimm4:$mod)>;
}
// VD = VC and an immediate. The base instructions of most have $vd_in, but
// don't read it with these modifiers.
foreach op = ["IADD", "SHFT", "SETEXP", "SETMAN", "SETSGN"] in
defm PseudoSFP # op # _I
    : SFPUPseudoImmMerge<!cast<Instruction>("SFP" # op), (ins SFPRAny:$vc),
                         !if(!or(!eq(op, "IADD"), !eq(op, "SHFT")), sfpu_simm12,
                             sfpu_uimm12), (ins sfpu_uimm4:$mod)>;
defm PseudoSFPDIVP2
    : SFPUPseudoImmMerge<SFPDIVP2, (ins SFPRAny:$vc), sfpu_simm12,
                         (ins sfpu_uimm4:$mod)>;
// VD = VD and an immediate.
foreach op = ["MULI", "ADDI"] in
defm PseudoSFP # op
    : SFPUPseudoImm<!cast<Instruction>("SFP" # op), (outs SFPR:$vd),
                    (ins SFPR:$vd_in), sfpu_uimm16, (ins sfpu_uimm4:$mod),
                    "$vd_in">;

defm PseudoSFPSTOCHRND
    : SFPUPseudoImmMerge<SFPSTOCHRND, (ins SFPRAny:$vb, SFPRAny:$vc),
                         sfpu_uimm5, (ins sfpu_uimm4:$mod, sfpu_uimm2:$rnd)>;
// These depend on the random number generator or the configuration, and change
// them.
let mayLoad = 1, mayStore = 1 in {
defm PseudoSFPSTOCHRND_RAND
    : SFPUPseudoImmMerge<SFPSTOCHRND, (ins SFPRAny:$vb, SFPRAny:$vc),
                         sfpu_uimm5, (ins sfpu_uimm4:$mod, sfpu_uimm2:$rnd)>;
def PseudoSFPCAST_RAND
    : SFPUPseudoMerge<(ins SFPRAny:$vc, sfpu_uimm4:$mod)> {
  let BaseInstr = SFPCAST;
}
// Here VC is not a register.
def PseudoSFPMOV_CONFIG
    : SFPUPseudoMerge<(ins sfpu_uimm4:$vc, sfpu_uimm4:$mod)> {
  let BaseInstr = SFPMOV;
}
// These also define L12 to L14 if they are the destination.
let hasPostISelHook = 1 in {
def PseudoSFPCONFIG
    : SFPUPseudo<(outs), (ins SFPR0:$l0, sfpu_uimm4:$dest, sfpu_uimm4:$mod)>;
defm PseudoSFPCONFIG_I
    : SFPUPseudoImm<SFPCONFIG, (outs), (ins sfpu_uimm4:$dest), sfpu_uimm16,
                    (ins sfpu_uimm4:$mod)>;
}
} // mayLoad = 1, mayStore = 1

let hasSideEffects = 1, mayLoad = 1, mayStore = 1 in
def PseudoSFPNOP : SFPUPseudo<(outs), (ins)>;

def PseudoSFPLUT
    : SFPUPseudoMerge<(ins SFPR0:$l0, SFPR1:$l1, SFPR2:$l2, SFPR3:$l3,
                           sfpu_uimm4:$mod)>;
def PseudoSFPLUTFP32
    : SFPUPseudoMerge<(ins SFPR0:$l0, SFPR1:$l1, SFPR2:$l2, SFPR4:$l4,
                           SFPR5:$l5, SFPR6:$l6, SFPR3:$l3, sfpu_uimm4:$mod)>;

// Several results. A lane that isn't enabled keeps the input which is tied to
// each result. The configuration changes what sfpswap does.
let mayLoad = 1 in
def PseudoSFPSWAP
    : SFPUPseudo<(outs SFPR:$vd, SFPR:$vc),
                 (ins SFPR:$vd_in, SFPR:$vc_in, sfpu_uimm4:$mod)> {
  let Constraints = "$vd = $vd_in, $vc = $vc_in";
}
def PseudoSFPTRANSP
    : SFPUPseudo<(outs SFPR0:$l0, SFPR1:$l1, SFPR2:$l2, SFPR3:$l3, SFPR4:$l4,
                       SFPR5:$l5, SFPR6:$l6, SFPR7:$l7),
                 (ins SFPR0:$l0_in, SFPR1:$l1_in, SFPR2:$l2_in, SFPR3:$l3_in,
                      SFPR4:$l4_in, SFPR5:$l5_in, SFPR6:$l6_in, SFPR7:$l7_in)> {
  let Constraints = "$l0 = $l0_in, $l1 = $l1_in, $l2 = $l2_in, $l3 = $l3_in, "
                    "$l4 = $l4_in, $l5 = $l5_in, $l6 = $l6_in, $l7 = $l7_in";
}
let BaseInstr = SFPSHFT2 in {
let Constraints =
        "$l0 = $l0_in, $l1 = $l1_in, $l2 = $l2_in, $l3 = $l3_in" in {
def PseudoSFPSHFT2_COPY4
    : SFPUPseudo<(outs SFPR0:$l0, SFPR1:$l1, SFPR2:$l2, SFPR3:$l3),
                 (ins SFPR0:$l0_in, SFPR1:$l1_in, SFPR2:$l2_in, SFPR3:$l3_in,
                      sfpu_uimm4:$mod)>;
def PseudoSFPSHFT2_COPY4_ROR
    : SFPUPseudo<(outs SFPR0:$l0, SFPR1:$l1, SFPR2:$l2, SFPR3:$l3),
                 (ins SFPR0:$l0_in, SFPR1:$l1_in, SFPR2:$l2_in, SFPR3:$l3_in,
                      SFPRAny:$vc, sfpu_uimm4:$mod)>;
}
def PseudoSFPSHFT2_LANES : SFPUPseudoMerge<(ins SFPRAny:$vc, sfpu_uimm4:$mod)>;
}

// These change the lane flags or their stack.
let Defs = [SFPCC], Uses = [SFPCC], hasSideEffects = 1, mayLoad = 1,
    mayStore = 1 in {
def PseudoSFPSETCC : SFPUPseudo<(outs), (ins SFPRAny:$vc, sfpu_uimm4:$mod)>;
def PseudoSFPSETCC_I
    : SFPUPseudo<(outs), (ins sfpu_uimm12:$imm, sfpu_uimm4:$mod)> {
  let BaseInstr = SFPSETCC;
}
def PseudoSFPENCC
    : SFPUPseudo<(outs), (ins sfpu_uimm12:$imm, sfpu_uimm4:$mod)>;
def PseudoSFPCOMPC : SFPUPseudo<(outs), (ins)>;
def PseudoSFPPUSHC : SFPUPseudo<(outs), (ins sfpu_uimm4:$mod)>;
def PseudoSFPPOPC : SFPUPseudo<(outs), (ins sfpu_uimm4:$mod)>;

// These also compute a value. Disabled lanes keep $vd_in or $passthru, and none
// are commutable for that reason.
let BaseInstr = SFPIADD, Constraints = "$vd = $vd_in" in
def PseudoSFPIADD_SETCC
    : SFPUPseudo<(outs SFPR:$vd), (ins SFPR:$vd_in, SFPRAny:$vc,
                                       sfpu_uimm4:$mod)>;
defm PseudoSFPIADD_I_SETCC
    : SFPUPseudoImmMerge<SFPIADD, (ins SFPRAny:$vc), sfpu_simm12,
                         (ins sfpu_uimm4:$mod)>;
foreach op = ["LZ", "EXEXP"] in
def PseudoSFP # op # _SETCC
    : SFPUPseudoMerge<(ins SFPRAny:$vc, sfpu_uimm4:$mod)> {
  let BaseInstr = !cast<Instruction>("SFP" # op);
}
foreach op = ["GT", "LE"] in {
let BaseInstr = !cast<Instruction>("SFP" # op) in {
let Constraints = "$vd = $vd_in" in
def PseudoSFP # op # _SETCC
    : SFPUPseudo<(outs SFPR:$vd), (ins SFPR:$vd_in, SFPRAny:$vc,
                                       sfpu_uimm4:$mod)>;
// VD is only an input. A number above 11 has the effect described for
// SFPRStore.
def PseudoSFP # op # _TEST
    : SFPUPseudo<(outs), (ins SFPRStore:$vd, SFPRAny:$vc, sfpu_uimm4:$mod)>;
}
}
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

// These only tell the register allocator which register a value is in, see
// llvm.riscv.tt.sfp.lreg.*. They stay until the end but aren't printed.
let Predicates = [HasVendorXTTTensixBH], hasSideEffects = 1, mayLoad = 1,
    mayStore = 1, Size = 0, isMeta = 1, hasNoSchedulingInfo = 1 in
foreach Index = 0-7 in {
defvar RC = !cast<RegisterClass>("SFPR" # Index);
def PseudoSFPLREG_GET_L # Index : Pseudo<(outs RC:$vd), (ins), []>;
let Constraints = "$vd = $vd_in" in {
def PseudoSFPLREG_HOLD_L # Index : Pseudo<(outs RC:$vd), (ins RC:$vd_in), []>;
def PseudoSFPLREG_TAKE_L # Index : Pseudo<(outs RC:$vd), (ins RC:$vd_in), []>;
}
def PseudoSFPLREG_KEEP_L # Index : Pseudo<(outs), (ins RC:$vd), []>;
}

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
// purpose, see IntrinsicsRISCVXTTSFPU.td. Those with several results are
// selected in RISCVSFPUISel.cpp.

// All lanes are the constant with these bits. Made from loadi and loadi.half.
def riscv_sfpu_li : RVSDNode<"SFPU_LI", SDTypeProfile<1, 1, [SDTCisVec<0>,
                                                             SDTCisVT<1, i32>]>>;

// (old, new), the new value in enabled lanes and the old one in others.
def riscv_sfpu_assign_lv
    : RVSDNode<"SFPU_ASSIGN_LV", SDTypeProfile<1, 2, [SDTCisVec<0>,
                                                      SDTCisSameAs<0, 1>,
                                                      SDTCisSameAs<0, 2>]>>;

// (value, buffer), an immediate that is only known at run time. The value is at
// its place in the instruction, with all other bits 0. The buffer is the
// address that the instruction has to be stored to.
def riscv_sfpu_rt_imm
    : RVSDNode<"SFPU_RT_IMM", SDTypeProfile<1, 2, [SDTCisVT<0, i32>,
                                                   SDTCisVT<1, i32>,
                                                   SDTCisVT<2, i32>]>>;

// (old, new), where new is an operation that is only done in enabled lanes. They
// keep the operand old, or are undefined if that is. This has to be selected
// together with the operation, so there is no pattern for any other operand.
// - SFPU_CC: The operation has no chain, this has it instead.
// - SFPU_CC_STATE: The operation has the chain.
// See llvm.riscv.tt.sfp.cc.*.
def SDT_SFPUMerge : SDTypeProfile<1, 2, [SDTCisVec<0>, SDTCisSameAs<0, 1>,
                                         SDTCisSameAs<0, 2>]>;
def riscv_sfpu_cc : RVSDNode<"SFPU_CC", SDT_SFPUMerge, [SDNPHasChain]>;
def riscv_sfpu_cc_state : RVSDNode<"SFPU_CC_STATE", SDT_SFPUMerge>;

// The operations under the lane flags, and the same ones for all lanes. If
// HasOld is set, the first one has an additional operand in front.
class SFPUCCIntrinsic<string name, bit hasOld> {
  Intrinsic CC = !cast<Intrinsic>("int_riscv_tt_sfp_cc_" # name);
  Intrinsic AllLanes = !cast<Intrinsic>("int_riscv_tt_sfp_" # name);
  bit HasOld = hasOld;
  // Whether the second one has a chain too.
  bit IsState = !isa<RISCVSFPUState>(AllLanes);
}
def SFPUCCIntrinsicsTable : GenericTable {
  let FilterClass = "SFPUCCIntrinsic";
  let CppTypeName = "SFPUCCIntrinsicInfo";
  let Fields = ["CC", "AllLanes", "HasOld", "IsState"];
  let PrimaryKey = ["CC"];
  let PrimaryKeyName = "getSFPUCCIntrinsicInfo";
}
def lookupSFPUCCIntrinsicByAllLanes : SearchIndex {
  let Table = SFPUCCIntrinsicsTable;
  let Key = ["AllLanes"];
}
foreach name = ["load", "loadi", "splat", "mad", "mul", "add", "muli", "addi",
                "mul24", "iadd", "iadd_i", "and", "or", "xor", "mov", "not",
                "abs", "shft", "shft_i", "gt", "le", "exexp", "exman", "lz",
                "setexp", "setman", "setsgn", "setexp_i", "setman_i",
                "setsgn_i", "divp2", "arecip", "arecip_cond", "lut", "lutfp32",
                "cast", "stochrnd", "stochrnd_descale", "stochrnd_descale_i",
                "cast_rand", "stochrnd_rand", "stochrnd_descale_rand",
                "stochrnd_descale_i_rand", "shft2_lanes", "readconfig"] in
def : SFPUCCIntrinsic<name, 1>;
foreach name = ["load_half", "loadi_half", "swap", "transp", "shft2_copy4",
                "shft2_copy4_ror"] in
def : SFPUCCIntrinsic<name, 0>;

// Any SFPU value. Uses L8 to L11 for the constants they hold.
def sfpusrc_i : ComplexPattern<v32i32, 1, "selectSFPUSrc">;
def sfpusrc_f : ComplexPattern<v32f32, 1, "selectSFPUSrc">;

// An operation that is merged into a previous value with assign.lv, as that is
// what the instruction does by itself.
def sfpu_merge : PatFrag<(ops node:$old, node:$new),
                         (riscv_sfpu_assign_lv node:$old, node:$new), [{
  return RISCVSFPU::isMergedNearby(N->getOperand(1).getNode());
}]>;
// The same for a constant that isn't in one of the registers L8 to L11.
def sfpu_merge_li : PatFrag<(ops node:$old, node:$imm),
                            (riscv_sfpu_assign_lv node:$old,
                                                  (riscv_sfpu_li node:$imm)), [{
  const SDNode *Imm = N->getOperand(1).getNode();
  return RISCVSFPU::isMergedNearby(Imm) &&
         !RISCVSFPU::getConstantReg(Imm->getConstantOperandVal(0));
}]>;

// The node that does op only in enabled lanes.
class SFPUCCNode<dag op> {
  SDNode Node = !if(!isa<RISCVSFPUState>(!getdagop(op)), riscv_sfpu_cc_state,
                    riscv_sfpu_cc);
}

// An instruction with $passthru. args are its other operands.
multiclass SFPUMergePat<ValueType vt, dag op, Instruction inst, dag args> {
  def : SFPUPat<(vt op), !con((inst (vt (IMPLICIT_DEF))), args)>;
  let AddedComplexity = 20 in
  def : SFPUPat<(vt (sfpu_merge (vt SFPR:$old), (vt op))),
                !con((inst $old), args)>;
  // This includes an undefined $old.
  def : SFPUPat<(vt (SFPUCCNode<op>.Node (vt SFPR:$old), (vt op))),
                !con((inst $old), args)>;
}

// An instruction that overwrites an input, called $vd in op. It can only be
// merged into that input. args are all its operands. InstMerge is an
// instruction that keeps $vd in disabled lanes, if inst can also be commuted.
multiclass SFPUTiedPat<ValueType vt, dag op, Instruction inst, dag args,
                       Instruction instMerge = inst> {
  def : SFPUPat<(vt op), !con((inst), args)>;
  def : SFPUPat<(vt (SFPUCCNode<op>.Node (vt undef), (vt op))),
                !con((inst), args)>;
  let AddedComplexity = 20 in {
  def : SFPUPat<(vt (sfpu_merge (vt SFPR:$vd), (vt op))),
                !setdagop(args, instMerge)>;
  def : SFPUPat<(vt (SFPUCCNode<op>.Node (vt SFPR:$vd), (vt op))),
                !setdagop(args, instMerge)>;
  }
}

// An immediate, and which instruction and additional operands it needs. IsRT is
// whether it is only known at run time.
class SFPUImmOp<bit IsRT, SFPUPseudo inst, Operand immty> {
  SFPUPseudo Inst = !if(IsRT, !cast<SFPUPseudo>(inst # "_RT"), inst);
  dag Imm = !if(IsRT, (i32 (riscv_sfpu_rt_imm GPR:$imm, GPR:$buf)),
                (i32 immty:$imm));
  dag Buf = !if(IsRT, (Inst GPR:$buf), (Inst));
}

foreach vt = [v32i32, v32f32] in {
defvar src = !if(!eq(vt, v32i32), sfpusrc_i, sfpusrc_f);
def : SFPUPat<(vt (riscv_sfpu_li timm:$imm)), (PseudoSFPLI timm:$imm)>;
let AddedComplexity = 20 in
def : SFPUPat<(vt (sfpu_merge_li (vt SFPR:$old), timm:$imm)),
              (PseudoSFPLI_MERGE $old, timm:$imm)>;
def : SFPUPat<(vt (riscv_sfpu_cc (vt SFPR:$old), (vt (riscv_sfpu_li timm:$imm)))),
              (PseudoSFPLI_MERGE $old, timm:$imm)>;
let AddedComplexity = 20 in
def : SFPUPat<(vt (riscv_sfpu_cc (vt undef), (vt (riscv_sfpu_li timm:$imm)))),
              (PseudoSFPLI timm:$imm)>;
def : SFPUPat<(vt (riscv_sfpu_assign_lv (vt SFPR:$old), (vt (src vt:$vc)))),
              (PseudoSFPMOV $old, $vc, 0)>;

foreach IsRT = [0, 1] in {
defvar Load = SFPUImmOp<IsRT, PseudoSFPLOAD, sfpu_uimm13>;
defm : SFPUMergePat<vt, (int_riscv_tt_sfp_load sfpu_uimm4:$mod,
                                               sfpu_uimm3:$addrmode, Load.Imm),
                    Load.Inst, !con((Load.Inst $imm, $mod, $addrmode),
                                    Load.Buf)>;
defvar LoadHalf = SFPUImmOp<IsRT, PseudoSFPLOAD_HALF, sfpu_uimm13>;
defm : SFPUTiedPat<vt, (int_riscv_tt_sfp_load_half (vt SFPR:$vd),
                                                   sfpu_uimm4:$mod,
                                                   sfpu_uimm3:$addrmode,
                                                   LoadHalf.Imm),
                   LoadHalf.Inst, !con((LoadHalf.Inst $vd, $imm, $mod,
                                                      $addrmode),
                                       LoadHalf.Buf)>;
defvar Store = SFPUImmOp<IsRT, PseudoSFPSTORE, sfpu_uimm13>;
def : SFPUPat<(int_riscv_tt_sfp_store (vt (src vt:$vd)), sfpu_uimm4:$mod,
                                      sfpu_uimm3:$addrmode, Store.Imm),
              !con((Store.Inst $vd, $imm, $mod, $addrmode), Store.Buf)>;

defvar LoadI = SFPUImmOp<IsRT, PseudoSFPLOADI, sfpu_uimm16>;
defm : SFPUMergePat<vt, (int_riscv_tt_sfp_loadi sfpu_uimm4:$mod, LoadI.Imm),
                    LoadI.Inst, !con((LoadI.Inst $imm, $mod), LoadI.Buf)>;
// This writes only half of the register, so the old value isn't a passthru.
defvar LoadIHalf = SFPUImmOp<IsRT, PseudoSFPLOADI_HALF, sfpu_uimm16>;
defm : SFPUTiedPat<vt, (int_riscv_tt_sfp_loadi_half (vt SFPR:$vd),
                                                    sfpu_uimm4:$mod,
                                                    LoadIHalf.Imm),
                   LoadIHalf.Inst, !con((LoadIHalf.Inst $vd, $imm, $mod),
                                        LoadIHalf.Buf)>;
}

foreach op = ["mov", "abs"] in {
defvar Unary = !cast<SFPUPseudo>("PseudoSFP" # !toupper(op));
defm : SFPUMergePat<vt, (!cast<Intrinsic>("int_riscv_tt_sfp_" # op)
                             (vt (src vt:$vc)), sfpu_uimm4:$mod),
                    Unary, (Unary $vc, $mod)>;
}
defm : SFPUMergePat<vt, (int_riscv_tt_sfp_shft2_lanes (vt (src vt:$vc)),
                                                      sfpu_uimm4:$mod),
                    PseudoSFPSHFT2_LANES, (PseudoSFPSHFT2_LANES $vc, $mod)>;

foreach op = ["gt", "le"] in {
defvar Cmp = !cast<SFPUPseudo>("PseudoSFP" # !toupper(op));
def : SFPUPat<(v32i32 (!cast<Intrinsic>("int_riscv_tt_sfp_" # op)
                           (vt SFPR:$vd), (vt (src vt:$vc)), sfpu_uimm4:$mod)),
              (Cmp $vd, $vc, $mod)>;
// RISCVSFPULaneFlags has removed other values for disabled lanes.
def : SFPUPat<(v32i32 (riscv_sfpu_cc
                  (v32i32 undef),
                  (!cast<Intrinsic>("int_riscv_tt_sfp_" # op)
                       (vt SFPR:$vd), (vt (src vt:$vc)), sfpu_uimm4:$mod))),
              (Cmp $vd, $vc, $mod)>;
defvar CmpSet = !cast<SFPUPseudo>("PseudoSFP" # !toupper(op) # "_SETCC");
def : SFPUPat<(v32i32 (!cast<Intrinsic>("int_riscv_tt_sfp_cc_" # op # "_setcc")
                           (v32i32 undef), (vt SFPR:$vd), (vt (src vt:$vc)),
                           sfpu_uimm4:$mod)),
              (CmpSet $vd, $vc, $mod)>;
defvar CmpTest = !cast<SFPUPseudo>("PseudoSFP" # !toupper(op) # "_TEST");
def : SFPUPat<(!cast<Intrinsic>("int_riscv_tt_sfp_cc_" # op # "_test")
                   (vt (src vt:$vd)), (vt (src vt:$vc)), sfpu_uimm4:$mod),
              (CmpTest $vd, $vc, $mod)>;
}
def : SFPUPat<(int_riscv_tt_sfp_cc_setcc (vt (src vt:$vc)), sfpu_uimm4:$mod),
              (PseudoSFPSETCC $vc, $mod)>;

defm : SFPUMergePat<vt, (int_riscv_tt_sfp_cast (v32i32 (sfpusrc_i v32i32:$vc)),
                                               sfpu_uimm4:$mod),
                    PseudoSFPCAST, (PseudoSFPCAST $vc, $mod)>;
// VB should be L9 where it isn't used.
defm : SFPUMergePat<vt, (int_riscv_tt_sfp_stochrnd
                             (v32f32 (sfpusrc_f v32f32:$vc)), sfpu_uimm4:$mod,
                             sfpu_uimm2:$rnd),
                    PseudoSFPSTOCHRND,
                    (PseudoSFPSTOCHRND (vt LReg9), $vc, 0, $mod, $rnd)>;
defm : SFPUMergePat<vt, (int_riscv_tt_sfp_stochrnd_rand
                             (v32f32 (sfpusrc_f v32f32:$vc)), sfpu_uimm4:$mod,
                             sfpu_uimm2:$rnd),
                    PseudoSFPSTOCHRND_RAND,
                    (PseudoSFPSTOCHRND_RAND (vt LReg9), $vc, 0, $mod, $rnd)>;

defm : SFPUMergePat<vt, (int_riscv_tt_sfp_readconfig sfpu_uimm4:$vc),
                    PseudoSFPMOV_CONFIG, (PseudoSFPMOV_CONFIG $vc, 8)>;
// Only from L8. RISCVCheckSFPU has replaced those of the other registers. This
// copies all lanes, and is replaced by a use of the register where possible.
def : SFPUPat<(vt (int_riscv_tt_sfp_readlreg sfpu_uimm4:$vc)),
              (PseudoSFPMOV_CONFIG (vt (IMPLICIT_DEF)), $vc, 2)>;
def : SFPUPat<(int_riscv_tt_sfp_writeconfig (vt SFPR:$l0), sfpu_uimm4:$dest,
                                            sfpu_uimm4:$mod),
              (PseudoSFPCONFIG $l0, $dest, $mod)>;
}

def : SFPUPat<(v32i32 (bitconvert (v32f32 SFPR:$v))), (v32i32 SFPR:$v)>;
def : SFPUPat<(v32f32 (bitconvert (v32i32 SFPR:$v))), (v32f32 SFPR:$v)>;

def : SFPUPat<(int_riscv_tt_sfp_nop), (PseudoSFPNOP)>;

def : SFPUPat<(int_riscv_tt_sfp_cc_setcc_i sfpu_uimm12:$imm, sfpu_uimm4:$mod),
              (PseudoSFPSETCC_I $imm, $mod)>;
def : SFPUPat<(int_riscv_tt_sfp_cc_encc sfpu_uimm12:$imm, sfpu_uimm4:$mod),
              (PseudoSFPENCC $imm, $mod)>;
def : SFPUPat<(int_riscv_tt_sfp_cc_compc), (PseudoSFPCOMPC)>;
def : SFPUPat<(int_riscv_tt_sfp_cc_pushc sfpu_uimm4:$mod),
              (PseudoSFPPUSHC $mod)>;
def : SFPUPat<(int_riscv_tt_sfp_cc_popc sfpu_uimm4:$mod),
              (PseudoSFPPOPC $mod)>;
def : SFPUPat<(v32i32 (int_riscv_tt_sfp_cc_iadd_setcc
                  (v32i32 undef), (v32i32 (sfpusrc_i v32i32:$vc)),
                  (v32i32 SFPR:$vd), sfpu_uimm4:$mod)),
              (PseudoSFPIADD_SETCC $vd, $vc, $mod)>;
def : SFPUPat<(v32i32 (int_riscv_tt_sfp_cc_lz_setcc
                  (v32i32 SFPR:$old), (v32i32 (sfpusrc_i v32i32:$vc)),
                  sfpu_uimm4:$mod)),
              (PseudoSFPLZ_SETCC $old, $vc, $mod)>;
def : SFPUPat<(v32i32 (int_riscv_tt_sfp_cc_exexp_setcc
                  (v32i32 SFPR:$old), (v32f32 (sfpusrc_f v32f32:$vc)),
                  sfpu_uimm4:$mod)),
              (PseudoSFPEXEXP_SETCC $old, $vc, $mod)>;

defm : SFPUMergePat<v32f32, (int_riscv_tt_sfp_mad
                                 (v32f32 (sfpusrc_f v32f32:$va)),
                                 (v32f32 (sfpusrc_f v32f32:$vb)),
                                 (v32f32 (sfpusrc_f v32f32:$vc)),
                                 sfpu_uimm4:$mod),
                    PseudoSFPMAD, (PseudoSFPMAD $va, $vb, $vc, $mod)>;
defm : SFPUMergePat<v32f32, (int_riscv_tt_sfp_mul
                                 (v32f32 (sfpusrc_f v32f32:$va)),
                                 (v32f32 (sfpusrc_f v32f32:$vb)),
                                 sfpu_uimm4:$mod),
                    PseudoSFPMUL, (PseudoSFPMUL $va, $vb, $mod)>;
defm : SFPUMergePat<v32f32, (int_riscv_tt_sfp_add
                                 (v32f32 (sfpusrc_f v32f32:$vb)),
                                 (v32f32 (sfpusrc_f v32f32:$vc)),
                                 sfpu_uimm4:$mod),
                    PseudoSFPADD, (PseudoSFPADD $vb, $vc, $mod)>;
defm : SFPUMergePat<v32i32, (int_riscv_tt_sfp_mul24
                                 (v32i32 (sfpusrc_i v32i32:$va)),
                                 (v32i32 (sfpusrc_i v32i32:$vb)),
                                 sfpu_uimm4:$mod),
                    PseudoSFPMUL24, (PseudoSFPMUL24 $va, $vb, $mod)>;

// Bitwise operations. Modifier 1 is for an output that differs from the inputs.
foreach op = ["and", "or"] in {
defvar Bitwise = !cast<SFPUPseudo>("PseudoSFP" # !toupper(op));
defm : SFPUMergePat<v32i32, (!cast<Intrinsic>("int_riscv_tt_sfp_" # op)
                                 (v32i32 (sfpusrc_i v32i32:$vb)),
                                 (v32i32 (sfpusrc_i v32i32:$vc))),
                    Bitwise, (Bitwise $vb, $vc, 1)>;
}
defm : SFPUTiedPat<v32i32, (int_riscv_tt_sfp_xor
                                (v32i32 (sfpusrc_i v32i32:$vc)),
                                (v32i32 SFPR:$vd)),
                   PseudoSFPXOR, (PseudoSFPXOR $vd, $vc), PseudoSFPXOR_MERGE>;
defm : SFPUMergePat<v32i32, (int_riscv_tt_sfp_not
                                 (v32i32 (sfpusrc_i v32i32:$vc))),
                    PseudoSFPNOT, (PseudoSFPNOT $vc)>;

defm : SFPUTiedPat<v32i32, (int_riscv_tt_sfp_iadd
                                (v32i32 (sfpusrc_i v32i32:$vc)),
                                (v32i32 SFPR:$vd), sfpu_uimm4:$mod),
                   PseudoSFPIADD, (PseudoSFPIADD $vd, $vc, 0, $mod),
                   PseudoSFPIADD_MERGE>;
// An addition can also be merged into the other operand.
let AddedComplexity = 20 in
foreach merge = [sfpu_merge, riscv_sfpu_cc] in
def : SFPUPat<(v32i32 (merge (v32i32 SFPR:$vd),
                             (int_riscv_tt_sfp_iadd
                                  (v32i32 SFPR:$vd),
                                  (v32i32 (sfpusrc_i v32i32:$vc)),
                                  sfpu_iadd_add:$mod))),
              (PseudoSFPIADD_MERGE $vd, $vc, 0, $mod)>;

defm : SFPUTiedPat<v32i32, (int_riscv_tt_sfp_shft
                                (v32i32 SFPR:$vd),
                                (v32i32 (sfpusrc_i v32i32:$vc)),
                                sfpu_uimm4:$mod),
                   PseudoSFPSHFT, (PseudoSFPSHFT $vd, $vc, $mod)>;

foreach op = ["exexp", "exman"] in {
defvar Field = !cast<SFPUPseudo>("PseudoSFP" # !toupper(op));
defm : SFPUMergePat<v32i32, (!cast<Intrinsic>("int_riscv_tt_sfp_" # op)
                                 (v32f32 (sfpusrc_f v32f32:$vc)),
                                 sfpu_uimm4:$mod),
                    Field, (Field $vc, $mod)>;
}
defm : SFPUMergePat<v32i32, (int_riscv_tt_sfp_lz
                                 (v32i32 (sfpusrc_i v32i32:$vc)),
                                 sfpu_uimm4:$mod),
                    PseudoSFPLZ, (PseudoSFPLZ $vc, $mod)>;

// These overwrite the operand with the field, which isn't the result with its
// other fields. So they are not merged.
foreach op = ["setexp", "setman", "setsgn"] in {
defvar Set = !cast<SFPUPseudo>("PseudoSFP" # !toupper(op));
def : SFPUPat<(v32f32 (!cast<Intrinsic>("int_riscv_tt_sfp_" # op)
                           (v32f32 (sfpusrc_f v32f32:$vc)), (v32i32 SFPR:$vd),
                           sfpu_uimm4:$mod)),
              (Set $vd, $vc, $mod)>;
// RISCVSFPULaneFlags has removed other values for disabled lanes.
def : SFPUPat<(v32f32 (riscv_sfpu_cc
                  (v32f32 undef),
                  (!cast<Intrinsic>("int_riscv_tt_sfp_" # op)
                       (v32f32 (sfpusrc_f v32f32:$vc)), (v32i32 SFPR:$vd),
                       sfpu_uimm4:$mod))),
              (Set $vd, $vc, $mod)>;
}

defm : SFPUMergePat<v32f32, (int_riscv_tt_sfp_arecip
                                 (v32f32 (sfpusrc_f v32f32:$vc)),
                                 sfpu_uimm4:$mod),
                    PseudoSFPARECIP, (PseudoSFPARECIP $vc, $mod)>;
defm : SFPUMergePat<v32f32, (int_riscv_tt_sfp_arecip_cond
                                 (v32f32 (sfpusrc_f v32f32:$vc)),
                                 (v32i32 SFPR:$l0), sfpu_uimm4:$mod),
                    PseudoSFPARECIP_COND, (PseudoSFPARECIP_COND $vc, $l0, $mod)>;

defm : SFPUMergePat<v32f32, (int_riscv_tt_sfp_lut
                                 (v32i32 SFPR:$l0), (v32i32 SFPR:$l1),
                                 (v32i32 SFPR:$l2), (v32f32 SFPR:$l3),
                                 sfpu_uimm4:$mod),
                    PseudoSFPLUT, (PseudoSFPLUT $l0, $l1, $l2, $l3, $mod)>;
defm : SFPUMergePat<v32f32, (int_riscv_tt_sfp_lutfp32
                                 (v32i32 SFPR:$l0), (v32i32 SFPR:$l1),
                                 (v32i32 SFPR:$l2), (v32i32 SFPR:$l4),
                                 (v32i32 SFPR:$l5), (v32i32 SFPR:$l6),
                                 (v32f32 SFPR:$l3), sfpu_uimm4:$mod),
                    PseudoSFPLUTFP32,
                    (PseudoSFPLUTFP32 $l0, $l1, $l2, $l4, $l5, $l6, $l3, $mod)>;

defm : SFPUMergePat<v32f32, (int_riscv_tt_sfp_cast_rand
                                 (v32i32 (sfpusrc_i v32i32:$vc)),
                                 sfpu_uimm4:$mod),
                    PseudoSFPCAST_RAND, (PseudoSFPCAST_RAND $vc, $mod)>;

// The pseudo-instructions for the deterministic and the stochastic modes.
foreach rand = ["", "_rand"] in {
defvar Descale = !cast<SFPUPseudo>("PseudoSFPSTOCHRND" # !toupper(rand));
defm : SFPUMergePat<v32i32, (!cast<Intrinsic>("int_riscv_tt_sfp_stochrnd_descale"
                                              # rand)
                                 (v32i32 (sfpusrc_i v32i32:$vc)),
                                 (v32i32 (sfpusrc_i v32i32:$vb)),
                                 sfpu_uimm4:$mod, sfpu_uimm2:$rnd),
                    Descale, (Descale $vb, $vc, 0, $mod, $rnd)>;
}

foreach IsRT = [0, 1] in {
foreach op = ["iadd", "shft"] in {
defvar Op = SFPUImmOp<IsRT, !cast<SFPUPseudo>("PseudoSFP" # !toupper(op) # "_I"),
                      sfpu_simm12>;
defm : SFPUMergePat<v32i32, (!cast<Intrinsic>("int_riscv_tt_sfp_" # op # "_i")
                                 (v32i32 (sfpusrc_i v32i32:$vc)), Op.Imm,
                                 sfpu_uimm4:$mod),
                    Op.Inst, !con((Op.Inst $vc, $imm, $mod), Op.Buf)>;
}
foreach op = ["setexp", "setman", "setsgn"] in {
defvar Op = SFPUImmOp<IsRT, !cast<SFPUPseudo>("PseudoSFP" # !toupper(op) # "_I"),
                      sfpu_uimm12>;
defm : SFPUMergePat<v32f32, (!cast<Intrinsic>("int_riscv_tt_sfp_" # op # "_i")
                                 (v32f32 (sfpusrc_f v32f32:$vc)), Op.Imm,
                                 sfpu_uimm4:$mod),
                    Op.Inst, !con((Op.Inst $vc, $imm, $mod), Op.Buf)>;
}
defvar IAddI = SFPUImmOp<IsRT, PseudoSFPIADD_I_SETCC, sfpu_simm12>;
def : SFPUPat<(v32i32 (int_riscv_tt_sfp_cc_iadd_i_setcc
                  (v32i32 SFPR:$old), (v32i32 (sfpusrc_i v32i32:$vc)),
                  IAddI.Imm, sfpu_uimm4:$mod)),
              !con((IAddI.Inst $old, $vc, $imm, $mod), IAddI.Buf)>;
defvar DivP2 = SFPUImmOp<IsRT, PseudoSFPDIVP2, sfpu_simm12>;
defm : SFPUMergePat<v32f32, (int_riscv_tt_sfp_divp2
                                 (v32f32 (sfpusrc_f v32f32:$vc)), DivP2.Imm,
                                 sfpu_uimm4:$mod),
                    DivP2.Inst, !con((DivP2.Inst $vc, $imm, $mod), DivP2.Buf)>;
foreach op = ["muli", "addi"] in {
defvar Op = SFPUImmOp<IsRT, !cast<SFPUPseudo>("PseudoSFP" # !toupper(op)),
                      sfpu_uimm16>;
defm : SFPUTiedPat<v32f32, (!cast<Intrinsic>("int_riscv_tt_sfp_" # op)
                                (v32f32 SFPR:$vd), Op.Imm, sfpu_uimm4:$mod),
                   Op.Inst, !con((Op.Inst $vd, $imm, $mod), Op.Buf)>;
}
foreach rand = ["", "_rand"] in {
defvar Op = SFPUImmOp<IsRT, !cast<SFPUPseudo>("PseudoSFPSTOCHRND"
                                              # !toupper(rand)), sfpu_uimm5>;
defm : SFPUMergePat<v32i32, (!cast<Intrinsic>("int_riscv_tt_sfp_stochrnd_"
                                              # "descale_i" # rand)
                                 (v32i32 (sfpusrc_i v32i32:$vc)), Op.Imm,
                                 sfpu_uimm4:$mod, sfpu_uimm2:$rnd),
                    Op.Inst, !con((Op.Inst (v32i32 LReg9), $vc, $imm, $mod,
                                           $rnd), Op.Buf)>;
}
defvar Config = SFPUImmOp<IsRT, PseudoSFPCONFIG_I, sfpu_uimm16>;
def : SFPUPat<(int_riscv_tt_sfp_writeconfig_i Config.Imm, sfpu_uimm4:$dest,
                                              sfpu_uimm4:$mod),
              !con((Config.Inst $dest, $imm, $mod), Config.Buf)>;
}
