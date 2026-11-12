#include "BorrowChecker.h"
#include "RuleToggles.h"
#include "../SemanticLogging.h"

#include "ASTAssignStmt.h"
#include "ASTBinaryExpr.h"
#include "ASTBlockStmt.h"
#include "ASTBorrowExpr.h"
#include "ASTCaseArm.h"
#include "ASTCaseStmt.h"
#include "ASTDeRefExpr.h"
#include "ASTErrorStmt.h"
#include "ASTFunAppExpr.h"
#include "ASTFunction.h"
#include "ASTIfStmt.h"
#include "ASTOutputStmt.h"
#include "ASTProgram.h"
#include "ASTReturnStmt.h"
#include "ASTSumCtorExpr.h"
#include "ASTVariableExpr.h"
#include "ASTWhileStmt.h"
#include "ASTForEachStmt.h"
#include "ASTForRangeStmt.h"
#include "ASTLambdaExpr.h"
#include "ASTSeqExpr.h"
#include "ASTSeqIndexExpr.h"
#include "ASTSeqLengthExpr.h"
#include "ASTSeqSliceExpr.h"
#include "OwnershipClassifier.h"
#include "OwnershipTypeRules.h"
#include "TopSeq.h"
#include "ReferenceMode.h"
#include "ReferenceType.h"
#include "SymbolTable.h"
#include "TopVar.h"
#include "TypeInference.h"

#include <algorithm>
#include <sstream>
#include <tuple>
#include <utility>

std::vector<BorrowChecker::BorrowTraceEvent> BorrowChecker::lastTrace;
std::vector<BorrowChecker::BorrowProvenanceEvent>
    BorrowChecker::lastProvenance;

namespace {

std::string repr(const ASTNode *node) {
  std::ostringstream oss;
  oss << *node;
  return oss.str();
}

std::string calleeName(ASTFunAppExpr *call) {
  if (auto *var = dynamic_cast<ASTVariableExpr *>(call->getFunction())) {
    return var->getName();
  }
  return repr(call->getFunction());
}

bool isBorrow(ASTExpr *e) { return dynamic_cast<ASTBorrowExpr *>(e) != nullptr; }

void rejectPosition(int line, const char *where) {
  std::ostringstream oss;
  oss << "Borrow error on line " << line << ": borrow expression " << where
      << "\n";
  RuleToggles::reject("borrow-position", oss.str());
}

void rejectNotArgument(ASTBorrowExpr *element) {
  std::ostringstream oss;
  oss << "Borrow error on line " << element->getLine()
      << ": borrow expression must be an immediate function argument"
         " — storing a borrow in a variable or using it in any other"
         " position is not permitted";
  RuleToggles::reject("borrow-position", oss.str());
}

} // namespace

// ===========================================================================
// check(): before types, `&x` only as a call argument
// ===========================================================================

// Pre-order: approve every direct borrow actual before its endVisit fires.
bool BorrowChecker::visit(ASTFunAppExpr *element) {
  auto actuals = element->getActuals();
  for (std::size_t index = 0; index < actuals.size(); ++index) {
    if (auto *borrow = dynamic_cast<ASTBorrowExpr *>(actuals[index])) {
      approvedBorrows.insert(borrow);
      addProvenance(provenance,
                    {BorrowProvenanceEvent::Kind::Direct, borrow->getLine(),
                     borrow->getColumn(), repr(borrow), 0, element->getLine(),
                     element->getColumn(), repr(borrow), calleeName(element),
                     index});
    }
  }
  return true;
}

// Positions that are never a call argument, named in the diagnostic. Checked
// on entry, before the borrow operand's own endVisit reports the general rule.
bool BorrowChecker::visit(ASTBinaryExpr *element) {
  if (isBorrow(element->getLeft()) || isBorrow(element->getRight())) {
    rejectPosition(element->getLine(),
                   "cannot be used in arithmetic or relational expression");
  }
  return true;
}

