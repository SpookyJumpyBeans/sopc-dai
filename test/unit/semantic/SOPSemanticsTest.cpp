// Deliverable 3: types, ownership, moves, borrows and destruction for SOP.
//
// Every test is named for the requirement in REQUIREMENTS3.md it evidences.
// "Accepted" means the full semantic pipeline passes (what --pownership
// checks); a rejection asserts a substring of this compiler's diagnostic, so
// a program rejected for the wrong reason fails the test.

#include "ASTDestroyStmt.h"
#include "ASTFunAppExpr.h"
#include "ASTFunction.h"
#include "ASTHelper.h"
#include "ASTLambdaExpr.h"
#include "ASTVisitor.h"
#include "BorrowChecker.h"
#include "CallGraph.h"
#include "FunctionEffectSummaries.h"
#include "MoveAnalysis.h"
#include "OwnershipClassifier.h"
#include "SemanticAnalysis.h"
#include "SemanticError.h"
#include "SymbolTable.h"
#include "TopInt.h"
#include "TopSeq.h"
#include "TypeInference.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <memory>
#include <sstream>
#include <string>

namespace {

struct Analyzed {
  std::shared_ptr<ASTProgram> ast;
  std::shared_ptr<SemanticAnalysis> analysis;
};

Analyzed analyze(const std::string &source) {
  std::stringstream stream(source);
  auto ast = ASTHelper::build_ast(stream);
  auto analysis = SemanticAnalysis::analyze(ast.get());
  return {ast, analysis};
}

void accepted(const std::string &source) {
  std::stringstream stream(source);
  auto ast = ASTHelper::build_ast(stream);
  REQUIRE_NOTHROW(SemanticAnalysis::analyze(ast.get()));
}

void rejected(const std::string &source, const std::string &because) {
  std::stringstream stream(source);
  auto ast = ASTHelper::build_ast(stream);
  REQUIRE_THROWS_WITH(SemanticAnalysis::analyze(ast.get()),
                      Catch::Matchers::ContainsSubstring(because));
}

/* --ptype, as the driver prints it. */
std::string ptype(const Analyzed &a) {
  std::ostringstream out;
  a.analysis->getTypeResults()->print(out);
  return out.str();
}

std::string typeOf(const Analyzed &a, const std::string &function,
                   const std::string &local) {
  auto *symbols = a.analysis->getSymbolTable();
  auto *decl = symbols->getLocal(local, symbols->getFunction(function));
  REQUIRE(decl != nullptr);
  return a.analysis->getTypeResults()->getInferredType(decl)->toString();
}

std::string classOf(const Analyzed &a, const std::string &function,
                    const std::string &local) {
  auto *symbols = a.analysis->getSymbolTable();
  auto *decl = symbols->getLocal(local, symbols->getFunction(function));
  REQUIRE(decl != nullptr);
  return a.analysis->getOwnershipClassifier()->classify(decl) ==
                 OwnershipClass::Own
             ? "Own"
             : "Copy";
}

/* The destroy statements DestructionPass inserted in one function: the count
 * --pownership's [destruction-summary] reports. */
int destroys(const Analyzed &a, const std::string &function) {
  struct Counter : public ASTVisitor {
    int count = 0;
    bool visit(ASTDestroyStmt *) override {
      ++count;
      return true;
    }
  } counter;
  for (auto *f : a.ast->getFunctions()) {
    if (f->getName() == function) {
      f->accept(&counter);
    }
  }
  return counter.count;
}

int sites(const Analyzed &a, MoveAnalysis::DestructionPlan::SiteKind kind,
          const std::string &what) {
  int n = 0;
  for (const auto &site : a.analysis->getDestructionPlan()->sites) {
    if (site.kind == kind && site.what == what) {
      ++n;
    }
  }
  return n;
}

bool traced(const std::string &label, const std::string &kind,
            const std::string &variable, const std::string &detail) {
  for (const auto &event : MoveAnalysis::getLastTrace()) {
    if (event.label == label && event.kind == kind &&
        event.variable == variable &&
        event.detail.find(detail) != std::string::npos) {
      return true;
    }
  }
  return false;
}

} // namespace

// ===========================================================================
// R1 Sequence literals
// ===========================================================================

