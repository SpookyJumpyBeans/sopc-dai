/*
 * Code generation for the SOP constructs: sequences (literal, length,
 * indexing, slices), range loops, borrowed loops, lambdas, and the release of
 * sequences.
 *
 * Every value is an i64, as in TOP. A sequence is the address of one heap
 * block of i64 words: word 0 holds the length n, words 1..n the elements.
 *
 *     s ──► [ n | e0 | e1 | ... | e(n-1) ]
 *
 * A nested sequence stores the addresses of its rows as its elements, so each
 * row's length lives in that row's own word 0. The layout is shared by every
 * generated access below and by the destroy functions; the runtime library
 * never looks inside a sequence. See SOLUTION-D4.md.
 */
#include "CodeGenVisitor.h"

#include "AST.h"
#include "CodeGenContext.h"
#include "InternalError.h"
#include "OwnershipClassifier.h"
#include "RuleToggles.h"
#include "SemanticAnalysis.h"
#include "SequenceOptFacts.h"
#include "TopMu.h"
#include "TopSeq.h"

#include "llvm/IR/BasicBlock.h"
#include "llvm/IR/Constants.h"
#include "llvm/IR/DerivedTypes.h"
#include "llvm/IR/Function.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/Intrinsics.h"
#include "llvm/IR/Metadata.h"
#include "llvm/IR/Verifier.h"

#include "loguru.hpp"

#include <algorithm>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace {

llvm::IntegerType *i64Type(CodeGenContext &ctx) {
  return llvm::Type::getInt64Ty(ctx.llvmContext);
}

llvm::ConstantInt *int64(CodeGenContext &ctx, int64_t v) {
  return llvm::ConstantInt::get(i64Type(ctx), v, true);
}

llvm::PointerType *ptrType(CodeGenContext &ctx) {
  return llvm::PointerType::get(ctx.llvmContext, 0);
}

llvm::AllocaInst *entryAlloca(llvm::Function *fn, const std::string &name,
                              CodeGenContext &ctx) {
  llvm::IRBuilder<> tmp(&fn->getEntryBlock(), fn->getEntryBlock().begin());
  return tmp.CreateAlloca(i64Type(ctx), nullptr, name);
}

/* The sequence type behind \p t, looking through a recursive (TopMu) type. */
TopSeq *asSeqType(TopType *t) {
  if (t == nullptr) {
    return nullptr;
  }
  if (auto *s = dynamic_cast<TopSeq *>(t)) {
    return s;
  }
  if (auto *mu = dynamic_cast<TopMu *>(t)) {
    return asSeqType(mu->getT().get());
  }
  return nullptr;
}

/* The sequence block an i64 sequence value points to. */
llvm::Value *seqBlock(llvm::Value *seq, CodeGenContext &ctx) {
  return ctx.irBuilder.CreateIntToPtr(seq, ptrType(ctx), "seq.block");
}

/* Word 0 of the block: the length. */
llvm::Value *seqLength(llvm::Value *block, CodeGenContext &ctx) {
  return ctx.irBuilder.CreateLoad(i64Type(ctx), block, "seq.len");
}

/* The address of element \p index: word index + 1 of the block. */
llvm::Value *elementAddress(llvm::Value *block, llvm::Value *index,
                            CodeGenContext &ctx) {
  auto *word = ctx.irBuilder.CreateAdd(index, int64(ctx, 1), "seq.word");
  return ctx.irBuilder.CreateInBoundsGEP(i64Type(ctx), block, {word},
                                         "seq.elem.addr");
}

/* A fresh block holding \p n elements, with its length word written. */
llvm::Value *allocateSequence(llvm::Value *n, CodeGenContext &ctx) {
  auto *words = ctx.irBuilder.CreateAdd(n, int64(ctx, 1), "seq.words");
  auto *block = ctx.irBuilder.CreateCall(ctx.callocFun, {words, int64(ctx, 8)},
                                         "seq.new");
  ctx.irBuilder.CreateStore(n, block);
  return block;
}

// ---------------------------------------------------------------------------
// Lambdas: which names each one captures
// ---------------------------------------------------------------------------

/* Names that \p node refers to and \p bound does not bind. A nested lambda
 * binds its own parameters for its body. */
void freeNames(ASTNode *node, const std::set<std::string> &bound,
               std::set<std::string> &out) {
  if (auto *var = dynamic_cast<ASTVariableExpr *>(node)) {
    if (bound.count(var->getName()) == 0) {
      out.insert(var->getName());
    }
    return;
  }
  if (auto *lambda = dynamic_cast<ASTLambdaExpr *>(node)) {
    auto inner = bound;
    for (auto *p : lambda->getParams()) {
      inner.insert(p->getName());
    }
    freeNames(lambda->getBody(), inner, out);
    return;
  }
  for (auto &child : node->getChildren()) {
    freeNames(child.get(), bound, out);
  }
}

struct FoundLambda {
  ASTLambdaExpr *lambda;
  std::vector<std::string> captures;
};

/* Every lambda under \p node in source order. \p enclosing holds the
 * parameter names of the lambdas around \p node: a lambda body may name them
 * (REQUIREMENTS3 R7.3), and those it names are its captures. Any other name
 * in a lambda body is one of its own parameters or a function. */
