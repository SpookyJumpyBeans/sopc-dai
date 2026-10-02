#pragma once

#include "ASTDeclNode.h"
#include "ASTExpr.h"

#include <memory>
#include <vector>

/*! \brief Class for a lambda expression ((x, y) => body).
 *
 * Owns its parameter declarations in source order, followed by the body
 * expression. Parameters are ordinary ASTDeclNode nodes, the same type an
 * ordinary var declaration uses: what differs is scope, not representation.
 * The parameters are scoped to this lambda and do not join the enclosing
 * function's locals.
 *
 * A lambda is not a function. It has no name, it is an expression, and
 * symbol processing reports it separately.
 *
 * \sa REQUIREMENTS2.md R5.1, R5.2, R5.4, R6.6
 */
class ASTLambdaExpr : public ASTExpr {
  std::vector<std::shared_ptr<ASTDeclNode>> PARAMS;
  std::shared_ptr<ASTExpr> BODY;

public:
  std::vector<std::shared_ptr<ASTNode>> getChildren() override;
  ASTLambdaExpr(std::vector<std::shared_ptr<ASTDeclNode>> PARAMS,
                std::shared_ptr<ASTExpr> BODY)
      : PARAMS(std::move(PARAMS)), BODY(BODY) {}
  std::vector<ASTDeclNode *> getParams() const;
  ASTExpr *getBody() const { return BODY.get(); }
  void accept(ASTVisitor *visitor) override;

  bool replaceChild(ASTNode *oldChild,
                    std::shared_ptr<ASTNode> newChild) override {
    for (auto &param : PARAMS)
      if (astReplaceSlot(param, oldChild, newChild))
        return true;
    return astReplaceSlot(BODY, oldChild, newChild);
  }

protected:
  std::ostream &print(std::ostream &out) const override;
};
