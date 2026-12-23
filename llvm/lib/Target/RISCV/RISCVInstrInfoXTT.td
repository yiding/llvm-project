//===-- RISCVInstrInfoXTT.td -------------------------------*- tablegen -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// This file describes the vendor extensions implemented by the "baby" RISC-V
// cores in Tenstorrent's Tensix-based accelerators.
//
//===----------------------------------------------------------------------===//

//===----------------------------------------------------------------------===//
// XTTZbkb: pack and brev8 from Zbkb, which are defined with the rest of Zbkb in
// RISCVInstrInfoZb.td, plus grevi from the Bitmanip 0.94 draft.
//===----------------------------------------------------------------------===//

def tt_tuimm5 : TImmLeaf<XLenVT, [{return isUInt<5>(Imm);}]>;

// brev8 and rev8 are grevi with shift amounts of 7 and 24. The separate decoder
// namespace lets those be tried first, so that they disassemble by name.
let Predicates = [HasVendorXTTZbkb, IsRV32], DecoderNamespace = "XTTZbkb",
    hasSideEffects = 0, mayLoad = 0, mayStore = 0 in
def TT_GREVI : RVInstIShift<0b01101, 0b101, OPC_OP_IMM, (outs GPR:$rd),
                            (ins GPR:$rs1, uimmlog2xlen:$shamt), "grevi",
                            "$rd, $rs1, $shamt">,
               Sched<[WriteBREV8, ReadBREV8]>;

// Without UseGrevi, RISCVTargetLowering expands these.
let Predicates = [HasVendorXTTZbkb, IsRV32, UseGrevi] in {
def : Pat<(i32 (int_riscv_tt_grevi (i32 GPR:$rs1), tt_tuimm5:$shamt)),
          (TT_GREVI GPR:$rs1, tt_tuimm5:$shamt)>;
def : Pat<(i32 (bitreverse (i32 GPR:$rs1))), (TT_GREVI GPR:$rs1, 31)>;
} // Predicates = [HasVendorXTTZbkb, IsRV32, UseGrevi]

//===----------------------------------------------------------------------===//
// XTTTensix<arch>: instructions pushed to the Tensix coprocessor.
//===----------------------------------------------------------------------===//

// .ttinsn pushes one 32-bit Tensix instruction, exactly as if it were stored to
// INSTRN_BUF_BASE. It is encoded as that instruction rotated left by two bits.
// The top two bits of a Tensix instruction are never both set, so this occupies
// the encoding space of the C extension, which these cores do not implement.
//
// This is parsed by RISCVAsmParser::parseDirectiveTTInsn and decoded by
// RISCVDisassembler::getInstructionTTInsn. isCodeGenOnly = 1 hides it from the
// tablegened parser and decoder. llvm.riscv.tt.push is selected to this by
// RISCVTargetLowering::LowerINTRINSIC_VOID.
let Predicates = [HasVendorXTTTensix], isCodeGenOnly = 1, hasSideEffects = 1,
    mayLoad = 0, mayStore = 1 in
def TT_TTINSN : RVInst<(outs), (ins uimm32:$imm), ".ttinsn", "$imm", [],
                       InstFormatOther>, Sched<[WriteSTW]> {
  bits<32> imm;

  let Inst{31-2} = imm{29-0};
  let Inst{1-0} = imm{31-30};
}
