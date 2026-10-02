#include "ASTLambdaExpr.h"
#include "ASTVisitor.h"

void ASTLambdaExpr::accept(ASTVisitor *visitor) {
  if (visitor->visit(this)) {
    for (auto param : getParams()) {
      param->accept(visitor);
    }
    getBody()->accept(visitor);
  }
  visitor->endVisit(this);
}

std::vector<ASTDeclNode *> ASTLambdaExpr::getParams() const {
  std::vector<ASTDeclNode *> params;
  for (auto &param : PARAMS)
    params.push_back(param.get());
  return params;
}

std::ostream &ASTLambdaExpr::print(std::ostream &out) const {
  out << "(";
  bool first = true;
  for (auto param : getParams()) {
    if (!first)
      out << ", ";
    out << param->getName();
    first = false;
  }
  out << ") => " << *getBody();
  return out;
}

std::vector<std::shared_ptr<ASTNode>> ASTLambdaExpr::getChildren() {
  std::vector<std::shared_ptr<ASTNode>> children;
  for (auto &param : PARAMS)
    children.push_back(param);
  children.push_back(BODY);
  return children;
}
