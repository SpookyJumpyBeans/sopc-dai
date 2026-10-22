#include "LambdaFlow.h"
#include "CubicSolverT.h"
#include "../SemanticLogging.h"

#include <vector>

namespace {

using LambdaSolver = CubicSolverT<ASTNode *, ASTLambdaExpr *>;

/* Walks the program with the scopes a name needs to resolve: the current
 * function's locals, then the parameters of the lambdas around the node. A
 * variable resolves to its declaration, so every use of a name shares one
 * solver variable, as in CFAnalyzer. */
class ScopedWalk : public ASTVisitor {
public:
  explicit ScopedWalk(SymbolTable *st) : symbols(st) {}

  bool visit(ASTFunction *element) override {
    function = element;
    lambdaScopes.clear();
    return true;
  }
  bool visit(ASTLambdaExpr *element) override {
    lambdaScopes.push_back(element->getParams());
    onLambda(element);
    return true;
  }
  void endVisit(ASTLambdaExpr *) override { lambdaScopes.pop_back(); }

protected:
  SymbolTable *symbols;
  ASTFunction *function = nullptr;
  std::vector<std::vector<ASTDeclNode *>> lambdaScopes;

  virtual void onLambda(ASTLambdaExpr *) {}

  ASTNode *canonical(ASTNode *n) const {
    auto *ve = dynamic_cast<ASTVariableExpr *>(n);
    if (ve == nullptr) {
      return n;
    }
    for (auto scope = lambdaScopes.rbegin(); scope != lambdaScopes.rend();
         ++scope) {
      for (auto *param : *scope) {
        if (param->getName() == ve->getName()) {
          return param;
        }
      }
    }
    if (function != nullptr) {
      if (auto *local = symbols->getLocal(ve->getName(), function->getDecl())) {
        return local;
      }
    }
    if (auto *fn = symbols->getFunction(ve->getName())) {
      return fn;
    }
    return n; // LCOV_EXCL_LINE -- every name resolved in symbol processing
  }
};

/* Phase 1: every lambda, with the solver variable of its body. */
class LambdaCollector : public ScopedWalk {
public:
  using ScopedWalk::ScopedWalk;
  std::vector<ASTLambdaExpr *> lambdas;
  std::map<ASTLambdaExpr *, ASTNode *> body;

protected:
  void onLambda(ASTLambdaExpr *element) override {
    lambdas.push_back(element);
    body[element] = canonical(element->getBody());
  }
};

/* Phase 2: the constraints. */
class ConstraintWalk : public ScopedWalk {
public:
  ConstraintWalk(SymbolTable *st, LambdaSolver &solver,
                 const LambdaCollector &lambdas,
                 const std::map<ASTFunAppExpr *, std::set<ASTFunction *>>
                     &namedTargets)
      : ScopedWalk(st), solver(solver), lambdas(lambdas),
        namedTargets(namedTargets) {}

  std::vector<std::pair<ASTFunAppExpr *, ASTNode *>> calls;

  bool visit(ASTAssignStmt *element) override {
    if (dynamic_cast<ASTVariableExpr *>(element->getLHS()) != nullptr) {
      solver.addSubseteqConstraint(canonical(element->getRHS()),
                                   canonical(element->getLHS()));
    }
    return true;
  }

  bool visit(ASTFunAppExpr *element) override {
    auto actuals = element->getActuals();
    ASTNode *callee = canonical(element->getFunction());
    calls.push_back({element, callee});

    // Named targets: their formals receive what the actuals hold, and the
    // call receives what they return.
    auto named = namedTargets.find(element);
    if (named != namedTargets.end()) {
      for (auto *f : named->second) {
        auto formals = f->getFormals();
        if (formals.size() != actuals.size()) {
          continue; // LCOV_EXCL_LINE -- CFA only reports arity-matching targets
        }
        for (std::size_t i = 0; i < actuals.size(); ++i) {
          solver.addSubseteqConstraint(canonical(actuals[i]), formals[i]);
        }
        auto stmts = f->getStmts();
        if (auto *ret = dynamic_cast<ASTReturnStmt *>(stmts.back())) {
          solver.addSubseteqConstraint(returnedNode(f, ret->getArg()), element);
        }
      }
    }

    // Lambda targets: only if the lambda reaches the callee.
    for (auto *lambda : lambdas.lambdas) {
      auto params = lambda->getParams();
      if (params.size() != actuals.size()) {
        continue;
      }
      for (std::size_t i = 0; i < actuals.size(); ++i) {
        solver.addConditionalConstraint(lambda, callee, canonical(actuals[i]),
                                        params[i]);
      }
      solver.addConditionalConstraint(lambda, callee, lambdas.body.at(lambda),
                                      element);
    }
    return true;
  }

protected:
  void onLambda(ASTLambdaExpr *element) override {
    solver.addElementofConstraint(element, element);
  }

private:
  LambdaSolver &solver;
  const LambdaCollector &lambdas;
  const std::map<ASTFunAppExpr *, std::set<ASTFunction *>> &namedTargets;

  /* A returned variable resolves in the callee's scope, not the caller's. */
  ASTNode *returnedNode(ASTFunction *f, ASTExpr *arg) const {
    if (auto *ve = dynamic_cast<ASTVariableExpr *>(arg)) {
      if (auto *local = symbols->getLocal(ve->getName(), f->getDecl())) {
        return local;
      }
      if (auto *fn = symbols->getFunction(ve->getName())) {
        return fn;
      }
    }
    return arg;
  }
};

} // namespace

LambdaFlow::Targets LambdaFlow::analyze(
    ASTProgram *p, SymbolTable *st,
    const std::map<ASTFunAppExpr *, std::set<ASTFunction *>> &namedTargets) {
  Targets targets;
  LambdaCollector collector(st);
  p->accept(&collector);
  if (collector.lambdas.empty()) {
    return targets;
  }
  SEMANTIC_LOG(1, "lambda-flow")
      << "start lambdas=" << collector.lambdas.size();

  LambdaSolver solver(collector.lambdas);
  ConstraintWalk walk(st, solver, collector, namedTargets);
  p->accept(&walk);

  for (auto &[call, callee] : walk.calls) {
    for (auto *lambda : solver.getElements(callee)) {
      targets[call].insert(lambda);
    }
  }
  SEMANTIC_LOG(1, "lambda-flow") << "complete calls=" << targets.size();
  return targets;
}