bool BorrowChecker::visit(ASTOutputStmt *element) {
  if (isBorrow(element->getArg())) {
    rejectPosition(element->getLine(), "cannot be the argument of 'output'");
  }
  return true;
}

bool BorrowChecker::visit(ASTErrorStmt *element) {
  if (isBorrow(element->getArg())) {
    rejectPosition(element->getLine(), "cannot be the argument of 'error'");
  }
  return true;
}

bool BorrowChecker::visit(ASTReturnStmt *element) {
  if (isBorrow(element->getArg())) {
    rejectPosition(element->getLine(), "cannot appear in a 'return' statement");
  }
  return true;
}

/* Borrowed iteration: for (e : &s).
 *
 * Before SOP a borrow could only be a call argument. Iterating a borrowed
 * sequence is the second position where lending is the point, so the subject
 * is approved on the way in, exactly as a direct call actual is. Whether the
 * subject actually owns a sequence is a question about its mode, read off a
 * solved type, and so is not asked here.
 */
bool BorrowChecker::visit(ASTForEachStmt *element) {
  if (auto *borrow = dynamic_cast<ASTBorrowExpr *>(element->getSubject())) {
    approvedBorrows.insert(borrow);
  }
  return true;
}

void BorrowChecker::endVisit(ASTBorrowExpr *element) {
  bool approved = approvedBorrows.count(element) > 0;
  trace.push_back(
      {element->getLine(), element->getColumn(), repr(element), approved});
  if (!approved) {
    lastTrace = trace;
    rejectNotArgument(element);
  }
}

void BorrowChecker::check(ASTProgram *p) {
  SEMANTIC_LOG(1, "borrow-direct") << "start";
  BorrowChecker checker;
  p->accept(&checker);
  publish(std::move(checker.trace), std::move(checker.provenance));
  SEMANTIC_LOG(1, "borrow-direct") << "complete events=" << lastTrace.size();
}

// ===========================================================================
// checkPositions(): after summaries, borrow-derived values and aliases
// ===========================================================================

class BorrowChecker::PositionWalk {
public:
  PositionWalk(SymbolTable *sym, TypeInference *types,
               FunctionEffectSummaries *effects)
      : sym(sym), types(types), effects(effects) {}

  void checkFunction(ASTFunction *f) {
    current = f;
    aliasNames.clear();
    loopAliases.clear();
    loopAliasBinders.clear();
    requirements[f->getDecl()].assign(
        f->getFormals().size(), FunctionEffectSummaries::FormalRequirement{});
    for (auto *stmt : f->getStmts()) {
      collectLoopAliasBinders(stmt);
    }
    for (auto *stmt : f->getStmts()) {
      checkStmt(stmt);
    }
  }

  Requirements requirements;
  std::vector<BorrowTraceEvent> trace;
  std::vector<BorrowProvenanceEvent> provenance;

private:
  // The position an expression is evaluated in. Taken: its value is used
  // (assigned, returned, passed, placed, computed with). Argument: a direct
  // call actual, where a borrow-derived value may flow. Reborrow, Deref, and
  // Scrutinee: under `&`, under `*`, and as a `case *` scrutinee, where an
  // alias is only looked at. Inspect (SOP): the operand of `#`, or the
  // sequence of `s[i]` or `s[i:j]`, which is read through and not taken,
  // so `#*p` and `(*p)[0]` do not move the sequence out of the borrow.
  enum class Ctx { Taken, Argument, Reborrow, Deref, Scrutinee, Inspect };

  struct BorrowOrigin {
    bool derived = false;
    bool hasConcreteOrigin = false;
    int line = 0;
    int column = 0;
    std::string expr;
    int hop = 0;
  };