TEST_CASE("SOP D3: R1.1 a literal is a Seq of its element type, nested too",
          "[SOP][D3][types]") {
  auto a = analyze(R"(
    main() { var s, t, x, u, n;
      s = [1, 2, 3]; t = [[1, 2], [3]];
      x = s[0]; u = s[0:2]; n = #u; return x + n; }
  )");
  REQUIRE(typeOf(a, "main", "s") == "Seq(int)");
  REQUIRE(typeOf(a, "main", "t") == "Seq(Seq(int))");
  REQUIRE(typeOf(a, "main", "u") == "Seq(int)");
  REQUIRE(typeOf(a, "main", "x") == "int");
  REQUIRE(typeOf(a, "main", "n") == "int");
}

TEST_CASE("SOP D3: R1.2 the elements of a literal must have one type",
          "[SOP][D3][types]") {
  rejected(R"(
    addone(x) { return x + 1; }
    main() { var s; s = [1, addone]; return 0; }
  )", "Cannot unify");
}

TEST_CASE("SOP D3: R1.3 an empty literal no use determines is rejected",
          "[SOP][D3][types]") {
  rejected("main() { var s; s = []; return 0; }",
           "nothing determines the element type of the empty sequence");
}

TEST_CASE("SOP D3: R1.3 an empty literal a use determines is accepted",
          "[SOP][D3][types]") {
  auto a = analyze("main() { var s, x; s = []; x = s[0] + 1; return x; }");
  REQUIRE(typeOf(a, "main", "s") == "Seq(int)");
}

TEST_CASE("SOP D3: R1.4 a sequence is Own whatever its elements are",
          "[SOP][D3][ownership]") {
  auto a = analyze(R"(
    main() { var s, t, x; s = [1, 2, 3]; t = [alloc 1, alloc 2]; x = s[0];
      return x; }
  )");
  REQUIRE(classOf(a, "main", "s") == "Own");
  REQUIRE(classOf(a, "main", "t") == "Own");
  REQUIRE(classOf(a, "main", "x") == "Copy");
  REQUIRE(OwnershipClassifier::classifyType(
              std::make_shared<TopSeq>(std::make_shared<TopInt>()).get()) ==
          OwnershipClass::Own);
}

TEST_CASE("SOP D3: R1.5 a literal takes ownership of an owned variable",
          "[SOP][D3][moves]") {
  auto a = analyze(R"(
    main() { var p, s; p = alloc 1; s = [p]; return 0; }
  )");
  REQUIRE(traced("move", "move", "p", "sequence element"));
  REQUIRE(destroys(a, "main") == 1); // s; p moved into it
  rejected(R"(
    main() { var p, s, x; p = alloc 1; s = [p]; x = *p; return x; }
  )", "used after move");
}

TEST_CASE("SOP D3: R1.6 a sequence element may not hold a borrow",
          "[SOP][D3][borrows]") {
  // q is a borrow (it is iterated), so [q] would store it in a sequence.
  rejected(R"(
    f(q) { var e, t, n; n = 0; for (e : q) { n = n + e; } t = [q];
      return n + #t; }
    main() { var s; s = [1]; return f(&s); }
  )", "sequence element holds a borrow");
  // An owned sequence is moved in, not borrowed: a sequence of sequences.
  accepted("main() { var s, t; s = [1, 2]; t = [s]; return #t; }");
}

// ===========================================================================
// R2 Indexing
// ===========================================================================

TEST_CASE("SOP D3: R2.1 indexing yields the element type, generically",
          "[SOP][D3][types]") {
  auto a = analyze(R"(
    get(s, i) { return s[i]; }
    len(s) { return #s; }
    main() { return 0; }
  )");
  auto view = ptype(a);
  REQUIRE_THAT(view, Catch::Matchers::ContainsSubstring(
                         "get : (Seq(α<s[i]@2:23>),int) -> α<s[i]@2:23>"));
  REQUIRE_THAT(view, Catch::Matchers::ContainsSubstring(
                         "len : (Seq(α<#s@3:20>)) -> int"));
}

TEST_CASE("SOP D3: R2.2 an index must be an int", "[SOP][D3][types]") {
  rejected("main() { var s, x; s = [1, 2]; x = s[s]; return x; }",
           "Cannot unify");
}

TEST_CASE("SOP D3: R2.3 a Copy element is taken by value",
          "[SOP][D3][ownership]") {
  auto a = analyze("main() { var s; s = [1, 2, 3]; return s[0]; }");
  REQUIRE(destroys(a, "main") == 1);
}

TEST_CASE("SOP D3: R2.4 an owned element may not be taken by value",
          "[SOP][D3][borrows]") {
  rejected(R"(
    main() { var s, x; s = [alloc 1, alloc 2]; x = s[0]; return 0; }
  )", "an owned element may not be taken by value; borrow it (&s[0])");
}

TEST_CASE("SOP D3: R2.4 nor passed by value", "[SOP][D3][borrows]") {
  rejected(R"(
    id(p) { return p; }
    main() { var s, x; s = [alloc 1, alloc 2]; x = id(s[0]); return 0; }
  )", "an owned element may not be taken by value");
}

TEST_CASE("SOP D3: R2.4 a nested sequence's element is owned too",
          "[SOP][D3][borrows]") {
  rejected("main() { var t, u; t = [[1, 2], [3]]; u = t[0]; return 0; }",
           "'t[0]' is Seq(int): an owned element may not be taken by value");
}

TEST_CASE("SOP D3: R2.5 an owned element is lent with &s[i]",
          "[SOP][D3][borrows]") {
  auto a = analyze(R"(
    readElem(p) { return **p; }
    main() { var s, x; s = [alloc 1, alloc 2]; x = readElem(&s[0]); return x; }
  )");
  REQUIRE(destroys(a, "main") == 1);
  bool found = false;
  for (const auto &e : BorrowChecker::getLastProvenance()) {
    if (e.kind == BorrowChecker::BorrowProvenanceEvent::Kind::Direct &&
        e.originExpr == "&s[0]" && e.callee == "readElem" &&
        e.argumentIndex == 0) {
      found = true;
    }
  }
  REQUIRE(found);
}

TEST_CASE("SOP D3: R2.6 lending an element lends its sequence to the call",
          "[SOP][D3][borrows]") {
  rejected(R"(
    take(x, q) { return #x; }
    main() { var s, n; s = [1, 2]; n = take(s, &s[0]); return n; }
  )", "is moved while the call take(s, &s[0]) borrows it");
}

TEST_CASE("SOP D3: R2.7 a generic body that takes an element holds callers to Copy elements",
          "[SOP][D3][summaries]") {
  accepted(R"(
    first(p) { return (*p)[0]; }
    main() { var s; s = [5, 6, 7]; return first(&s); }
  )");
  rejected(R"(
    first(p) { return (*p)[0]; }
    main() { var s, x; s = [alloc 1]; x = first(&s); return 0; }
  )", "callee 'first' takes an element of formal 'p'");
}

TEST_CASE("SOP D3: R2.8 an owned element of a borrowed sequence takes one more borrow",
          "[SOP][D3][borrows]") {
  auto a = analyze(R"(
    readOne(q) { return **q; }
    firstOwn(p) { return readOne(&(*p)[0]); }
    main() { var s; s = [alloc 1, alloc 2]; return firstOwn(&s) - 1; }
  )");
  REQUIRE(destroys(a, "firstOwn") == 0);
  REQUIRE(destroys(a, "main") == 1);
}

// ===========================================================================
// R3 Length
// ===========================================================================

TEST_CASE("SOP D3: R3.1 length is an int over any element type",
          "[SOP][D3][types]") {
  auto a = analyze(R"(
    len2(p) { return #*p; }
    main() { var s, t; s = [5, 6, 7]; t = [alloc 1]; return len2(&s) + len2(&t); }
  )");
  REQUIRE_THAT(ptype(a), Catch::Matchers::ContainsSubstring(
                             "len2 : (borrow&Seq(α<#(*p)@2:21>)) -> int"));
}

TEST_CASE("SOP D3: R3.2 length reads its operand without moving it",
          "[SOP][D3][moves]") {
  auto a = analyze("main() { var s, n; s = [1, 2]; n = #s; return n + #s; }");
  REQUIRE(destroys(a, "main") == 1);
}

// ===========================================================================
// R4 Slices
// ===========================================================================

TEST_CASE("SOP D3: R4.1 a slice is a new owned sequence of the same type",
          "[SOP][D3][ownership]") {
  auto a = analyze(R"(
    main() { var s, u; s = [1,2,3]; u = s[0:2]; return s[0] + u[0]; }
  )");
  REQUIRE(typeOf(a, "main", "u") == "Seq(int)");
  REQUIRE(classOf(a, "main", "u") == "Own");
  REQUIRE(destroys(a, "main") == 2);
}

TEST_CASE("SOP D3: R4.2 slice bounds are ints, and either may be omitted",
          "[SOP][D3][types]") {
  accepted("main() { var s, u, v; s = [1, 2]; u = s[1:]; v = s[:1]; return #u + #v; }");
  rejected("main() { var s, u; s = [1, 2]; u = s[s:1]; return 0; }",
           "Cannot unify");
}

TEST_CASE("SOP D3: R4.3 a copying slice of owned elements is rejected",
          "[SOP][D3][ownership]") {
  rejected(R"(
    main() { var s, u; s = [alloc 1, alloc 2]; u = s[0:1]; return 0; }
  )", "a copying slice would duplicate owned elements");
}

TEST_CASE("SOP D3: R4.4 a generic slice holds callers to Copy elements",
          "[SOP][D3][summaries]") {
  accepted(R"(
    tail(p) { var u, n; u = (*p)[1:]; n = #u; return n; }
    main() { var s; s = [1, 2, 3]; return tail(&s); }
  )");
  rejected(R"(
    tail(p) { var u, n; u = (*p)[1:]; n = #u; return n; }
    main() { var s, n; s = [alloc 1, alloc 2]; n = tail(&s); return 0; }
  )", "copies a slice of formal 'p'");
}

// ===========================================================================
// R5 Range loops
// ===========================================================================

TEST_CASE("SOP D3: R5.1 a range loop binds an int over int bounds",
          "[SOP][D3][types]") {
  auto a = analyze(R"(
    main() { var i, acc; acc = 0; for (i : 0 .. 3 by 1) { acc = acc + i; }
      return acc; }
  )");
  REQUIRE(typeOf(a, "main", "i") == "int");
  rejected(R"(
    main() { var s, i; s = [1]; for (i : 0 .. s) { } return 0; }
  )", "Cannot unify");
}

TEST_CASE("SOP D3: R5.2 a range loop body may not move an outer owner",
          "[SOP][D3][moves]") {
  rejected(R"(
    main() { var s, t, i; s = [1]; for (i : 0 .. 2) { t = s; } return 0; }
  )", "move inside range loop body");
}

TEST_CASE("SOP D3: R5.3 a for loop takes a while's two CFG edges",
          "[SOP][D3][cfg]") {
  auto a = analyze(R"(
    main() { var i, acc; acc = 0; for (i : 0 .. 3) { acc = acc + i; }
      return acc; }
  )");
  bool sawFor = false;
  for (const auto *cfg : a.analysis->getIntraproceduralCFGs()->getAll()) {
    for (const auto &block : cfg->getBlocks()) {
      if (block.getTerminatorKind() == CFGTerminatorKind::For) {
        sawFor = true;
        REQUIRE(block.getSuccessors().size() == 2);
      }
    }
  }
  REQUIRE(sawFor);
}

// ===========================================================================
// R6 Borrowed iteration
// ===========================================================================

TEST_CASE("SOP D3: R6.5 a borrowed Copy sequence binds the element and survives the loop",
          "[SOP][D3][types]") {
  auto a = analyze(R"(
    main() { var s, e, acc; s = [1, 2, 3]; acc = 0;
      for (e : &s) { acc = acc + e; } return acc + #s; }
  )");
  REQUIRE(typeOf(a, "main", "e") == "int");
  REQUIRE(classOf(a, "main", "e") == "Copy");
  REQUIRE(classOf(a, "main", "s") == "Own");
  REQUIRE(destroys(a, "main") == 1); // the sequence survives the loop
}

// Deliverable 4 settles the binder as the element's own type (`e : own&int`,
// `r : Seq(int)`); REQUIREMENTS4.md R6.2 states the revision.
TEST_CASE("SOP D3: R6.2 iterating owned elements binds each element as an alias",
          "[SOP][D3][types]") {
  auto a = analyze(R"(
    readElem(p) { return **p; }
    main() { var s, e, acc; s = [alloc 1, alloc 2]; acc = 0;
      for (e : &s) { acc = acc + readElem(&e); } return acc; }
  )");
  REQUIRE(typeOf(a, "main", "e") == "own&int");
  // The binder's type owns, but the binder never does: only s is destroyed.
  REQUIRE(destroys(a, "main") == 1);
}

TEST_CASE("SOP D3: R6.2 a nested sequence binds each row as Seq(int)",
          "[SOP][D3][types]") {
  auto a = analyze(R"(
    rowsum(r) { var e, a; a = 0; for (e : r) { a = a + e; } return a; }
    main() { var g, r, tot; g = [[5, 5], [6]]; tot = 0;
      for (r : &g) { tot = tot + rowsum(&r); } return tot; }
  )");
  REQUIRE(typeOf(a, "main", "r") == "Seq(int)");
  REQUIRE_THAT(ptype(a), Catch::Matchers::ContainsSubstring(
                             "rowsum : (borrow&Seq(int)) -> int"));
  REQUIRE(destroys(a, "main") == 1);
}

TEST_CASE("SOP D3: R6.1 only a borrowed sequence is iterated",
          "[SOP][D3][types]") {
  rejected(R"(
    main() { var s, e, acc; s = [1, 2]; acc = 0;
      for (e : s) { acc = acc + e; } return acc; }
  )", "Cannot unify Seq(");
}

TEST_CASE("SOP D3: R6.1 a borrowed formal is iterated without another &",
          "[SOP][D3][types]") {
  auto a = analyze(R"(
    total(q) { var e, acc; acc = 0; for (e : q) { acc = acc + e; } return acc; }
    main() { var s; s = [1, 2, 3]; return total(&s) + #s; }
  )");
  REQUIRE_THAT(ptype(a), Catch::Matchers::ContainsSubstring(
                             "total : (borrow&Seq(int)) -> int"));
  REQUIRE(classOf(a, "total", "q") == "Copy");
  REQUIRE(classOf(a, "total", "e") == "Copy");
  REQUIRE(destroys(a, "total") == 0);
}

TEST_CASE("SOP D3: R6.4 the owner may not be moved while the loop borrows it",
          "[SOP][D3][moves]") {
  rejected(R"(
    main() { var s, e, t; s = [1, 2]; for (e : &s) { t = s; } return 0; }
  )", "is moved while the loop borrows it");
}

TEST_CASE("SOP D3: R6.3 a binder over owned elements may be lent but not taken",
          "[SOP][D3][borrows]") {
  rejected(R"(
    main() { var s, e, keep; s = [alloc 1]; for (e : &s) { keep = e; } return 0; }
  )", "is a loop binder over owned elements");
  rejected(R"(
    take(p) { return *p; }
    main() { var s, e, x; s = [alloc 1]; x = 0; for (e : &s) { x = take(e); }
      return x; }
  )", "may not be taken by value; lend it (&e)");
  // Reading through it reads the Copy referent.
  accepted(R"(
    main() { var s, e, x; s = [alloc 1]; x = 0; for (e : &s) { x = *e; }
      return x; }
  )");
}

TEST_CASE("SOP D3: R6.3 a binder over owned elements is used only in its loop",
          "[SOP][D3][borrows]") {
  rejected(R"(
    main() { var s, e, x; s = [alloc 1]; for (e : &s) { } x = *e; return x; }
  )", "may be used only inside that loop's body");
  rejected(R"(
    main() { var s, e; s = [[1]]; e = [2]; for (e : &s) { } return 0; }
  )", "may be used only inside that loop's body");
}

TEST_CASE("SOP D3: R6.3 a Copy binder may be stored", "[SOP][D3][borrows]") {
  accepted(R"(
    main() { var s, e, keep; s = [1, 2]; keep = 0; for (e : &s) { keep = e; }
      return keep; }
  )");
}

TEST_CASE("SOP D3: R6.4 a loop borrow is recorded as lasting for the loop",
          "[SOP][D3][borrows][views]") {
  analyze(R"(
    readElem(p) { return **p; }
    main() { var s, e, acc; s = [alloc 1, alloc 2]; acc = 0;
      for (e : &s) { acc = acc + readElem(&e); } return acc; }
  )");
  bool found = false;
  for (const auto &e : BorrowChecker::getLastProvenance()) {
    if (e.kind == BorrowChecker::BorrowProvenanceEvent::Kind::Loop &&
        e.originExpr == "&s" && e.originLine == 4 && e.useLine == 4) {
      found = true;
    }
  }
  REQUIRE(found);
}

TEST_CASE("SOP D3: R6.7 a generic by-value loop holds callers to Copy elements",
          "[SOP][D3][summaries]") {
  rejected(R"(
    count(q) { var e, n; n = 0; for (e : q) { n = n + 1; } return n; }
    main() { var s, n; s = [alloc 1]; n = count(&s); return 0; }
  )", "iterates by value over formal 'q'");
  accepted(R"(
    count(q) { var e, n; n = 0; for (e : q) { n = n + 1; } return n; }
    main() { var s; s = [1, 2]; return count(&s); }
  )");
}

TEST_CASE("SOP D3: R6.6 a loop body may not change ownership",
          "[SOP][D3][moves]") {
  rejected(R"(
    main() { var s, e, p; s = [1]; for (e : &s) { p = alloc 1; } return 0; }
  )", "still owned at the end of a borrowed loop iteration");
}

// ===========================================================================
// R7 Lambdas
// ===========================================================================

TEST_CASE("SOP D3: R7.1 a lambda value gets an inferred function type",
          "[SOP][D3][types][views]") {
  auto a = analyze(R"(
    apply(f, v) { return f(v); }
    main() { var g, i, acc; acc = 0;
      for (i : 0 .. 3) { acc = acc + i; }
      g = (x) => x + 1; return apply(g, 41) + acc; }
  )");
  auto view = ptype(a);
  REQUIRE_THAT(view, Catch::Matchers::ContainsSubstring(
                         "Lambdas : {\n  (x) => (x + 1) @5:10 : (int) -> int"));
  REQUIRE_THAT(view, Catch::Matchers::ContainsSubstring(
                         "Params for lambda (x) => (x + 1) @5:10 : {\n  x : int"));
  REQUIRE(typeOf(a, "main", "g") == "(int) -> int");
}

TEST_CASE("SOP D3: R7.2 a call through a lambda is checked against its arity",
          "[SOP][D3][types]") {
  rejected("main() { var g; g = (x) => x + 1; return g(1, 2); }",
           "Cannot unify");
}

TEST_CASE("SOP D3: R7.3 a lambda does not capture locals",
          "[SOP][D3][symbols]") {
  rejected("main() { var g, t; t = 1; g = (x) => x + t; return 0; }",
           "t is not in scope inside the lambda");
  accepted(R"(
    addone(x) { return x + 1; }
    main() { var g; g = (x) => addone(x); return g(1); }
  )");
}

TEST_CASE("SOP D3: R7.4 a higher-order function's call resolves to the lambda",
          "[SOP][D3][callgraph]") {
  auto a = analyze(R"(
    apply(f, v) { return f(v); }
    main() { var g; g = (x) => x + 1; return apply(g, 41); }
  )");
  auto *cg = a.analysis->getCallGraph();
  ASTFunction *apply = nullptr;
  for (auto *f : a.ast->getFunctions()) {
    if (f->getName() == "apply") {
      apply = f;
    }
  }
  REQUIRE(apply != nullptr);
  auto lambdas = cg->getLambdaCallees(apply);
  REQUIRE(lambdas.size() == 1);
  REQUIRE(SymbolTable::designate(*lambdas.begin()) == "(x) => (x + 1) @3:24");
  REQUIRE(a.analysis->getFunctionEffectSummaries()->getLambda(
              *lambdas.begin()) != nullptr);
}

TEST_CASE("SOP D3: R7.5 a lambda takes and returns Copy values only",
          "[SOP][D3][ownership]") {
  rejected(R"(
    main() { var g, s, n; s = [1]; g = (q) => #q; n = g(s); return n; }
  )", "lambda parameter 'q' is owned");
  rejected(R"(
    main() { var g; g = (x) => [x]; return 0; }
  )", "lambda result is owned");
}

// ===========================================================================
// R8 Sequences across calls
// ===========================================================================

TEST_CASE("SOP D3: R8.1 a sequence passed by value moves to the callee",
          "[SOP][D3][moves]") {
  auto a = analyze(R"(
    size(q) { return #q; }
    main() { var s, n; s = [1, 2, 3]; n = size(s); return n; }
  )");
  REQUIRE(classOf(a, "size", "q") == "Own");
  REQUIRE(destroys(a, "size") == 1);
  REQUIRE(destroys(a, "main") == 0);
  REQUIRE(traced("move", "move", "s", "ownership moved via function argument"));
}

TEST_CASE("SOP D3: R8.2 a generic callee cannot free owned elements",
          "[SOP][D3][summaries]") {
  rejected(R"(
    size(q) { return #q; }
    main() { var s, n; s = [alloc 1, alloc 2]; n = size(s); return n; }
  )", "owned sequence passed by value to formal 'q' of 'size' on line 3: the "
      "callee does not know the element type, so its elements would never be "
      "freed; pass a borrow (&s) or return the sequence");
}

TEST_CASE("SOP D3: R8.2 the requirement passes up through a generic caller",
          "[SOP][D3][summaries]") {
  rejected(R"(
    size(q) { return #q; }
    wrap(r) { return size(r); }
    main() { var s, n; s = [alloc 1]; n = wrap(s); return n; }
  )", "formal 'r' of 'wrap'");
}

TEST_CASE("SOP D3: R8.3 lending the sequence instead keeps the caller the owner",
          "[SOP][D3][summaries]") {
  auto a = analyze(R"(
    size(p) { return #*p; }
    main() { var s, n; s = [alloc 1, alloc 2]; n = size(&s); return n; }
  )");
  REQUIRE(classOf(a, "size", "p") == "Copy");
  REQUIRE(destroys(a, "size") == 0);
  REQUIRE(destroys(a, "main") == 1);
}

TEST_CASE("SOP D3: R8.4 returning the sequence makes the caller the owner again",
          "[SOP][D3][summaries]") {
  auto a = analyze(R"(
    pass(q) { return q; }
    main() { var s, t, n; s = [alloc 1, alloc 2]; t = pass(s); n = #t;
      return n - 2; }
  )");
  REQUIRE(classOf(a, "main", "t") == "Own");
  REQUIRE(destroys(a, "pass") == 0);
  REQUIRE(destroys(a, "main") == 1);
}

TEST_CASE("SOP D3: R8.5 a moved sequence may not be used",
          "[SOP][D3][moves]") {
  rejected("main() { var s, t, x; s = [1, 2]; t = s; x = s[0]; return x; }",
           "variable 's' used after move");
}

TEST_CASE("SOP D3: R8.6 a live sequence may not be overwritten",
          "[SOP][D3][moves]") {
  rejected("main() { var s; s = [1, 2]; s = [3, 4]; return 0; }",
           "variable 's' assigned while still owned");
}

TEST_CASE("SOP D3: R8.7 a sequence moved on one path only is rejected",
          "[SOP][D3][moves]") {
  rejected(R"(
    size(q) { return #q; }
    main() { var s, r, n; s = [1, 2]; n = 1; r = 0;
      if (n > 0) { r = size(s); } return r; }
  )", "one path leaves it Moved and the other leaves it Owned");
}

// ===========================================================================
// R9 Destruction
// ===========================================================================

TEST_CASE("SOP D3: R9.1 each named owner still Owned at exit gets one destroy",
          "[SOP][D3][destruction]") {
  auto a = analyze(R"(
    main() { var s; s = [alloc 1, alloc 2]; return 0; }
  )");
  REQUIRE(destroys(a, "main") == 1);
  REQUIRE(sites(a, MoveAnalysis::DestructionPlan::SiteKind::AtExit, "s") == 1);
}

TEST_CASE("SOP D3: R9.2 unnamed sequences are destroyed right after their use",
          "[SOP][D3][destruction]") {
  auto a = analyze(R"(
    mk() { return [4, 5, 6]; }
    main() { var s; s = [1, 2, 3]; return #mk() + #(s[1:3]); }
  )");
  REQUIRE(destroys(a, "mk") == 0);
  REQUIRE(destroys(a, "main") == 1);
  using Kind = MoveAnalysis::DestructionPlan::SiteKind;
  REQUIRE(sites(a, Kind::TemporarySequence, "mk()") == 1);
  REQUIRE(sites(a, Kind::TemporarySequence, "s[1:3]") == 1);
}

TEST_CASE("SOP D3: R9.3 a moved owner gets no destroy",
          "[SOP][D3][destruction]") {
  auto a = analyze(R"(
    main() { var s, t; s = [1]; t = s; return #t; }
  )");
  REQUIRE(destroys(a, "main") == 1);
  REQUIRE(sites(a, MoveAnalysis::DestructionPlan::SiteKind::AtExit, "s") == 0);
  REQUIRE(sites(a, MoveAnalysis::DestructionPlan::SiteKind::AtExit, "t") == 1);
}

TEST_CASE("SOP D3: R9.4 a sequence of sequences is one named owner",
          "[SOP][D3][destruction]") {
  auto a = analyze("main() { var t, n; t = [[1, 2], [3]]; n = #t; return n; }");
  REQUIRE(classOf(a, "main", "t") == "Own");
  REQUIRE(destroys(a, "main") == 1);
}

// ===========================================================================
// R10 TOP is unchanged
// ===========================================================================

TEST_CASE("SOP D3: R10.1 owned sequences are not compared with ==",
          "[SOP][D3][ownership]") {
  rejected(R"(
    main() { var s, t; s = [1]; t = [1]; return s == t; }
  )", "compares their addresses");
}

TEST_CASE("SOP D3: R10.2 a TOP program types and owns exactly as before",
          "[SOP][D3][regression]") {
  auto a = analyze(R"(
    main() { var p, q; p = alloc 5; q = p; return *q; }
  )");
  REQUIRE(typeOf(a, "main", "p") == "own&int");
  REQUIRE(destroys(a, "main") == 1);
}

// ===========================================================================
// Boundaries of the generic-element rules (R2.7, R6.7, R8.2) and lambda flow
// ===========================================================================

TEST_CASE("SOP D3: R2.7 a requirement reached through &q moves to the formal q",
          "[SOP][D3][summaries]") {
  // wrap lends its own formal to first, which takes an element: the decision
  // is wrap's caller's, so it lands on wrap's formal and is judged at main.
  accepted(R"(
    first(p) { return (*p)[0]; }
    wrap(q) { var x; x = first(&q); return q; }
    main() { var s, t; s = [1, 2]; t = wrap(s); return #t; }
  )");
  rejected(R"(
    first(p) { return (*p)[0]; }
    wrap(q) { var x; x = first(&q); return q; }
    main() { var s, t; s = [alloc 1]; t = wrap(s); return #t; }
  )", "callee 'wrap' takes an element of formal 'q'");
}

TEST_CASE("SOP D3: R2.7 an element of a generic local cannot be judged anywhere",
          "[SOP][D3][summaries]") {
  // s is a local whose element type is a variable: no call can decide it.
  rejected(R"(
    g(v) { var s, x; s = [v]; x = s[0]; return 0; }
    main() { return g(1); }
  )", "cannot tell whether the elements of 's' are owned");
  rejected(R"(
    first(p) { return (*p)[0]; }
    g(v) { var s, x; s = [v]; x = first(&s); return 0; }
    main() { return g(1); }
  )", "cannot tell whether the elements of &s are owned");
}

TEST_CASE("SOP D3: R6.7 iterating a lent owned formal needs Copy elements",
          "[SOP][D3][summaries]") {
  accepted(R"(
    count(q) { var e, n; n = 0; for (e : &q) { n = n + 1; } return n; }
    main() { var s; s = [1, 2]; return count(s); }
  )");
  rejected(R"(
    count(q) { var e, n; n = 0; for (e : &q) { n = n + 1; } return n; }
    main() { var s, n; s = [alloc 1]; n = count(s); return n; }
  )", "owned sequence passed by value to formal 'q' of 'count'");
}

TEST_CASE("SOP D3: R6.6 another owner may move in a loop only if the body allows",
          "[SOP][D3][moves]") {
  // u is not the borrowed owner, so the loop borrow does not object; the
  // loop-body rule still does (u moved, and t left owned, by one iteration).
  rejected(R"(
    main() { var s, u, t, e; s = [1]; u = [2];
      for (e : &s) { t = u; } return 0; }
  )", "borrowed loop");
}

TEST_CASE("SOP D3: R7.4 a lambda returned by a function reaches its caller's calls",
          "[SOP][D3][callgraph]") {
  auto a = analyze(R"(
    mk() { var g; g = (x) => x + 1; return g; }
    main() { var h; h = mk(); return h(1); }
  )");
  ASTFunction *mainFn = nullptr;
  for (auto *f : a.ast->getFunctions()) {
    if (f->getName() == "main") {
      mainFn = f;
    }
  }
  auto lambdas = a.analysis->getCallGraph()->getLambdaCallees(mainFn);
  REQUIRE(lambdas.size() == 1);
  REQUIRE(SymbolTable::designate(*lambdas.begin()) == "(x) => (x + 1) @2:22");
}