void collectLambdas(ASTNode *node, const std::set<std::string> &enclosing,
                    std::vector<FoundLambda> &out) {
  if (auto *lambda = dynamic_cast<ASTLambdaExpr *>(node)) {
    std::set<std::string> params;
    for (auto *p : lambda->getParams()) {
      params.insert(p->getName());
    }
    std::set<std::string> free;
    freeNames(lambda->getBody(), params, free);
    FoundLambda found{lambda, {}};
    for (const auto &name : free) {
      if (enclosing.count(name) > 0) {
        found.captures.push_back(name); // std::set: sorted, so a fixed order
      }
    }
    out.push_back(found);
    auto inner = enclosing;
    inner.insert(params.begin(), params.end());
    collectLambdas(lambda->getBody(), inner, out);
    return;
  }
  for (auto &child : node->getChildren()) {
    collectLambdas(child.get(), enclosing, out);
  }
}

} // namespace

// ---------------------------------------------------------------------------
// Run-time checks
// ---------------------------------------------------------------------------

llvm::Function *CodeGenVisitor::runtimeError(llvm::Function *&slot,
                                             const char *name,
                                             unsigned arity) {
  auto &ctx = *ctx_;
  if (slot == nullptr) {
    std::vector<llvm::Type *> params(arity, i64Type(ctx));
    auto *fnTy = llvm::FunctionType::get(llvm::Type::getVoidTy(ctx.llvmContext),
                                         params, false);
    slot = llvm::Function::Create(fnTy, llvm::Function::ExternalLinkage, name,
                                  ctx.module.get());
    slot->addFnAttr(llvm::Attribute::NoReturn);
  }
  return slot;
}

void CodeGenVisitor::emitRuntimeCheck(llvm::Value *ok, llvm::Function *fail,
                                      const std::vector<llvm::Value *> &failArgs,
                                      const std::string &label) {
  auto &ctx = *ctx_;
  llvm::Function *fn = ctx.irBuilder.GetInsertBlock()->getParent();
  auto *failBB = llvm::BasicBlock::Create(ctx.llvmContext, label + ".fail", fn);
  auto *okBB = llvm::BasicBlock::Create(ctx.llvmContext, label + ".ok", fn);
  ctx.irBuilder.CreateCondBr(ok, okBB, failBB);

  // The runtime reports the failure and exits; the program goes no further.
  ctx.irBuilder.SetInsertPoint(failBB);
  ctx.irBuilder.CreateCall(fail, failArgs);
  ctx.irBuilder.CreateUnreachable();

  ctx.irBuilder.SetInsertPoint(okBB);
}

// ---------------------------------------------------------------------------
// Releasing sequences
// ---------------------------------------------------------------------------

/*
 * One destroy function per element type that owns, plus one shared by every
 * sequence of Copy elements. With owned elements it destroys each element by
 * its type (an own&int is freed, an inner sequence or a sum is destroyed by
 * its own function), then frees the block. Elements are released before the
 * block that holds their addresses.
 */
llvm::Function *CodeGenVisitor::getOrCreateSeqDestroyFn(TopType *seqTypeRaw,
                                                        CodeGenContext &ctx) {
  TopSeq *seq = asSeqType(seqTypeRaw);
  if (seq == nullptr) {
    throw InternalError("sequence destroy requested for a non-sequence type");
  }
  auto elementType = seq->getElementType();
  bool ownsElements = OwnershipClassifier::classifyType(elementType.get()) ==
                      OwnershipClass::Own;
  std::string key = ownsElements ? elementType->toString() : "";
  auto cached = ctx.seqDestroyFns.find(key);
  if (cached != ctx.seqDestroyFns.end()) {
    return cached->second;
  }

  auto *fnTy = llvm::FunctionType::get(llvm::Type::getVoidTy(ctx.llvmContext),
                                       {i64Type(ctx)}, false);
  std::string name =
      ownsElements ? "_top_destroy_seq." + key : "_top_destroy_seq";
  auto *fn = llvm::Function::Create(fnTy, llvm::Function::InternalLinkage, name,
                                    ctx.module.get());
  fn->addFnAttr(llvm::Attribute::NoUnwind);
  fn->getArg(0)->setName("seq");
  // Cache before the body, so a recursive element type reuses this function.
  ctx.seqDestroyFns[key] = fn;

  auto savedIP = ctx.irBuilder.saveIP();
  ensureFreeDecl(ctx);

  auto *entry = llvm::BasicBlock::Create(ctx.llvmContext, "entry", fn);
  ctx.irBuilder.SetInsertPoint(entry);
  auto *block = seqBlock(fn->getArg(0), ctx);

  if (ownsElements) {
    auto *len = seqLength(block, ctx);
    auto *counter = ctx.irBuilder.CreateAlloca(i64Type(ctx), nullptr, "i");
    ctx.irBuilder.CreateStore(int64(ctx, 0), counter);
    auto *header = llvm::BasicBlock::Create(ctx.llvmContext, "elem.header", fn);
    auto *body = llvm::BasicBlock::Create(ctx.llvmContext, "elem.destroy", fn);
    auto *done = llvm::BasicBlock::Create(ctx.llvmContext, "free", fn);
    ctx.irBuilder.CreateBr(header);

    ctx.irBuilder.SetInsertPoint(header);
    auto *i = ctx.irBuilder.CreateLoad(i64Type(ctx), counter, "i.val");
    auto *more = ctx.irBuilder.CreateICmpSLT(i, len, "elem.more");
    ctx.irBuilder.CreateCondBr(more, body, done);

    ctx.irBuilder.SetInsertPoint(body);
    auto *element = ctx.irBuilder.CreateLoad(
        i64Type(ctx), elementAddress(block, i, ctx), "elem");
    emitDestroyValue(element, elementType.get(), ctx);
    ctx.irBuilder.CreateStore(
        ctx.irBuilder.CreateAdd(i, int64(ctx, 1), "i.next"), counter);
    ctx.irBuilder.CreateBr(header);

    ctx.irBuilder.SetInsertPoint(done);
  }
  ctx.irBuilder.CreateCall(ctx.freeFun, {block});
  ctx.irBuilder.CreateRetVoid();

  ctx.irBuilder.restoreIP(savedIP);
  return fn;
}