  SymbolTable *sym;
  TypeInference *types;
  FunctionEffectSummaries *effects;
  ASTFunction *current = nullptr;
  /// Names of alias binders in scope (the arms being checked).
  std::set<std::string> aliasNames;
  /// SOP: binders of the borrowed loops being checked whose element type
  /// owns. The binder holds the element's value, but the sequence still owns
  /// it: like an alias binder of `case *p`, it may be lent (&e), read through
  /// (*e), or inspected (#e, e[i]), never taken or passed by value.
  std::set<std::string> loopAliases;
  /// SOP: every name some borrowed loop over owned elements binds in the
  /// current function, with that loop's line. Outside such a loop the name
  /// holds an element whose owner may since have released it, so it may not
  /// be used there at all.
  std::map<std::string, int> loopAliasBinders;

  bool bindsOwnedElements(ASTForEachStmt *each) {
    auto binderType =
        types->getInferredType(each->getBinder(), current->getDecl());
    return OwnershipClassifier::classifyType(binderType.get()) ==
           OwnershipClass::Own;
  }

  void collectLoopAliasBinders(ASTNode *node) {
    if (auto *each = dynamic_cast<ASTForEachStmt *>(node)) {
      if (bindsOwnedElements(each)) {
        loopAliasBinders.emplace(each->getBinder()->getName(), each->getLine());
      }
    }
    for (auto &child : node->getChildren()) {
      collectLoopAliasBinders(child.get());
    }
  }

  void checkStmt(ASTStmt *stmt) {
    // SOP: a range loop is a while over int bounds.
    if (auto *range = dynamic_cast<ASTForRangeStmt *>(stmt)) {
      checkExpr(range->getLower(), Ctx::Taken);
      checkExpr(range->getUpper(), Ctx::Taken);
      if (range->hasStep()) {
        checkExpr(range->getStep(), Ctx::Taken);
      }
      checkStmt(range->getBody());
      return;
    }
    // SOP: a borrowed loop lends its sequence for the whole body.
    if (auto *each = dynamic_cast<ASTForEachStmt *>(stmt)) {
      checkForEach(each);
      return;
    }
    if (auto *assign = dynamic_cast<ASTAssignStmt *>(stmt)) {
      if (auto *target = dynamic_cast<ASTDeRefExpr *>(assign->getLHS())) {
        // Write-through: the *slot* is taken over, so it must be Copy.
        checkDerefTaken(target, "overwrite");
        checkExpr(target->getPtr(), Ctx::Deref);
      } else {
        checkExpr(assign->getLHS(), Ctx::Taken);
      }
      checkExpr(assign->getRHS(), Ctx::Taken, "assignment");
      return;
    }
    checkTopStmt(stmt);
  }

  void checkForEach(ASTForEachStmt *each) {
    auto *subject = each->getSubject();
    if (auto *borrow = dynamic_cast<ASTBorrowExpr *>(subject)) {
      // `&s` is the iterable: approved here as a call actual is, and recorded
      // as a loop borrow, which lasts until the loop ends rather than until a
      // call returns.
      checkExpr(borrow->getVar(), Ctx::Reborrow);
      trace.push_back(
          {borrow->getLine(), borrow->getColumn(), repr(borrow), true});
      addProvenance(provenance,
                    {BorrowProvenanceEvent::Kind::Loop, borrow->getLine(),
                     borrow->getColumn(), repr(borrow), 0, each->getLine(),
                     each->getColumn(), repr(borrow), "", 0});
    } else {
      // A formal that already holds a borrow is lent on to the loop.
      checkExpr(subject, Ctx::Argument);
    }

    // The binder holds the element. When the element owns, the sequence
    // still owns it and the binder is an alias for the body. An element
    // type that is still a variable is iterated by value, which is sound only
    // for Copy elements: the call decides.
    auto binderType =
        types->getInferredType(each->getBinder(), current->getDecl());
    if (OwnershipTypeRules::classDependsOnInstantiation(binderType.get())) {
      requireElements(subject, FunctionEffectSummaries::ElementsIterated,
                      each->getLine());
    }
    auto saved = loopAliases;
    auto savedAliases = aliasNames;
    const auto &name = each->getBinder()->getName();
    aliasNames.erase(name);
    if (bindsOwnedElements(each)) {
      loopAliases.insert(name);
    } else {
      loopAliases.erase(name);
    }
    checkStmt(each->getBody());
    loopAliases = saved;
    aliasNames = savedAliases;
  }

