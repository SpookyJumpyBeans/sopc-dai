#include "ASTForRangeStmt.h"
#include "ASTVisitor.h"

void ASTForRangeStmt::accept(ASTVisitor *visitor) {
  if (visitor->visit(this)) {
    getBinder()->accept(visitor);
    getLower()->accept(visitor);
    getUpper()->accept(visitor);
    if (hasStep())
      getStep()->accept(visitor);
    getBody()->accept(visitor);
  }
  visitor->endVisit(this);
}

std::ostream &ASTForRangeStmt::print(std::ostream &out) const {
  out << "for (" << *getBinder() << " : " << *getLower() << " .. "
      << *getUpper();
  if (hasStep())
    out << " by " << *getStep();
  out << ") " << *getBody();
  return out;
}

std::vector<std::shared_ptr<ASTNode>> ASTForRangeStmt::getChildren() {
  std::vector<std::shared_ptr<ASTNode>> children;
  children.push_back(BINDER);
  children.push_back(LOWER);
  children.push_back(UPPER);
  if (STEP)
    children.push_back(STEP);
  children.push_back(BODY);
  return children;
}
