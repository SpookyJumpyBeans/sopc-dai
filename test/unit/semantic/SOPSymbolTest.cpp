/*! \file SOPSymbolTest.cpp
 *  \brief Symbol and scope tests for the SOP front end.
 *
 * Covers lambda parameter scoping, the two sections --psym adds, the for-loop
 * binder resolving to an existing var, and the boundaries between those rules.
 * Requirement IDs refer to REQUIREMENTS2.md.
 */

#include "ASTHelper.h"
#include "ASTLambdaExpr.h"
#include "SemanticError.h"
#include "SymbolTable.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <set>
#include <sstream>
#include <string>

namespace {

std::shared_ptr<SymbolTable> symbolsFor(const std::string &source) {
  std::stringstream stream;
  stream << source;
  auto ast = ASTHelper::build_ast(stream);
  // The AST is kept alive by the caller's string going out of scope after the
  // table is read, so everything is inspected inside the test body.
  return SymbolTable::build(ast.get());
}

std::string reportFor(const std::string &source) {
  std::stringstream stream;
  stream << source;
  auto ast = ASTHelper::build_ast(stream);
  auto table = SymbolTable::build(ast.get());
  std::stringstream out;
  table->print(out);
  return out.str();
}

// The program the deliverable uses to show what --psym reports.
const char *REFERENCE_PROGRAM = R"(main() {
  var add, s, x, r, e;
  add = (a, b) => a + b;
  s = [10, 20, 30];
  x = 0;
  for (e : s) { x = x + e; }
  r = add(x, 1);
  return r;
})";

} // namespace

/* ------------------------------------------- R6.7: what --psym reports */

TEST_CASE("SOP Symbols: R6.7 the reference program reports what is specified",
          "[SOP Symbols]") {
  auto report = reportFor(REFERENCE_PROGRAM);

  REQUIRE_THAT(report, Catch::Matchers::ContainsSubstring("Functions : {main}"));
  REQUIRE_THAT(report, Catch::Matchers::ContainsSubstring(
                           "Lambdas : {(a, b) => (a + b) @3:8}"));
  REQUIRE_THAT(report, Catch::Matchers::ContainsSubstring(
                           "Locals for function main : {add, e, r, s, x}"));
  REQUIRE_THAT(report,
               Catch::Matchers::ContainsSubstring(
                   "Params for lambda (a, b) => (a + b) @3:8 : {a, b}"));
}

TEST_CASE("SOP Symbols: R6.7 a lambda is designated by text and position",
          "[SOP Symbols]") {
  auto table = symbolsFor(REFERENCE_PROGRAM);
  auto lambdas = table->getLambdas();

  REQUIRE(lambdas.size() == 1);
  REQUIRE(lambdas[0] == "(a, b) => (a + b) @3:8");
}

TEST_CASE("SOP Symbols: R6.7 a lambda is not listed as a function",
          "[SOP Symbols]") {
  auto report = reportFor(REFERENCE_PROGRAM);
  // "Functions : {main}" and nothing else on that line.
  REQUIRE_THAT(report, Catch::Matchers::ContainsSubstring("Functions : {main}\n"));
}

TEST_CASE("SOP Symbols: R6.7 two lambdas at different positions are distinct",
          "[SOP Symbols]") {
  // Same text, different positions: the position is what separates them.
  auto table = symbolsFor(
      "main() { var f, g; f = (a) => a + 1; g = (a) => a + 1; return 0; }");
  REQUIRE(table->getLambdas().size() == 2);
}

/* ------------------------------------------- R6.6: parameters are scoped */

TEST_CASE("SOP Symbols: R6.6 parameters are listed under the lambda",
          "[SOP Symbols]") {
  auto table = symbolsFor(REFERENCE_PROGRAM);
  auto params = table->getLambdaParams("(a, b) => (a + b) @3:8");

  REQUIRE(params.size() == 2);
}

TEST_CASE("SOP Symbols: R6.6 parameters are absent from the function's locals",
          "[SOP Symbols]") {
  // Compared as whole names, not substrings: "add" contains both "a" and "d",
  // so a substring check here passes and fails for the wrong reasons.
  auto report = reportFor(REFERENCE_PROGRAM);
  auto open = report.find('{', report.find("Locals for function main"));
  auto close = report.find('}', open);
  auto inside = report.substr(open + 1, close - open - 1);

  std::set<std::string> locals;
  std::size_t start = 0;
  while (start < inside.size()) {
    auto comma = inside.find(',', start);
    auto name = inside.substr(start, comma - start);
    name.erase(0, name.find_first_not_of(' '));
    locals.insert(name);
    if (comma == std::string::npos)
      break;
    start = comma + 1;
  }

  REQUIRE(locals == std::set<std::string>{"add", "e", "r", "s", "x"});
  // a and b are the lambda's formals and must not have leaked into main.
  REQUIRE(locals.count("a") == 0);
  REQUIRE(locals.count("b") == 0);
}