  void checkTopStmt(ASTStmt *stmt) {
    if (auto *caseStmt = dynamic_cast<ASTCaseStmt *>(stmt)) {
      // `case *e` borrows; `case v` on an alias binder would consume it.
      auto *scrutinee = caseStmt->getCaseExpr();
      bool borrowed = dynamic_cast<ASTDeRefExpr *>(scrutinee) != nullptr;
      checkExpr(scrutinee, borrowed ? Ctx::Scrutinee : Ctx::Taken);
      for (auto *arm : caseStmt->getArms()) {
        // Every binding of the arm shadows an enclosing binding of the same
        // name for the arm's body. Under a borrowed scrutinee an Own-typed
        // binding names a payload the caller still owns: an alias. Binders are
        // tracked by name and arm because uses resolve by name.
        auto saved = aliasNames;
        auto savedLoopAliases = loopAliases;
        auto savedLoopBinders = loopAliasBinders;
        for (auto *binding : arm->getBindings()) {
          // The arm's binding shadows any loop binder of the same name.
          loopAliases.erase(binding->getName());
          loopAliasBinders.erase(binding->getName());
          auto type = types->getInferredType(binding);
          if (borrowed && OwnershipClassifier::classifyType(type.get()) ==
                              OwnershipClass::Own) {
            aliasNames.insert(binding->getName());
            SEMANTIC_LOG(2, "alias-check")
                << "function=" << current->getName()
                << " alias-binder=" << binding->getName()
                << " line=" << caseStmt->getLine();
          } else {
            aliasNames.erase(binding->getName());
          }
        }
        checkStmt(arm->getBody());
        aliasNames = saved;
        loopAliases = savedLoopAliases;
        loopAliasBinders = savedLoopBinders;
      }
      return;
    }
    if (auto *block = dynamic_cast<ASTBlockStmt *>(stmt)) {
      for (auto *s : block->getStmts()) {
        checkStmt(s);
      }
      return;
    }
    if (auto *ifStmt = dynamic_cast<ASTIfStmt *>(stmt)) {
      checkExpr(ifStmt->getCondition(), Ctx::Taken);
      checkStmt(ifStmt->getThen());
      if (ifStmt->getElse() != nullptr) {
        checkStmt(ifStmt->getElse());
      }
      return;
    }
    if (auto *whileStmt = dynamic_cast<ASTWhileStmt *>(stmt)) {
      checkExpr(whileStmt->getCondition(), Ctx::Taken);
      checkStmt(whileStmt->getBody());
      return;
    }
    if (auto *ret = dynamic_cast<ASTReturnStmt *>(stmt)) {
      checkExpr(ret->getArg(), Ctx::Taken, "return");
      return;
    }
    // output, error: the value is taken. (A borrow-derived int operand is a
    // type error before this pass, so these are not escape sinks.)
    for (auto &child : stmt->getChildren()) {
      if (auto *e = dynamic_cast<ASTExpr *>(child.get())) {
        checkExpr(e, Ctx::Taken);
      }
    }
  }

