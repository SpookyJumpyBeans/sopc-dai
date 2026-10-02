/*! \file SOPASTTest.cpp
 *  \brief Node-level tests for the SOP front-end AST.
 *
 * Constructs each new node directly and reads it back through its accessors,
 * and checks that a visitor traversal reaches every child in a deterministic
 * order. Requirement IDs refer to REQUIREMENTS2.md.
 */

#include "ASTSeqExpr.h"
#include "ASTSeqIndexExpr.h"
#include "ASTSeqSliceExpr.h"
#include "ASTSeqLengthExpr.h"
#include "ASTLambdaExpr.h"
#include "ASTForRangeStmt.h"
#include "ASTForEachStmt.h"

#include "ASTHelper.h"

#include "ASTBlockStmt.h"
#include "ASTBorrowExpr.h"
#include "ASTDeclNode.h"
#include "ASTNumberExpr.h"
#include "ASTVariableExpr.h"
#include "ASTVisitor.h"
#include "ASTWhileStmt.h"

#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace {

std::shared_ptr<ASTNumberExpr> num(int v) {
  return std::make_shared<ASTNumberExpr>(v);
}

std::shared_ptr<ASTVariableExpr> var(const std::string &name) {
  return std::make_shared<ASTVariableExpr>(name);
}

std::shared_ptr<ASTDeclNode> decl(const std::string &name) {
  return std::make_shared<ASTDeclNode>(name);
}

