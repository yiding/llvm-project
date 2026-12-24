//===-- RISCVExternalIntrinsics.cpp - Map external names to intrinsics ----===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// This pass turns calls of external functions with reserved names into calls of
// RISC-V intrinsics. Compilers for other languages bring their own LLVM, which
// may not know an intrinsic and then rejects its name, but they can all declare
// an ordinary external function.
//
// The function's name is two underscores and the full name of the intrinsic:
// "__llvm.riscv.tt.grevi" or, for languages where a name must be an identifier,
// "__llvm_riscv_tt_grevi". A name without dots has all its underscores replaced
// by dots. Overloaded intrinsics need the usual type suffixes.
//
// Parameters and results have the types of the intrinsic, or are passed the way
// that C ABIs pass vectors: a pointer to the argument, a pointer to memory for
// the result as an extra first parameter, or another type of the same size.
//
// The pass runs at the start of the optimization pipelines, so that inlining
// and all later passes see the intrinsic. An argument that has to be a constant
// may only become one by inlining. Such calls are left alone at first. The pass
// runs again after inlining, and finally before code generation, where whatever
// cannot be mapped is an error.
//
//===----------------------------------------------------------------------===//

#include "RISCV.h"
#include "llvm/ADT/SetVector.h"
#include "llvm/ADT/Statistic.h"
#include "llvm/ADT/StringExtras.h"
#include "llvm/IR/ConstantRange.h"
#include "llvm/IR/DiagnosticInfo.h"
#include "llvm/IR/Dominators.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/Intrinsics.h"
#include "llvm/IR/Module.h"
#include "llvm/Pass.h"
#include "llvm/Support/raw_ostream.h"
#include "llvm/Transforms/Utils/Local.h"
#include "llvm/Transforms/Utils/PromoteMemToReg.h"

using namespace llvm;

#define DEBUG_TYPE "riscv-external-intrinsics"
#define PASS_NAME "RISC-V map external names to intrinsics"

STATISTIC(NumMapped, "Number of external calls mapped to intrinsics");

namespace {

/// How a parameter or the result is passed.
///  Elements: with other structures and arrays around the same values.
enum class PassedAs { Same, Bitcast, Elements, Memory };

/// An external function and the intrinsic it stands for.
struct Mapping {
  Intrinsic::ID ID = Intrinsic::not_intrinsic;
  SmallVector<Type *, 4> OverloadTys;
  FunctionType *FT = nullptr;
  PassedAs Result = PassedAs::Same;
  SmallVector<PassedAs, 8> Params;

  /// With the result in memory, the external function has an extra parameter.
  unsigned firstParam() const { return Result == PassedAs::Memory; }
};

class ExternalIntrinsics {
  Module &M;
  bool Final;
  SetVector<AllocaInst *> Allocas;

  Error parseOverloadTypes(StringRef Suffix, Mapping &Map) const;
  Expected<Mapping> getMapping(const Function &F, StringRef Name) const;
  Error checkCall(const CallBase &CB, const Function &F,
                  const Mapping &Map) const;
  void mapCall(CallBase &CB, const Mapping &Map);
  bool runOnFunction(Function &F, const std::string &Name);

public:
  ExternalIntrinsics(Module &M, bool Final) : M(M), Final(Final) {}
  bool run();
};

class RISCVExternalIntrinsicsLegacy : public ModulePass {
public:
  static char ID;

  RISCVExternalIntrinsicsLegacy() : ModulePass(ID) {}

  StringRef getPassName() const override { return PASS_NAME; }

  // Not subject to skipModule: code generation cannot do without it.
  bool runOnModule(Module &M) override {
    return ExternalIntrinsics(M, /*Final=*/true).run();
  }
};

} // namespace

template <typename... Ts> static Error makeError(const Ts &...Args) {
  std::string Message;
  raw_string_ostream OS(Message);
  (OS << ... << Args);
  return createStringError(Message);
}

/// The name of the intrinsic that \p F stands for, or "" if there is none.
static std::string getIntrinsicName(const Function &F) {
  if (!F.isDeclaration())
    return "";
  StringRef Name = F.getName();
  // An assembler name set in C may have this prefix.
  Name.consume_front("\1");
  if (!Name.consume_front("__") ||
      !(Name.starts_with("llvm.riscv.") || Name.starts_with("llvm_riscv_")))
    return "";
  std::string Result = Name.str();
  if (!Name.contains('.'))
    replace(Result, '_', '.');
  return Result;
}

