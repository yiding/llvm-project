//===-- RISCVCheckSFPU.cpp - Reject generic operations on SFPU values -----===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// On cores with the vector unit (SFPU) of Tenstorrent's Tensix coprocessor,
// <32 x i32> and <32 x float> only carry SFPU values between intrinsics. An
// operation such as fadd or fcmp would hide what the hardware does: how it
// rounds, treats denormals and NaNs, and which lanes it writes. So a program
// has to say which instruction it wants.
//
// This pass reports an error for everything else, with the location in the
// source. Allowed is only what moves values around: phi, freeze, bitcast
// between the two types, select with one condition for all lanes, and members
// of structures, which are results of intrinsics.
//
// The same types can also come from code that copies ordinary data. Loads which
// are only stored again, and stores of constants, are split into words here.
//
//===----------------------------------------------------------------------===//

#include "RISCV.h"
#include "RISCVSFPU.h"
#include "RISCVTargetMachine.h"
#include "llvm/ADT/SmallSet.h"
#include "llvm/Analysis/ValueTracking.h"
#include "llvm/CodeGen/TargetPassConfig.h"
#include "llvm/IR/DebugInfoMetadata.h"
#include "llvm/IR/DiagnosticInfo.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/InstIterator.h"
#include "llvm/IR/IntrinsicInst.h"
#include "llvm/IR/IntrinsicsRISCV.h"
#include "llvm/InitializePasses.h"
#include "llvm/Pass.h"

using namespace llvm;

#define DEBUG_TYPE "riscv-check-sfpu"
#define PASS_NAME "RISC-V check SFPU values"

namespace {

class RISCVCheckSFPULegacy : public FunctionPass {
public:
  static char ID;

  RISCVCheckSFPULegacy() : FunctionPass(ID) {}

  StringRef getPassName() const override { return PASS_NAME; }

  void getAnalysisUsage(AnalysisUsage &AU) const override {
    AU.setPreservesCFG();
    AU.addRequired<TargetPassConfig>();
  }

  bool runOnFunction(Function &F) override;
};

class SFPUChecker {
  Function &F;
  bool IsOptimized;
  /// Don't report anything.
  bool IsSilent;
  bool Changed = false;
  // One operation in the source can be several here.
  SmallSet<std::pair<const DILocation *, std::string>, 4> Reported;

  void report(const Instruction &I, const Twine &Msg, bool OncePerFunction);
  void replaceByPoison(Instruction &I);
  void checkMemoryAccess(Instruction &I);
  void checkConstants(Instruction &I);
  void check(Instruction &I);

public:
  SFPUChecker(Function &F, bool IsOptimized, bool IsSilent)
      : F(F), IsOptimized(IsOptimized), IsSilent(IsSilent) {}
  bool run();
  bool removeTuples();
  bool hasError() const { return !Reported.empty(); }
};

} // namespace

static bool isSFPU(const Type *Ty) {
  auto *VT = dyn_cast<FixedVectorType>(Ty);
  return VT && VT->getNumElements() == 32 &&
         (VT->getElementType()->isIntegerTy(32) ||
          VT->getElementType()->isFloatTy());
}

/// Whether Ty is a vector of words that is legalized to one or more SFPU
/// values, although it isn't one. Only copies of these are handled here.
static bool isLargeWordVector(const Type *Ty) {
  auto *VT = dyn_cast<FixedVectorType>(Ty);
  return VT && !isSFPU(Ty) && VT->getNumElements() > 16 &&
         (VT->getElementType()->isIntegerTy(32) ||
          VT->getElementType()->isFloatTy());
}

/// Return how an instruction which isn't allowed is called in an error, or an
/// empty string if it is allowed.
static std::string getGenericOperation(const Instruction &I) {
  switch (I.getOpcode()) {
  case Instruction::PHI:
  case Instruction::Freeze:
  case Instruction::InsertValue:
  case Instruction::ExtractValue:
  case Instruction::Ret:
    return "";
  case Instruction::BitCast:
    if (isSFPU(I.getType()) && isSFPU(I.getOperand(0)->getType()))
      return "";
    return "bitcast to or from another type";
  case Instruction::Select:
    if (!cast<SelectInst>(I).getCondition()->getType()->isVectorTy())
      return "";
    return "select with a condition for each lane";
  case Instruction::Call:
  case Instruction::Invoke:
  case Instruction::CallBr: {
    // Those of functions which aren't inlined have their own error.
    const auto *II = dyn_cast<IntrinsicInst>(&I);
    if (!II)
      return "";
    StringRef Name = Intrinsic::getBaseName(II->getIntrinsicID());
    if (Name.starts_with("llvm.riscv.tt.") ||
        II->getIntrinsicID() == Intrinsic::fake_use)
      return "";
    return Name.str();
  }
  default:
    return I.getOpcodeName();
  }
}