  /* \p escapeSink names the position if a borrow-derived value may not flow
   * into it (checked after the expression's own operands). */
  void checkExpr(ASTExpr *expr, Ctx ctx, const char *escapeSink = nullptr) {
    if (auto *var = dynamic_cast<ASTVariableExpr *>(expr)) {
      if ((ctx == Ctx::Taken || ctx == Ctx::Argument) &&
          aliasNames.count(var->getName()) > 0) {
        std::ostringstream oss;
        oss << "Ownership error on line " << var->getLine() << ": '"
            << var->getName()
            << "' is bound by matching a borrowed value and can only be "
               "reborrowed (&"
            << var->getName() << ").";
        RuleToggles::reject("alias-binder", oss.str());
      }
      if ((ctx == Ctx::Taken || ctx == Ctx::Argument) &&
          loopAliases.count(var->getName()) > 0) {
        std::ostringstream oss;
        oss << "Ownership error on line " << var->getLine() << ": '"
            << var->getName()
            << "' is a loop binder over owned elements: it names an element "
               "the sequence still owns, so it may not be taken by value; "
               "lend it (&"
            << var->getName() << ") or read through it.";
        RuleToggles::reject("loop-binder-escape", oss.str());
      }
      auto bound = loopAliasBinders.find(var->getName());
      if (bound != loopAliasBinders.end() &&
          loopAliases.count(var->getName()) == 0) {
        std::ostringstream oss;
        oss << "Ownership error on line " << var->getLine() << ": '"
            << var->getName()
            << "' is the binder of a borrowed loop over owned elements (line "
            << bound->second
            << ") and may be used only inside that loop's body.";
        RuleToggles::reject("loop-binder-scope", oss.str());
      }
    } else if (auto *index = dynamic_cast<ASTSeqIndexExpr *>(expr)) {
      // s[i] names one element. Taken by value it would be copied out of the
      // sequence, which an owned element cannot be: lend it (&s[i]) instead.
      checkExpr(index->getSeq(), Ctx::Inspect);
      checkExpr(index->getIndex(), Ctx::Taken);
      if (ctx == Ctx::Taken || ctx == Ctx::Argument) {
        checkElementTaken(index);
      }
    } else if (auto *slice = dynamic_cast<ASTSeqSliceExpr *>(expr)) {
      checkExpr(slice->getSeq(), Ctx::Inspect);
      if (slice->hasLower()) {
        checkExpr(slice->getLower(), Ctx::Taken);
      }
      if (slice->hasUpper()) {
        checkExpr(slice->getUpper(), Ctx::Taken);
      }
      // Owned elements are rejected by type (OwnershipTypeRules); elements
      // whose type is still a variable are the caller's to decide.
      auto sliceType = types->getInferredType(slice);
      if (auto *seq = dynamic_cast<TopSeq *>(sliceType.get())) {
        if (OwnershipTypeRules::classDependsOnInstantiation(
                seq->getElementType().get())) {
          requireElements(slice->getSeq(),
                          FunctionEffectSummaries::ElementsSliced,
                          slice->getLine());
        }
      }
    } else if (auto *length = dynamic_cast<ASTSeqLengthExpr *>(expr)) {
      checkExpr(length->getOperand(), Ctx::Inspect);
    } else if (auto *literal = dynamic_cast<ASTSeqExpr *>(expr)) {
      // An element lives in the sequence, which outlives the statement.
      for (auto *element : literal->getElements()) {
        checkExpr(element, Ctx::Taken, "sequence element");
      }
    } else if (auto *lambda = dynamic_cast<ASTLambdaExpr *>(expr)) {
      // A lambda body sees only its parameters and function names, so no
      // binder of the enclosing function is in scope there.
      auto savedAliases = aliasNames;
      auto savedLoopAliases = loopAliases;
      auto savedLoopBinders = loopAliasBinders;
      aliasNames.clear();
      loopAliases.clear();
      loopAliasBinders.clear();
      checkExpr(lambda->getBody(), Ctx::Taken, "lambda result");
      aliasNames = savedAliases;
      loopAliases = savedLoopAliases;
      loopAliasBinders = savedLoopBinders;
    } else if (auto *deref = dynamic_cast<ASTDeRefExpr *>(expr)) {
      if (ctx == Ctx::Taken || ctx == Ctx::Argument) {
        checkDerefTaken(deref, "move");
      }
      checkExpr(deref->getPtr(), Ctx::Deref);
    } else if (auto *borrow = dynamic_cast<ASTBorrowExpr *>(expr)) {
      checkExpr(borrow->getVar(), Ctx::Reborrow);
      bool approved = ctx == Ctx::Argument;
      trace.push_back(
          {borrow->getLine(), borrow->getColumn(), repr(borrow), approved});
      if (!approved) {
        rejectNotArgument(borrow); // LCOV_EXCL_LINE -- check() rejects it first
      }
    } else if (auto *call = dynamic_cast<ASTFunAppExpr *>(expr)) {
      checkExpr(call->getFunction(), Ctx::Taken);
      recordProvenance(call);
      for (auto *actual : call->getActuals()) {
        checkExpr(actual, Ctx::Argument);
      }
    } else if (auto *ctor = dynamic_cast<ASTSumCtorExpr *>(expr)) {
      // A payload lives in a heap box that outlives the call.
      for (auto *payload : ctor->getArgs()) {
        checkExpr(payload, Ctx::Taken, "constructor payload");
      }
    } else {
      // Arithmetic, alloc, input: every operand is taken.
      for (auto &child : expr->getChildren()) {
        if (auto *e = dynamic_cast<ASTExpr *>(child.get())) {
          checkExpr(e, Ctx::Taken);
        }
      }
    }

    if (escapeSink != nullptr && borrowOrigin(expr).derived) {
      std::ostringstream oss;
      oss << "Borrow error on line " << expr->getLine()
          << ": borrow-derived value " << repr(expr) << " escapes into "
          << escapeSink
          << "; a borrowed alias may only flow through immediate call "
             "arguments. Return or store a copy instead.";
      RuleToggles::reject("borrow-escape", oss.str());
    }
  }