/// Parse a type as it is written in the names of intrinsics. Only the types
/// that overloaded RISC-V intrinsics use for operands are supported.
static Type *parseMangledType(StringRef &S, LLVMContext &Ctx) {
  bool Scalable = S.consume_front("nxv");
  if (Scalable || S.consume_front("v")) {
    unsigned NumElts;
    if (S.consumeInteger(10, NumElts) || !NumElts)
      return nullptr;
    Type *EltTy = parseMangledType(S, Ctx);
    if (!EltTy || !VectorType::isValidElementType(EltTy))
      return nullptr;
    return VectorType::get(EltTy, NumElts, Scalable);
  }
  if (S.consume_front("bf16"))
    return Type::getBFloatTy(Ctx);
  if (S.consume_front("f16"))
    return Type::getHalfTy(Ctx);
  if (S.consume_front("f32"))
    return Type::getFloatTy(Ctx);
  if (S.consume_front("f64"))
    return Type::getDoubleTy(Ctx);
  unsigned N;
  if (S.consume_front("p"))
    return S.consumeInteger(10, N) || N >= (1u << 24)
               ? nullptr
               : PointerType::get(Ctx, N);
  if (S.consume_front("i"))
    return S.consumeInteger(10, N) || N < IntegerType::MIN_INT_BITS ||
                   N > IntegerType::MAX_INT_BITS
               ? nullptr
               : IntegerType::get(Ctx, N);
  return nullptr;
}

/// Get the overload types from the suffix of an intrinsic's name. The types in
/// the external function's signature are no help if they are passed in memory.
Error ExternalIntrinsics::parseOverloadTypes(StringRef Suffix,
                                             Mapping &Map) const {
  using Intrinsic::IITDescriptor;

  while (!Suffix.empty()) {
    StringRef Rest = Suffix;
    Type *Ty = nullptr;
    if (Rest.consume_front("."))
      Ty = parseMangledType(Rest, M.getContext());
    if (!Ty || !(Rest.empty() || Rest.starts_with(".")))
      return makeError("unknown type at '", Suffix, "' in the name");
    Map.OverloadTys.push_back(Ty);
    Suffix = Rest;
  }

  // Check what Intrinsic::getType requires of the types.
  SmallVector<IITDescriptor, 8> Table;
  Intrinsic::getIntrinsicInfoTableEntries(Map.ID, Table);
  unsigned NumTys = 0;
  for (const IITDescriptor &D : Table) {
    switch (D.Kind) {
    default:
      continue;
    case IITDescriptor::Overloaded:
    case IITDescriptor::AnySameVecWidth:
    case IITDescriptor::Match:
    case IITDescriptor::SameVecWidth:
      break;
    case IITDescriptor::VecElement:
    case IITDescriptor::VecOfBitcastsToInt: {
      unsigned I = D.getOverloadIndex();
      if (I < Map.OverloadTys.size()) {
        auto *VTy = dyn_cast<VectorType>(Map.OverloadTys[I]);
        if (!VTy || VTy->getElementType()->isPointerTy())
          return makeError("overload type ", *Map.OverloadTys[I],
                           " must be a vector of integers or floating-point "
                           "values");
      }
      break;
    }
    case IITDescriptor::Extend:
    case IITDescriptor::Trunc:
    case IITDescriptor::OneNthEltsVec:
    case IITDescriptor::Subdivide2:
    case IITDescriptor::Subdivide4:
      return makeError("this overloaded intrinsic is not supported");
    }
    NumTys = std::max(NumTys, D.getOverloadIndex() + 1);
  }
  if (Map.OverloadTys.size() != NumTys)
    return makeError("the name needs ", NumTys, " type suffix",
                     NumTys == 1 ? "" : "es", ", but has ",
                     Map.OverloadTys.size());
  return Error::success();
}