void SFPUChecker::report(const Instruction &I, const Twine &Msg,
                         bool OncePerFunction = false) {
  const DILocation *Loc = OncePerFunction ? nullptr : I.getDebugLoc().get();
  if (Reported.insert({Loc, Msg.str()}).second && !IsSilent)
    F.getContext().diagnose(DiagnosticInfoUnsupported(
        F, Msg + RISCVSFPU::getInlinedAt(I.getDebugLoc()), I.getDebugLoc()));
}

void SFPUChecker::replaceByPoison(Instruction &I) {
  I.replaceAllUsesWith(PoisonValue::get(I.getType()));
  I.eraseFromParent();
  Changed = true;
}

/// Call Fn for each word of the memory that I accesses, with its number,
/// address and alignment.
template <typename Fn> static void forEachWord(Instruction &I, Fn Access) {
  IRBuilder<> B(&I);
  auto *VT = cast<FixedVectorType>(getLoadStoreType(&I));
  for (unsigned Idx = 0, E = VT->getNumElements(); Idx != E; ++Idx)
    Access(B, Idx,
           B.CreateConstInBoundsGEP1_32(
               B.getInt8Ty(), getLoadStorePointerOperand(&I), Idx * 4),
           commonAlignment(getLoadStoreAlignment(&I), Idx * 4));
}

/// Whether the memory at Ptr is there to pass a value to a function or to
/// return it. Frontends do that with vectors that are larger than what they
/// know of the CPU.
static bool isForCall(const Value *Ptr) {
  const Value *Object = getUnderlyingObject(Ptr);
  if (const auto *Arg = dyn_cast<Argument>(Object))
    return Arg->hasStructRetAttr() || Arg->getParent()->hasLocalLinkage();
  return isa<AllocaInst>(Object) && any_of(Object->uses(), [](const Use &U) {
           const auto *CB = dyn_cast<CallBase>(U.getUser());
           return CB && !isa<IntrinsicInst>(CB) && CB->isArgOperand(&U);
         });
}

void SFPUChecker::checkMemoryAccess(Instruction &I) {
  if (auto *Store = dyn_cast<StoreInst>(&I)) {
    auto *C = dyn_cast<Constant>(Store->getValueOperand());
    if (C && Store->isSimple() && C->getAggregateElement(0u)) {
      forEachWord(I, [&](IRBuilder<> &B, unsigned Idx, Value *Ptr, Align A) {
        B.CreateAlignedStore(C->getAggregateElement(Idx), Ptr, A);
      });
      I.eraseFromParent();
      Changed = true;
      return;
    }
  }

  if (auto *Load = dyn_cast<LoadInst>(&I)) {
    auto IsCopy = [&](const User *U) {
      auto *Store = dyn_cast<StoreInst>(U);
      return Store && Store->isSimple() && Store->getValueOperand() == Load;
    };
    if (Load->isSimple() && all_of(Load->users(), IsCopy)) {
      Type *WordTy = I.getType()->getScalarType();
      SmallVector<Value *, 32> Words;
      if (!Load->use_empty())
        forEachWord(I, [&](IRBuilder<> &B, unsigned Idx, Value *Ptr, Align A) {
          Words.push_back(B.CreateAlignedLoad(WordTy, Ptr, A));
        });
      for (User *U : make_early_inc_range(Load->users())) {
        auto *Store = cast<StoreInst>(U);
        forEachWord(*Store,
                    [&](IRBuilder<> &B, unsigned Idx, Value *Ptr, Align A) {
                      B.CreateAlignedStore(Words[Idx], Ptr, A);
                    });
        Store->eraseFromParent();
      }
      I.eraseFromParent();
      Changed = true;
      return;
    }
  }

  if (!isSFPU(getLoadStoreType(&I)))
    return;

  // Clang and rustc keep all variables on the stack first.
  const Value *Ptr = getLoadStorePointerOperand(&I);
  if (!IsOptimized && isa<AllocaInst>(getUnderlyingObject(Ptr)))
    report(I, RISCVSFPU::getNeedsOptimizationMessage(),
           /*OncePerFunction=*/true);
  else if (isForCall(Ptr))
    report(I, "SFPU values can't be passed to or returned from a function that "
              "is not inlined");
  else
    report(I, "SFPU values can't be loaded from or stored to memory, and must "
              "stay in registers");
  replaceByPoison(I);
}

void SFPUChecker::checkConstants(Instruction &I) {
  for (Use &U : I.operands()) {
    if (!isSFPU(U->getType()) || !isa<Constant>(U) || isa<UndefValue>(U))
      continue;
    report(I, "a constant is not supported as an SFPU value, which has to be "
              "made by an SFPU function that loads it");
    U.set(PoisonValue::get(U->getType()));
    Changed = true;
  }
}

void SFPUChecker::check(Instruction &I) {
  if (isa<LoadInst, StoreInst>(I)) {
    Type *Ty = getLoadStoreType(&I);
    if (isSFPU(Ty) || isLargeWordVector(Ty))
      checkMemoryAccess(I);
    return;
  }

  if (!isSFPU(I.getType()) &&
      none_of(I.operands(), [](const Use &U) { return isSFPU(U->getType()); }))
    return;

  std::string Operation = getGenericOperation(I);
  if (Operation.empty()) {
    checkConstants(I);
    return;
  }
  report(I, RISCVSFPU::getUnsupportedMessage(Operation));
  replaceByPoison(I);
}

