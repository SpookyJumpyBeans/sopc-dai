// Deliverable 5: unit tests for the sequence transformations of --opt=sop.
//
// Each test compiles a small program through the front end and semantic
// analysis, runs SequenceOptFacts, and checks the decision it records (the
// --popt remark) and the IR code generation emits with the facts, against the
// IR without them (exactly as Deliverable 4 generated it). The IR is read
// before any LLVM pass, so what is absent was never emitted. Test names cite
// the requirements in REQUIREMENTS5.md.

#include "ASTHelper.h"
#include "CodeGenerator.h"
#include "SemanticAnalysis.h"
#include "SemanticError.h"
#include "SequenceOptFacts.h"

#include "llvm/IR/Function.h"
#include "llvm/IR/Module.h"
#include "llvm/IR/Verifier.h"
#include "llvm/Support/raw_ostream.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <memory>
#include <sstream>
#include <string>

using Catch::Matchers::ContainsSubstring;

namespace {

struct Compiled {
  std::shared_ptr<ASTProgram> ast;
  std::shared_ptr<SemanticAnalysis> analysis;
  std::unique_ptr<SequenceOptFacts> facts;
  std::shared_ptr<llvm::Module> module;
};

/* Compile \p source; with \p sop the facts drive code generation. */
Compiled compile(const std::string &source, bool sop = true) {
  std::stringstream stream(source);
  Compiled c;
  c.ast = ASTHelper::build_ast(stream);
  c.analysis = SemanticAnalysis::analyze(c.ast.get());
  c.facts = SequenceOptFacts::analyze(c.ast.get(), c.analysis.get());
  if (sop) {
    c.analysis->setSequenceOptFacts(c.facts.get());
  }
  c.module = CodeGenerator::generate(c.ast.get(), c.analysis.get(), "d5");
  std::string errors;
  llvm::raw_string_ostream os(errors);
  INFO(errors);
  REQUIRE_FALSE(llvm::verifyModule(*c.module, &os));
  return c;
}

std::string irOf(const Compiled &c, const std::string &name) {
  auto *fn = c.module->getFunction(name == "main" ? "_top_main" : name);
  REQUIRE(fn != nullptr);
  std::string text;
  llvm::raw_string_ostream os(text);
  fn->print(os);
  return text;
}

/* The whole module, where the !sop.opt strings themselves are printed. */
std::string moduleText(const Compiled &c) {
  std::string text;
  llvm::raw_string_ostream os(text);
  c.module->print(os, nullptr);
  return text;
}

std::string remarks(const Compiled &c) {
  std::ostringstream os;
  c.facts->print(os);
  return os.str();
}

std::size_t count(const std::string &hay, const std::string &needle) {
  std::size_t n = 0;
  for (auto pos = hay.find(needle); pos != std::string::npos;
       pos = hay.find(needle, pos + 1)) {
    ++n;
  }
  return n;
}

/* The failure call of an access check, once per check emitted by D4. */
const char *const CHECK = "call void @_top_index_error";

} // namespace

// ---------------------------------------------------------------------------
// R1: bounds-check elimination (T1)
// ---------------------------------------------------------------------------

TEST_CASE("SOP D5: R1.1 a canonical loop over a local drops the check",
          "[SOP][D5][T1]") {
  const std::string src = R"(main() {
    var s, i, a; s = [3, 1, 4]; a = 0;
    for (i : 0 .. #s) { output s[i]; a = a + s[i]; }
    return a; })";
  auto opt = compile(src);
  auto plain = compile(src, false);
  REQUIRE(count(irOf(plain, "main"), CHECK) == 2);
  auto ir = irOf(opt, "main");
  REQUIRE(count(ir, CHECK) == 0);
  REQUIRE(count(ir, "_top_index_error") == 0);
  REQUIRE_THAT(ir, ContainsSubstring("!sop.opt"));
  REQUIRE_THAT(remarks(opt),
               ContainsSubstring("T1 applied: removed the bounds check on s[i]: "
                                 "0 <= i < #s at every access, and s is only "
                                 "read in the loop"));
}

