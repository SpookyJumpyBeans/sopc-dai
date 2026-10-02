#include "ASTSeqLengthExpr.h"
#include "ASTVisitor.h"

void ASTSeqLengthExpr::accept(ASTVisitor *visitor) {
  if (visitor->visit(this)) {
    getOperand()->accept(visitor);
  }
  visitor->endVisit(this);
}

std::ostream &ASTSeqLengthExpr::print(std::ostream &out) const {
  // No parentheses: indexing and slicing bind tighter than #, so an operand
  // that is an index or a slice needs none, and nothing else can appear here
  // without the parser having required its own.
  out << "#" << *getOperand();
  return out;
}

std::vector<std::shared_ptr<ASTNode>> ASTSeqLengthExpr::getChildren() {
  std::vector<std::shared_ptr<ASTNode>> children;
  children.push_back(OPERAND);
  return children;
}
