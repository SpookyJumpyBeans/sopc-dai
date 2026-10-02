#include "ASTSeqIndexExpr.h"
#include "ASTVisitor.h"

void ASTSeqIndexExpr::accept(ASTVisitor *visitor) {
  if (visitor->visit(this)) {
    getSeq()->accept(visitor);
    getIndex()->accept(visitor);
  }
  visitor->endVisit(this);
}

std::ostream &ASTSeqIndexExpr::print(std::ostream &out) const {
  out << *getSeq() << "[" << *getIndex() << "]";
  return out;
}

std::vector<std::shared_ptr<ASTNode>> ASTSeqIndexExpr::getChildren() {
  std::vector<std::shared_ptr<ASTNode>> children;
  children.push_back(SEQ);
  children.push_back(INDEX);
  return children;
}
