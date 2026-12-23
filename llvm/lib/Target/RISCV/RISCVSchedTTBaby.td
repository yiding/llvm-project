//==- RISCVSchedTTBaby.td - Tenstorrent Baby RISC-V Scheduling -*- tablegen -*-=//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

// The "baby" RISC-V cores in Tenstorrent's Tensix-based accelerators:
// https://github.com/tenstorrent/tt-isa-documentation/tree/main/TensixTile/BabyRISCV
//
// All generations are small single-issue in-order cores that share the
// structure below, and differ in latencies and in which extensions they have.
// Each generation has its own SchedMachineModel and instantiates TTBabySched
// with its parameters.

class TTBabySchedModel : SchedMachineModel {
  let MicroOpBufferSize = 0;
  let IssueWidth = 1;
  let CompleteModel = 0;
  let UnsupportedFeatures = [HasStdExtZbkc, HasStdExtZbkx, HasStdExtZknd,
                             HasStdExtZkne, HasStdExtZknh, HasStdExtZksed,
                             HasStdExtZksh, HasStdExtZkr, HasVInstructions];
}

// Every instruction passes through EX1 in order and most leave it after one
// cycle. Dividers are iterative and block EX1 until they finish.
//
// LoadLat is for the core-local data RAM and L0 data cache hits. The address
// space also covers L1 and various device registers which take longer, but the
// compiler can't tell these apart.
multiclass TTBabySched<int LoadLat, int MulLat, int DivLat, int AtomicLat> {
let BufferSize = 0 in {
def EX1 : ProcResource<1>;
def LSU : ProcResource<1>;
}

defvar ALU = !cast<ProcResource>(NAME # "EX1");
defvar Mem = !cast<ProcResource>(NAME # "LSU");

// Branching
def : WriteRes<WriteJmp, [ALU]>;
def : WriteRes<WriteJal, [ALU]>;
def : WriteRes<WriteJalr, [ALU]>;

// Integer arithmetic and logic
def : WriteRes<WriteIALU, [ALU]>;
def : WriteRes<WriteIALU32, [ALU]>;
def : WriteRes<WriteShiftImm, [ALU]>;
def : WriteRes<WriteShiftImm32, [ALU]>;
def : WriteRes<WriteShiftReg, [ALU]>;
def : WriteRes<WriteShiftReg32, [ALU]>;

// Instructions are allowed to finish out of order, and their results are
// forwarded before they retire.
let RetireOOO = true in {

// Integer multiplication
let Latency = MulLat in {
def : WriteRes<WriteIMul, [ALU]>;
def : WriteRes<WriteIMul32, [ALU]>;
}

// Integer division and remainder
let Latency = DivLat, ReleaseAtCycles = [DivLat] in {
def : WriteRes<WriteIDiv, [ALU]>;
def : WriteRes<WriteIDiv32, [ALU]>;
def : WriteRes<WriteIRem, [ALU]>;
def : WriteRes<WriteIRem32, [ALU]>;
}

// Memory
let Latency = LoadLat in {
def : WriteRes<WriteLDB, [ALU, Mem]>;
def : WriteRes<WriteLDH, [ALU, Mem]>;
def : WriteRes<WriteLDW, [ALU, Mem]>;
def : WriteRes<WriteLDD, [ALU, Mem]>;
}
let Latency = AtomicLat in {
def : WriteRes<WriteAtomicW, [ALU, Mem]>;
def : WriteRes<WriteAtomicD, [ALU, Mem]>;
}
} // RetireOOO = true

def : WriteRes<WriteSTB, [ALU, Mem]>;
def : WriteRes<WriteSTH, [ALU, Mem]>;
def : WriteRes<WriteSTW, [ALU, Mem]>;
def : WriteRes<WriteSTD, [ALU, Mem]>;

// Bit manipulation
def : WriteRes<WriteSHXADD, [ALU]>;
def : WriteRes<WriteSHXADD32, [ALU]>;
def : WriteRes<WriteRotateImm, [ALU]>;
def : WriteRes<WriteRotateImm32, [ALU]>;
def : WriteRes<WriteRotateReg, [ALU]>;
def : WriteRes<WriteRotateReg32, [ALU]>;
def : WriteRes<WriteCLZ, [ALU]>;
def : WriteRes<WriteCLZ32, [ALU]>;
def : WriteRes<WriteCTZ, [ALU]>;
def : WriteRes<WriteCTZ32, [ALU]>;
def : WriteRes<WriteCPOP, [ALU]>;
def : WriteRes<WriteCPOP32, [ALU]>;
def : WriteRes<WriteREV8, [ALU]>;
def : WriteRes<WriteORCB, [ALU]>;
def : WriteRes<WriteIMinMax, [ALU]>;
def : WriteRes<WriteBREV8, [ALU]>;
def : WriteRes<WritePACK, [ALU]>;
def : WriteRes<WritePACK32, [ALU]>;

// Others
def : WriteRes<WriteCSR, [ALU]>;
def : WriteRes<WriteNop, [ALU]>;

def : InstRW<[WriteIALU], (instrs COPY)>;

// To the core, an SFPU instruction is a store. But the coprocessor needs two
// cycles for those that use its multiplier, and an instruction that reads the
// result has to wait for it or, if the hardware can't do that, for an sfpnop.
def LateSFPU : SchedWriteRes<[ALU, Mem]> {
  let Latency = 2;
}
def : InstRW<[!cast<SchedWriteRes>(NAME # "LateSFPU")],
             (instregex "^PseudoSFP(MAD|MUL|ADD|MULI|ADDI|LUT|LUTFP32|MUL24)(_RT)?$")>;

//===----------------------------------------------------------------------===//
// Bypasses (none)
foreach Read = [ReadJmp, ReadJalr, ReadCSR, ReadStoreData, ReadMemBase,
                ReadIALU, ReadIALU32, ReadShiftImm, ReadShiftImm32,
                ReadShiftReg, ReadShiftReg32, ReadIDiv, ReadIDiv32, ReadIRem,
                ReadIRem32, ReadIMul, ReadIMul32, ReadAtomicWA, ReadAtomicWD,
                ReadAtomicDA, ReadAtomicDD, ReadSHXADD, ReadSHXADD32,
                ReadRotateImm, ReadRotateImm32, ReadRotateReg, ReadRotateReg32,
                ReadCLZ, ReadCLZ32, ReadCTZ, ReadCTZ32, ReadCPOP, ReadCPOP32,
                ReadREV8, ReadORCB, ReadIMinMax, ReadBREV8, ReadPACK,
                ReadPACK32] in
def : ReadAdvance<Read, 0>;

//===----------------------------------------------------------------------===//
// Unsupported extensions
let Unsupported = true in {
def : WriteRes<WriteAtomicLDW, []>;
def : WriteRes<WriteAtomicLDD, []>;
def : WriteRes<WriteAtomicSTW, []>;
def : WriteRes<WriteAtomicSTD, []>;
def : WriteRes<WriteZIP, []>;

def : ReadAdvance<ReadAtomicLDW, 0>;
def : ReadAdvance<ReadAtomicLDD, 0>;
def : ReadAdvance<ReadAtomicSTW, 0>;
def : ReadAdvance<ReadAtomicSTD, 0>;
def : ReadAdvance<ReadZIP, 0>;
}
defm : UnsupportedSchedF;
defm : UnsupportedSchedSFB;
defm : UnsupportedSchedV;
defm : UnsupportedSchedZabha;
defm : UnsupportedSchedZbc;
defm : UnsupportedSchedZbs;
defm : UnsupportedSchedZbkx;
defm : UnsupportedSchedZfa;
defm : UnsupportedSchedZvk;
defm : UnsupportedSchedXsf;
}

//===----------------------------------------------------------------------===//
// Blackhole
//===----------------------------------------------------------------------===//

def TTBlackholeModel : TTBabySchedModel {
  let LoadLatency = 2;
  let MispredictPenalty = 4;
}

// Division takes between 6 and 33 cycles depending on the magnitude of the
// dividend, or 2 if the divisor is 0 or 1. Use a value in the middle.
let SchedModel = TTBlackholeModel in
defm TTBlackhole : TTBabySched<LoadLat=2, MulLat=2, DivLat=20, AtomicLat=12>;
