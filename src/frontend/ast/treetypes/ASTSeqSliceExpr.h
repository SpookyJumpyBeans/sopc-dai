#pragma once

#include "ASTExpr.h"

/*! \brief Class for a sequence slice (s[lo:hi], s[lo:], s[:hi], s[:]).
 *
 * Owns the sequence and up to two bounds. A bound that was not written is an
 * absent child: the pointer is null, getChildren() omits it, and a traversal
 * never reaches it. Nothing is substituted in its place, because filling in a
 * missing bound would mean knowing the sequence's length and this phase does
 * not know that.
 *
 * A slice is a different node type from an index however many bounds are
 * missing, which is what keeps s[i] a legal borrow target while s[i:j] is not.
 *
 * \sa REQUIREMENTS2.md R3.1, R3.2, R3.3
 */
class ASTSeqSliceExpr : public ASTExpr {
  std::shared_ptr<ASTExpr> SEQ;
  std::shared_ptr<ASTExpr> LOWER; // may be null
  std::shared_ptr<ASTExpr> UPPER; // may be null

public:
  std::vector<std::shared_ptr<ASTNode>> getChildren() override;
  ASTSeqSliceExpr(std::shared_ptr<ASTExpr> SEQ, std::shared_ptr<ASTExpr> LOWER,
                  std::shared_ptr<ASTExpr> UPPER)
      : SEQ(SEQ), LOWER(LOWER), UPPER(UPPER) {}
  ASTExpr *getSeq() const { return SEQ.get(); }

  //! Lower bound, or nullptr when it was not written.
  ASTExpr *getLower() const { return LOWER.get(); }
  //! Upper bound, or nullptr when it was not written.
  ASTExpr *getUpper() const { return UPPER.get(); }
  bool hasLower() const { return LOWER != nullptr; }
  bool hasUpper() const { return UPPER != nullptr; }

  void accept(ASTVisitor *visitor) override;

  bool replaceChild(ASTNode *oldChild,
                    std::shared_ptr<ASTNode> newChild) override {
    return astReplaceSlot(SEQ, oldChild, newChild) ||
           (LOWER && astReplaceSlot(LOWER, oldChild, newChild)) ||
           (UPPER && astReplaceSlot(UPPER, oldChild, newChild));
  }

protected:
  std::ostream &print(std::ostream &out) const override;
};
