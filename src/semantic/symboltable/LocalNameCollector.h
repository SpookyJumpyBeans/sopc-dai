#pragma once

#include "ASTVisitor.h"
#include <map>
#include <set>
#include <string>
#include <vector>

/*! \class LocalNameCollector
 *  \brief Records local names declared in each function and checks for errors.
 *
 * The local name pass visits a restricted set of nodes:
 * \sa Function to create the instance of the local map and make it current.
 * \sa DeclNode to install declared names in the current local map and
 * to check that a name is declared at most once.
 * \sa VariableExpr to ensure that the referenced name is in the map.
 * Errors are reported by throwing SemanticError exceptions.
 * \sa SemanticError
 */
class LocalNameCollector : public ASTVisitor {
  std::map<std::string, ASTDeclNode *> curMap;
  std::map<std::string, std::pair<ASTDeclNode *, bool>> fMap;
  std::string funName;
  bool first = true;
  // Scoping stacks for lexically-scoped constructs
  std::set<std::string> caseArmBindingNames;     // names bound by any case arm (may be overwritten)

  /* Lambda parameter scopes, innermost last.
   *
   * A lambda's parameters are scoped to the lambda, so they go here rather
   * than into curMap and never reach the enclosing function's locals. The
   * stack rather than a single map is what lets lambdas nest.
   *
   * Any ASTDeclNode reached while this is non-empty is a parameter of the
   * innermost lambda: a lambda body is an expression, so the only
   * declarations inside one are its own formals or those of a nested
   * lambda, and a nested lambda pushes its own scope first.
   */
  std::vector<std::map<std::string, ASTDeclNode *>> lambdaScopes;

public:
  LocalNameCollector(std::map<std::string, std::pair<ASTDeclNode *, bool>> fMap)
      : fMap(fMap) {}

  // this map is public so that the static method can access it
  std::map<ASTDeclNode *, std::map<std::string, ASTDeclNode *>> lMap;

  //! Each lambda's parameters, keyed by its --psym designation.
  std::map<std::string, std::map<std::string, ASTDeclNode *>> lambdaMap;

  /*! \brief Collect local names, and optionally each lambda's parameters.
   *
   * \param lambdaOut When non-null, receives the lambda parameter map keyed by
   * each lambda's --psym designation. The parameter is optional so callers that
   * only want locals keep the original signature.
   */
  static std::map<ASTDeclNode *, std::map<std::string, ASTDeclNode *>>
  build(ASTProgram *p,
        std::map<std::string, std::pair<ASTDeclNode *, bool>> fMap,
        std::map<std::string, std::map<std::string, ASTDeclNode *>> *lambdaOut =
            nullptr);

  virtual bool visit(ASTFunction *element) override;
  virtual void endVisit(ASTFunction *element) override;
  virtual void endVisit(ASTDeclNode *element) override;
  virtual void endVisit(ASTVariableExpr *element) override;

  // Skip sum type declarations — their DeclNode children are not local variables
  virtual bool visit(ASTSumTypeDecl *element) override { return false; }

  // Case arm binding scoping
  virtual bool visit(ASTCaseArm *element) override;
  virtual void endVisit(ASTCaseArm *element) override;

  // Lambda parameter scoping
  virtual bool visit(ASTLambdaExpr *element) override;
  virtual void endVisit(ASTLambdaExpr *element) override;
};
