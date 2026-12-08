#pragma once

#include "CodeGenContext.h"
#include "llvm/IR/Value.h"

#include <map>
#include <memory>
#include <string>
#include <vector>

// Forward-declare all AST node types to avoid pulling in AST headers.
class ASTAllocExpr;
class ASTAssignStmt;
class ASTBinaryExpr;
class ASTBlockStmt;
class ASTCaseArm;
class ASTCaseStmt;
class ASTDeclNode;
class ASTDeclStmt;
class ASTDeRefExpr;
 class ASTDestroyStmt;
class ASTErrorStmt;
class ASTExpr;
class ASTFunAppExpr;
class ASTFunction;
class ASTIfStmt;
class ASTInputExpr;
class ASTNode;
class ASTNumberExpr;
class ASTOutputStmt;
class ASTPattern;
class ASTProgram;
class ASTBorrowExpr;
class ASTReturnStmt;
class ASTSumCtorExpr;
class ASTVariableExpr;
class ASTWhileStmt;
class ASTSeqExpr;
class ASTSeqIndexExpr;
class ASTSeqLengthExpr;
class ASTSeqSliceExpr;
class ASTForRangeStmt;
class ASTForEachStmt;
class ASTLambdaExpr;
class SemanticAnalysis;
class SequenceOptFacts;
class TopType;

/*! \class CodeGenVisitor
 *  \brief Walks an AST and emits LLVM IR into a CodeGenContext.
 *
 *  All LLVM-specific code generation logic lives here.  The AST node
 *  hierarchy is kept clean of LLVM dependencies; this visitor provides the
 *  only bridge between the two.
 */
class CodeGenVisitor {
public:
  CodeGenVisitor() = default;

  /*! \brief Set the context for use during unit testing.
   *
   *  In normal operation the context is created by the top-level generate().
   *  Unit tests that call dispatch() directly need to supply a context first.
   */
  void setContext(CodeGenContext *ctx) { ctx_ = ctx; }

  /*! \brief Top-level entry point: compile an entire TOP program.
   *
   *  Initialises the CodeGenContext, visits every function, verifies the
   *  module, and returns it.
   */
  std::shared_ptr<llvm::Module> generate(ASTProgram *program,
                                         SemanticAnalysis *semanticAnalysis,
                                         const std::string &programName);

  /*! \brief Dispatch to the correct generate() overload for any AST node. */
  llvm::Value *dispatch(ASTNode *node);

  // -------------------------------------------------------------------------
  // Per-node generate() overloads — one per concrete AST node type.
  // -------------------------------------------------------------------------
  llvm::Value *generate(ASTFunction     *node);
  llvm::Value *generate(ASTNumberExpr   *node);
  llvm::Value *generate(ASTBinaryExpr   *node);
  llvm::Value *generate(ASTVariableExpr *node);
  llvm::Value *generate(ASTInputExpr    *node);
  llvm::Value *generate(ASTFunAppExpr   *node);
  llvm::Value *generate(ASTAllocExpr    *node);
  llvm::Value *generate(ASTBorrowExpr     *node);
  llvm::Value *generate(ASTDeRefExpr    *node);

  llvm::Value *generate(ASTDeclNode     *node);
  llvm::Value *generate(ASTDeclStmt     *node);
  llvm::Value *generate(ASTAssignStmt   *node);
  llvm::Value *generate(ASTBlockStmt    *node);
  llvm::Value *generate(ASTWhileStmt    *node);
  llvm::Value *generate(ASTIfStmt       *node);
  llvm::Value *generate(ASTOutputStmt   *node);
  llvm::Value *generate(ASTErrorStmt    *node);
  llvm::Value *generate(ASTReturnStmt   *node);
  llvm::Value *generate(ASTDestroyStmt  *node);
  llvm::Value *generate(ASTSumCtorExpr  *node);
  llvm::Value *generate(ASTCaseStmt     *node);

  // SOP (CodeGenSOP.cpp)
  llvm::Value *generate(ASTSeqExpr       *node);
  llvm::Value *generate(ASTSeqLengthExpr *node);
  llvm::Value *generate(ASTSeqIndexExpr  *node);
  llvm::Value *generate(ASTSeqSliceExpr  *node);
  llvm::Value *generate(ASTForRangeStmt  *node);
  llvm::Value *generate(ASTForEachStmt   *node);
  llvm::Value *generate(ASTLambdaExpr    *node);

private:
  /*! \brief SOP: an unnamed sequence whose destruction waits for the end of
   *  the enclosing statement, because what was read from it (an owned
   *  element, or an element's address) is still in use. */
  struct PendingTemporary {
    llvm::Value *value;            ///< the sequence, as an i64
    std::shared_ptr<TopType> type; ///< its type, which says how to destroy it
  };
  std::vector<PendingTemporary> pendingTemporaries_;

  /*! \brief SOP: give every lambda a function-table slot, a function, and
   *  its capture list. Called before the table is built. */
  void declareLambdas(ASTProgram *program);

  /*! \brief SOP: emit the body of every lambda declared by declareLambdas. */
  void generateLambdaBodies();

  /*! \brief SOP: call a function value: a table index, or (only when the
   *  program has capturing lambdas) a closure record. */
  llvm::Value *emitIndirectCall(llvm::Value *funVal,
                                const std::vector<llvm::Value *> &args);

