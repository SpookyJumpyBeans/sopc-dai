#pragma once

#include "ASTExpr.h"

/*! \brief Class for a sequence index (s[i]).
 *
 * Owns the sequence expression and the index expression, visited in that
 * order. Chained indexing nests: s[0][1] is an index whose sequence child is
 * itself an index.
 *
 * \sa REQUIREMENTS2.md R2.1, R2.2
 */
class ASTSeqIndexExpr : public ASTExpr {
  std::shared_ptr<ASTExpr> SEQ;
  std::shared_ptr<ASTExpr> INDEX;

public:
  std::vector<std::shared_ptr<ASTNode>> getChildren() override;
  ASTSeqIndexExpr(std::shared_ptr<ASTExpr> SEQ, std::shared_ptr<ASTExpr> INDEX)
      : SEQ(SEQ), INDEX(INDEX) {}
  ASTExpr *getSeq() const { return SEQ.get(); }
  ASTExpr *getIndex() const { return INDEX.get(); }
  void accept(ASTVisitor *visitor) override;

  bool replaceChild(ASTNode *oldChild,
                    std::shared_ptr<ASTNode> newChild) override {
    return astReplaceSlot(SEQ, oldChild, newChild) ||
           astReplaceSlot(INDEX, oldChild, newChild);
  }

protected:
  std::ostream &print(std::ostream &out) const override;
};
