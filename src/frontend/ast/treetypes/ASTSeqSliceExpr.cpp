#include "ASTSeqSliceExpr.h"
#include "ASTVisitor.h"

void ASTSeqSliceExpr::accept(ASTVisitor *visitor) {
  if (visitor->visit(this)) {
    getSeq()->accept(visitor);
    // Only bounds that were written exist, so only those are traversed.
    if (hasLower())
      getLower()->accept(visitor);
    if (hasUpper())
      getUpper()->accept(visitor);
  }
  visitor->endVisit(this);
}

std::ostream &ASTSeqSliceExpr::print(std::ostream &out) const {
  out << *getSeq() << "[";
  if (hasLower())
    out << *getLower();
  out << ":";
  if (hasUpper())
    out << *getUpper();
  out << "]";
  return out;
}

std::vector<std::shared_ptr<ASTNode>> ASTSeqSliceExpr::getChildren() {
  std::vector<std::shared_ptr<ASTNode>> children;
  children.push_back(SEQ);
  if (LOWER)
    children.push_back(LOWER);
  if (UPPER)
    children.push_back(UPPER);
  return children;
}