  void recordProvenance(ASTFunAppExpr *call) {
    auto actuals = call->getActuals();
    for (std::size_t index = 0; index < actuals.size(); ++index) {
      auto *actual = actuals[index];
      if (auto *borrow = dynamic_cast<ASTBorrowExpr *>(actual)) {
        addProvenance(provenance,
                      {BorrowProvenanceEvent::Kind::Direct, borrow->getLine(),
                       borrow->getColumn(), repr(borrow), 0, call->getLine(),
                       call->getColumn(), repr(borrow), calleeName(call),
                       index});
        continue;
      }
      const auto origin = borrowOrigin(actual);
      if (origin.derived && origin.hasConcreteOrigin) {
        addProvenance(provenance,
                      {BorrowProvenanceEvent::Kind::Flow, origin.line,
                       origin.column, origin.expr, origin.hop, call->getLine(),
                       call->getColumn(), repr(actual), calleeName(call),
                       index});
      }
    }
  }

  /* Whether \p expr evaluates to a borrow: `&x`, or a call that returns (a
   * value derived from) one of its borrowed actuals. */
  BorrowOrigin borrowOrigin(ASTExpr *expr) const {
    if (auto *borrow = dynamic_cast<ASTBorrowExpr *>(expr)) {
      return {true, true, borrow->getLine(), borrow->getColumn(), repr(borrow),
              0};
    }
    auto *call = dynamic_cast<ASTFunAppExpr *>(expr);
    if (call == nullptr) {
      return {};
    }
    auto *calleeVar = dynamic_cast<ASTVariableExpr *>(call->getFunction());
    ASTDeclNode *calleeDecl =
        calleeVar != nullptr ? sym->getFunction(calleeVar->getName()) : nullptr;
    const auto *summary =
        calleeDecl != nullptr ? effects->get(calleeDecl) : nullptr;
    if (summary == nullptr ||
        (summary->returnOrigin !=
             FunctionEffectSummaries::ReturnOrigin::FromFormal &&
         summary->returnOrigin !=
             FunctionEffectSummaries::ReturnOrigin::BorrowFromFormal)) {
      return {};
    }
    int index = summary->returnFormalIndex;
    auto actuals = call->getActuals();
    if (index < 0 || static_cast<std::size_t>(index) >= actuals.size()) {
      return {}; // LCOV_EXCL_LINE -- defensive: formal index is always in range
    }
    auto origin = borrowOrigin(actuals[static_cast<std::size_t>(index)]);
    if (origin.derived) {
      origin.hop++;
    }
    return origin;
  }

