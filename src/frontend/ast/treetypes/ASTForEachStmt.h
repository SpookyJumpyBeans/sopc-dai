#pragma once

#include "ASTExpr.h"
#include "ASTStmt.h"
#include "ASTVariableExpr.h"

/*! \brief Class for a sequence loop (for (e : s) body, for (e : &s) body).
 *
 * Owns the binder, the subject, and the body.
 *
 * The subject is kept exactly as written, so a borrowed subject keeps its
 * ASTBorrowExpr; the loop does not unwrap it. Whether borrowing there is
 * appropriate depends on whether the subject owns its sequence or borrows it,
 * which is read off a solved type and so belongs to a later phase.
 *
 * As in ASTForRangeStmt, the binder is a use and not a declaration.
 *
 * \sa REQUIREMENTS2.md R6.2, R6.5
 */
class ASTForEachStmt : public ASTStmt {
  std::shared_ptr<ASTVariableExpr> BINDER;
  std::shared_ptr<ASTExpr> SUBJECT;
  std::shared_ptr<ASTStmt> BODY;

public:
  std::vector<std::shared_ptr<ASTNode>> getChildren() override;
  ASTForEachStmt(std::shared_ptr<ASTVariableExpr> BINDER,
                 std::shared_ptr<ASTExpr> SUBJECT,
                 std::shared_ptr<ASTStmt> BODY)
      : BINDER(BINDER), SUBJECT(SUBJECT), BODY(BODY) {}
  ASTVariableExpr *getBinder() const { return BINDER.get(); }
  ASTExpr *getSubject() const { return SUBJECT.get(); }
  ASTStmt *getBody() const { return BODY.get(); }
  void accept(ASTVisitor *visitor) override;

  bool replaceChild(ASTNode *oldChild,
                    std::shared_ptr<ASTNode> newChild) override {
    return astReplaceSlot(BINDER, oldChild, newChild) ||
           astReplaceSlot(SUBJECT, oldChild, newChild) ||
           astReplaceSlot(BODY, oldChild, newChild);
  }

protected:
  std::ostream &print(std::ostream &out) const override;
};
