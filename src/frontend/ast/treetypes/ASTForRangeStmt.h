#pragma once

#include "ASTExpr.h"
#include "ASTStmt.h"
#include "ASTVariableExpr.h"

/*! \brief Class for a range loop (for (i : lo .. hi by step) body).
 *
 * Owns the binder, the two bounds, the step when written, and the body.
 *
 * The binder is an ASTVariableExpr -- a *use* of a name, not a declaration.
 * The loop introduces no scope and declares nothing: it uses a var the
 * enclosing function already declared. Representing it as a use is what makes
 * an undeclared binder a symbol error, because the ordinary variable-reference
 * check reaches it; representing it as a declaration would instead install the
 * name and silently accept the program.
 *
 * An absent `by` step is an absent child, as with slice bounds.
 *
 * \sa REQUIREMENTS2.md R6.1, R6.5
 */
class ASTForRangeStmt : public ASTStmt {
  std::shared_ptr<ASTVariableExpr> BINDER;
  std::shared_ptr<ASTExpr> LOWER;
  std::shared_ptr<ASTExpr> UPPER;
  std::shared_ptr<ASTExpr> STEP; // may be null
  std::shared_ptr<ASTStmt> BODY;

public:
  std::vector<std::shared_ptr<ASTNode>> getChildren() override;
  ASTForRangeStmt(std::shared_ptr<ASTVariableExpr> BINDER,
                  std::shared_ptr<ASTExpr> LOWER,
                  std::shared_ptr<ASTExpr> UPPER, std::shared_ptr<ASTExpr> STEP,
                  std::shared_ptr<ASTStmt> BODY)
      : BINDER(BINDER), LOWER(LOWER), UPPER(UPPER), STEP(STEP), BODY(BODY) {}
  ASTVariableExpr *getBinder() const { return BINDER.get(); }
  ASTExpr *getLower() const { return LOWER.get(); }
  ASTExpr *getUpper() const { return UPPER.get(); }
  //! Step expression, or nullptr when no `by` clause was written.
  ASTExpr *getStep() const { return STEP.get(); }
  bool hasStep() const { return STEP != nullptr; }
  ASTStmt *getBody() const { return BODY.get(); }
  void accept(ASTVisitor *visitor) override;

  bool replaceChild(ASTNode *oldChild,
                    std::shared_ptr<ASTNode> newChild) override {
    return astReplaceSlot(BINDER, oldChild, newChild) ||
           astReplaceSlot(LOWER, oldChild, newChild) ||
           astReplaceSlot(UPPER, oldChild, newChild) ||
           (STEP && astReplaceSlot(STEP, oldChild, newChild)) ||
           astReplaceSlot(BODY, oldChild, newChild);
  }

protected:
  std::ostream &print(std::ostream &out) const override;
};