  /*! \brief SOP: true if \p seq is an unnamed sequence the destruction plan
   *  says dies at the use that reads it. */
  bool isTemporarySequence(ASTExpr *seq) const;

  /*! \brief SOP: destroy the unnamed sequence \p value (of expression \p seq)
   *  now, or at the end of the statement if \p deferred. */
  void releaseTemporary(llvm::Value *value, ASTExpr *seq, bool deferred);

  /*! \brief SOP: destroy every deferred temporary; called where a statement
   *  (or a loop condition, or a return value) is complete. */
  void flushTemporaries();

  /*! \brief SOP: branch to a block that calls \p fail with \p failArgs
   *  (a noreturn runtime error) unless \p ok holds; continue in a new block. */
  void emitRuntimeCheck(llvm::Value *ok, llvm::Function *fail,
                        const std::vector<llvm::Value *> &failArgs,
                        const std::string &label);

  /*! \brief SOP: declare (once) a noreturn runtime error function taking
   *  \p arity i64 arguments. */
  llvm::Function *runtimeError(llvm::Function *&slot, const char *name,
                               unsigned arity);

  /*! \brief SOP: get or generate the destroy function for sequences of
   *  type \p seqType: each owned element by its type, then the block. */
  llvm::Function *getOrCreateSeqDestroyFn(TopType *seqType,
                                          CodeGenContext &ctx);

  /*! \brief Deliverable 5 (T2): the hidden base and length of each view
   *  variable of the function being generated. Element k of a view is the
   *  word at base + k; a view owns nothing and is never released. */
  struct ViewSlots {
    llvm::AllocaInst *base; ///< address of the view's first element, as i64
    llvm::AllocaInst *len;
  };
  std::map<std::string, ViewSlots> viewSlots_;

  /*! \brief Deliverable 5: the facts of `--opt=sop`, or nullptr. */
  const SequenceOptFacts *optFacts() const;

  /*! \brief Deliverable 5: tag \p inst with `!sop.opt` metadata naming the
   *  transformation and the fact that justified it. */
  void markOptimized(llvm::Instruction *inst, const std::string &why);

  /*! \brief Deliverable 5 (T2): the view read by \p node (`#t`, `t[k]`,
   *  `for (e : &t)`), or nullptr when \p node reads an ordinary sequence. */
  const ViewSlots *viewOf(const ASTNode *node);

  /*! \brief Deliverable 5 (T2): `t = P[L:U]` with t a view: evaluate and
   *  check as a slice, then record P's address and the length, copying
   *  nothing. */
  llvm::Value *generateViewSlice(ASTSeqSliceExpr *slice, const std::string &t);

  /*! \brief The check 0 <= L <= U <= len shared by slices and views. */
  void emitSliceCheck(ASTSeqSliceExpr *node, llvm::Value *lower,
                      llvm::Value *upper, llvm::Value *len);

  // The context is created fresh for each top-level generate() call.
  CodeGenContext *ctx_ = nullptr;
  // Set during the top-level generate(); used by generate(ASTDestroyStmt*).
  SemanticAnalysis *semanticAnalysis_ = nullptr;

  /*! \brief Lazily declare free() in the module if not yet declared. */
  void ensureFreeDecl(CodeGenContext &ctx);

  /*! \brief Recursively emit free() calls for an owned value.
   *
   * \p ptrAsInt  An i64 holding the owning pointer value.
   * \p topType   The TopType of the owned value (expected to be TopOwningRef).
   */
  llvm::Value *emitCheckedDivision(llvm::Value *L, llvm::Value *R, int line,
                                   CodeGenContext &ctx);
  void emitDestroyValue(llvm::Value *ptrAsInt, TopType *topType,
                        CodeGenContext &ctx);

  /*! \brief Get or lazily generate the recursive destroy function for a sum
   *         type, keyed by type name. Reads the tag, recursively destroys owned
   *         payload fields, then frees the box. Returns null for non-sum types.
   */
  llvm::Function *getOrCreateSumDestroyFn(TopType *sumType, CodeGenContext &ctx);

  /*! \brief Emit code to match a single pattern position within an arm.
   *
   * \p basePtr    Opaque pointer to the containing sum-type or record struct.
   * \p offset     GEP offset within basePtr (1 for first payload slot, etc.).
   * \p pat        The pattern to match.
   * \p paramDecl  The ASTDeclNode whose inferred type gives the slot's type
   *               (used for wildcard destruction on Own payloads; may be null).
   * \p failBB     Where to jump if the pattern test fails (nested-ctor only).
   * \p func       The containing LLVM function (for alloca / BB insertion).
   */
  /*! \brief Branch to \p failBB unless \p pat matches the payload at
   *  \p offset; no bindings, no frees. */
  void emitPatternTest(llvm::Value *basePtr, int64_t offset, ASTPattern *pat,
                       llvm::BasicBlock *failBB, llvm::Function *func,
                       CodeGenContext &ctx);

  /*! \brief Bind the variables of a pattern already known to match; in a
   *  \p consuming match, destroy discarded owned payloads and free nested
   *  boxes. */
  void emitPatternBind(llvm::Value *basePtr, int64_t offset, ASTPattern *pat,
                       ASTDeclNode *paramDecl, bool consuming,
                       llvm::Function *func, CodeGenContext &ctx);
};
