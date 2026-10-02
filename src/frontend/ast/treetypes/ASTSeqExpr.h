#pragma once

#include "ASTExpr.h"

#include <memory>
#include <vector>

/*! \brief Class for a sequence literal ([e1, ..., en]).
 *
 * The node owns its element expressions and keeps them in source order, so a
 * traversal reaches the first element first. The list may be empty, in which
 * case the node is a leaf.
 *
 * \sa REQUIREMENTS2.md R1.1, R1.2
 */
class ASTSeqExpr : public ASTExpr {
  std::vector<std::shared_ptr<ASTExpr>> ELEMENTS;

public:
  std::vector<std::shared_ptr<ASTNode>> getChildren() override;
  ASTSeqExpr(std::vector<std::shared_ptr<ASTExpr>> ELEMENTS)
      : ELEMENTS(std::move(ELEMENTS)) {}
  std::vector<ASTExpr *> getElements() const;
  void accept(ASTVisitor *visitor) override;

  bool replaceChild(ASTNode *oldChild,
                    std::shared_ptr<ASTNode> newChild) override {
    for (auto &element : ELEMENTS)
      if (astReplaceSlot(element, oldChild, newChild))
        return true;
    return false;
  }

protected:
  std::ostream &print(std::ostream &out) const override;
};
