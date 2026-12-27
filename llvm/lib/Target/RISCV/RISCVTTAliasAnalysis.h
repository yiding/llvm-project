//===- RISCVTTAliasAnalysis.h - Registers and variables on tt-bh -*- C++ -*-==//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// An alias analysis for the baby RISC-V cores of Tenstorrent Blackhole: an
// access to a hardware register doesn't touch the variables of the program. See
// RISCVTTAliasAnalysis.cpp for the reasons and the limits.
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_RISCV_RISCVTTALIASANALYSIS_H
#define LLVM_LIB_TARGET_RISCV_RISCVTTALIASANALYSIS_H

#include "llvm/Analysis/AliasAnalysis.h"

namespace llvm {

class RISCVTargetMachine;

class RISCVTTAAResult : public AAResultBase {
  const Function &F;
  /// Whether F is compiled for one of the cores with this memory map.
  bool HasTTMemoryMap;

public:
  RISCVTTAAResult(const Function &F, bool HasTTMemoryMap)
      : F(F), HasTTMemoryMap(HasTTMemoryMap) {}

  /// The result has no state which depends on the instructions of the function.
  bool invalidate(Function &, const PreservedAnalyses &,
                  FunctionAnalysisManager::Invalidator &) {
    return false;
  }

  AliasResult alias(const MemoryLocation &LocA, const MemoryLocation &LocB,
                    AAQueryInfo &AAQI, const Instruction *CtxI);
};

class RISCVTTAA : public AnalysisInfoMixin<RISCVTTAA> {
  friend AnalysisInfoMixin<RISCVTTAA>;
  static AnalysisKey Key;

  const RISCVTargetMachine *TM;

public:
  using Result = RISCVTTAAResult;

  explicit RISCVTTAA(const RISCVTargetMachine *TM) : TM(TM) {}

  RISCVTTAAResult run(Function &F, FunctionAnalysisManager &AM);
};

} // namespace llvm

#endif // LLVM_LIB_TARGET_RISCV_RISCVTTALIASANALYSIS_H
