#include "TopSeq.h"
#include "TopTypeVisitor.h"

#include <stdexcept>

TopSeq::TopSeq(std::shared_ptr<TopType> element)
    : TopCons(std::vector<std::shared_ptr<TopType>>{std::move(element)}) {}

std::shared_ptr<TopType> TopSeq::getElementType() const {
  return arguments[0];
}

bool TopSeq::operator==(const TopType &other) const {
  auto otherSeq = dynamic_cast<const TopSeq *>(&other);
  if (!otherSeq) {
    return false;
  }
  return *getElementType() == *otherSeq->getElementType();
}

bool TopSeq::operator!=(const TopType &other) const {
  return !(*this == other);
}

void TopSeq::accept(TopTypeVisitor *visitor) {
  if (visitor->visit(this)) {
    getElementType()->accept(visitor);
  }
  visitor->endVisit(this);
}

std::shared_ptr<TopType> TopSeq::withChildTypes(
    std::vector<std::shared_ptr<TopType>> children) const {
  if (children.size() != 1) {
    throw std::invalid_argument("TopSeq requires exactly 1 child type");
  }
  return std::make_shared<TopSeq>(children[0]);
}

std::ostream &TopSeq::print(std::ostream &out) const {
  out << "Seq(" << *getElementType() << ")";
  return out;
}