TEST_CASE("SOP Symbols: R6.6 a lambda body may use its own parameter",
          "[SOP Symbols]") {
  REQUIRE_NOTHROW(
      symbolsFor("main() { var f; f = (a) => a + 1; return 0; }"));
}

TEST_CASE("SOP Symbols: R6.6 a nested lambda sees the outer parameter",
          "[SOP Symbols]") {
  // Scopes are searched innermost outward, so x resolves to the outer formal.
  REQUIRE_NOTHROW(
      symbolsFor("main() { var h; h = (x) => (y) => x + y; return 0; }"));
}

TEST_CASE("SOP Symbols: R6.6 a parameter does not escape its lambda",
          "[SOP Symbols]") {
  // `a` is a formal of the lambda only, so using it afterwards is undeclared.
  REQUIRE_THROWS_AS(
      symbolsFor("main() { var f, x; f = (a) => a; x = a; return 0; }"),
      SemanticError);
}

/* ------------------------------------------- R6.8: uniqueness per list */

TEST_CASE("SOP Symbols: R6.8 duplicate formals in one list are rejected",
          "[SOP Symbols]") {
  REQUIRE_THROWS_WITH(
      symbolsFor("main() { var f; f = (a, a) => a; return 0; }"),
      Catch::Matchers::ContainsSubstring(
          "a duplicated in lambda parameter list"));
}

TEST_CASE("SOP Symbols: R6.8 the same name in two lambdas is legal",
          "[SOP Symbols]") {
  REQUIRE_NOTHROW(symbolsFor(
      "main() { var f, g; f = (a) => a; g = (a) => a; return 0; }"));
}

TEST_CASE("SOP Symbols: R6.8 the same name in two functions is legal",
          "[SOP Symbols]") {
  // The flat, no-shadowing model scopes locals per function, so this is two
  // separate declarations rather than one shadowing the other.
  REQUIRE_NOTHROW(symbolsFor("one() { var v; v = 1; return v; }\n"
                             "two() { var v; v = 2; return v; }"));
}

TEST_CASE("SOP Symbols: R6.8 a lambda formal may reuse an unrelated local name",
          "[SOP Symbols]") {
  // `x` is a local of main and a formal of the lambda; they are different
  // scopes, so this is not shadowing and not a redeclaration.
  REQUIRE_NOTHROW(
      symbolsFor("main() { var x, f; x = 1; f = (x) => x; return 0; }"));
}

/* ------------------------------------------- R6.5: the loop binder */

TEST_CASE("SOP Symbols: R6.5 a declared binder resolves", "[SOP Symbols]") {
  REQUIRE_NOTHROW(symbolsFor(
      "main() { var s, e, x; s = [1]; for (e : s) { x = e; } return 0; }"));
}

TEST_CASE("SOP Symbols: R6.5 an undeclared binder is a symbol error",
          "[SOP Symbols]") {
  REQUIRE_THROWS_WITH(
      symbolsFor("main() { var s, x; s = [1]; for (e : s) { x = 0; } return 0; }"),
      Catch::Matchers::ContainsSubstring("e undeclared in function main"));
}

TEST_CASE("SOP Symbols: R6.5 an undeclared range binder is a symbol error",
          "[SOP Symbols]") {
  REQUIRE_THROWS_WITH(
      symbolsFor("main() { var x; for (i : 1 .. 5) { x = 0; } return 0; }"),
      Catch::Matchers::ContainsSubstring("i undeclared in function main"));
}

TEST_CASE("SOP Symbols: R6.5 the binder stays an ordinary local",
          "[SOP Symbols]") {
  // The loop introduces no scope: e is reported among main's locals, exactly
  // as the var declaration put it there.
  auto report = reportFor(
      "main() { var s, e, x; s = [1]; for (e : s) { x = e; } return 0; }");
  REQUIRE_THAT(report, Catch::Matchers::ContainsSubstring(
                           "Locals for function main : {e, s, x}"));
}

TEST_CASE("SOP Symbols: R6.5 a binder resolves without the subject typing",
          "[SOP Symbols]") {
  // Iterating an integer is ill typed and still resolves here: the binder
  // question is about names, not types (R0.1).
  REQUIRE_NOTHROW(symbolsFor(
      "main() { var n, e, x; n = 7; for (e : n) { x = e; } return 0; }"));
}

/* ------------------------------------------- R6.9: locations survive */

TEST_CASE("SOP Symbols: R6.9 a lambda records the position diagnostics need",
          "[SOP Symbols]") {
  std::stringstream stream;
  stream << REFERENCE_PROGRAM;
  auto ast = ASTHelper::build_ast(stream);
  auto *lambda = ASTHelper::find_node<ASTLambdaExpr>(ast);

  REQUIRE(lambda != nullptr);
  REQUIRE(lambda->getLine() == 3);
  REQUIRE(lambda->getColumn() == 8);
}
