/*! \file SOPASTTest.cpp
 *  \brief Node-level tests for the SOP front-end AST.
 *
 * Constructs each new node directly and reads it back through its accessors,
 * and checks that a visitor traversal reaches every child in a deterministic
 * order. Requirement IDs refer to REQUIREMENTS2.md.
 */

#include "ASTSeqExpr.h"

#include "ASTNumberExpr.h"
#include "ASTVariableExpr.h"
#include "ASTVisitor.h"

#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <string>
#include <vector>

namespace {

std::shared_ptr<ASTNumberExpr> num(int v) {
  return std::make_shared<ASTNumberExpr>(v);
}

/*! \brief Records the order in which a traversal reaches nodes.
 *
 * Only endVisit is recorded, so the sequence read back is the post-order the
 * later phases rely on.
 */
class OrderRecorder : public ASTVisitor {
public:
  std::vector<std::string> order;
  void endVisit(ASTNumberExpr *element) override {
    order.push_back(std::to_string(element->getValue()));
  }
  void endVisit(ASTSeqExpr *element) override { order.push_back("seq"); }
};

} // namespace

/* ---------------------------------------------------------------- R1.1 */

TEST_CASE("SOP AST: R1.1 a sequence literal owns its elements in source order",
          "[SOP AST]") {
  auto one = num(1);
  auto two = num(2);
  auto three = num(3);
  ASTSeqExpr node({one, two, three});

  REQUIRE(node.getElements().size() == 3);
  REQUIRE(node.getElements()[0] == one.get());
  REQUIRE(node.getElements()[1] == two.get());
  REQUIRE(node.getElements()[2] == three.get());
}

TEST_CASE("SOP AST: R1.1 getChildren returns the elements in source order",
          "[SOP AST]") {
  auto one = num(1);
  auto two = num(2);
  ASTSeqExpr node({one, two});

  auto children = node.getChildren();
  REQUIRE(children.size() == 2);
  REQUIRE(children[0].get() == one.get());
  REQUIRE(children[1].get() == two.get());
}

TEST_CASE("SOP AST: R1.1 traversal reaches elements before the sequence",
          "[SOP AST]") {
  // Post-order: every element is finished before the node that owns them.
  auto node = std::make_shared<ASTSeqExpr>(
      std::vector<std::shared_ptr<ASTExpr>>{num(1), num(2), num(3)});

  OrderRecorder recorder;
  node->accept(&recorder);

  REQUIRE(recorder.order == std::vector<std::string>{"1", "2", "3", "seq"});
}

/* ---------------------------------------------------------------- R1.2 */

TEST_CASE("SOP AST: R1.2 an empty sequence literal has no children",
          "[SOP AST]") {
  ASTSeqExpr node({});

  REQUIRE(node.getElements().empty());
  REQUIRE(node.getChildren().empty());
}

TEST_CASE("SOP AST: R1.2 an empty sequence literal is a traversal leaf",
          "[SOP AST]") {
  auto node =
      std::make_shared<ASTSeqExpr>(std::vector<std::shared_ptr<ASTExpr>>{});

  OrderRecorder recorder;
  node->accept(&recorder);

  // The node itself is still reached; it simply has nothing beneath it.
  REQUIRE(recorder.order == std::vector<std::string>{"seq"});
}

/* ---------------------------------------------------------------- R6.9 */

TEST_CASE("SOP AST: R6.9 a sequence literal carries a source location",
          "[SOP AST]") {
  ASTSeqExpr node({num(1)});
  node.setLocation(7, 11);

  REQUIRE(node.getLine() == 7);
  REQUIRE(node.getColumn() == 11);
}
