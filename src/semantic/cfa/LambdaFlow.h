#pragma once

#include "ASTVisitor.h"
#include "SymbolTable.h"
#include "treetypes/AST.h"

#include <map>
#include <set>

/*! \class LambdaFlow
 *  \brief SOP: which lambdas can reach each call site.
 *
 * A call through a variable of function type must resolve to everything that
 * can flow there. CFAnalyzer answers that for named functions, whose tokens
 * are ASTFunction nodes; a lambda is not an ASTFunction, so this is the same
 * control-flow analysis with lambdas as the tokens, solved by the same cubic
 * solver (CubicSolverT is a template over its token type). Constraints:
 *
 *   L in [[L]]                                   for each lambda L
 *   [[E]] subseteq [[X]]                         for X = E
 *   [[Ai]] subseteq [[Fi]], [[R]] subseteq [[C]] for C = E(A1..An) and each
 *                                                named target F of C (from
 *                                                CFA), Fi its formals, R its
 *                                                returned expression
 *   L in [[E]] implies [[Ai]] subseteq [[Pi]] and [[B]] subseteq [[C]]
 *                                                for each lambda L with n
 *                                                parameters Pi and body B
 *
 * A lambda is designated by its source (SymbolTable::designate), never by an
 * internal name, so the call graph and every view name it the same way.
 */
class LambdaFlow {
public:
  using Targets = std::map<ASTFunAppExpr *, std::set<ASTLambdaExpr *>>;

  /*! \param namedTargets each call's named callees, as CFA resolved them. */
  static Targets analyze(ASTProgram *p, SymbolTable *st,
                         const std::map<ASTFunAppExpr *,
                                        std::set<ASTFunction *>> &namedTargets);
};