bool CodeGenVisitor::isTemporarySequence(ASTExpr *seq) const {
  const auto *plan = semanticAnalysis_->getDestructionPlan();
  return plan != nullptr && plan->temporarySequences.count(seq) > 0;
}

void CodeGenVisitor::releaseTemporary(llvm::Value *value, ASTExpr *seq,
                                      bool deferred) {
  auto type = semanticAnalysis_->getTypeResults()->getInferredType(seq);
  if (deferred) {
    pendingTemporaries_.push_back({value, type});
    return;
  }
  emitDestroyValue(value, type.get(), *ctx_);
}

void CodeGenVisitor::flushTemporaries() {
  if (ctx_ == nullptr || pendingTemporaries_.empty()) {
    return;
  }
  auto pending = std::move(pendingTemporaries_);
  pendingTemporaries_.clear();
  for (auto &temp : pending) {
    emitDestroyValue(temp.value, temp.type.get(), *ctx_);
  }
}

// ---------------------------------------------------------------------------
// Sequences
// ---------------------------------------------------------------------------

/* [E1, ..., En]: the elements left to right, then one block of n + 1 words.
 * Each element is moved into the block (an owned element now belongs to the
 * sequence), so nothing is copied and nothing is freed here. */
llvm::Value *CodeGenVisitor::generate(ASTSeqExpr *node) {
  LOG_S(1) << "Generating code for " << *node;
  auto &ctx = *ctx_;
  ctx.lValueGen = false;

  std::vector<llvm::Value *> values;
  for (auto *element : node->getElements()) {
    llvm::Value *v = dispatch(element);
    if (v == nullptr) {
      throw InternalError("failed to generate bitcode for a sequence element");
    }
    values.push_back(v);
  }

  auto n = static_cast<int64_t>(values.size());
  auto *block = allocateSequence(int64(ctx, n), ctx);
  for (int64_t i = 0; i < n; ++i) {
    ctx.irBuilder.CreateStore(values[i],
                              elementAddress(block, int64(ctx, i), ctx));
  }
  return ctx.irBuilder.CreatePtrToInt(block, i64Type(ctx), "seq.value");
}

/* #S: word 0 of S's block. An unnamed S dies here, right after the read. */
llvm::Value *CodeGenVisitor::generate(ASTSeqLengthExpr *node) {
  LOG_S(1) << "Generating code for " << *node;
  auto &ctx = *ctx_;
  ctx.lValueGen = false;

  if (const ViewSlots *view = viewOf(node)) {
    return ctx.irBuilder.CreateLoad(i64Type(ctx), view->len, "view.len");
  }

  llvm::Value *seq = dispatch(node->getOperand());
  if (seq == nullptr) {
    throw InternalError("failed to generate bitcode for the operand of #");
  }
  auto *len = seqLength(seqBlock(seq, ctx), ctx);
  if (isTemporarySequence(node->getOperand())) {
    releaseTemporary(seq, node->getOperand(), false);
  }
  return len;
}

/* S[I]: S, then I, then the check 0 <= I < #S (one unsigned comparison, so a
 * negative I fails too), then the element. Under & (an l-value) it is the
 * element's address instead. */
