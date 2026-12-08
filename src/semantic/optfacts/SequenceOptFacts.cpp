#include "SequenceOptFacts.h"

#include "RuleToggles.h"
#include "SemanticAnalysis.h"
#include "TopBorrowRef.h"
#include "TypeInference.h"

#include <algorithm>
#include <optional>
#include <ostream>
#include <sstream>
#include <tuple>

namespace {

std::string show(ASTNode *node) {
  std::ostringstream os;
  os << *node;
  return os.str();
}

std::string at(ASTNode *node) {
  return " at line " + std::to_string(node->getLine());
}

ASTVariableExpr *asVariable(ASTNode *node) {
  return dynamic_cast<ASTVariableExpr *>(node);
}

} // namespace

/*
 * The analysis of one function. A place is what a bound `#P` or an access
 * `P[i]` names: a local owner `x` (a declared variable or an owning formal),
 * or `*p` for a borrowed formal `p`. Its root is `x` or `p`.
 */
class SequenceOptFacts::FunctionAnalysis {
public:
  FunctionAnalysis(ASTFunction *fn, SemanticAnalysis *analysis,
                   SequenceOptFacts &out)
      : fn_(fn), out_(out) {
    collect(fn, nullptr);
    for (auto *decl : fn->getDeclarations()) {
      for (auto *var : decl->getVars()) {
        locals_.insert(var->getName());
        declared_.insert(var->getName());
      }
    }
    for (auto *formal : fn->getFormals()) {
      auto type = analysis->getTypeResults()->getInferredType(formal);
      if (dynamic_cast<TopBorrowRef *>(type.get()) != nullptr) {
        borrowedFormals_.insert(formal->getName());
      } else {
        locals_.insert(formal->getName());
      }
    }
    top_ = fn->getStmts();
  }

  void run() {
    for (auto *node : nodes_) {
      if (auto *loop = dynamic_cast<ASTForRangeStmt *>(node)) {
        rangeLoop(loop);
      }
    }
    for (auto *node : nodes_) {
      auto *assign = dynamic_cast<ASTAssignStmt *>(node);
      if (assign != nullptr &&
          dynamic_cast<ASTSeqSliceExpr *>(assign->getRHS()) != nullptr &&
          asVariable(assign->getLHS()) != nullptr) {
        sliceAssignment(assign);
      }
    }
  }

private:
  struct Place {
    std::string root;
    bool deref; ///< `*p` for a borrowed formal p, rather than a local x
    bool operator==(const Place &o) const {
      return root == o.root && deref == o.deref;
    }
  };

  ASTFunction *fn_;
  SequenceOptFacts &out_;
  std::map<ASTNode *, ASTNode *> parent_;
  std::vector<ASTNode *> nodes_; ///< preorder, so source order
  std::set<std::string> locals_;
  std::set<std::string> borrowedFormals_;
  std::set<std::string> declared_; ///< declared with var, not formals
  std::vector<ASTStmt *> top_;

  void collect(ASTNode *node, ASTNode *parent) {
    parent_[node] = parent;
    nodes_.push_back(node);
    for (auto &child : node->getChildren()) {
      if (child != nullptr) {
        collect(child.get(), node);
      }
    }
  }

  ASTNode *parentOf(ASTNode *node) const {
    auto it = parent_.find(node);
    return it == parent_.end() ? nullptr : it->second;
  }

  bool under(ASTNode *node, ASTNode *root) const {
    for (auto *n = node; n != nullptr; n = parentOf(n)) {
      if (n == root) {
        return true;
      }
    }
    return false;
  }

  /* Some lambda between \p node and \p stop: its parameters may shadow. */
  bool insideLambda(ASTNode *node, ASTNode *stop) const {
    for (auto *n = parentOf(node); n != nullptr && n != stop; n = parentOf(n)) {
      if (dynamic_cast<ASTLambdaExpr *>(n) != nullptr) {
        return true;
      }
    }
    return false;
  }

  /* The position in the function's statement list of the top-level
   * statement that contains \p node, or -1. */
  int topIndex(ASTNode *node) const {
    for (auto *n = node; n != nullptr; n = parentOf(n)) {
      auto it = std::find(top_.begin(), top_.end(), n);
      if (it != top_.end()) {
        return static_cast<int>(it - top_.begin());
      }
    }
    return -1;
  }

