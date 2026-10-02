#include "ASTForEachStmt.h"
#include "ASTVisitor.h"

void ASTForEachStmt::accept(ASTVisitor *visitor) {
  if (visitor->visit(this)) {
    getBinder()->accept(visitor);
    getSubject()->accept(visitor);
    getBody()->accept(visitor);
  }
  visitor->endVisit(this);
}

std::ostream &ASTForEachStmt::print(std::ostream &out) const {
  out << "for (" << *getBinder() << " : " << *getSubject() << ") "
      << *getBody();
  return out;
}

std::vector<std::shared_ptr<ASTNode>> ASTForEachStmt::getChildren() {
  std::vector<std::shared_ptr<ASTNode>> children;
  children.push_back(BINDER);
  children.push_back(SUBJECT);
  children.push_back(BODY);
  return children;
}