  // SOP: `s[i]` in a position that takes the element's value. An owned
  // element is rejected here; one whose type is still a variable becomes a
  // requirement on the formal the sequence came from.
  void checkElementTaken(ASTSeqIndexExpr *index) {
    auto elementType = types->getInferredType(index);
    if (OwnershipTypeRules::classDependsOnInstantiation(elementType.get())) {
      requireElements(index->getSeq(), FunctionEffectSummaries::ElementTaken,
                      index->getLine());
      return;
    }
    if (OwnershipClassifier::classifyType(elementType.get()) !=
        OwnershipClass::Own) {
      return;
    }
    std::ostringstream oss;
    oss << "Ownership error on line " << index->getLine() << ": '"
        << repr(index) << "' is " << *elementType
        << ": an owned element may not be taken by value; borrow it (&"
        << repr(index) << ")";
    RuleToggles::reject("element-move-out", oss.str());
  }

  // SOP: record that the elements of the sequence \p seqExpr denotes must be
  // Copy, on the formal it is reached through: `q`, `&q`, or `*q`.
  void requireElements(ASTExpr *seqExpr, unsigned reason, int line) {
    ASTExpr *root = seqExpr;
    if (auto *borrow = dynamic_cast<ASTBorrowExpr *>(root)) {
      root = borrow->getVar();
    }
    if (auto *deref = dynamic_cast<ASTDeRefExpr *>(root)) {
      root = deref->getPtr();
    }
    auto *var = dynamic_cast<ASTVariableExpr *>(root);
    auto *decl = var != nullptr
                     ? sym->getLocal(var->getName(), current->getDecl())
                     : nullptr;
    auto formals = current->getFormals();
    for (std::size_t i = 0; i < formals.size(); ++i) {
      if (formals[i] == decl) {
        requirements[current->getDecl()][i].elementReasons |= reason;
        SEMANTIC_LOG(2, "alias-check")
            << "function=" << current->getName() << " formal=" << i
            << " requires=copy-elements line=" << line;
        return;
      }
    }
    std::ostringstream oss;
    oss << "Ownership error on line " << line
        << ": cannot tell whether the elements of '" << repr(seqExpr)
        << "' are owned; reach them through a formal parameter so the "
           "decision can be made where the function is called";
    RuleToggles::reject("element-undecidable", oss.str());
  }

  // `*e` in a position that takes the value (or, for `what == "overwrite"`,
  // the slot `*e` being replaced). Concretely Own: reject here. Still a type
  // variable: the caller decides, so record the requirement on the formal.
  void checkDerefTaken(ASTDeRefExpr *deref, const char *what) {
    auto type = types->getInferredType(deref);
    if (dynamic_cast<const TopVar *>(type.get()) != nullptr) {
      // Through an *owning* reference the referent can never be Own (alloc
      // payloads are Copy), so `**p` reads a Copy whatever a turns out to be.
      auto ptrType = std::dynamic_pointer_cast<ReferenceType>(
          types->getInferredType(deref->getPtr(), current->getDecl()));
      auto mode = ptrType != nullptr ? std::dynamic_pointer_cast<ReferenceMode>(
                                           ptrType->getMode())
                                     : nullptr;
      if (mode != nullptr && mode->getMode() == ReferenceMode::Mode::Own) {
        return;
      }
      require(deref->getPtr(), deref, what);
      return;
    }
    if (OwnershipClassifier::classifyType(type.get()) != OwnershipClass::Own) {
      return;
    }
    std::ostringstream oss;
    oss << "Ownership error on line " << deref->getLine() << ": ";
    bool overwrite = std::string(what) == "overwrite";
    if (overwrite) {
      oss << "cannot overwrite the owned value '" << repr(deref)
          << "' through a borrow.";
    } else {
      oss << "'" << repr(deref)
          << "' is an owned value reached through a borrow and cannot be moved "
             "out; reborrow it with & or build a copy.";
    }
    RuleToggles::reject(overwrite ? "alias-overwrite" : "alias-move-out",
                        oss.str());
  }