llvm::Value *CodeGenVisitor::generate(ASTSeqIndexExpr *node) {
  LOG_S(1) << "Generating code for " << *node;
  auto &ctx = *ctx_;
  bool wantAddress = ctx.lValueGen;
  ctx.lValueGen = false;
  // Deliverable 5 (T1): the loop around this access proves it in bounds.
  bool unchecked = optFacts() != nullptr && optFacts()->uncheckedIndex(node);

  // Deliverable 5 (T2): an element of a view is word k of the viewed span.
  if (const ViewSlots *view = viewOf(node)) {
    llvm::Value *index = dispatch(node->getIndex());
    if (index == nullptr) {
      throw InternalError("failed to generate bitcode for an index expression");
    }
    auto *base = ctx.irBuilder.CreateIntToPtr(
        ctx.irBuilder.CreateLoad(i64Type(ctx), view->base, "view.base"),
        ptrType(ctx), "view.ptr");
    if (!unchecked && RuleToggles::enabled("bounds-check")) {
      auto *len = ctx.irBuilder.CreateLoad(i64Type(ctx), view->len, "view.len");
      auto *inBounds = ctx.irBuilder.CreateICmpULT(index, len, "index.inbounds");
      emitRuntimeCheck(inBounds,
                       runtimeError(ctx.indexErrorIntrinsic, "_top_index_error", 3),
                       {int64(ctx, node->getLine()), index, len}, "index");
    }
    auto *address = ctx.irBuilder.CreateInBoundsGEP(i64Type(ctx), base, {index},
                                                    "view.elem.addr");
    auto *element = ctx.irBuilder.CreateLoad(i64Type(ctx), address, "view.elem");
    markOptimized(element, unchecked ? "T1+T2: view element, bounds proven"
                                     : "T2: view element, no copy");
    return element;
  }

  llvm::Value *seq = dispatch(node->getSeq());
  llvm::Value *index = dispatch(node->getIndex());
  if (seq == nullptr || index == nullptr) {
    throw InternalError("failed to generate bitcode for an index expression");
  }
  auto *block = seqBlock(seq, ctx);

  if (!unchecked && RuleToggles::enabled("bounds-check")) {
    auto *len = seqLength(block, ctx);
    auto *inBounds = ctx.irBuilder.CreateICmpULT(index, len, "index.inbounds");
    emitRuntimeCheck(inBounds,
                     runtimeError(ctx.indexErrorIntrinsic, "_top_index_error", 3),
                     {int64(ctx, node->getLine()), index, len}, "index");
  }
  auto *address = elementAddress(block, index, ctx);
  bool temporary = isTemporarySequence(node->getSeq());

  if (wantAddress) {
    // The address points into S: an unnamed S lives until the statement ends.
    if (temporary) {
      releaseTemporary(seq, node->getSeq(), true);
    }
    return address;
  }

  auto *element = ctx.irBuilder.CreateLoad(i64Type(ctx), address, "seq.elem");
  if (unchecked) {
    markOptimized(element, "T1: bounds check removed, 0 <= i < #P");
  }
  if (temporary) {
    // A Copy element is a value of its own; an owned one is still S's, and is
    // used by the enclosing expression (#, [ ], *), so S waits for it.
    auto elementType = semanticAnalysis_->getTypeResults()->getInferredType(node);
    bool ownsElement = OwnershipClassifier::classifyType(elementType.get()) ==
                       OwnershipClass::Own;
    releaseTemporary(seq, node->getSeq(), ownsElement);
  }
  return element;
}

/* S[L:U]: S, then L (0 if omitted), then U (#S if omitted), then the check
 * 0 <= L <= U <= #S, then a new block of U - L elements copied from S. The
 * copy is shallow: a slice's elements are Copy (REQUIREMENTS3 R4.3). */
llvm::Value *CodeGenVisitor::generate(ASTSeqSliceExpr *node) {
  LOG_S(1) << "Generating code for " << *node;
  auto &ctx = *ctx_;
  ctx.lValueGen = false;

  llvm::Value *seq = dispatch(node->getSeq());
  llvm::Value *lower = node->hasLower() ? dispatch(node->getLower()) : nullptr;
  llvm::Value *upper = node->hasUpper() ? dispatch(node->getUpper()) : nullptr;
  if (seq == nullptr || (node->hasLower() && lower == nullptr) ||
      (node->hasUpper() && upper == nullptr)) {
    throw InternalError("failed to generate bitcode for a slice expression");
  }
  auto *block = seqBlock(seq, ctx);
  auto *len = seqLength(block, ctx);
  if (lower == nullptr) {
    lower = int64(ctx, 0);
  }
  if (upper == nullptr) {
    upper = len;
  }

  emitSliceCheck(node, lower, upper, len);

  auto *count = ctx.irBuilder.CreateSub(upper, lower, "slice.len");
  auto *copy = allocateSequence(count, ctx);
  auto *bytes = ctx.irBuilder.CreateMul(count, int64(ctx, 8), "slice.bytes");
  ctx.irBuilder.CreateMemCpy(elementAddress(copy, int64(ctx, 0), ctx),
                             llvm::MaybeAlign(8),
                             elementAddress(block, lower, ctx),
                             llvm::MaybeAlign(8), bytes);

  if (isTemporarySequence(node->getSeq())) {
    releaseTemporary(seq, node->getSeq(), false); // copied: S may die now
  }
  return ctx.irBuilder.CreatePtrToInt(copy, i64Type(ctx), "slice.value");
}

void CodeGenVisitor::emitSliceCheck(ASTSeqSliceExpr *node, llvm::Value *lower,
                                    llvm::Value *upper, llvm::Value *len) {
  if (!RuleToggles::enabled("bounds-check")) {
    return;
  }
  auto &ctx = *ctx_;
  auto *lowOk = ctx.irBuilder.CreateICmpSGE(lower, int64(ctx, 0), "slice.lo.ok");
  auto *orderOk = ctx.irBuilder.CreateICmpSLE(lower, upper, "slice.order.ok");
  auto *highOk = ctx.irBuilder.CreateICmpSLE(upper, len, "slice.hi.ok");
  auto *ok = ctx.irBuilder.CreateAnd(ctx.irBuilder.CreateAnd(lowOk, orderOk),
                                     highOk, "slice.inbounds");
  emitRuntimeCheck(ok,
                   runtimeError(ctx.sliceErrorIntrinsic, "_top_slice_error", 4),
                   {int64(ctx, node->getLine()), lower, upper, len}, "slice");
}