bool SFPUChecker::run() {
  // This can also remove later stores of a value that is loaded.
  SmallVector<WeakTrackingVH> Insts;
  for (Instruction &I : instructions(F))
    Insts.push_back(&I);
  for (WeakTrackingVH &V : Insts)
    if (auto *I = dyn_cast_or_null<Instruction>(V))
      check(*I);
  return Changed;
}

/// Remove the intrinsics that pack several values. The builtins that take these
/// apart are gone already, so anything else that uses them is an error.
bool SFPUChecker::removeTuples() {
  bool Changed = false;
  for (Instruction &I : make_early_inc_range(instructions(F))) {
    const auto *II = dyn_cast<IntrinsicInst>(&I);
    if (!II || II->getIntrinsicID() != Intrinsic::riscv_tt_sfp_tuple)
      continue;
    if (!I.use_empty())
      report(I,
             IsOptimized ? "the results of an SFPU operation can only be used "
                           "by the builtins that select one of them"
                         : RISCVSFPU::getNeedsOptimizationMessage(),
             /*OncePerFunction=*/!IsOptimized);
    I.replaceAllUsesWith(PoisonValue::get(I.getType()));
    I.eraseFromParent();
    Changed = true;
  }
  return Changed;
}

/// Remove the SFPU intrinsics in a function for a CPU that doesn't have them,
/// and report the first one.
static bool rejectSFPU(Function &F) {
  bool Changed = false;
  for (Instruction &I : make_early_inc_range(instructions(F))) {
    const auto *II = dyn_cast<IntrinsicInst>(&I);
    if (!II || !Intrinsic::getBaseName(II->getIntrinsicID())
                    .starts_with("llvm.riscv.tt.sfp."))
      continue;
    if (!Changed)
      F.getContext().diagnose(DiagnosticInfoUnsupported(
          F,
          "the SFPU functions (llvm.riscv.tt.sfp.*) need a CPU with an SFPU, "
          "like tt-bh-tensix" +
              RISCVSFPU::getInlinedAt(I.getDebugLoc()),
          I.getDebugLoc()));
    I.replaceAllUsesWith(PoisonValue::get(I.getType()));
    I.eraseFromParent();
    Changed = true;
  }
  return Changed;
}

static bool checkSFPU(Function &F, const RISCVTargetMachine &TM) {
  if (!TM.getSubtarget<RISCVSubtarget>(F).hasVendorXTTTensixBH())
    return rejectSFPU(F);
  bool IsOptimized =
      TM.getOptLevel() != CodeGenOptLevel::None && !F.hasOptNone();
  // Without optimization, a program that can't be compiled because of that
  // would also have errors about loops and variables that optimization removes.
  bool HasError = false;
  bool Changed = RISCVSFPU::lowerBuiltins(F, IsOptimized, HasError);
  SFPUChecker Checker(F, IsOptimized, /*IsSilent=*/!IsOptimized && HasError);
  Changed |= Checker.run();
  Changed |= Checker.removeTuples();
  const uint32_t InstrBufAddress =
      TM.getSubtarget<RISCVSubtarget>(F).getTensixInstrBufAddress();
  HasError = !IsOptimized && (HasError || Checker.hasError());
  Changed |= RISCVSFPU::moveOutOfRecordings(F, InstrBufAddress);
  if (IsOptimized)
    Changed |= RISCVSFPU::sinkAllLanesOps(F, InstrBufAddress);
  Changed |= RISCVSFPU::lowerMasks(F, InstrBufAddress, IsOptimized, HasError);
  Changed |=
      RISCVSFPU::lowerLaneFlags(F, InstrBufAddress, IsOptimized, HasError);
  return RISCVSFPU::lowerNamedRegisters(F, InstrBufAddress) || Changed;
}

bool RISCVCheckSFPULegacy::runOnFunction(Function &F) {
  // Not subject to skipFunction: this is needed for correct diagnostics.
  return checkSFPU(F,
                   getAnalysis<TargetPassConfig>().getTM<RISCVTargetMachine>());
}

PreservedAnalyses RISCVCheckSFPUPass::run(Function &F,
                                          FunctionAnalysisManager &) {
  return checkSFPU(F, *TM) ? PreservedAnalyses::allInSet<CFGAnalyses>()
                           : PreservedAnalyses::all();
}

char RISCVCheckSFPULegacy::ID = 0;

INITIALIZE_PASS_BEGIN(RISCVCheckSFPULegacy, DEBUG_TYPE, PASS_NAME, false, false)
INITIALIZE_PASS_DEPENDENCY(TargetPassConfig)
INITIALIZE_PASS_END(RISCVCheckSFPULegacy, DEBUG_TYPE, PASS_NAME, false, false)

FunctionPass *llvm::createRISCVCheckSFPULegacyPass() {
  return new RISCVCheckSFPULegacy();
}
