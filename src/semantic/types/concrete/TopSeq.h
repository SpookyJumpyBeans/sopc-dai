#pragma once

#include "TopCons.h"
#include <memory>
#include <string>
#include <vector>

class TopTypeVisitor;

/*!
 * \class TopSeq
 *
 * \brief A proper type for SOP sequences: Seq(T).
 *
 * A one-argument constructor, the element type. It carries no length and no
 * ownership mode. A sequence value is always a heap buffer the holder owns,
 * so whether a value of type Seq(T) is owned is not a question the type has
 * to answer (OwnershipClassifier says Own for every Seq). What T is decides
 * the rest: whether an element may be taken by value, whether a slice may
 * copy, and how a destroy releases the elements.
 *
 * Because it is an ordinary TopCons with functor "Seq" and arity 1, the term
 * unifier, closure, copier and fresh-variable instantiation handle it with no
 * code of their own; only the visitor-based Substituter needs a case.
 */
class TopSeq : public TopCons {
public:
  TopSeq() = delete;
  explicit TopSeq(std::shared_ptr<TopType> element);

  std::shared_ptr<TopType> getElementType() const;

  bool operator==(const TopType &other) const override;
  bool operator!=(const TopType &other) const;

  void accept(TopTypeVisitor *visitor) override;

  // ========== Solver-facing interface ==========
  std::string getFunctor() const override { return "Seq"; }
  std::size_t arity() const override { return 1; }

  // ========== TopType structural interface ==========
  std::shared_ptr<TopType> withChildTypes(
      std::vector<std::shared_ptr<TopType>> children) const override;

protected:
  std::ostream &print(std::ostream &out) const override;
};