/// Get the indices and types of all values in the structures and arrays that
/// \p Ty consists of. Return false if there are too many.
using Element = std::pair<SmallVector<unsigned, 2>, Type *>;
static bool getElements(Type *Ty, SmallVectorImpl<Element> &Elements,
                        SmallVector<unsigned, 2> Indices = {}) {
  if (!isa<StructType, ArrayType>(Ty)) {
    Elements.push_back({Indices, Ty});
    return Elements.size() <= 16;
  }
  const uint64_t Num = isa<StructType>(Ty) ? Ty->getStructNumElements()
                                           : Ty->getArrayNumElements();
  if (Num > 16)
    return false;
  Indices.push_back(0);
  for (uint64_t I = 0; I != Num; ++I) {
    Indices.back() = I;
    if (!getElements(isa<StructType>(Ty) ? Ty->getStructElementType(I)
                                         : Ty->getArrayElementType(),
                     Elements, Indices))
      return false;
  }
  return true;
}

/// Convert \p V to a type for which getPassedAs returns PassedAs::Elements.
static Value *convertElements(Value *V, Type *Ty, IRBuilder<> &B) {
  SmallVector<Element> From, To;
  getElements(V->getType(), From);
  getElements(Ty, To);
  Value *Result = PoisonValue::get(Ty);
  for (auto [F, T] : zip_equal(From, To)) {
    Value *E = F.first.empty() ? V : B.CreateExtractValue(V, F.first);
    Result = T.first.empty() ? E : B.CreateInsertValue(Result, E, T.first);
  }
  return Result;
}

/// Decide how a value which the intrinsic has as \p Ty is passed as \p ExtTy.
static std::optional<PassedAs> getPassedAs(Type *Ty, Type *ExtTy) {
  if (Ty == ExtTy)
    return PassedAs::Same;
  if (ExtTy->isPointerTy() && !Ty->isPointerTy() && Ty->isSized())
    return PassedAs::Memory;
  if (CastInst::castIsValid(Instruction::BitCast, ExtTy, Ty))
    return PassedAs::Bitcast;
  if (Ty->isAggregateType() || ExtTy->isAggregateType()) {
    SmallVector<Element> Elements, ExtElements;
    if (getElements(Ty, Elements) && getElements(ExtTy, ExtElements) &&
        equal(make_second_range(Elements), make_second_range(ExtElements)))
      return PassedAs::Elements;
  }
  return std::nullopt;
}

Expected<Mapping> ExternalIntrinsics::getMapping(const Function &F,
                                                 StringRef Name) const {
  Mapping Map;
  Map.ID = Intrinsic::lookupIntrinsicID(Name);
  if (Map.ID == Intrinsic::not_intrinsic)
    return makeError("unknown intrinsic");

  if (Intrinsic::isOverloaded(Map.ID))
    if (Error E = parseOverloadTypes(
            Name.drop_front(Intrinsic::getBaseName(Map.ID).size()), Map))
      return std::move(E);

  Map.FT = Intrinsic::getType(M.getContext(), Map.ID, Map.OverloadTys);
  SmallVector<Type *, 4> ValidTys;
  std::string Reason;
  raw_string_ostream OS(Reason);
  if (!Intrinsic::isSignatureValid(Map.ID, Map.FT, ValidTys, OS))
    return makeError("invalid overload types: ", StringRef(Reason).rtrim());

  // The result is in memory if the external function returns nothing instead.
  FunctionType *ExtFT = F.getFunctionType();
  auto Mismatch = [&] {
    return makeError("declared as '", *ExtFT, "', but the intrinsic is '",
                     *Map.FT, "'");
  };
  Type *RetTy = Map.FT->getReturnType(), *ExtRetTy = ExtFT->getReturnType();
  if (ExtRetTy->isVoidTy() && !RetTy->isVoidTy()) {
    if (!RetTy->isSized() || !ExtFT->getNumParams() ||
        !ExtFT->getParamType(0)->isPointerTy())
      return Mismatch();
    Map.Result = PassedAs::Memory;
  } else {
    std::optional<PassedAs> As = getPassedAs(RetTy, ExtRetTy);
    if (!As || *As == PassedAs::Memory)
      return Mismatch();
    Map.Result = *As;
  }

  unsigned First = Map.firstParam();
  if (ExtFT->isVarArg() || Map.FT->isVarArg() ||
      ExtFT->getNumParams() != Map.FT->getNumParams() + First)
    return Mismatch();
  for (auto [I, Ty] : enumerate(Map.FT->params())) {
    std::optional<PassedAs> As =
        getPassedAs(Ty, ExtFT->getParamType(I + First));
    if (!As)
      return Mismatch();
    Map.Params.push_back(*As);
  }
  return Map;
}