  void require(ASTExpr *operand, ASTDeRefExpr *deref, const char *what) {
    auto *var = dynamic_cast<ASTVariableExpr *>(operand);
    auto *decl = var != nullptr
                     ? sym->getLocal(var->getName(), current->getDecl())
                     : nullptr;
    auto formals = current->getFormals();
    for (std::size_t i = 0; i < formals.size(); ++i) {
      if (formals[i] == decl) {
        auto &requirement = requirements[current->getDecl()][i];
        requirement.kind = FunctionEffectSummaries::CopyRequirement::Referent;
        requirement.reasons |=
            std::string(what) == "overwrite"
                ? FunctionEffectSummaries::OverwritesThroughBorrow
                : FunctionEffectSummaries::MovesOutOfBorrow;
        SEMANTIC_LOG(2, "alias-check")
            << "function=" << current->getName() << " formal=" << i
            << " requires=referent-copy reason=" << what
            << " line=" << deref->getLine();
        return;
      }
    }
    // Not a formal: nobody can decide this later, so decide now.
    std::ostringstream oss;
    oss << "Ownership error on line " << deref->getLine()
        << ": cannot tell whether '" << repr(deref)
        << "' is an owned value; dereference a formal parameter directly so "
           "the decision can be made where the function is called.";
    RuleToggles::reject("alias-undecidable", oss.str());
  }
};

BorrowChecker::Requirements
BorrowChecker::checkPositions(ASTProgram *p, SymbolTable *sym,
                              TypeInference *types, OwnershipClassifier *,
                              FunctionEffectSummaries *effects) {
  SEMANTIC_LOG(1, "borrow-positions") << "start";
  PositionWalk walk(sym, types, effects);
  for (auto *f : p->getFunctions()) {
    walk.checkFunction(f);
  }
  publish(std::move(walk.trace), std::move(walk.provenance));
  SEMANTIC_LOG(1, "borrow-positions")
      << "complete events=" << lastTrace.size();
  return std::move(walk.requirements);
}

// ===========================================================================
// Results
// ===========================================================================

void BorrowChecker::addProvenance(std::vector<BorrowProvenanceEvent> &events,
                                  BorrowProvenanceEvent event) {
  for (const auto &existing : events) {
    if (existing.kind == event.kind && existing.originLine == event.originLine &&
        existing.originColumn == event.originColumn &&
        existing.hop == event.hop && existing.useLine == event.useLine &&
        existing.useColumn == event.useColumn &&
        existing.argumentIndex == event.argumentIndex &&
        existing.expression == event.expression &&
        existing.callee == event.callee) {
      return; // LCOV_EXCL_LINE -- defensive: one pass produces no exact-duplicate event
    }
  }
  events.push_back(std::move(event));
}

void BorrowChecker::publish(std::vector<BorrowTraceEvent> trace,
                            std::vector<BorrowProvenanceEvent> provenance) {
  std::sort(provenance.begin(), provenance.end(),
            [](const auto &left, const auto &right) {
              return std::tie(left.originLine, left.originColumn, left.hop,
                              left.useLine, left.useColumn, left.argumentIndex,
                              left.callee) <
                     std::tie(right.originLine, right.originColumn, right.hop,
                              right.useLine, right.useColumn,
                              right.argumentIndex, right.callee);
            });
  lastTrace = std::move(trace);
  lastProvenance = std::move(provenance);
}

const std::vector<BorrowChecker::BorrowTraceEvent> &
BorrowChecker::getLastTrace() {
  return lastTrace;
}

const std::vector<BorrowChecker::BorrowProvenanceEvent> &
BorrowChecker::getLastProvenance() {
  return lastProvenance;
}
