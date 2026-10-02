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

TEST_CASE("SOP Visualizer: every new construct appears in the graph",
          "[SOP Visualizer]") {
  auto graph = graphFor(NESTED);

  // The visualizer labels nodes with their printed form, so each construct is
  // identifiable by the text it prints.
  SECTION("sequence literal") {
    REQUIRE_THAT(graph, Catch::Matchers::ContainsSubstring("["));
  }
  SECTION("length") {
    REQUIRE_THAT(graph, Catch::Matchers::ContainsSubstring("#"));
  }
  SECTION("lambda") {
    REQUIRE_THAT(graph, Catch::Matchers::ContainsSubstring("=>"));
  }
  SECTION("loops") {
    REQUIRE_THAT(graph, Catch::Matchers::ContainsSubstring("for"));
  }
}

TEST_CASE("SOP Visualizer: an ascii tree is produced for nested constructs",
          "[SOP Visualizer]") {
  auto ascii = asciiFor(NESTED);

  REQUIRE_FALSE(ascii.empty());
  REQUIRE_THAT(ascii, Catch::Matchers::ContainsSubstring("=>"));
  REQUIRE_THAT(ascii, Catch::Matchers::ContainsSubstring("for"));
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
