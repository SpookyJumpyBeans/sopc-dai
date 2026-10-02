#pragma once

#include "ASTExpr.h"

/*! \brief Class for a sequence length (#s).
 *
 * Owns one operand. Indexing and slicing bind tighter than #, so the written
 * parentheses in #(s[1:3]) are redundant and no parenthesis node is recorded;
 * the printer therefore emits #s[1:3].
 *
 * \sa REQUIREMENTS2.md R4.1, R4.2
 */
class ASTSeqLengthExpr : public ASTExpr {
  std::shared_ptr<ASTExpr> OPERAND;

public:
  std::vector<std::shared_ptr<ASTNode>> getChildren() override;
  ASTSeqLengthExpr(std::shared_ptr<ASTExpr> OPERAND) : OPERAND(OPERAND) {}
  ASTExpr *getOperand() const { return OPERAND.get(); }
  void accept(ASTVisitor *visitor) override;

  bool replaceChild(ASTNode *oldChild,
                    std::shared_ptr<ASTNode> newChild) override {
    return astReplaceSlot(OPERAND, oldChild, newChild);
  }

protected:
  std::ostream &print(std::ostream &out) const override;
};