  std::vector<ASTVariableExpr *> occurrences(const std::string &name,
                                             ASTNode *within) const {
    std::vector<ASTVariableExpr *> found;
    for (auto *node : nodes_) {
      auto *var = asVariable(node);
      if (var != nullptr && var->getName() == name && under(var, within)) {
        found.push_back(var);
      }
    }
    return found;
  }

  std::optional<Place> placeOf(ASTExpr *expr) const {
    if (auto *var = asVariable(expr)) {
      if (locals_.count(var->getName()) > 0) {
        return Place{var->getName(), false};
      }
      return std::nullopt;
    }
    if (auto *deref = dynamic_cast<ASTDeRefExpr *>(expr)) {
      auto *ptr = asVariable(deref->getPtr());
      if (ptr != nullptr && borrowedFormals_.count(ptr->getName()) > 0) {
        return Place{ptr->getName(), true};
      }
    }
    return std::nullopt;
  }

  /*
   * Does this occurrence of a place's root leave the place's sequence where
   * it is? A local x is only read through `x[k]`, `#x`, `x[a:b]` or lent as
   * `&x`: no callee can replace or free what it borrows. Any other use (an
   * argument, the right side of an assignment, a return value, an element of
   * a literal) may move x, after which x could hold another sequence. For a
   * borrowed formal p, `*p` and passing p on are reads; assigning p is not.
   */
  bool onlyReads(const Place &place, ASTVariableExpr *occ) const {
    ASTNode *parent = parentOf(occ);
    if (!place.deref) {
      if (auto *idx = dynamic_cast<ASTSeqIndexExpr *>(parent)) {
        return idx->getSeq() == occ;
      }
      if (auto *slice = dynamic_cast<ASTSeqSliceExpr *>(parent)) {
        return slice->getSeq() == occ;
      }
      return dynamic_cast<ASTSeqLengthExpr *>(parent) != nullptr ||
             dynamic_cast<ASTBorrowExpr *>(parent) != nullptr;
    }
    if (dynamic_cast<ASTDeRefExpr *>(parent) != nullptr) {
      return true;
    }
    if (auto *call = dynamic_cast<ASTFunAppExpr *>(parent)) {
      return call->getFunction() != occ;
    }
    return false;
  }

  /* The first occurrence of the place's root under \p within that is not a
   * read, or nullptr. */
  ASTVariableExpr *firstNonRead(const Place &place, ASTNode *within) const {
    if (!RuleToggles::enabled("opt-owner-reads")) {
      return nullptr;
    }
    for (auto *occ : occurrences(place.root, within)) {
      if (!onlyReads(place, occ)) {
        return occ;
      }
    }
    return nullptr;
  }

  void remark(ASTNode *node, const char *transformation, bool applied,
              const std::string &text) {
    out_.remarks_.push_back(
        {node->getLine(), node->getColumn(), transformation, applied, text});
  }

  // -------------------------------------------------------------------------
  // T1
  // -------------------------------------------------------------------------