std::shared_ptr<ASTBlockStmt> block() {
  return std::make_shared<ASTBlockStmt>(
      std::vector<std::shared_ptr<ASTStmt>>{});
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
  void endVisit(ASTVariableExpr *element) override {
    order.push_back(element->getName());
  }
  void endVisit(ASTDeclNode *element) override {
    order.push_back(element->getName());
  }
  void endVisit(ASTBlockStmt *element) override { order.push_back("block"); }
  void endVisit(ASTSeqExpr *element) override { order.push_back("seq"); }
  void endVisit(ASTSeqIndexExpr *element) override {
    order.push_back("index");
  }
  void endVisit(ASTSeqSliceExpr *element) override {
    order.push_back("slice");
  }
  void endVisit(ASTSeqLengthExpr *element) override {
    order.push_back("length");
  }
  void endVisit(ASTLambdaExpr *element) override { order.push_back("lambda"); }
  void endVisit(ASTForRangeStmt *element) override {
    order.push_back("forrange");
  }
  void endVisit(ASTForEachStmt *element) override {
    order.push_back("foreach");
  }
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

/* ================================================================ R2: index */

TEST_CASE("SOP AST: R2.1 an index owns the sequence and the index",
          "[SOP AST]") {
  auto seq = var("s");
  auto index = num(3);
  ASTSeqIndexExpr node(seq, index);

  REQUIRE(node.getSeq() == seq.get());
  REQUIRE(node.getIndex() == index.get());
  REQUIRE(node.getChildren().size() == 2);
}

TEST_CASE("SOP AST: R2.1 traversal reaches the sequence before the index",
          "[SOP AST]") {
  auto node = std::make_shared<ASTSeqIndexExpr>(var("s"), num(3));

  OrderRecorder recorder;
  node->accept(&recorder);

  REQUIRE(recorder.order == std::vector<std::string>{"s", "3", "index"});
}

/* ================================================================ R3: slice */

TEST_CASE("SOP AST: R3.1 a slice with both bounds owns three children",
          "[SOP AST]") {
  auto seq = var("s");
  auto lo = num(1);
  auto hi = num(4);
  ASTSeqSliceExpr node(seq, lo, hi);

  REQUIRE(node.getSeq() == seq.get());
  REQUIRE(node.getLower() == lo.get());
  REQUIRE(node.getUpper() == hi.get());
  REQUIRE(node.hasLower());
  REQUIRE(node.hasUpper());
  REQUIRE(node.getChildren().size() == 3);
}

TEST_CASE("SOP AST: R3.2 a missing bound is absent, not substituted",
          "[SOP AST]") {
  SECTION("no upper bound") {
    ASTSeqSliceExpr node(var("s"), num(1), nullptr);
    REQUIRE(node.hasLower());
    REQUIRE_FALSE(node.hasUpper());
    REQUIRE(node.getUpper() == nullptr);
    REQUIRE(node.getChildren().size() == 2);
  }
  SECTION("no lower bound") {
    ASTSeqSliceExpr node(var("s"), nullptr, num(4));
    REQUIRE_FALSE(node.hasLower());
    REQUIRE(node.hasUpper());
    REQUIRE(node.getLower() == nullptr);
    REQUIRE(node.getChildren().size() == 2);
  }
  SECTION("neither bound") {
    ASTSeqSliceExpr node(var("s"), nullptr, nullptr);
    REQUIRE_FALSE(node.hasLower());
    REQUIRE_FALSE(node.hasUpper());
    REQUIRE(node.getChildren().size() == 1);
  }
}

TEST_CASE("SOP AST: R3.2 a traversal never reaches an absent bound",
          "[SOP AST]") {
  // s[:] has one child, so only the sequence is visited.
  auto node =
      std::make_shared<ASTSeqSliceExpr>(var("s"), nullptr, nullptr);

  OrderRecorder recorder;
  node->accept(&recorder);

  REQUIRE(recorder.order == std::vector<std::string>{"s", "slice"});
}

TEST_CASE("SOP AST: R3.2 bounds are traversed lower then upper",
          "[SOP AST]") {
  auto node = std::make_shared<ASTSeqSliceExpr>(var("s"), num(1), num(4));

  OrderRecorder recorder;
  node->accept(&recorder);

  REQUIRE(recorder.order == std::vector<std::string>{"s", "1", "4", "slice"});
}

/* =============================================================== R4: length */

TEST_CASE("SOP AST: R4.1 length owns one operand", "[SOP AST]") {
  auto operand = var("s");
  ASTSeqLengthExpr node(operand);

  REQUIRE(node.getOperand() == operand.get());
  REQUIRE(node.getChildren().size() == 1);
}

TEST_CASE("SOP AST: R4.1 traversal reaches the operand first", "[SOP AST]") {
  auto node = std::make_shared<ASTSeqLengthExpr>(var("s"));

  OrderRecorder recorder;
  node->accept(&recorder);

  REQUIRE(recorder.order == std::vector<std::string>{"s", "length"});
}

/* =============================================================== R5: lambda */

TEST_CASE("SOP AST: R5.1 a lambda owns its parameters then its body",
          "[SOP AST]") {
  auto a = decl("a");
  auto b = decl("b");
  auto body = var("a");
  ASTLambdaExpr node({a, b}, body);

  REQUIRE(node.getParams().size() == 2);
  REQUIRE(node.getParams()[0] == a.get());
  REQUIRE(node.getParams()[1] == b.get());
  REQUIRE(node.getBody() == body.get());
  REQUIRE(node.getChildren().size() == 3);
}

TEST_CASE("SOP AST: R5.1 traversal reaches parameters in order, then the body",
          "[SOP AST]") {
  auto node = std::make_shared<ASTLambdaExpr>(
      std::vector<std::shared_ptr<ASTDeclNode>>{decl("a"), decl("b")},
      var("a"));

  OrderRecorder recorder;
  node->accept(&recorder);

  REQUIRE(recorder.order ==
          std::vector<std::string>{"a", "b", "a", "lambda"});
}

TEST_CASE("SOP AST: R5.2 a parameter is an ordinary declaration node",
          "[SOP AST]") {
  // Same type an ordinary var uses; only the scope differs.
  auto a = decl("a");
  ASTLambdaExpr node({a}, var("a"));
  REQUIRE(dynamic_cast<ASTDeclNode *>(node.getParams()[0]) != nullptr);
}

TEST_CASE("SOP AST: R5.4 a lambda body may be another lambda", "[SOP AST]") {
  auto inner = std::make_shared<ASTLambdaExpr>(
      std::vector<std::shared_ptr<ASTDeclNode>>{decl("y")}, var("y"));
  ASTLambdaExpr outer({decl("x")}, inner);

  REQUIRE(dynamic_cast<ASTLambdaExpr *>(outer.getBody()) == inner.get());
}

/* ============================================================ R6: iteration */

TEST_CASE("SOP AST: R6.1 a range loop owns binder, bounds, step and body",
          "[SOP AST]") {
  auto binder = var("i");
  auto lo = num(1);
  auto hi = num(5);
  auto step = num(2);
  auto body = block();
  ASTForRangeStmt node(binder, lo, hi, step, body);

  REQUIRE(node.getBinder() == binder.get());
  REQUIRE(node.getLower() == lo.get());
  REQUIRE(node.getUpper() == hi.get());
  REQUIRE(node.getStep() == step.get());
  REQUIRE(node.hasStep());
  REQUIRE(node.getBody() == body.get());
  REQUIRE(node.getChildren().size() == 5);
}

TEST_CASE("SOP AST: R6.1 an absent step is absent, not substituted",
          "[SOP AST]") {
  ASTForRangeStmt node(var("i"), num(1), num(5), nullptr, block());

  REQUIRE_FALSE(node.hasStep());
  REQUIRE(node.getStep() == nullptr);
  REQUIRE(node.getChildren().size() == 4);
}

TEST_CASE("SOP AST: R6.1 a range loop is traversed in source order",
          "[SOP AST]") {
  auto node = std::make_shared<ASTForRangeStmt>(var("i"), num(1), num(5),
                                                num(2), block());

  OrderRecorder recorder;
  node->accept(&recorder);

  REQUIRE(recorder.order ==
          std::vector<std::string>{"i", "1", "5", "2", "block", "forrange"});
}

TEST_CASE("SOP AST: R6.2 a sequence loop owns binder, subject and body",
          "[SOP AST]") {
  auto binder = var("e");
  auto subject = var("s");
  auto body = block();
  ASTForEachStmt node(binder, subject, body);

  REQUIRE(node.getBinder() == binder.get());
  REQUIRE(node.getSubject() == subject.get());
  REQUIRE(node.getBody() == body.get());
  REQUIRE(node.getChildren().size() == 3);
}

TEST_CASE("SOP AST: R6.2 a borrowed subject keeps its borrow node",
          "[SOP AST]") {
  // The loop does not unwrap the borrow: whether it is appropriate depends on
  // a mode read off a solved type, which is a later phase's question.
  auto borrow = std::make_shared<ASTBorrowExpr>(var("s"));
  ASTForEachStmt node(var("e"), borrow, block());

  REQUIRE(dynamic_cast<ASTBorrowExpr *>(node.getSubject()) == borrow.get());
}

TEST_CASE("SOP AST: R6.5 a loop binder is a variable use, not a declaration",
          "[SOP AST]") {
  // This is the representation choice that makes an undeclared binder an
  // error: a use is checked against the enclosing scope, a declaration would
  // instead install the name.
  ASTForEachStmt node(var("e"), var("s"), block());

  REQUIRE(dynamic_cast<ASTVariableExpr *>(node.getBinder()) != nullptr);
  REQUIRE(dynamic_cast<ASTDeclNode *>(
              static_cast<ASTNode *>(node.getBinder())) == nullptr);
}

TEST_CASE("SOP AST: R6.2 a sequence loop is traversed in source order",
          "[SOP AST]") {
  auto node =
      std::make_shared<ASTForEachStmt>(var("e"), var("s"), block());

  OrderRecorder recorder;
  node->accept(&recorder);

  REQUIRE(recorder.order ==
          std::vector<std::string>{"e", "s", "block", "foreach"});
}

/* ============================================ R6.9: locations on every node */

TEST_CASE("SOP AST: R6.9 every new node carries a source location",
          "[SOP AST]") {
  ASTSeqIndexExpr index(var("s"), num(0));
  ASTSeqSliceExpr slice(var("s"), nullptr, nullptr);
  ASTSeqLengthExpr length(var("s"));
  ASTLambdaExpr lambda({decl("a")}, var("a"));
  ASTForRangeStmt range(var("i"), num(1), num(5), nullptr, block());
  ASTForEachStmt each(var("e"), var("s"), block());

  int line = 1;
  for (ASTNode *node : std::vector<ASTNode *>{&index, &slice, &length, &lambda,
                                              &range, &each}) {
    node->setLocation(line, line + 1);
    REQUIRE(node->getLine() == line);
    REQUIRE(node->getColumn() == line + 1);
    line++;
  }
}

/* ========================================== replaceChild on the new shapes */

TEST_CASE("SOP AST: replaceChild reaches an element of a sequence literal",
          "[SOP AST]") {
  auto one = num(1);
  auto two = num(2);
  ASTSeqExpr node({one, two});
  auto replacement = num(99);

  REQUIRE(node.replaceChild(two.get(), replacement));
  REQUIRE(node.getElements()[1] == replacement.get());
}

TEST_CASE("SOP AST: replaceChild reaches a present slice bound",
          "[SOP AST]") {
  auto lo = num(1);
  ASTSeqSliceExpr node(var("s"), lo, nullptr);
  auto replacement = num(7);

  REQUIRE(node.replaceChild(lo.get(), replacement));
  REQUIRE(node.getLower() == replacement.get());
}

TEST_CASE("SOP AST: replaceChild reports failure for a node that is not a child",
          "[SOP AST]") {
  ASTSeqLengthExpr node(var("s"));
  auto stranger = num(5);

  REQUIRE_FALSE(node.replaceChild(stranger.get(), num(6)));
}

/* ======================================= structural claims built from source */

/* The tests above construct nodes by hand. These build from source instead,
 * because the claims they check are about what the *builder* produces: which
 * node type a form yields, and how chained forms nest. */

TEST_CASE("SOP AST: R2.2 chained indexing nests left-associatively",
          "[SOP AST]") {
  // s[0][1] is (s[0])[1], not a two-dimensional index: the outer node's
  // sequence child is itself an index.
  std::stringstream stream;
  stream << "main() { var s, x; s = [[1, 2]]; x = s[0][1]; return 0; }";
  auto ast = ASTHelper::build_ast(stream);
  auto *outer = ASTHelper::find_node<ASTSeqIndexExpr>(ast);

  REQUIRE(outer != nullptr);
  REQUIRE(dynamic_cast<ASTSeqIndexExpr *>(outer->getSeq()) != nullptr);
}

TEST_CASE("SOP AST: R3.3 a slice builds a slice node, never an index",
          "[SOP AST]") {
  // The structural distinction the weeding rule rests on: if any slice form
  // collapsed into an index node, &s[0:1] would become a legal borrow target.
  for (const char *form : {"s[0:1]", "s[0:]", "s[:1]", "s[:]"}) {
    std::stringstream stream;
    stream << "main() { var s, x; s = [1, 2]; x = " << form
           << "; return 0; }";
    auto ast = ASTHelper::build_ast(stream);

    REQUIRE(ASTHelper::find_node<ASTSeqSliceExpr>(ast) != nullptr);
    REQUIRE(ASTHelper::find_node<ASTSeqIndexExpr>(ast) == nullptr);
  }
}

TEST_CASE("SOP AST: R3.3 an index builds an index node, never a slice",
          "[SOP AST]") {
  std::stringstream stream;
  stream << "main() { var s, x; s = [1, 2]; x = s[0]; return 0; }";
  auto ast = ASTHelper::build_ast(stream);

  REQUIRE(ASTHelper::find_node<ASTSeqIndexExpr>(ast) != nullptr);
  REQUIRE(ASTHelper::find_node<ASTSeqSliceExpr>(ast) == nullptr);
}

TEST_CASE("SOP AST: R0.5 a sequence loop is represented, not rewritten",
          "[SOP AST]") {
  // Nothing is lowered here: for (e : s) yields a ForEachStmt and introduces
  // no while loop, no counter, and no index expression. Rewriting it would
  // need the subject's mode, which only a solved type provides.
  std::stringstream stream;
  stream << "main() { var s, e, x; s = [1, 2]; for (e : s) { x = e; } "
            "return 0; }";
  auto ast = ASTHelper::build_ast(stream);

  REQUIRE(ASTHelper::find_node<ASTForEachStmt>(ast) != nullptr);
  REQUIRE(ASTHelper::find_node<ASTWhileStmt>(ast) == nullptr);
  REQUIRE(ASTHelper::find_node<ASTSeqIndexExpr>(ast) == nullptr);
}

TEST_CASE("SOP AST: R0.5 a range loop is represented, not rewritten",
          "[SOP AST]") {
  std::stringstream stream;
  stream << "main() { var i, x, lo, hi; for (i : lo .. hi) { x = i; } "
            "return 0; }";
  auto ast = ASTHelper::build_ast(stream);

  REQUIRE(ASTHelper::find_node<ASTForRangeStmt>(ast) != nullptr);
  REQUIRE(ASTHelper::find_node<ASTWhileStmt>(ast) == nullptr);
}

TEST_CASE("SOP AST: R6.2 a borrowed subject survives the builder",
          "[SOP AST]") {
  std::stringstream stream;
  stream << "main() { var s, e, x; s = [1, 2]; for (e : &s) { x = e; } "
            "return 0; }";
  auto ast = ASTHelper::build_ast(stream);
  auto *loop = ASTHelper::find_node<ASTForEachStmt>(ast);

  REQUIRE(loop != nullptr);
  REQUIRE(dynamic_cast<ASTBorrowExpr *>(loop->getSubject()) != nullptr);
}

TEST_CASE("SOP AST: R0.2 the AST is identical whether or not the borrow is sound",
          "[SOP AST]") {
  // Ownership is not reasoned about here, so borrowing an integer builds the
  // same shape as borrowing a sequence.
  std::stringstream sequence, integer;
  sequence << "main() { var s, e, x; s = [1]; for (e : &s) { x = e; } return 0; }";
  integer << "main() { var n, e, x; n = 7; for (e : &n) { x = e; } return 0; }";

  for (auto *stream : {&sequence, &integer}) {
    auto ast = ASTHelper::build_ast(*stream);
    auto *loop = ASTHelper::find_node<ASTForEachStmt>(ast);
    REQUIRE(loop != nullptr);
    REQUIRE(dynamic_cast<ASTBorrowExpr *>(loop->getSubject()) != nullptr);
  }
}
