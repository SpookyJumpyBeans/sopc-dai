#pragma once

#include "AST.h"

#include <map>
#include <set>
#include <string>
#include <vector>

class SemanticAnalysis;

/*! \class SequenceOptFacts
 *  \brief Deliverable 5: where SOP's own facts make a sequence access cheaper.
 *
 * Two transformations, both decided here from the AST of an accepted program
 * and carried out by code generation (`topc --opt=sop`):
 *
 *  - T1, bounds-check elimination. In `for (i : L .. #P) B` with L a literal
 *    >= 0 and no step or a positive literal one, an access `P[i]` in B needs
 *    no check when B never assigns or lends `i` and only reads the owner of P.
 *    A sequence never changes after it is built (SOP has no element
 *    assignment) and the block a place holds changes only through its owner
 *    (D3: no assignment while owned, no overwrite through a borrow), so
 *    0 <= L <= i < #P holds at every access.
 *
 *  - T2, read-only slice views. `t = P[L:U];` gives t no copy of its own when
 *    t is assigned exactly once, at the top level of its function, every
 *    later use of t is `#t`, `t[k]` or `for (e : &t)`, and the owner of P is
 *    only read while t is live. t is then a view (base and length) on P's
 *    block and is never released. The decision is made once per variable, so
 *    t is a view on every path or a copy on every path, never a mix.
 *
 * Every decision is recorded as a Remark, printed by `topc --popt`, whether
 * the transformation was applied or withheld, with the fact or the reason.
 */
class SequenceOptFacts {
public:
  struct Remark {
    int line;
    int column;
    std::string transformation; ///< "T1" or "T2"
    bool applied;
    std::string text;
  };

  /*! \brief Analyze every function of \p program; \p analysis supplies the
   *  inferred types (to tell a borrowed formal from an owning one). */
  static std::unique_ptr<SequenceOptFacts> analyze(ASTProgram *program,
                                                   SemanticAnalysis *analysis);

  /*! T1: the check of this access is proven unnecessary. */
  bool uncheckedIndex(const ASTSeqIndexExpr *node) const;

  /*! T2: the view variable this slice assignment defines, or nullptr. */
  const std::string *viewDef(const ASTAssignStmt *node) const;

  /*! T2: the view variable read by this `#t`, `t[k]` or `for (e : &t)`. */
  const std::string *viewUse(const ASTNode *node) const;

  /*! T2: this destroy statement releases a view, which owns nothing. */
  bool skipDestroy(const ASTDestroyStmt *node) const;

  /*! Every decision, in source order. */
  const std::vector<Remark> &remarks() const { return remarks_; }

  /*! The remarks, one per line, as `topc --popt` prints them. */
  void print(std::ostream &out) const;

private:
  class FunctionAnalysis;
  friend class FunctionAnalysis;

  std::set<const ASTSeqIndexExpr *> unchecked_;
  std::map<const ASTAssignStmt *, std::string> viewDefs_;
  std::map<const ASTNode *, std::string> viewUses_;
  std::set<const ASTDestroyStmt *> skippedDestroys_;
  std::vector<Remark> remarks_;
};