// ---------------------------------------------------------------------------
// Deliverable 5: views (T2)
// ---------------------------------------------------------------------------

const SequenceOptFacts *CodeGenVisitor::optFacts() const {
  return semanticAnalysis_ == nullptr ? nullptr
                                      : semanticAnalysis_->getSequenceOptFacts();
}

void CodeGenVisitor::markOptimized(llvm::Instruction *inst,
                                   const std::string &why) {
  auto &ctx = *ctx_;
  inst->setMetadata("sop.opt",
                    llvm::MDNode::get(ctx.llvmContext,
                                      {llvm::MDString::get(ctx.llvmContext, why)}));
}

const CodeGenVisitor::ViewSlots *CodeGenVisitor::viewOf(const ASTNode *node) {
  if (optFacts() == nullptr) {
    return nullptr;
  }
  const std::string *name = optFacts()->viewUse(node);
  if (name == nullptr) {
    return nullptr;
  }
  auto slots = viewSlots_.find(*name);
  if (slots == viewSlots_.end()) {
    throw InternalError("view '" + *name + "' is read before its slice");
  }
  return &slots->second;
}

/*
 * t = P[L:U] with t a view. P, L and U are evaluated and checked exactly as
 * for a slice, so a bad slice fails the same way. Then, instead of a new
 * block and a copy, t's hidden slots receive the address of P's element L and
 * the length U - L. P's owner outlives t (SequenceOptFacts), and sequences
 * never change, so the span reads the same as a copy would.
 */
llvm::Value *CodeGenVisitor::generateViewSlice(ASTSeqSliceExpr *node,
                                               const std::string &t) {
  LOG_S(1) << "Generating a view for " << t << " = " << *node;
  auto &ctx = *ctx_;
  ctx.lValueGen = false;
  llvm::Function *fn = ctx.irBuilder.GetInsertBlock()->getParent();

  llvm::Value *seq = dispatch(node->getSeq());
  llvm::Value *lower = node->hasLower() ? dispatch(node->getLower()) : nullptr;
  llvm::Value *upper = node->hasUpper() ? dispatch(node->getUpper()) : nullptr;
  if (seq == nullptr || (node->hasLower() && lower == nullptr) ||
      (node->hasUpper() && upper == nullptr)) {
    throw InternalError("failed to generate bitcode for a view's slice");
  }
  auto *block = seqBlock(seq, ctx);
  auto *len = seqLength(block, ctx);
  if (lower == nullptr) {
    lower = int64(ctx, 0);
  }
  if (upper == nullptr) {
    upper = len;
  }
  emitSliceCheck(node, lower, upper, len);

  auto &slots = viewSlots_[t];
  if (slots.base == nullptr) {
    slots.base = entryAlloca(fn, t + ".view.base", ctx);
    slots.len = entryAlloca(fn, t + ".view.len", ctx);
  }
  auto *first = ctx.irBuilder.CreatePtrToInt(elementAddress(block, lower, ctx),
                                             i64Type(ctx), "view.first");
  auto *store = ctx.irBuilder.CreateStore(first, slots.base);
  markOptimized(store, "T2: view of the source span, no allocation or copy");
  ctx.irBuilder.CreateStore(ctx.irBuilder.CreateSub(upper, lower, "view.count"),
                            slots.len);
  return store;
}

// ---------------------------------------------------------------------------
// Loops
// ---------------------------------------------------------------------------

/*
 * for (X : L .. U by S) B
 *
 * L, U and S are evaluated once, in that order (S defaults to 1); S == 0 is a
 * run-time error. A hidden counter starts at L. Before each iteration the loop
 * continues while counter < U (S > 0) or counter > U (S < 0); a bound on the
 * wrong side of L runs no iteration. The body sees X = counter; assigning X
 * does not change the counter. The counter advances by S unless that
 * overflows, which ends the loop. After the loop X holds the last value it
 * was given, so a loop that never runs leaves X unchanged.
 */
