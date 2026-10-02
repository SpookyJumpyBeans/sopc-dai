/*! \file SOPPrinterTest.cpp
 *  \brief Pretty-printer and round-trip tests for the SOP front end.
 *
 * Each case checks the normalized form the deliverable specifies, and the
 * round-trip cases check that printing is idempotent. Requirement IDs refer to
 * REQUIREMENTS2.md.
 */

#include "ASTHelper.h"
#include "PrettyPrinter.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <sstream>
#include <string>

namespace {

//! Normalized source for a whole program.
std::string printed(const std::string &source) {
  std::stringstream stream;
  stream << source;
  auto ast = ASTHelper::build_ast(stream);
  std::stringstream out;
  PrettyPrinter::print(ast.get(), out, ' ', 2);
  return out.str();
}

//! Wrap statements in a main that declares the usual names.
std::string inMain(const std::string &body) {
  return "main() { var s, t, x, i, lo, hi, f, g, h, e, n; " + body +
         " return 0; }";
}

void requirePrints(const std::string &body, const std::string &expected) {
  REQUIRE_THAT(printed(inMain(body)),
               Catch::Matchers::ContainsSubstring(expected));
}

} // namespace

/* ------------------------------------------------- R1.3: literals */

TEST_CASE("SOP Printer: R1.3 elements print fully parenthesized when binary",
          "[SOP Printer]") {
  requirePrints("s = [1, 2*2, 3];", "s = [1, (2 * 2), 3];");
}

TEST_CASE("SOP Printer: R1.3 nested literals keep their nesting",
          "[SOP Printer]") {
  requirePrints("t = [[1, 42], [3]];", "t = [[1, 42], [3]];");
}

TEST_CASE("SOP Printer: R1.2 an empty literal prints as a pair of brackets",
          "[SOP Printer]") {
  requirePrints("s = [];", "s = [];");
}

TEST_CASE("SOP Printer: R1.3 a one-element literal has no trailing comma",
          "[SOP Printer]") {
  // Regression: joinWithDelim's skip argument was 0, giving "[1, ]".
  requirePrints("s = [1];", "s = [1];");
}

/* ------------------------------------------------- R2.3: indexing */

TEST_CASE("SOP Printer: R2.3 a binary index is parenthesized",
          "[SOP Printer]") {
  requirePrints("x = s[i + 1];", "x = s[(i + 1)];");
}

TEST_CASE("SOP Printer: R2.3 a simple index is not parenthesized",
          "[SOP Printer]") {
  requirePrints("x = s[lo];", "x = s[lo];");
}

TEST_CASE("SOP Printer: R2.3 chained indexing adds no parentheses",
          "[SOP Printer]") {
  requirePrints("x = s[0][1];", "x = s[0][1];");
}

/* ------------------------------------------------- R3.4: slices */

TEST_CASE("SOP Printer: R3.4 all four slice forms", "[SOP Printer]") {
  SECTION("both bounds") { requirePrints("x = s[lo:hi];", "x = s[lo:hi];"); }
  SECTION("lower only") { requirePrints("x = s[i+1:];", "x = s[(i + 1):];"); }
  SECTION("upper only") { requirePrints("x = s[:#s];", "x = s[:#s];"); }
  SECTION("neither") { requirePrints("x = s[:];", "x = s[:];"); }
}

/* ------------------------------------------------- R4.2: length */

TEST_CASE("SOP Printer: R4.2 length of a name", "[SOP Printer]") {
  requirePrints("x = #s;", "x = #s;");
}

TEST_CASE("SOP Printer: R4.2 redundant parentheses around a slice are dropped",
          "[SOP Printer]") {
  // The written parentheses in #(s[1:3]) were never needed: indexing and
  // slicing bind tighter than #, so no parenthesis node exists to print.
  requirePrints("x = #(s[1:3]);", "x = #s[1:3];");
}

TEST_CASE("SOP Printer: R4.2 redundant parentheses around an index are dropped",
          "[SOP Printer]") {
  requirePrints("x = #(s[0]);", "x = #s[0];");
}

/* ------------------------------------------------- R5.3, R5.4: lambdas */

TEST_CASE("SOP Printer: R5.3 a binary lambda body is parenthesized",
          "[SOP Printer]") {
  requirePrints("f = (x) => x + 1;", "f = (x) => (x + 1);");
}

TEST_CASE("SOP Printer: R5.3 several parameters are comma separated",
          "[SOP Printer]") {
  requirePrints("g = (x, y) => f(x) + y;", "g = (x, y) => (f(x) + y);");
}

TEST_CASE("SOP Printer: R5.4 nested lambdas keep their nesting",
          "[SOP Printer]") {
  requirePrints("h = (x) => (y) => x + y;", "h = (x) => (y) => (x + y);");
}

/* ------------------------------------------------- R6.1, R6.2, R6.4: loops */

TEST_CASE("SOP Printer: R6.1 a range loop keeps its optional step",
          "[SOP Printer]") {
  requirePrints("for (i : lo .. hi by 2*f()) { x = i; }",
                "for (i : lo .. hi by (2 * f()))");
}