/// Check the arguments that must be constants. ErrorSuccess means that the call
/// can be mapped.
Error ExternalIntrinsics::checkCall(const CallBase &CB, const Function &F,
                                    const Mapping &Map) const {
  AttributeList Attrs =
      Intrinsic::getAttributes(M.getContext(), Map.ID, Map.FT);
  for (unsigned I = 0, E = Map.FT->getNumParams(); I != E; ++I) {
    if (!Attrs.hasParamAttr(I, Attribute::ImmArg))
      continue;
    unsigned ExtI = I + Map.firstParam();
    if (Map.Params[I] != PassedAs::Same)
      return makeError("argument ", ExtI + 1,
                       " must be a constant and cannot be passed as ",
                       *F.getFunctionType()->getParamType(ExtI));
    const Value *Arg = CB.getArgOperand(ExtI);
    if (!isa<ConstantInt, ConstantFP>(Arg))
      return makeError("argument ", ExtI + 1,
                       " must be a constant, but its value is not known at "
                       "compile time");
    Attribute Range = Attrs.getParamAttr(I, Attribute::Range);
    if (auto *CI = dyn_cast<ConstantInt>(Arg); CI && Range.isValid()) {
      const ConstantRange &CR = Range.getValueAsConstantRange();
      if (!CR.contains(CI->getValue()))
        return makeError("argument ", ExtI + 1, " is ", CI->getValue(),
                         ", which is not in the range ", CR);
    }
  }
  return Error::success();
}

void ExternalIntrinsics::mapCall(CallBase &CB, const Mapping &Map) {
  const DataLayout &DL = M.getDataLayout();
  IRBuilder<> B(&CB);
  auto GetMemory = [&](unsigned ArgNo) {
    Value *Ptr = CB.getArgOperand(ArgNo);
    if (auto *AI = dyn_cast<AllocaInst>(Ptr->stripPointerCasts()))
      Allocas.insert(AI);
    return std::pair(Ptr, std::max(CB.getParamAlign(ArgNo).valueOrOne(),
                                   Ptr->getPointerAlignment(DL)));
  };

  SmallVector<Value *, 8> Args;
  for (auto [I, As] : enumerate(Map.Params)) {
    unsigned ExtI = I + Map.firstParam();
    Type *Ty = Map.FT->getParamType(I);
    if (As == PassedAs::Memory) {
      auto [Ptr, Alignment] = GetMemory(ExtI);
      Args.push_back(B.CreateAlignedLoad(Ty, Ptr, Alignment));
    } else if (As == PassedAs::Elements) {
      Args.push_back(convertElements(CB.getArgOperand(ExtI), Ty, B));
    } else {
      Args.push_back(B.CreateBitCast(CB.getArgOperand(ExtI), Ty));
    }
  }

  Function *Callee =
      Intrinsic::getOrInsertDeclaration(&M, Map.ID, Map.OverloadTys);
  CallInst *Call = B.CreateCall(Callee, Args);
  if (Map.Result == PassedAs::Memory) {
    auto [Ptr, Alignment] = GetMemory(0);
    B.CreateAlignedStore(Call, Ptr, Alignment);
  } else if (!CB.getType()->isVoidTy()) {
    Value *Result = Map.Result == PassedAs::Elements
                        ? convertElements(Call, CB.getType(), B)
                        : B.CreateBitCast(Call, CB.getType());
    if (Result == Call)
      Call->takeName(&CB);
    CB.replaceAllUsesWith(Result);
  }
  CB.eraseFromParent();
  ++NumMapped;
}

