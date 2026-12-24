//===-- RISCVRegisterInfoXTT.td ----------------------------*- tablegen -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Registers of the vector unit (SFPU) of Tenstorrent's Tensix coprocessor. Each
// has 32 lanes of 32 bits.
//
//===----------------------------------------------------------------------===//

// The names are not matched by the generic register parser, because L0 and the
// like are also common label names. See RISCVAsmParser::parseSFPUReg.
foreach Index = 0-15 in
  def LReg#Index : RISCVReg<Index, "L"#Index>;

class SFPURegisterClass<dag regList>
    : RISCVRegisterClass<[v32i32, v32f32], 32, regList> {
  let Size = 1024;
  let DecoderMethod = "DecodeSimpleRegisterClass<RISCV::LReg0, 16>";
}

// L0 to L7 can hold any value.
def SFPR : SFPURegisterClass<(sequence "LReg%u", 0, 7)>;

// For instructions that read or write a certain register without having an
// operand for it. An operand with one of these classes describes that. A value
// which is only used there can live in that register all the time, without
// copies.
foreach Index = 0-7 in
  def SFPR#Index : SFPURegisterClass<(add !cast<Register>("LReg"#Index))>;

// L8 to L15 hold constants: L8 is 0.8373, L9 is 0, L10 is 1.0 and L15 is twice
// the lane number. L11 to L14 can be changed with SFPCONFIG. By convention L11
// is -1.0. They are never allocated, so a virtual register of this class
// behaves like one of SFPR.
def SFPRAny : SFPURegisterClass<(sequence "LReg%u", 0, 15)>;

// The registers that sfpstore can read. If the field for VD is at least 12,
// most instructions are not executed but written to the configuration as a
// template for sfploadmacro, and this is the field for its source.
def SFPRStore : SFPURegisterClass<(sequence "LReg%u", 0, 11)>;

// Which lanes are enabled: the lane flags, whether they are used, and their
// stack. There is no such operand in any instruction. This is only for the
// dependences between instructions, see RISCVInstrInfoXTTSFPU.td.
def SFPCC : RISCVReg<0, "sfpcc">;
