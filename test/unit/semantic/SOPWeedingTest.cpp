/*! \file SOPWeedingTest.cpp
 *  \brief Weeding tests: what may be assigned to, and what may be borrowed.
 *
 * These are two separate questions with different answers, and the tests are
 * arranged to pin the rule in both directions. Requirement IDs refer to
 * REQUIREMENTS2.md.
 */

#include "ASTHelper.h"
#include "CheckAssignable.h"
#include "SemanticError.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <sstream>
#include <string>

namespace {

void check(const std::string &source) {
  std::stringstream stream;
  stream << source;
  auto ast = ASTHelper::build_ast(stream);
  CheckAssignable::check(ast.get());
}

//! A program whose only interesting statement is an assignment.
std::string assigning(const std::string &statement) {
  return "main() { var s, x, i, p; s = [1, 2]; i = 0; x = 1; " + statement +
         " return 0; }";
}

//! A program that borrows something as a call argument.
std::string borrowing(const std::string &target) {
  return "read(p) { return *p; }\n"
         "main() { var s, x, i, r; s = [1, 2]; i = 0; x = 1;"
         " r = read(&" +
         target + "); return 0; }";
}

} // namespace

/* ------------------------------------------- R7.2: assignment l-values */

TEST_CASE("SOP Weeding: R7.2 a variable is an assignment target",
          "[SOP Weeding]") {
  REQUIRE_NOTHROW(check(assigning("x = 2;")));
}

TEST_CASE("SOP Weeding: R7.2 a dereference is an assignment target",
          "[SOP Weeding]") {
  REQUIRE_NOTHROW(check(assigning("*p = 2;")));
}

TEST_CASE("SOP Weeding: R7.2 an index is not an assignment target",
          "[SOP Weeding]") {
  REQUIRE_THROWS_WITH(check(assigning("s[i] = x;")),
                      Catch::Matchers::ContainsSubstring("s[i] not an l-value"));
}

TEST_CASE("SOP Weeding: R7.2 a length is not an assignment target",
          "[SOP Weeding]") {
  REQUIRE_THROWS_WITH(check(assigning("#s = x;")),
                      Catch::Matchers::ContainsSubstring("#s not an l-value"));
}

TEST_CASE("SOP Weeding: R7.2 a slice is not an assignment target",
          "[SOP Weeding]") {
  REQUIRE_THROWS_WITH(
      check(assigning("s[0:1] = x;")),
      Catch::Matchers::ContainsSubstring("s[0:1] not an l-value"));
}

TEST_CASE("SOP Weeding: R7.2 a literal is not an assignment target",
          "[SOP Weeding]") {
  REQUIRE_THROWS_WITH(
      check(assigning("[1, 2] = x;")),
      Catch::Matchers::ContainsSubstring("[1, 2] not an l-value"));
}

TEST_CASE("SOP Weeding: R7.2 an assignment error names the statement's line",
          "[SOP Weeding]") {
  REQUIRE_THROWS_WITH(check(assigning("s[i] = x;")),
                      Catch::Matchers::ContainsSubstring("Assignment error"));
}

/* ------------------------------------------- R7.3: borrow targets */

TEST_CASE("SOP Weeding: R7.3 a variable is a borrow target",
          "[SOP Weeding]") {
  REQUIRE_NOTHROW(check(borrowing("x")));
}

TEST_CASE("SOP Weeding: R7.3 a sequence element is a borrow target",
          "[SOP Weeding]") {
  // The rule SOP adds: an element exists in memory, so it can be referred to.
  REQUIRE_NOTHROW(check(borrowing("s[i]")));
}

TEST_CASE("SOP Weeding: R7.3 a dereference is not a borrow target",
          "[SOP Weeding]") {
  // Predates SOP, and is the reason the two predicates are not nested: a
  // dereference is assignable but not borrowable.
  REQUIRE_THROWS_WITH(check(borrowing("(*p)")),
                      Catch::Matchers::ContainsSubstring("not an l-value"));
}

/* ------------------------------------------- R7.4: not borrow targets */

TEST_CASE("SOP Weeding: R7.4 a length is not a borrow target",
          "[SOP Weeding]") {
  REQUIRE_THROWS_WITH(check(borrowing("#s")),
                      Catch::Matchers::ContainsSubstring("#s not an l-value"));
}

TEST_CASE("SOP Weeding: R7.4 a slice is not a borrow target",
          "[SOP Weeding]") {
  REQUIRE_THROWS_WITH(
      check(borrowing("s[0:1]")),
      Catch::Matchers::ContainsSubstring("s[0:1] not an l-value"));
}

TEST_CASE("SOP Weeding: R7.4 a sequence literal is not a borrow target",
          "[SOP Weeding]") {
  REQUIRE_THROWS_WITH(
      check(borrowing("[1, 2, 3]")),
      Catch::Matchers::ContainsSubstring("[1, 2, 3] not an l-value"));
}

TEST_CASE("SOP Weeding: R7.4 a borrow error is reported as an address-of error",
          "[SOP Weeding]") {
  REQUIRE_THROWS_WITH(check(borrowing("#s")),
                      Catch::Matchers::ContainsSubstring("Address of error"));
}

/* ------------------------------------------- R7.1: the two differ */

TEST_CASE("SOP Weeding: R7.1 an index is borrowable but not assignable",
          "[SOP Weeding]") {
  // One test, both directions, because this pair is the whole point of having
  // two predicates rather than one.
  REQUIRE_NOTHROW(check(borrowing("s[i]")));
  REQUIRE_THROWS_AS(check(assigning("s[i] = x;")), SemanticError);
}

TEST_CASE("SOP Weeding: R7.1 a dereference is assignable but not borrowable",
          "[SOP Weeding]") {
  // The opposite direction, which is why neither predicate contains the other.
  REQUIRE_NOTHROW(check(assigning("*p = 2;")));
  REQUIRE_THROWS_AS(check(borrowing("(*p)")), SemanticError);
}

/* ------------------------------------------- R0.1: no typing here */

TEST_CASE("SOP Weeding: R0.1 weeding does not care what is indexed",
          "[SOP Weeding]") {
  // Borrowing an element of an integer is ill typed and structurally fine.
  REQUIRE_NOTHROW(check("read(p) { return *p; }\n"
                        "main() { var n, i, r; n = 7; i = 0;"
                        " r = read(&n[i]); return 0; }"));
}

TEST_CASE("SOP Weeding: R0.3 reversed slice bounds are not checked",
          "[SOP Weeding]") {
  REQUIRE_NOTHROW(check(assigning("x = s[5:1];")));
}