llvm::Value *CodeGenVisitor::generate(ASTForRangeStmt *node) {
  LOG_S(1) << "Generating code for " << *node;
  auto &ctx = *ctx_;
  llvm::Function *fn = ctx.irBuilder.GetInsertBlock()->getParent();

  llvm::Value *lower = dispatch(node->getLower());
  llvm::Value *upper = dispatch(node->getUpper());
  llvm::Value *step = node->hasStep() ? dispatch(node->getStep()) : int64(ctx, 1);
  if (lower == nullptr || upper == nullptr || step == nullptr) {
    throw InternalError("failed to generate bitcode for the range bounds");
  }
  flushTemporaries();

  if (node->hasStep() && RuleToggles::enabled("range-step-check")) {
    auto *nonZero = ctx.irBuilder.CreateICmpNE(step, int64(ctx, 0), "step.nonzero");
    emitRuntimeCheck(nonZero,
                     runtimeError(ctx.stepErrorIntrinsic, "_top_step_error", 1),
                     {int64(ctx, node->getLine())}, "range.step");
  }

  auto binder = ctx.namedValues.find(node->getBinder()->getName());
  if (binder == ctx.namedValues.end()) {
    throw InternalError("range binder '" + node->getBinder()->getName() +
                        "' has no storage");
  }
  auto *counter = entryAlloca(fn, "range.counter", ctx);
  ctx.irBuilder.CreateStore(lower, counter);

  ctx.labelNum++;
  std::string n = std::to_string(ctx.labelNum);
  auto *header = llvm::BasicBlock::Create(ctx.llvmContext, "range.header" + n, fn);
  auto *body = llvm::BasicBlock::Create(ctx.llvmContext, "range.body" + n, fn);
  auto *latch = llvm::BasicBlock::Create(ctx.llvmContext, "range.latch" + n, fn);
  auto *advance = llvm::BasicBlock::Create(ctx.llvmContext, "range.advance" + n, fn);
  auto *exit = llvm::BasicBlock::Create(ctx.llvmContext, "range.exit" + n, fn);
  ctx.irBuilder.CreateBr(header);

  // header: is there another value to visit?
  ctx.irBuilder.SetInsertPoint(header);
  auto *current = ctx.irBuilder.CreateLoad(i64Type(ctx), counter, "range.i");
  auto *ascending = ctx.irBuilder.CreateICmpSGT(step, int64(ctx, 0), "range.up");
  auto *belowEnd = ctx.irBuilder.CreateICmpSLT(current, upper, "range.below");
  auto *aboveEnd = ctx.irBuilder.CreateICmpSGT(current, upper, "range.above");
  auto *more = ctx.irBuilder.CreateSelect(ascending, belowEnd, aboveEnd, "range.more");
  ctx.irBuilder.CreateCondBr(more, body, exit);

  // body: bind X, run B
  ctx.irBuilder.SetInsertPoint(body);
  ctx.irBuilder.CreateStore(current, binder->second);
  if (dispatch(node->getBody()) == nullptr) {
    throw InternalError("failed to generate bitcode for the range loop body");
  }
  ctx.irBuilder.CreateBr(latch);

  // latch: counter + S, stopping instead of wrapping past the int range
  ctx.irBuilder.SetInsertPoint(latch);
  auto *last = ctx.irBuilder.CreateLoad(i64Type(ctx), counter, "range.i");
  auto *sum = ctx.irBuilder.CreateBinaryIntrinsic(
      llvm::Intrinsic::sadd_with_overflow, last, step, nullptr, "range.sum");
  auto *next = ctx.irBuilder.CreateExtractValue(sum, 0, "range.next");
  auto *overflow = ctx.irBuilder.CreateExtractValue(sum, 1, "range.overflow");
  ctx.irBuilder.CreateCondBr(overflow, exit, advance);

  ctx.irBuilder.SetInsertPoint(advance);
  ctx.irBuilder.CreateStore(next, counter);
  ctx.irBuilder.CreateBr(header);

  ctx.irBuilder.SetInsertPoint(exit);
  return ctx.irBuilder.CreateCall(ctx.nop);
}

/*
 * for (X : E) B, with E : borrow&Seq(T)
 *
 * E is evaluated once, to the address of the slot that holds the sequence
 * (`&s`, or a formal that holds such an address); the sequence and its
 * length are read once. Each iteration stores element k into X and runs B.
 * X receives the element's value and owns nothing: when T owns, the element
 * is still the sequence's, so no destroy is ever emitted for X.
 */
llvm::Value *CodeGenVisitor::generate(ASTForEachStmt *node) {
  LOG_S(1) << "Generating code for " << *node;
  auto &ctx = *ctx_;
  llvm::Function *fn = ctx.irBuilder.GetInsertBlock()->getParent();

  auto binder = ctx.namedValues.find(node->getBinder()->getName());
  if (binder == ctx.namedValues.end()) {
    throw InternalError("loop binder '" + node->getBinder()->getName() +
                        "' has no storage");
  }

  // Element k is word k + 1 of a block or, for a view (Deliverable 5, T2),
  // word k of the viewed span.
  llvm::Value *first = nullptr; // a view's span, or nullptr for a block
  llvm::Value *block = nullptr;
  llvm::Value *len = nullptr;
  if (const ViewSlots *view = viewOf(node)) {
    first = ctx.irBuilder.CreateIntToPtr(
        ctx.irBuilder.CreateLoad(i64Type(ctx), view->base, "view.base"),
        ptrType(ctx), "view.ptr");
    len = ctx.irBuilder.CreateLoad(i64Type(ctx), view->len, "view.len");
  } else {
    llvm::Value *subject = dispatch(node->getSubject());
    if (subject == nullptr) {
      throw InternalError("failed to generate bitcode for the iterated sequence");
    }
    flushTemporaries();
    auto *slot = ctx.irBuilder.CreateIntToPtr(subject, ptrType(ctx), "each.slot");
    auto *seq = ctx.irBuilder.CreateLoad(i64Type(ctx), slot, "each.seq");
    block = seqBlock(seq, ctx);
    len = seqLength(block, ctx);
  }
  auto *counter = entryAlloca(fn, "each.index", ctx);
  ctx.irBuilder.CreateStore(int64(ctx, 0), counter);

  ctx.labelNum++;
  std::string n = std::to_string(ctx.labelNum);
  auto *header = llvm::BasicBlock::Create(ctx.llvmContext, "each.header" + n, fn);
  auto *body = llvm::BasicBlock::Create(ctx.llvmContext, "each.body" + n, fn);
  auto *latch = llvm::BasicBlock::Create(ctx.llvmContext, "each.latch" + n, fn);
  auto *exit = llvm::BasicBlock::Create(ctx.llvmContext, "each.exit" + n, fn);
  ctx.irBuilder.CreateBr(header);

  ctx.irBuilder.SetInsertPoint(header);
  auto *k = ctx.irBuilder.CreateLoad(i64Type(ctx), counter, "each.k");
  auto *more = ctx.irBuilder.CreateICmpSLT(k, len, "each.more");
  ctx.irBuilder.CreateCondBr(more, body, exit);

  ctx.irBuilder.SetInsertPoint(body);
  auto *element = ctx.irBuilder.CreateLoad(
      i64Type(ctx),
      first != nullptr
          ? ctx.irBuilder.CreateInBoundsGEP(i64Type(ctx), first, {k},
                                            "view.elem.addr")
          : elementAddress(block, k, ctx),
      "each.elem");
  if (first != nullptr) {
    markOptimized(element, "T2: view element, no copy");
  }
  ctx.irBuilder.CreateStore(element, binder->second);
  if (dispatch(node->getBody()) == nullptr) {
    throw InternalError("failed to generate bitcode for the loop body");
  }
  ctx.irBuilder.CreateBr(latch);

  ctx.irBuilder.SetInsertPoint(latch);
  auto *k2 = ctx.irBuilder.CreateLoad(i64Type(ctx), counter, "each.k");
  ctx.irBuilder.CreateStore(
      ctx.irBuilder.CreateNSWAdd(k2, int64(ctx, 1), "each.next"), counter);
  ctx.irBuilder.CreateBr(header);

  ctx.irBuilder.SetInsertPoint(exit);
  return ctx.irBuilder.CreateCall(ctx.nop);
}

