#include "RuleToggles.h"
#include "SemanticError.h"

#include <algorithm>
#include <cstdlib>
#include <set>
#include <sstream>

namespace {

std::set<std::string> &disabled() {
  static std::set<std::string> ids;
  return ids;
}

} // namespace

namespace RuleToggles {

const std::vector<std::string> &known() {
  static const std::vector<std::string> ids = {
      // Checks: each rejects a class of programs.
      "borrow-position",        // &x only as a call argument (syntactic)
      "borrow-escape",          // borrow-derived value reaches a sink
      "borrow-component",       // no borrow inside a payload, alloc, or result
      "alloc-payload",          // an owning pointer's payload is Copy
      "compare-owned",          // == and != compare Copy values only
      "compare-undecidable",    // generic compare not through a formal
      "alias-binder",           // binder of case *e may only be reborrowed
      "alias-move-out",         // *p of an owned referent is not taken
      "alias-overwrite",        // *p = v may not replace an owned referent
      "alias-undecidable",      // generic deref not through a formal
      "use-after-move",         // use, borrow, or second move after a move
      "assign-over-live",       // assigning an owner that still owns
      "call-held-borrow",       // a call may not move an owner it borrows
      "join-agreement",         // owned on every path or on none
      "loop-body-invariant",    // a loop body leaves ownership unchanged
      "loop-condition",         // a loop condition moves nothing
      "generic-copy-bound",     // requirement violated at a call
      "generic-untracked-actual", // requirement cannot move to a caller
      "generic-drop",           // owned value to a generic formal that drops it
      "recursive-type",         // recursive function types unsupported
      // SOP checks.
      "element-move-out",       // an owned element is lent (&s[i]), not taken
      "slice-owned",            // a copying slice needs Copy elements
      "loop-binder-escape",     // an owned-element binder is lent, not taken
      "loop-binder-scope",      // an owned-element binder is used in its loop
      "loop-held-borrow",       // a loop may not move the owner it borrows
      "generic-element",        // generic body needs Copy elements; violated
      "element-undecidable",    // generic element access not through a formal
      "lambda-owned",           // a lambda takes and returns Copy values only
      // Mechanisms: each makes accepted programs memory-safe.
      "destroy-at-exit",        // free owners still owned at function exit
      "destroy-arm-binders",    // free by-value case binders at arm end
      "free-unbound-reference", // free *mk() after the read or write
      "free-unbound-sequence",  // free a sequence temporary after #, [i], [:]
      "division-check",         // divide by zero / overflow is a runtime error
      "bounds-check",           // s[i] and s[l:u] outside s are runtime errors
      "range-step-check",       // a range loop with step 0 is a runtime error
      // Deliverable 5: legality conditions of the sequence transformations
      // (--opt=sop). Each switched off is a plausible wrong optimizer.
      "opt-bound-place",        // T1: the access indexes the bound's sequence
      "opt-binder-reads",       // T1: the binder is only read in the loop
      "opt-owner-reads",        // T1/T2: the owner is only read meanwhile
      "opt-view-uses",          // T2: the view is only read (#t, t[k], &t loop)
  };
  return ids;
}

bool disable(const std::string &id) {
  const auto &ids = known();
  if (std::find(ids.begin(), ids.end(), id) == ids.end()) {
    return false;
  }
  disabled().insert(id);
  return true;
}

std::string disableList(const std::string &list) {
  std::stringstream stream(list);
  std::string id;
  while (std::getline(stream, id, ',')) {
    if (id.empty()) {
      continue;
    }
    if (!disable(id)) {
      return id;
    }
  }
  return "";
}

bool enabled(const char *id) {
  // The environment variable reaches every process that runs the analyses,
  // including the unit tests, not only topc's command line.
  static bool fromEnvironment = [] {
    if (const char *env = std::getenv("TOPC_UNSAFE_DISABLE")) {
      disableList(env);
    }
    return true;
  }();
  (void)fromEnvironment;
  return disabled().count(id) == 0;
}

void reject(const char *id, const std::string &message) {
  if (enabled(id)) {
    throw SemanticError(message);
  }
}

} // namespace RuleToggles
