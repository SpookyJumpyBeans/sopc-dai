#pragma once

#include "ASTVisitor.h"
#include "ConstraintHandler.h"
#include "SymbolTable.h"
#include "TopType.h"
#include <memory>
#include <set>
#include <stack>
#include <string>
#include <vector>

/*! \class TypeConstraintVisitor
 *  \brief Visitor generates type constraints and processes them.
 *
 * This visitor performs a post-order visit of the program AST.  It
 * constructs type constraints for each node that requires a type judgement.
 * The constraints are then processed by a concrete implemntation of
 * A ConstraintHandler. This provides flexibility in using the visitor - it
 * can simply record the constraints or it can solve them on the fly.
 */
class TypeConstraintVisitor : public ASTVisitor {
public:
  TypeConstraintVisitor() = delete;

  /**
   * Construct a TypeConstraintVisitor from the given SymbolTable and
   * ConstraintHandler.
   *
   * Subclasses define the handler (eg. TypeConstraintUnifyVisitor defines the
   * ConstraintUnfier as its handler) and pass it up to the base class during
   * construction. This allows us to not call virtual methods in the
   * constructor.
   *
   * Scott Meyers defines this pattern in his Effective C++ series. You can read
   * more about it here, https://www.aristeia.com/EC3E/3E_item9.pdf.
   */
  TypeConstraintVisitor(SymbolTable *st,
                        std::shared_ptr<ConstraintHandler> handler);

  bool visit(ASTFunction *element) override;
  void endVisit(ASTAllocExpr *element) override;
  void endVisit(ASTAssignStmt *element) override;
  void endVisit(ASTBinaryExpr *element) override;
  void endVisit(ASTDeRefExpr *element) override;
  void endVisit(ASTErrorStmt *element) override;
  void endVisit(ASTFunAppExpr *element) override;
  void endVisit(ASTFunction *element) override;
  void endVisit(ASTIfStmt *element) override;
  void endVisit(ASTInputExpr *element) override;
  void endVisit(ASTNumberExpr *element) override;
  void endVisit(ASTOutputStmt *element) override;
  void endVisit(ASTBorrowExpr *element) override;
  void endVisit(ASTWhileStmt *element) override;

  // TOP extensions
  bool visit(ASTSumTypeDecl *element) override;
  void endVisit(ASTSumCtorExpr *element) override;
  void endVisit(ASTCaseStmt *element) override;

  // SOP extensions
  void endVisit(ASTSeqExpr *element) override;
  void endVisit(ASTSeqIndexExpr *element) override;
  void endVisit(ASTSeqSliceExpr *element) override;
  void endVisit(ASTSeqLengthExpr *element) override;
  void endVisit(ASTForRangeStmt *element) override;
  void endVisit(ASTForEachStmt *element) override;
  bool visit(ASTLambdaExpr *element) override;
  void endVisit(ASTLambdaExpr *element) override;

  /*! \brief A borrowed loop whose binder type waits on its element type.
   *
   * `for (e : S)` iterates a borrowed sequence, S : borrow&Seq(T). The binder
   * is T itself when T is Copy, and borrow&T when T owns something: an owned
   * element may be lent to the body but not copied out of the sequence. Which
   * of the two holds is a fact about the *solved* T, so the constraint cannot
   * be written while constraints are being collected. The loop is recorded
   * here and TypeInference adds the binder constraint once T is solved.
   */
  struct DeferredBinder {
    ASTForEachStmt *loop;
    std::shared_ptr<TopType> element; ///< T
    std::shared_ptr<TopType> binder;  ///< [[e]]
  };
  const std::vector<DeferredBinder> &getDeferredBinders() const {
    return deferredBinders;
  }

protected:
  std::shared_ptr<ConstraintHandler> constraintHandler;
  SymbolTable *symbolTable;
  std::shared_ptr<TopType> astToVar(ASTNode *n);

  /*! \brief Recursively generate type constraints for a case-arm pattern.
   *
   * \param pat       The pattern node (any concrete subclass of ASTPattern).
   * \param slotType  The type of the payload slot that \p pat is matching.
   */
  void constrainPattern(ASTPattern *pat, std::shared_ptr<TopType> slotType,
                         ASTNode *anchor);

private:
  std::stack<ASTDeclNode *> scope;
  /*! Parameters of the lambdas enclosing the current node, innermost last.
   *  A lambda parameter is not one of the function's locals, so a name in a
   *  lambda body is looked up here before the function scope. */
  std::vector<std::vector<ASTDeclNode *>> lambdaScopes;
  std::vector<DeferredBinder> deferredBinders;
};
