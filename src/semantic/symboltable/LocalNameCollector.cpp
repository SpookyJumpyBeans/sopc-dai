#include "LocalNameCollector.h"
#include "PrettyPrinter.h"
#include "SymbolTable.h"
#include "SemanticError.h"
#include "../SemanticLogging.h"

std::map<ASTDeclNode *, std::map<std::string, ASTDeclNode *>>
LocalNameCollector::build(
    ASTProgram *p, std::map<std::string, std::pair<ASTDeclNode *, bool>> fMap,
    std::map<std::string, std::map<std::string, ASTDeclNode *>> *lambdaOut) {
  LocalNameCollector visitor(fMap);
  p->accept(&visitor);
  if (lambdaOut != nullptr)
    *lambdaOut = visitor.lambdaMap;
  return visitor.lMap;
}

bool LocalNameCollector::visit(ASTFunction *element) {
  curMap.clear();
  caseArmBindingNames.clear();
  lambdaScopes.clear();
  funName = element->getName();
  first = true;
  return true;
}

void LocalNameCollector::endVisit(ASTFunction *element) {
  auto decl = element->getDecl();
  SEMANTIC_LOG(2, "symbol-table")
      << "add function=" << decl->getName() << " line=" << decl->getLine()
      << " column=" << decl->getColumn();
  lMap.insert(std::pair<ASTDeclNode *, std::map<std::string, ASTDeclNode *>>(
      decl, curMap));
}

void LocalNameCollector::endVisit(ASTDeclNode *element) {
  // Inside a lambda, a declaration is one of its formals. It is scoped to the
  // lambda, so it goes into the lambda's scope and not into the function's
  // locals. Uniqueness is checked within this one parameter list only, which
  // is why the same name may appear in another lambda or another function.
  if (!lambdaScopes.empty()) {
    auto &scope = lambdaScopes.back();
    if (scope.count(element->getName()) != 0) {
      throw SemanticError(
          "Symbol error line " + std::to_string(element->getLine()) +
          " in column " + std::to_string(element->getColumn()) + ": " +
          element->getName() + " duplicated in lambda parameter list\n");
    }
    SEMANTIC_LOG(2, "symbol-table")
        << "add lambda param=" << element->getName()
        << " line=" << element->getLine()
        << " column=" << element->getColumn();
    scope[element->getName()] = element;
    return;
  }

  if (first) {
    // first declaration found in visiting a function is the function name which
    // is in the function map so we skip it
    first = false;
  } else {
    if (fMap.count(element->getName()) == 0) {
      if (curMap.count(element->getName()) == 0 ||
          caseArmBindingNames.count(element->getName()) != 0) {
        // Either first occurrence, or a case arm binding being re-bound by
        // a subsequent case arm — silently overwrite.
        SEMANTIC_LOG(2, "symbol-table")
          << "add local=" << element->getName()
          << " line=" << element->getLine()
          << " column=" << element->getColumn();
        curMap[element->getName()] = element;
      } else {
        throw SemanticError(
            "Symbol error line " + std::to_string(element->getLine()) +
            " in column " + std::to_string(element->getColumn()) + ": " +
            element->getName() + " redeclared in function " + funName + "\n");
      }
    } else {
      throw SemanticError(
          "Symbol error line " + std::to_string(element->getLine()) +
          " in column " + std::to_string(element->getColumn()) + ": " +
          element->getName() + " already declared as function\n");
    }
  }
}

void LocalNameCollector::endVisit(ASTVariableExpr *element) {
  // A use inside a lambda body may name one of that lambda's parameters, or a
  // parameter of a lambda it nests inside, so the scopes are searched from the
  // innermost outward before the enclosing function's locals.
  for (auto scope = lambdaScopes.rbegin(); scope != lambdaScopes.rend();
       ++scope) {
    if (scope->count(element->getName()) != 0)
      return;
  }

  // Deliverable 3: a lambda does not capture. Inside its body the only names
  // in scope are lambda parameters and function names, so a local of the
  // enclosing function is out of scope there, not merely untyped. This is a
  // symbol rule: it is decided before types exist, from the name alone.
  if (!lambdaScopes.empty() && fMap.count(element->getName()) == 0) {
    throw SemanticError(
        "Symbol error line " + std::to_string(element->getLine()) +
        " in column " + std::to_string(element->getColumn()) + ": " +
        element->getName() +
        " is not in scope inside the lambda; a lambda sees only its own "
        "parameters and function names, not the locals of " +
        funName + "\n");
  }

  if (fMap.count(element->getName()) == 0) {
    if (curMap.count(element->getName()) == 0) {
      throw SemanticError(
          "Symbol error line " + std::to_string(element->getLine()) +
          " in column " + std::to_string(element->getColumn()) + ": " +
          element->getName() + " undeclared in function " + funName + "\n");
    }
  }
}

// ---- Case arm binding scoping ----

bool LocalNameCollector::visit(ASTCaseArm *element) {
  // Register binding names so they may be overwritten by a subsequent arm.
  for (auto b : element->getBindings())
    caseArmBindingNames.insert(b->getName());
  return true;
}

void LocalNameCollector::endVisit(ASTCaseArm *element) {
  // Arm bindings stay in curMap (and thus in localNames) for type inference.
  // The caseArmBindingNames set allows subsequent arms with the same binding
  // name to overwrite without a "redeclared" error.
}

// ---- Lambda parameter scoping ----------------------------------------------
//
// A lambda's parameters belong to the lambda, not to the function containing
// it, so they are collected into a scope of their own and never enter curMap.
// The for-loop binder needs no code here at all: it is built as a variable
// reference, so endVisit(ASTVariableExpr*) resolves it against the enclosing
// function's locals like any other use, and reports it undeclared if there is
// no var for it.

bool LocalNameCollector::visit(ASTLambdaExpr *element) {
  lambdaScopes.push_back({});
  return true;
}

void LocalNameCollector::endVisit(ASTLambdaExpr *element) {
  auto params = lambdaScopes.back();
  lambdaScopes.pop_back();

  // Designate the lambda by its normalized source text and position, which is
  // what --psym reports and what distinguishes two lambdas with the same
  // parameter names.
  std::string designation = SymbolTable::designate(element);
  SEMANTIC_LOG(2, "symbol-table")
      << "add lambda=" << designation << " params=" << params.size();
  lambdaMap[designation] = params;
}