// ---------------------------------------------------------------------------
// Lambdas
// ---------------------------------------------------------------------------

/*
 * A lambda is compiled to an internal function and given a slot in
 * _top_ftable after the named functions, so as a value it is a table index,
 * exactly like a function name, and every call through a variable reaches it
 * the usual way.
 *
 * A lambda that names a parameter of an enclosing lambda captures it. Its
 * function takes the closure record as an extra first argument, and its value
 * is the address of that record: [table index | captured values...]. Because
 * a record's address is never below the table size, a call can tell the two
 * apart (emitIndirectCall). Records are made by the runtime, which releases
 * them all at exit: a function value is Copy, so no owner frees it earlier.
 */
void CodeGenVisitor::declareLambdas(ASTProgram *program) {
  auto &ctx = *ctx_;
  std::vector<FoundLambda> found;
  collectLambdas(program, {}, found);

  int next = static_cast<int>(ctx.functionIndex.size());
  for (auto &f : found) {
    ctx.lambdaIndex[f.lambda] = next++;
    ctx.lambdaCaptures[f.lambda] = f.captures;
    bool closure = !f.captures.empty();
    ctx.hasClosures = ctx.hasClosures || closure;

    auto params = f.lambda->getParams();
    std::vector<llvm::Type *> formals(params.size() + (closure ? 1 : 0),
                                      i64Type(ctx));
    auto *fnTy = llvm::FunctionType::get(i64Type(ctx), formals, false);
    auto *fn = llvm::Function::Create(
        fnTy, llvm::Function::InternalLinkage,
        "lambda." + std::to_string(f.lambda->getLine()) + "." +
            std::to_string(f.lambda->getColumn()),
        ctx.module.get());
    auto arg = fn->arg_begin();
    if (closure) {
      (arg++)->setName("closure");
    }
    for (auto *p : params) {
      (arg++)->setName(p->getName());
    }
    ctx.lambdaFns[f.lambda] = fn;
  }
}

void CodeGenVisitor::generateLambdaBodies() {
  auto &ctx = *ctx_;
  std::vector<std::pair<int, const ASTLambdaExpr *>> order;
  for (auto &[lambda, index] : ctx.lambdaIndex) {
    order.emplace_back(index, lambda);
  }
  std::sort(order.begin(), order.end());

  for (auto &[index, lambda] : order) {
    auto *node = const_cast<ASTLambdaExpr *>(lambda);
    llvm::Function *fn = ctx.lambdaFns.at(lambda);
    const auto &captures = ctx.lambdaCaptures.at(lambda);
    auto *entry = llvm::BasicBlock::Create(ctx.llvmContext, "entry", fn);
    ctx.irBuilder.SetInsertPoint(entry);
    ctx.namedValues.clear();
    viewSlots_.clear();

    auto arg = fn->arg_begin();
    if (!captures.empty()) {
      // Unpack the captured values into locals of the same names.
      auto *record = ctx.irBuilder.CreateIntToPtr(&*arg++, ptrType(ctx),
                                                  "closure.record");
      for (std::size_t c = 0; c < captures.size(); ++c) {
        auto *slot = ctx.irBuilder.CreateInBoundsGEP(
            i64Type(ctx), record, {int64(ctx, static_cast<int64_t>(c) + 1)},
            "capture.addr");
        auto *value = ctx.irBuilder.CreateLoad(i64Type(ctx), slot,
                                               captures[c] + ".captured");
        auto *local = entryAlloca(fn, captures[c], ctx);
        ctx.irBuilder.CreateStore(value, local);
        ctx.namedValues[captures[c]] = local;
      }
    }
    for (auto *param : node->getParams()) {
      auto *local = entryAlloca(fn, param->getName(), ctx);
      ctx.irBuilder.CreateStore(&*arg++, local);
      ctx.namedValues[param->getName()] = local;
    }

    llvm::Value *result = dispatch(node->getBody());
    if (result == nullptr) {
      throw InternalError("failed to generate bitcode for a lambda body");
    }
    flushTemporaries();
    ctx.irBuilder.CreateRet(result);
    llvm::verifyFunction(*fn);
  }
}

