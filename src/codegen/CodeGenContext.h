#pragma once

#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/LLVMContext.h"
#include "llvm/IR/Module.h"

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

class ASTLambdaExpr;

/*! \struct CodeGenContext
 *  \brief Holds all per-compilation state for TOP code generation.
 *
 * Replacing the 22 file-scope globals that lived in the anonymous namespace of
 * CodeGenFunctions.cpp.  Constructing a fresh CodeGenContext for each
 * compilation guarantees that no state bleeds between compilations.
 *
 * LIFETIME NOTE: The LLVMContext must outlive any llvm::Module that was
 * created from it.  CodeGenContext owns both; callers that need the Module
 * must transfer ownership together with the context via the helper
 * bundleModule() below.
 */
struct CodeGenContext {
  // The LLVM context is heap-allocated so that ownership can be shared with
  // the returned Module (see bundleModule below).
  std::shared_ptr<llvm::LLVMContext> llvmContextPtr =
      std::make_shared<llvm::LLVMContext>();
  llvm::LLVMContext &llvmContext = *llvmContextPtr;

  llvm::IRBuilder<> irBuilder{llvmContext};

  std::shared_ptr<llvm::Module> module;

  // Per-program function dispatch state
  std::map<std::string, int>                      functionIndex;
  std::map<std::string, std::vector<std::string>> functionFormalNames;

  // Per-function local variable bindings
  std::map<std::string, llvm::AllocaInst *> namedValues;

  // Lazily generated per-sum-type recursive destroy functions, keyed by the
  // sum type name (e.g. "List" -> @_top_destroy_List).
  std::map<std::string, llvm::Function *> sumDestroyFns;

  // SOP: lazily generated sequence destroy functions, keyed by the element
  // type as printed (e.g. "own&int" -> @_top_destroy_seq.own&int). Sequences
  // of Copy elements share one, keyed by the empty string.
  std::map<std::string, llvm::Function *> seqDestroyFns;

  // SOP: every lambda of the program gets a slot in the function table after
  // the named functions, and an internal function that computes its body.
  // A lambda that names a parameter of an enclosing lambda also has captures,
  // in a fixed order; its value is then a closure record, not a table index.
  std::map<const ASTLambdaExpr *, int>                      lambdaIndex;
  std::map<const ASTLambdaExpr *, llvm::Function *>         lambdaFns;
  std::map<const ASTLambdaExpr *, std::vector<std::string>> lambdaCaptures;
  // Number of entries in _top_ftable: a function value below this is a table
  // index, anything else is the address of a closure record.
  int64_t functionTableSize = 0;
  // True when some lambda captures; only then do calls test for closures.
  bool hasClosures = false;

  // Global variables emitted into the module
  llvm::GlobalVariable *topFunctionTable = nullptr;
  llvm::GlobalVariable *topNumInputs     = nullptr;
  llvm::GlobalVariable *topInputArray    = nullptr;

  // Intrinsic / runtime functions
  llvm::Function *nop             = nullptr;
  llvm::Function *inputIntrinsic  = nullptr;
  llvm::Function *outputIntrinsic = nullptr;
  llvm::Function *errorIntrinsic  = nullptr;
  llvm::Function *divisionErrorIntrinsic = nullptr;
  llvm::Function *indexErrorIntrinsic    = nullptr;
  llvm::Function *sliceErrorIntrinsic    = nullptr;
  llvm::Function *stepErrorIntrinsic     = nullptr;
  llvm::Function *closureNewFun          = nullptr;
  llvm::Function *callocFun       = nullptr;
  llvm::Function *freeFun         = nullptr;

  // Counters and flags
  int     labelNum = 0;
  int64_t numArgs  = 0;
  bool    lValueGen = false;
  bool    allocFlag  = false;

  // Non-copyable.
  CodeGenContext()                               = default;
  CodeGenContext(const CodeGenContext &)         = delete;
  CodeGenContext &operator=(const CodeGenContext &) = delete;

  /*! \fn bundleModule
   *  \brief Extract the module while keeping the LLVMContext alive.
   *
   * Returns a shared_ptr<Module> that carries a shared reference to the
   * underlying LLVMContext via a custom deleter, guaranteeing the context
   * outlives the module.
   */
  std::shared_ptr<llvm::Module> bundleModule() {
    auto ctxRef = llvmContextPtr;  // shared ownership of context
    auto mod    = module;          // shared ownership of module
    // Wrap in a new shared_ptr that keeps ctxRef alive through a custom owner.
    // We allocate a small helper struct that holds both shared_ptrs; the
    // returned pointer aliases the Module inside it.
    struct Owner {
      std::shared_ptr<llvm::LLVMContext> ctx;
      std::shared_ptr<llvm::Module>      mod;
    };
    auto owner = std::make_shared<Owner>(Owner{ctxRef, mod});
    // Aliasing constructor: control block from owner, pointer from mod.get()
    return std::shared_ptr<llvm::Module>(owner, owner->mod.get());
  }
};