  void rangeLoop(ASTForRangeStmt *loop) {
    const std::string &binder = loop->getBinder()->getName();
    std::vector<ASTSeqIndexExpr *> candidates;
    for (auto *node : nodes_) {
      auto *idx = dynamic_cast<ASTSeqIndexExpr *>(node);
      if (idx == nullptr || !under(idx, loop->getBody())) {
        continue;
      }
      auto *index = asVariable(idx->getIndex());
      if (index != nullptr && index->getName() == binder) {
        candidates.push_back(idx);
      }
    }
    if (candidates.empty()) {
      return;
    }

    std::string reason;
    std::optional<Place> bound;
    auto *lower = dynamic_cast<ASTNumberExpr *>(loop->getLower());
    auto *step = loop->hasStep() ? dynamic_cast<ASTNumberExpr *>(loop->getStep())
                                 : nullptr;
    auto *length = dynamic_cast<ASTSeqLengthExpr *>(loop->getUpper());
    if (length != nullptr) {
      bound = placeOf(length->getOperand());
    }
    if (lower == nullptr || lower->getValue() < 0) {
      reason = "the lower bound " + show(loop->getLower()) +
               " is not a literal >= 0";
    } else if (loop->hasStep() && (step == nullptr || step->getValue() <= 0)) {
      reason = "the step " + show(loop->getStep()) + " is not a positive literal";
    } else if (!bound) {
      reason = "the upper bound " + show(loop->getUpper()) +
               " is not #P for a local or a borrowed *p";
    } else {
      auto binderUses = RuleToggles::enabled("opt-binder-reads")
                            ? occurrences(binder, loop->getBody())
                            : std::vector<ASTVariableExpr *>{};
      for (auto *occ : binderUses) {
        ASTNode *parent = parentOf(occ);
        auto *assign = dynamic_cast<ASTAssignStmt *>(parent);
        auto *range = dynamic_cast<ASTForRangeStmt *>(parent);
        auto *each = dynamic_cast<ASTForEachStmt *>(parent);
        if ((assign != nullptr && assign->getLHS() == occ) ||
            dynamic_cast<ASTBorrowExpr *>(parent) != nullptr ||
            (range != nullptr && range->getBinder() == occ) ||
            (each != nullptr && each->getBinder() == occ)) {
          reason = binder + " is assigned, lent or rebound in the loop" + at(occ);
          break;
        }
      }
    }

    for (auto *idx : candidates) {
      std::string why = reason;
      if (why.empty() && insideLambda(idx, loop)) {
        why = "the access is inside a lambda";
      }
      if (why.empty() && RuleToggles::enabled("opt-bound-place") &&
          !(placeOf(idx->getSeq()) == bound)) {
        why = show(idx->getSeq()) + " is not the sequence of the bound " +
              show(loop->getUpper());
      }
      if (why.empty()) {
        if (auto *use = firstNonRead(*bound, loop->getBody())) {
          why = "the owner " + bound->root + " is used as " +
                show(parentOf(use)) + at(use) +
                ", which may move it or rebind it";
        }
      }
      if (!why.empty()) {
        remark(idx, "T1", false,
               "kept the bounds check on " + show(idx) + ": " + why);
        continue;
      }
      out_.unchecked_.insert(idx);
      std::string fact =
          bound->deref ? "*" + bound->root +
                             " is borrowed, so its sequence cannot change"
                       : bound->root + " is only read in the loop";
      remark(idx, "T1", true,
             "removed the bounds check on " + show(idx) + ": " +
                 show(loop->getLower()) + " <= " + binder + " < " +
                 show(loop->getUpper()) + " at every access, and " + fact);
    }
  }

  // -------------------------------------------------------------------------
  // T2
  // -------------------------------------------------------------------------