llvm::Value *CodeGenVisitor::generate(ASTLambdaExpr *node) {
  LOG_S(1) << "Generating code for " << *node;
  auto &ctx = *ctx_;
  auto index = ctx.lambdaIndex.find(node);
  if (index == ctx.lambdaIndex.end()) {
    throw InternalError("lambda was not declared before code generation");
  }
  const auto &captures = ctx.lambdaCaptures.at(node);
  if (captures.empty()) {
    return int64(ctx, index->second);
  }

  if (ctx.closureNewFun == nullptr) {
    auto *fnTy = llvm::FunctionType::get(ptrType(ctx), {i64Type(ctx)}, false);
    ctx.closureNewFun = llvm::Function::Create(
        fnTy, llvm::Function::ExternalLinkage, "_top_closure_new",
        ctx.module.get());
  }
  auto words = static_cast<int64_t>(captures.size()) + 1;
  auto *record = ctx.irBuilder.CreateCall(ctx.closureNewFun,
                                          {int64(ctx, words)}, "closure.new");
  ctx.irBuilder.CreateStore(int64(ctx, index->second), record);
  for (std::size_t c = 0; c < captures.size(); ++c) {
    auto local = ctx.namedValues.find(captures[c]);
    if (local == ctx.namedValues.end()) {
      throw InternalError("captured name '" + captures[c] + "' is not in scope");
    }
    auto *value = ctx.irBuilder.CreateLoad(i64Type(ctx), local->second,
                                           captures[c]);
    auto *slot = ctx.irBuilder.CreateInBoundsGEP(
        i64Type(ctx), record, {int64(ctx, static_cast<int64_t>(c) + 1)},
        "capture.addr");
    ctx.irBuilder.CreateStore(value, slot);
  }
  return ctx.irBuilder.CreatePtrToInt(record, i64Type(ctx), "closure.value");
}

llvm::Value *
CodeGenVisitor::emitIndirectCall(llvm::Value *funVal,
                                 const std::vector<llvm::Value *> &args) {
  auto &ctx = *ctx_;
  llvm::Function *fn = ctx.irBuilder.GetInsertBlock()->getParent();
  auto *tableTy = ctx.topFunctionTable->getValueType();

  auto callThrough = [&](llvm::Value *index, llvm::Value *closure) {
    auto *gep = ctx.irBuilder.CreateInBoundsGEP(
        tableTy, ctx.topFunctionTable, {int64(ctx, 0), index},
        "function.table.slot");
    auto *target = ctx.irBuilder.CreateLoad(ptrType(ctx), gep, "function.ptr");
    std::vector<llvm::Value *> actuals;
    if (closure != nullptr) {
      actuals.push_back(closure);
    }
    actuals.insert(actuals.end(), args.begin(), args.end());
    std::vector<llvm::Type *> types(actuals.size(), i64Type(ctx));
    auto *fnTy = llvm::FunctionType::get(i64Type(ctx), types, false);
    return ctx.irBuilder.CreateCall(fnTy, target, actuals, "call.result");
  };

  ctx.labelNum++;
  std::string n = std::to_string(ctx.labelNum);
  auto *plainBB = llvm::BasicBlock::Create(ctx.llvmContext, "call.index" + n, fn);
  auto *closureBB = llvm::BasicBlock::Create(ctx.llvmContext, "call.closure" + n, fn);
  auto *mergeBB = llvm::BasicBlock::Create(ctx.llvmContext, "call.merge" + n, fn);
  auto *isIndex = ctx.irBuilder.CreateICmpULT(
      funVal, int64(ctx, ctx.functionTableSize), "call.is.index");
  ctx.irBuilder.CreateCondBr(isIndex, plainBB, closureBB);

  ctx.irBuilder.SetInsertPoint(plainBB);
  auto *plainResult = callThrough(funVal, nullptr);
  ctx.irBuilder.CreateBr(mergeBB);

  ctx.irBuilder.SetInsertPoint(closureBB);
  auto *record = ctx.irBuilder.CreateIntToPtr(funVal, ptrType(ctx), "closure.record");
  auto *index = ctx.irBuilder.CreateLoad(i64Type(ctx), record, "closure.index");
  auto *closureResult = callThrough(index, funVal);
  ctx.irBuilder.CreateBr(mergeBB);

  ctx.irBuilder.SetInsertPoint(mergeBB);
  auto *result = ctx.irBuilder.CreatePHI(i64Type(ctx), 2, "call.value");
  result->addIncoming(plainResult, plainBB);
  result->addIncoming(closureResult, closureBB);
  return result;
}
