/*! \file SOPVisualizerTest.cpp
 *  \brief AST visualizer (--past) tests for the SOP front end.
 *
 * The visualizer walks the AST and renders every node it reaches, so these
 * tests double as a check that the new nodes are reachable from a generic
 * traversal rather than only from the printer. Requirement IDs refer to
 * REQUIREMENTS2.md.
 */

#include "ASTHelper.h"
#include "ASTVisualizer.h"
#include "SyntaxTree.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <sstream>
#include <string>

namespace {

//! The dot graph for a program.
std::string graphFor(const std::string &source) {
  std::stringstream stream;
  stream << source;
  auto ast = ASTHelper::build_ast(stream);
  SyntaxTree tree(ast);
  std::stringstream out;
  ASTVisualizer visualizer(out);
  visualizer.buildGraph(tree);
  return out.str();
}

//! The indented ASCII tree for a program.
std::string asciiFor(const std::string &source) {
  std::stringstream stream;
  stream << source;
  auto ast = ASTHelper::build_ast(stream);
  SyntaxTree tree(ast);
  std::stringstream out;
  ASTVisualizer visualizer(out);
  visualizer.buildAscii(tree);
  return out.str();
}

// Nested SOP constructs: a lambda and a slice inside a borrowed-sequence loop,
// inside a range loop. This is the program the oral-exam AST sketch is drawn
// from.
const char *NESTED = R"(main() {
  var s, e, i, x, f, lo, hi;
  s = [1, 2*2, 3];
  f = (a) => a + 1;
  for (i : lo .. hi by 2) {
    for (e : &s) {
      x = f(e) + #s[lo:];
    }
  }
  return 0;
})";

} // namespace

TEST_CASE("SOP Visualizer: a dot graph is produced for nested constructs",
          "[SOP Visualizer]") {
  auto graph = graphFor(NESTED);

  REQUIRE_THAT(graph, Catch::Matchers::ContainsSubstring("digraph"));
  REQUIRE_FALSE(graph.empty());
}

TEST_CASE("SOP Visualizer: every new construct gets its own node label",
          "[SOP Visualizer]") {
  // The ascii tree labels nodes by type; the dot graph labels them by printed
  // form, so the type names are asserted against the ascii output.
  auto ascii = asciiFor(NESTED);

  for (const char *label : {"SeqExpr", "SeqSliceExpr", "SeqLengthExpr",
                            "LambdaExpr", "ForRangeStmt", "ForEachStmt"}) {
    REQUIRE_THAT(ascii, Catch::Matchers::ContainsSubstring(label));
  }
}

TEST_CASE("SOP Visualizer: the dot graph carries each construct's printed form",
          "[SOP Visualizer]") {
  auto graph = graphFor(NESTED);

  REQUIRE_THAT(graph, Catch::Matchers::ContainsSubstring("digraph"));
  for (const char *text : {"=>", "#s[lo:]", "for (e : &s)"}) {
    REQUIRE_THAT(graph, Catch::Matchers::ContainsSubstring(text));
  }
}

TEST_CASE("SOP Visualizer: child edges are named by role", "[SOP Visualizer]") {
  auto ascii = asciiFor(NESTED);

  for (const char *role : {"element[0]", "parameter[0]", "body", "binder",
                           "lower", "upper", "step", "subject", "operand",
                           "sequence"}) {
    REQUIRE_THAT(ascii, Catch::Matchers::ContainsSubstring(role));
  }
}

TEST_CASE("SOP Visualizer: an ascii tree is produced for nested constructs",
          "[SOP Visualizer]") {
  auto ascii = asciiFor(NESTED);

  REQUIRE_FALSE(ascii.empty());
  REQUIRE_THAT(ascii, Catch::Matchers::ContainsSubstring("LambdaExpr"));
  REQUIRE_THAT(ascii, Catch::Matchers::ContainsSubstring("ForRangeStmt"));
  REQUIRE_THAT(ascii, Catch::Matchers::ContainsSubstring("ForEachStmt"));
}

TEST_CASE("SOP Visualizer: a loop binder renders as a use, not a declaration",
          "[SOP Visualizer]") {
  // R6.5 made visible in the tree: the binder edge leads to a VariableExpr,
  // while a lambda's parameter edge leads to a Declaration.
  auto ascii = asciiFor(NESTED);

  REQUIRE_THAT(ascii, Catch::Matchers::ContainsSubstring(
                          "binder: VariableExpr: i"));
  REQUIRE_THAT(ascii, Catch::Matchers::ContainsSubstring(
                          "parameter[0]: Declaration: a"));
}

TEST_CASE("SOP Visualizer: an absent slice bound has no edge at all",
          "[SOP Visualizer]") {
  // R3.2: s[lo:] shows sequence and lower, and no upper edge. The surviving
  // bound is labelled lower, which the role lookup must infer from hasLower()
  // because the child index alone cannot say which bound it is.
  auto ascii = asciiFor(
      "main() { var s, x, lo; s = [1]; lo = 0; x = s[lo:]; return 0; }");

  REQUIRE_THAT(ascii, Catch::Matchers::ContainsSubstring("SeqSliceExpr"));
  REQUIRE_THAT(ascii, Catch::Matchers::ContainsSubstring("lower:"));
  REQUIRE_THAT(ascii, !Catch::Matchers::ContainsSubstring("upper:"));
}

TEST_CASE("SOP Visualizer: a slice with only an upper bound labels it upper",
          "[SOP Visualizer]") {
  auto ascii = asciiFor(
      "main() { var s, x, hi; s = [1]; hi = 1; x = s[:hi]; return 0; }");

  REQUIRE_THAT(ascii, Catch::Matchers::ContainsSubstring("upper:"));
  REQUIRE_THAT(ascii, !Catch::Matchers::ContainsSubstring("lower:"));
}

TEST_CASE("SOP Visualizer: a range loop without a step labels body correctly",
          "[SOP Visualizer]") {
  // The fourth child is the body when no step was written, so the role lookup
  // must consult hasStep() rather than the index.
  auto ascii = asciiFor(
      "main() { var i, x, lo, hi; for (i : lo .. hi) { x = i; } return 0; }");

  REQUIRE_THAT(ascii, Catch::Matchers::ContainsSubstring("body: BlockStmt"));
  REQUIRE_THAT(ascii, !Catch::Matchers::ContainsSubstring("step:"));
}

TEST_CASE("SOP Visualizer: a slice with a missing bound renders",
          "[SOP Visualizer]") {
  // R3.2: the absent bound has no node, so the walk must not trip over it.
  auto graph = graphFor("main() { var s, x; s = [1]; x = s[:]; return 0; }");
  REQUIRE_THAT(graph, Catch::Matchers::ContainsSubstring("digraph"));
  REQUIRE_THAT(graph, Catch::Matchers::ContainsSubstring(":"));
}

TEST_CASE("SOP Visualizer: an empty sequence literal renders",
          "[SOP Visualizer]") {
  // R1.2: a leaf with no children.
  auto graph = graphFor("main() { var s; s = []; return 0; }");
  REQUIRE_THAT(graph, Catch::Matchers::ContainsSubstring("digraph"));
}

TEST_CASE("SOP Visualizer: nested lambdas render", "[SOP Visualizer]") {
  auto ascii =
      asciiFor("main() { var h; h = (x) => (y) => x + y; return 0; }");
  REQUIRE_THAT(ascii, Catch::Matchers::ContainsSubstring("=>"));
}
