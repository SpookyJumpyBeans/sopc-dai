#include "CheckAssignable.h"
#include "PrettyPrinter.h"
#include "SemanticError.h"
#include "../SemanticLogging.h"

#include <sstream>

#include "loguru.hpp"

namespace {

/* Two questions, two predicates.
 *
 * "May this be assigned to?" and "may this be borrowed?" are different
 * questions with different answers, and SOP's sequences are where they come
 * apart: s[i] may be borrowed but not assigned. One predicate with a mode flag
 * would hide that; two make it the point.
 *
 * Both decide from the shape of the node alone. Neither consults a type, the
 * statements before it, or a call site, which is why this check can run in the
 * front end before inference exists.
 */

/* Neither set contains the other, which is why neither predicate is written
 * in terms of the other:
 *
 *              assignable   borrowable
 *   x              yes          yes
 *   *p             yes          no     -- &(*p) was already rejected in TOP
 *   s[i]           no           yes    -- what SOP adds
 *   #s, s[i:j]     no           no
 *   [1, 2]         no           no
 */

//! May this expression appear on the left of an assignment?
bool isAssignTarget(ASTExpr *e) {
  // A variable names storage.
  if (dynamic_cast<ASTVariableExpr *>(e))
    return true;
  // Writing through a reference is permitted for either mode.
  if (dynamic_cast<ASTDeRefExpr *>(e))
    return true;
  return false;
}

//! May this expression be the target of a borrow?
bool isBorrowTarget(ASTExpr *e) {
  if (dynamic_cast<ASTVariableExpr *>(e))
    return true;
  /* A sequence element: s[i] names one element that already exists in memory,
   * so there is something to refer to. A slice names a range rather than a
   * single element, a length names a computed integer, and a literal names a
   * value with no storage -- none of which can be handed out as a reference
   * without inventing storage for it. */
  if (dynamic_cast<ASTSeqIndexExpr *>(e))
    return true;
  /* Deliberately not a dereference. &(*p) is rejected, as it was before SOP:
   * it would re-borrow what p already refers to, adding nothing while
   * duplicating a reference. */
  return false;
}

} // namespace

void CheckAssignable::endVisit(ASTAssignStmt *element) {
  SEMANTIC_LOG(3, "assignability") << "assignment=" << *element;

  if (isAssignTarget(element->getLHS()))
    return;

  std::ostringstream oss;
  oss << "Assignment error on line " << element->getLine() << ": ";
  oss << *element->getLHS() << " not an l-value\n";
  throw SemanticError(oss.str());
}

void CheckAssignable::endVisit(ASTBorrowExpr *element) {
  SEMANTIC_LOG(3, "assignability") << "borrow=" << *element;

  if (isBorrowTarget(element->getVar()))
    return;

  std::ostringstream oss;
  oss << "Address of error on line " << element->getLine() << ": ";
  oss << *element->getVar() << " not an l-value\n";
  throw SemanticError(oss.str());
}

void CheckAssignable::check(ASTProgram *p) {
  SEMANTIC_LOG(1, "assignability") << "start";
  CheckAssignable visitor;
  p->accept(&visitor);
  SEMANTIC_LOG(1, "assignability") << "complete";
}