bool ExternalIntrinsics::runOnFunction(Function &F, const std::string &Name) {
  Expected<Mapping> Map = getMapping(F, Name);
  std::string MapError;
  if (!Map)
    MapError = toString(Map.takeError());

  // After an error the module must still be valid, and there should be no
  // second error for the same reason. So calls are removed in any case.
  bool Changed = false, Reported = false;
  auto Diagnose = [&](const Function &Caller, const DebugLoc &Loc,
                      const Twine &Message) {
    M.getContext().diagnose(DiagnosticInfoUnsupported(
        Caller,
        "cannot use '" + F.getName() + "' as the intrinsic '" + Name +
            "': " + Message,
        Loc));
  };

  // The last use comes first in the list. Report errors in source order.
  SmallSetVector<User *, 16> Users(F.user_begin(), F.user_end());
  for (User *U : reverse(Users)) {
    auto *CB = dyn_cast<CallBase>(U);
    if (!CB || !CB->isCallee(&CB->getCalledOperandUse()) ||
        CB->getCalledOperand() != &F || is_contained(CB->args(), &F))
      continue;
    std::string Message = MapError;
    if (Message.empty()) {
      if (CB->getFunctionType() != F.getFunctionType()) {
        Message = "the call and the declaration have different types";
      } else if (Error E = checkCall(*CB, F, *Map)) {
        Message = toString(std::move(E));
        if (!Final)
          continue;
      }
    }

    if (isa<CallBrInst>(CB))
      continue;
    if (auto *II = dyn_cast<InvokeInst>(CB))
      CB = changeToCall(II);
    Changed = true;
    if (Message.empty()) {
      mapCall(*CB, *Map);
      continue;
    }
    // An error in the declaration is only reported for the first call.
    if (MapError.empty() || !Reported)
      Diagnose(*CB->getFunction(), CB->getDebugLoc(), Message);
    Reported = true;
    CB->replaceAllUsesWith(PoisonValue::get(CB->getType()));
    CB->eraseFromParent();
  }

  if (F.use_empty()) {
    F.eraseFromParent();
    return true;
  }
  if (!Final)
    return Changed;

  // What is left takes the address of the function, or is not a plain call.
  if (!Reported) {
    const Instruction *User = nullptr;
    for (const llvm::User *U : F.users())
      if ((User = dyn_cast<Instruction>(U)))
        break;
    StringRef Message = "it can only be called directly";
    if (User)
      Diagnose(*User->getFunction(), User->getDebugLoc(), Message);
    else
      Diagnose(F, DebugLoc(), Message);
  }
  F.replaceAllUsesWith(PoisonValue::get(F.getType()));
  F.eraseFromParent();
  return true;
}

bool ExternalIntrinsics::run() {
  bool Changed = false;
  for (Function &F : make_early_inc_range(M)) {
    std::string Name = getIntrinsicName(F);
    if (!Name.empty())
      Changed |= runOnFunction(F, Name);
  }

  // Values which were only in memory to be passed to an external function
  // should not stay there, even if no optimization follows.
  MapVector<Function *, SmallVector<Instruction *, 8>> Promotable;
  for (AllocaInst *AI : Allocas)
    if (!AI->getFunction()->hasOptNone() && isAllocaPromotable(AI))
      Promotable[AI->getFunction()].push_back(AI);
  for (auto &[F, FAllocas] : Promotable) {
    DominatorTree DT(*F);
    PromoteMemToReg(FAllocas, DT);
  }
  return Changed;
}

PreservedAnalyses RISCVExternalIntrinsicsPass::run(Module &M,
                                                   ModuleAnalysisManager &) {
  return ExternalIntrinsics(M, Final).run() ? PreservedAnalyses::none()
                                            : PreservedAnalyses::all();
}

void RISCVExternalIntrinsicsPass::printPipeline(
    raw_ostream &OS, function_ref<StringRef(StringRef)> MapClassName2PassName) {
  static_cast<PassInfoMixin<RISCVExternalIntrinsicsPass> *>(this)
      ->printPipeline(OS, MapClassName2PassName);
  if (Final)
    OS << "<final>";
}

char RISCVExternalIntrinsicsLegacy::ID = 0;

INITIALIZE_PASS(RISCVExternalIntrinsicsLegacy, DEBUG_TYPE, PASS_NAME, false,
                false)

ModulePass *llvm::createRISCVExternalIntrinsicsLegacyPass() {
  return new RISCVExternalIntrinsicsLegacy();
}