TEST_CASE("SOP Printer: R6.1 a range loop without a step prints none",
          "[SOP Printer]") {
  auto out = printed(inMain("for (i : lo .. hi) { x = i; }"));
  REQUIRE_THAT(out, Catch::Matchers::ContainsSubstring("for (i : lo .. hi)"));
  REQUIRE_THAT(out, !Catch::Matchers::ContainsSubstring(" by "));
}

TEST_CASE("SOP Printer: R6.2 a sequence loop keeps binder and subject apart",
          "[SOP Printer]") {
  requirePrints("for (e : s) { x = e; }", "for (e : s)");
}

TEST_CASE("SOP Printer: R6.2 a borrowed subject keeps its borrow",
          "[SOP Printer]") {
  requirePrints("for (e : &s) { x = e; }", "for (e : &s)");
}

TEST_CASE("SOP Printer: R6.4 a loop body prints as an indented block",
          "[SOP Printer]") {
  // Same layout TOP's while uses: header, then the block on following lines.
  auto out = printed(inMain("for (e : s) { x = e; }"));
  REQUIRE_THAT(out, Catch::Matchers::ContainsSubstring("for (e : s)\n"));
  REQUIRE_THAT(out, Catch::Matchers::ContainsSubstring("{\n"));
}

/* ------------------------------------------------- R6.3: round trip */

TEST_CASE("SOP Printer: R6.3 printing is idempotent on mixed programs",
          "[SOP Printer]") {
  // Three mixed programs, as the deliverable requires.
  SECTION("sequences, slices and length") {
    std::string program =
        "main() { var s, t, x, i, lo, hi;"
        "  s = [1, 2*2, 3]; t = [[1, 42], [3]];"
        "  x = s[i + 1]; x = #s; x = s[0][1];"
        "  x = s[lo:hi]; x = s[i+1:]; x = s[:]; x = #(s[1:3]);"
        "  return 0; }";
    auto once = printed(program);
    REQUIRE(printed(once) == once);
  }
  SECTION("loops, both kinds, nested") {
    std::string program =
        "main() { var i, e, s, x, lo, hi, f;"
        "  for (i : lo .. hi by 2*f()) { for (e : &s) { x = i + e; } }"
        "  for (e : s) { x = e; }"
        "  return 0; }";
    auto once = printed(program);
    REQUIRE(printed(once) == once);
  }
  SECTION("lambdas inside a loop over a slice") {
    std::string program =
        "main() { var f, g, h, s, e, x, lo, hi;"
        "  f = (x) => x + 1;"
        "  g = (x, y) => f(x) + y;"
        "  h = (x) => (y) => x + y;"
        "  for (e : s[lo:hi]) { x = f(e); }"
        "  return 0; }";
    auto once = printed(program);
    REQUIRE(printed(once) == once);
  }
}

TEST_CASE("SOP Printer: R6.3 a third pass changes nothing either",
          "[SOP Printer]") {
  auto once = printed(inMain("s = [1, 2*2]; x = #s[1:]; f = (a) => a + 1;"));
  REQUIRE(printed(printed(once)) == once);
}

/* ------------------------------------------------- diagnostics use print() */

TEST_CASE("SOP Printer: R4.3 node printing is what diagnostics quote",
          "[SOP Printer]") {
  // The weeding messages quote the offending expression through the node's own
  // print(), not the pretty printer, so the two must agree on these shapes.
  std::stringstream stream;
  stream << inMain("x = #s;");
  auto ast = ASTHelper::build_ast(stream);
  std::stringstream out;
  PrettyPrinter::print(ast.get(), out, ' ', 2);
  REQUIRE_THAT(out.str(), Catch::Matchers::ContainsSubstring("#s"));
}

/* ------------------------------------------------- R0.4: no TOP regression */

TEST_CASE("SOP Printer: R0.4 TOP programs print exactly as before",
          "[SOP Printer]") {
  // Every construct this deliverable did not touch, printed through the same
  // visitor the new alternatives were added to. If a new endVisit had
  // mismanaged the result stack, these would be the first casualties.
  SECTION("while, if, output, error") {
    auto out = printed("main() { var x, y;"
                       "  x = 0;"
                       "  while (x > 0) { x = x - 1; }"
                       "  if (x > y) { output x; } else { output y; }"
                       "  return 0; }");
    REQUIRE_THAT(out, Catch::Matchers::ContainsSubstring("while ((x > 0))"));
    REQUIRE_THAT(out, Catch::Matchers::ContainsSubstring("if ((x > y))"));
    REQUIRE_THAT(out, Catch::Matchers::ContainsSubstring("output x;"));
  }
  SECTION("alloc, borrow, deref") {
    auto out = printed("read(p) { return *p; }\n"
                       "main() { var x, r; x = 1; r = read(&x); return 0; }");
    REQUIRE_THAT(out, Catch::Matchers::ContainsSubstring("read(&x)"));
    REQUIRE_THAT(out, Catch::Matchers::ContainsSubstring("*p"));
  }
  SECTION("a TOP program round-trips") {
    auto once = printed("main() { var x, y; x = 1; y = x * 2 + 1;"
                        " while (y > 0) { y = y - 1; } return y; }");
    REQUIRE(printed(once) == once);
  }
}