TEST_CASE("SOP D5: R1.2 a borrowed *p is a place, and passing p on is a read",
          "[SOP][D5][T1]") {
  auto c = compile(R"(n(p) { return #*p; }
    sum(p) { var i, a; a = 0;
      for (i : 0 .. #*p) { a = a + (*p)[i] * n(p); } return a; }
    main() { var s; s = [1, 2]; return sum(&s); })");
  REQUIRE(count(irOf(c, "sum"), CHECK) == 0);
  REQUIRE_THAT(remarks(c), ContainsSubstring(
                               "*p is borrowed, so its sequence cannot change"));
}

TEST_CASE("SOP D5: R1.1 a literal lower bound >= 0 and a positive step qualify",
          "[SOP][D5][T1]") {
  auto c = compile(R"(main() { var s, i, a; s = [1, 2, 3, 4]; a = 0;
    for (i : 1 .. #s by 2) { a = a + s[i]; } return a; })");
  REQUIRE(count(irOf(c, "main"), CHECK) == 0);
  REQUIRE_THAT(remarks(c), ContainsSubstring("1 <= i < #s"));
}

TEST_CASE("SOP D5: R1.1 the loop shape withholds T1 (step, lower, upper)",
          "[SOP][D5][T1][near-miss]") {
  auto c = compile(R"(main(k) { var s, i, a, lo; s = [1, 2, 3]; a = 0; lo = 0;
    for (i : 2 .. 0 by -1) { a = a + s[i]; }
    for (i : lo .. #s) { a = a + s[i]; }
    for (i : 0 .. #s by k) { a = a + s[i]; }
    for (i : 0 .. #s + 1) { a = a + 0; }
    for (i : 0 .. 3) { a = a + s[i]; }
    return a; })");
  REQUIRE(count(irOf(c, "main"), CHECK) == 4);
  auto r = remarks(c);
  REQUIRE_THAT(r, ContainsSubstring("the step -1 is not a positive literal"));
  REQUIRE_THAT(r, ContainsSubstring("the lower bound lo is not a literal >= 0"));
  REQUIRE_THAT(r, ContainsSubstring("the step k is not a positive literal"));
  REQUIRE_THAT(r, ContainsSubstring("the upper bound 3 is not #P"));
  REQUIRE(count(r, "applied") == 0);
}

TEST_CASE("SOP D5: R1.3 a binder that is assigned, lent or rebound withholds T1",
          "[SOP][D5][T1][near-miss]") {
  auto c = compile(R"(bump(q) { *q = *q + 1; return 0; }
    assigned() { var s, i, a; s = [1, 2, 3]; a = 0;
      for (i : 0 .. #s) { i = i + 0; a = a + s[i]; } return a; }
    lent() { var s, i, a, z; s = [1, 2, 3]; a = 0;
      for (i : 0 .. #s) { z = bump(&i); a = a + s[i]; } return a; }
    main() { return assigned() + lent(); })");
  REQUIRE(count(irOf(c, "assigned"), CHECK) == 1);
  REQUIRE(count(irOf(c, "lent"), CHECK) == 1);
  REQUIRE(count(remarks(c), "i is assigned, lent or rebound in the loop") == 2);
}

TEST_CASE("SOP D5: R1.4 an owner moved in the body withholds T1",
          "[SOP][D5][T1][near-miss]") {
  auto c = compile(R"(g(u) { return #u; }
    main() { var s, i, a; s = [1, 2, 3]; a = 0;
      for (i : 0 .. #s) { a = a + g(s); s = [7]; a = a + s[i]; }
      return a; })");
  REQUIRE(count(irOf(c, "main"), CHECK) == 1);
  REQUIRE_THAT(remarks(c),
               ContainsSubstring("the owner s is used as g(s) at line 3, which "
                                 "may move it or rebind it"));
}

TEST_CASE("SOP D5: R1.4 lending the owner (&s) is a read and keeps T1",
          "[SOP][D5][T1]") {
  auto c = compile(R"(n(p) { return #*p; }
    main() { var s, i, a; s = [1, 2, 3]; a = 0;
      for (i : 0 .. #s) { a = a + n(&s) + s[i]; } return a; })");
  REQUIRE(count(irOf(c, "main"), CHECK) == 0);
}

TEST_CASE("SOP D5: R1.5 an access to another sequence than the bound's is checked",
          "[SOP][D5][T1][near-miss]") {
  auto c = compile(R"(main() { var s, u, i, a; s = [1, 2]; u = [1, 2, 3];
    a = 0; for (i : 0 .. #u) { a = a + u[i] + s[i]; } return a; })");
  REQUIRE(count(irOf(c, "main"), CHECK) == 1); // s[i] keeps it, u[i] does not
  auto r = remarks(c);
  REQUIRE_THAT(r, ContainsSubstring("s is not the sequence of the bound #u"));
  REQUIRE(count(r, "T1 applied") == 1);
}

TEST_CASE("SOP D5: R1.7 only the proven access loses its check",
          "[SOP][D5][T1]") {
  auto c = compile(R"(main(k) { var s, i, a; s = [1, 2, 3]; a = 0;
    for (i : 0 .. #s) { a = a + s[i] + s[k]; } return a; })");
  REQUIRE(count(irOf(c, "main"), CHECK) == 1); // s[k] is not the binder
}

// ---------------------------------------------------------------------------
// R2: read-only slice views (T2)
// ---------------------------------------------------------------------------

TEST_CASE("SOP D5: R2.5 a view allocates nothing and copies nothing",
          "[SOP][D5][T2]") {
  const std::string src = R"(main() { var s, t, e, a;
    s = [9, 8, 7, 6]; t = s[1:3]; a = 0;
    for (e : &t) { a = a + e; } return a + #t + t[0]; })";
  auto plain = compile(src, false);
  auto opt = compile(src);
  auto before = irOf(plain, "main");
  auto after = irOf(opt, "main");
  REQUIRE(count(before, "@calloc(") == 2); // the literal and the slice
  REQUIRE(count(after, "@calloc(") == 1);  // the literal only
  REQUIRE(count(before, "llvm.memcpy") == 1);
  REQUIRE(count(after, "llvm.memcpy") == 0);
  REQUIRE_THAT(after, ContainsSubstring("t.view.base"));
  REQUIRE_THAT(after, ContainsSubstring("!sop.opt"));
  REQUIRE_THAT(remarks(opt),
               ContainsSubstring("T2 applied: made t a view of s[1:3] with no "
                                 "copy: t is only read (3 uses)"));
}

TEST_CASE("SOP D5: R2.5 a view keeps the slice check and its own index check",
          "[SOP][D5][T2]") {
  auto c = compile(R"(main(k) { var s, t; s = [1, 2, 3]; t = s[0:k];
    return t[1]; })");
  auto ir = irOf(c, "main");
  REQUIRE_THAT(ir, ContainsSubstring("slice.inbounds"));
  REQUIRE(count(ir, CHECK) == 1); // t[1] against #t
  REQUIRE_THAT(ir, ContainsSubstring("view.len"));
}

TEST_CASE("SOP D5: R2.6 a view is never released; its source once",
          "[SOP][D5][T2]") {
  const std::string src = R"(main() { var s, t; s = [1, 2, 3];
    t = s[1:3]; return t[0]; })";
  REQUIRE(count(irOf(compile(src, false), "main"), "call void @_top_destroy_seq") == 2);
  REQUIRE(count(irOf(compile(src), "main"), "call void @_top_destroy_seq") == 1);
}

TEST_CASE("SOP D5: R2.7 T1 applies to a loop over a view of a borrowed source",
          "[SOP][D5][T1][T2]") {
  auto c = compile(R"(win(p, k) { var w, i, a; w = (*p)[k : k + 2]; a = 0;
      for (i : 0 .. #w) { a = a + w[i]; } return a; }
    main() { var s; s = [1, 2, 3]; return win(&s, 1); })");
  auto ir = irOf(c, "win");
  REQUIRE(count(ir, "@calloc(") == 0);
  REQUIRE(count(ir, CHECK) == 0);
  REQUIRE_THAT(moduleText(c), ContainsSubstring("T1+T2: view element, bounds proven"));
}

TEST_CASE("SOP D5: R2.3 a view passed on or returned stays a copy",
          "[SOP][D5][T2][near-miss]") {
  auto c = compile(R"(f(u) { return #u; }
    passed() { var s, t; s = [1, 2, 3]; t = s[0:2]; return f(t); }
    tailof(s) { var t; t = s[1:#s]; return t; }
    main() { var r; r = tailof([1, 2]); return passed() + #r; })");
  REQUIRE(count(irOf(c, "passed"), "llvm.memcpy") == 1);
  REQUIRE(count(irOf(c, "tailof"), "llvm.memcpy") == 1);
  auto r = remarks(c);
  REQUIRE_THAT(r, ContainsSubstring("t is used as f(t) at line 2"));
  REQUIRE_THAT(r, ContainsSubstring("t is used as return t; at line 3"));
}

TEST_CASE("SOP D5: R2.4 a source moved while the view is live keeps the copy",
          "[SOP][D5][T2][near-miss]") {
  auto c = compile(R"(g(u) { return #u; }
    main() { var s, t, a; s = [1, 2, 3]; t = s[1:3]; a = g(s);
      return a + t[0]; })");
  REQUIRE(count(irOf(c, "main"), "llvm.memcpy") == 1);
  REQUIRE_THAT(remarks(c), ContainsSubstring(
                               "the source's owner s is used as g(s) at line 2 "
                               "while t is live"));
}

TEST_CASE("SOP D5: R2.2 a slice on both paths is two assignments: copies",
          "[SOP][D5][T2][near-miss]") {
  auto c = compile(R"(main(c) { var s, t; s = [1, 2, 3, 4];
    if (c > 0) { t = s[0:2]; } else { t = s[2:4]; } return t[0]; })");
  REQUIRE(count(irOf(c, "main"), "llvm.memcpy") == 2);
  REQUIRE(count(remarks(c), "t is assigned more than once") == 2);
}

TEST_CASE("SOP D5: R2.2 a slice on one path only is rejected before T2 runs",
          "[SOP][D5][T2]") {
  std::stringstream stream(R"(main(c) { var s, t, a; s = [1, 2]; a = 0;
    if (c > 0) { t = s[0:1]; a = t[0]; } return a; })");
  auto ast = ASTHelper::build_ast(stream);
  REQUIRE_THROWS_AS(SemanticAnalysis::analyze(ast.get()), SemanticError);
}

TEST_CASE("SOP D5: R2.2 one top-level slice is a view on every path",
          "[SOP][D5][T2]") {
  auto c = compile(R"(main(c) { var s, t, a; s = [1, 2, 3]; a = 0;
    t = s[0:2];
    if (c > 0) { a = t[0]; } else { a = #t; }
    while (a > 10) { a = a - t[1]; }
    return a; })");
  REQUIRE(count(irOf(c, "main"), "llvm.memcpy") == 0);
  REQUIRE_THAT(remarks(c), ContainsSubstring("t is only read (3 uses)"));
}

TEST_CASE("SOP D5: R2.3 the source of another slice is a copy, the slice a view",
          "[SOP][D5][T2]") {
  auto c = compile(R"(main() { var s, t, u; s = [1, 2, 3, 4];
    t = s[1:4]; u = t[0:1]; return u[0] + #t; })");
  auto ir = irOf(c, "main");
  REQUIRE(count(ir, "llvm.memcpy") == 1); // t
  REQUIRE_THAT(ir, ContainsSubstring("u.view.base"));
}

TEST_CASE("SOP D5: R2.1 a slice of an unnamed sequence is not a view",
          "[SOP][D5][T2][near-miss]") {
  auto c = compile(R"(main() { var t; t = [5, 6, 7][1:3]; return t[0]; })");
  REQUIRE(count(irOf(c, "main"), "llvm.memcpy") == 1);
  REQUIRE_THAT(remarks(c),
               ContainsSubstring("the source [5, 6, 7] is not a local or a "
                                 "borrowed *p"));
}

// ---------------------------------------------------------------------------
// R0 and R3: inspection, and what must not change
// ---------------------------------------------------------------------------

TEST_CASE("SOP D5: R0.2 remarks are in source order, one per candidate",
          "[SOP][D5]") {
  auto c = compile(R"(main() { var s, t, i, a; s = [1, 2, 3]; a = 0;
    t = s[0:2];
    for (i : 0 .. #s) { a = a + s[i]; }
    return a + t[0]; })");
  auto r = remarks(c);
  REQUIRE(r.rfind("2:4: T2 applied", 0) == 0);
  REQUIRE_THAT(r, ContainsSubstring("\n3:32: T1 applied"));
  REQUIRE(count(r, "\n") == 2);
}

TEST_CASE("SOP D5: R3.1 a TOP program has no candidates and the same IR",
          "[SOP][D5]") {
  const std::string src = R"(fib(n) { var r; if (n > 1) { r = fib(n - 1) +
      fib(n - 2); } else { r = n; } return r; }
    main() { var p, x; p = alloc 3; x = *p; while (x > 0) { x = x - 1; }
      return fib(10) + x; })";
  auto opt = compile(src);
  auto plain = compile(src, false);
  REQUIRE(remarks(opt).empty());
  REQUIRE(irOf(opt, "main") == irOf(plain, "main"));
  REQUIRE(irOf(opt, "fib") == irOf(plain, "fib"));
}

TEST_CASE("SOP D5: R3.1 without --opt=sop the D4 code is generated",
          "[SOP][D5]") {
  auto c = compile(R"(main() { var s, t, i, a; s = [1, 2, 3]; a = 0;
    t = s[0:2]; for (i : 0 .. #s) { a = a + s[i]; } return a + t[0]; })",
                   false);
  REQUIRE_FALSE(remarks(c).empty()); // the facts exist ...
  auto ir = irOf(c, "main");         // ... but code generation ignores them
  REQUIRE(count(ir, CHECK) == 2);
  REQUIRE(count(ir, "llvm.memcpy") == 1);
  REQUIRE(count(ir, "!sop.opt") == 0);
}
