#include "ASTSeqExpr.h"
#include "ASTVisitor.h"

void ASTSeqExpr::accept(ASTVisitor *visitor) {
  if (visitor->visit(this)) {
    for (auto element : getElements()) {
      element->accept(visitor);
    }
  }
  visitor->endVisit(this);
}

std::vector<ASTExpr *> ASTSeqExpr::getElements() const {
  std::vector<ASTExpr *> elements;
  for (auto &element : ELEMENTS)
    elements.push_back(element.get());
  return elements;
}

std::ostream &ASTSeqExpr::print(std::ostream &out) const {
  out << "[";
  bool first = true;
  for (auto element : getElements()) {
    if (!first)
      out << ", ";
    out << *element;
    first = false;
  }
  out << "]";
  return out;
}

std::vector<std::shared_ptr<ASTNode>> ASTSeqExpr::getChildren() {
  std::vector<std::shared_ptr<ASTNode>> children;
  for (auto &element : ELEMENTS)
    children.push_back(element);
  return children;
}