  void sliceAssignment(ASTAssignStmt *assign) {
    auto *slice = dynamic_cast<ASTSeqSliceExpr *>(assign->getRHS());
    auto *target = asVariable(assign->getLHS());
    const std::string &t = target->getName();
    int position = topIndex(assign);
    auto source = placeOf(slice->getSeq());

    std::string why;
    std::vector<ASTNode *> uses;
    int assignments = 0;
    for (auto *occ : occurrences(t, fn_)) {
      auto *a = dynamic_cast<ASTAssignStmt *>(parentOf(occ));
      if (a != nullptr && a->getLHS() == occ) {
        assignments++;
      }
    }

    if (declared_.count(t) == 0) {
      why = t + " is a parameter";
    } else if (assignments != 1) {
      why = t + " is assigned more than once, so it could be a view at one "
                "assignment and a copy at another";
    } else if (position < 0 || top_[position] != assign) {
      why = "the slice is not a top-level statement of " + fn_->getName() +
            ", so " + t + " could be a view on one path and a copy on another";
    } else if (!source) {
      why = "the source " + show(slice->getSeq()) +
            " is not a local or a borrowed *p";
    }

    if (why.empty()) {
      for (auto *occ : occurrences(t, fn_)) {
        if (occ == target) {
          continue;
        }
        ASTNode *parent = parentOf(occ);
        ASTNode *use = nullptr;
        if (dynamic_cast<ASTSeqLengthExpr *>(parent) != nullptr) {
          use = parent;
        } else if (auto *idx = dynamic_cast<ASTSeqIndexExpr *>(parent)) {
          if (idx->getSeq() == occ &&
              dynamic_cast<ASTBorrowExpr *>(parentOf(idx)) == nullptr) {
            use = idx;
          }
        } else if (auto *borrow = dynamic_cast<ASTBorrowExpr *>(parent)) {
          auto *each = dynamic_cast<ASTForEachStmt *>(parentOf(borrow));
          if (each != nullptr && each->getSubject() == borrow) {
            use = each;
          }
        }
        if (insideLambda(occ, fn_)) {
          why = "the name " + t + " is also used inside a lambda" + at(occ);
        } else if (use == nullptr && !RuleToggles::enabled("opt-view-uses")) {
          continue; // the unsound variant: other uses read t's empty slot
        } else if (use == nullptr) {
          why = t + " is used as " + show(parent) + at(occ) +
                ", which may move, lend or keep it";
        } else if (topIndex(occ) <= position) {
          why = t + " is used" + at(occ) + " before its slice is made";
        }
        if (!why.empty()) {
          break;
        }
        uses.push_back(use);
      }
    }

    if (why.empty()) {
      // The source's owner must stay put from the slice to the end of the
      // function: in the slice's own bounds and in every later statement.
      std::vector<ASTNode *> scopes;
      if (slice->hasLower()) {
        scopes.push_back(slice->getLower());
      }
      if (slice->hasUpper()) {
        scopes.push_back(slice->getUpper());
      }
      for (std::size_t i = position + 1; i < top_.size(); ++i) {
        scopes.push_back(top_[i]);
      }
      for (auto *scope : scopes) {
        if (auto *use = firstNonRead(*source, scope)) {
          why = "the source's owner " + source->root + " is used as " +
                show(parentOf(use)) + at(use) + " while " + t + " is live";
          break;
        }
      }
    }

    if (!why.empty()) {
      remark(assign, "T2", false,
             "kept the copy for " + t + " = " + show(slice) + ": " + why);
      return;
    }

    out_.viewDefs_[assign] = t;
    for (auto *use : uses) {
      out_.viewUses_[use] = t;
    }
    for (auto *node : nodes_) {
      auto *destroy = dynamic_cast<ASTDestroyStmt *>(node);
      if (destroy != nullptr && destroy->getVar()->getName() == t) {
        out_.skippedDestroys_.insert(destroy);
      }
    }
    std::string fact = source->deref
                           ? "*" + source->root + " is borrowed for the whole call"
                           : source->root + " is only read while " + t +
                                 " is live";
    remark(assign, "T2", true,
           "made " + t + " a view of " + show(slice) + " with no copy: " + t +
               " is only read (" + std::to_string(uses.size()) +
               " use" + (uses.size() == 1 ? "" : "s") + "), and " + fact);
  }
};

std::unique_ptr<SequenceOptFacts>
SequenceOptFacts::analyze(ASTProgram *program, SemanticAnalysis *analysis) {
  auto facts = std::make_unique<SequenceOptFacts>();
  for (auto *fn : program->getFunctions()) {
    FunctionAnalysis(fn, analysis, *facts).run();
  }
  std::stable_sort(facts->remarks_.begin(), facts->remarks_.end(),
                   [](const Remark &a, const Remark &b) {
                     return std::tie(a.line, a.column) <
                            std::tie(b.line, b.column);
                   });
  return facts;
}

bool SequenceOptFacts::uncheckedIndex(const ASTSeqIndexExpr *node) const {
  return unchecked_.count(node) > 0;
}

const std::string *SequenceOptFacts::viewDef(const ASTAssignStmt *node) const {
  auto it = viewDefs_.find(node);
  return it == viewDefs_.end() ? nullptr : &it->second;
}

const std::string *SequenceOptFacts::viewUse(const ASTNode *node) const {
  auto it = viewUses_.find(node);
  return it == viewUses_.end() ? nullptr : &it->second;
}

bool SequenceOptFacts::skipDestroy(const ASTDestroyStmt *node) const {
  return skippedDestroys_.count(node) > 0;
}

void SequenceOptFacts::print(std::ostream &out) const {
  for (const auto &r : remarks_) {
    out << r.line << ":" << r.column << ": " << r.transformation << " "
        << (r.applied ? "applied" : "withheld") << ": " << r.text << "\n";
  }
}
