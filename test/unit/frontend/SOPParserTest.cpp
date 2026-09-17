#include "FrontEnd.h"
#include <catch2/matchers/catch_matchers_string.hpp>
#include "ParseError.h"
#include "ParserHelper.h"

#include <catch2/catch_test_macros.hpp>

// Parser tests for the SOP extensions: sequences, ranges and iteration, and
// lambdas.  Test names cite the requirement they evidence; see REQUIREMENTS1.md.
//
// Structure assertions use ParserHelper::parsetree, which returns ANTLR's
// toStringTree rendering.  Note that toStringTree prints the RULE name, so the
// two for-loop forms are told apart here by the shape of their subject rather
// than by their alternative label.  The labels are still load-bearing: they
// generate distinct ForRangeStmtContext / ForEachStmtContext classes and
// distinct visitor entry points, which is what Deliverables 2-4 dispatch on.

/************************ Sequence literals (R1) ************************/

TEST_CASE("SOP Parser: R1.1-R1.3 sequence literals", "[SOP Parser]") {
  std::stringstream stream;
  stream << R"(
      main() {
        var s, t, a, b, x;
        s = [1, 2*2, 3];
        s = [];
        s = [a, f(b), x + 1];
        t = [[1, 42], [3]];
        return 0;
      }
    )";

  REQUIRE(ParserHelper::is_parsable(stream));
}

TEST_CASE("SOP Parser: R1.2 empty literal has no elements", "[SOP Parser]") {
  std::stringstream stream;
  stream << R"(main() { var s; s = []; return 0; })";

  std::string expected = "(expr [ ])";
  std::string tree = ParserHelper::parsetree(stream);
  REQUIRE(tree.find(expected) != std::string::npos);
}

TEST_CASE("SOP Parser: R1.3 literals nest", "[SOP Parser]") {
  std::stringstream stream;
  stream << R"(main() { var t; t = [[1], [2]]; return 0; })";

  std::string expected = "(expr [ (expr [ (expr 1) ]) , (expr [ (expr 2) ]) ])";
  std::string tree = ParserHelper::parsetree(stream);
  REQUIRE(tree.find(expected) != std::string::npos);
}

TEST_CASE("SOP Parser: R1.4 boundary", "[SOP Parser]") {
  std::stringstream stream;
  stream << R"(main() { var s; s = [1, 2]; return 0; })";

  REQUIRE(ParserHelper::is_parsable(stream));
}

TEST_CASE("SOP Parser: R1.4 trailing comma rejected", "[SOP Parser]") {
  std::stringstream stream;
  stream << R"(main() { var s; s = [1, 2, ]; return 0; })";

  REQUIRE_FALSE(ParserHelper::is_parsable(stream));
}

/******************* Indexing, slicing, length (R2) ********************/

TEST_CASE("SOP Parser: R2.1-R2.2 indexing", "[SOP Parser]") {
  std::stringstream stream;
  stream << R"(
      main() {
        var s, x, i;
        x = s[0];
        x = s[i + 1];
        x = s[0][1];
        return 0;
      }
    )";

  REQUIRE(ParserHelper::is_parsable(stream));
}

TEST_CASE("SOP Parser: R2.2 indexing chains left associatively", "[SOP Parser]") {
  std::stringstream stream;
  stream << R"(main() { var s, x; x = s[0][1]; return 0; })";

  std::string expected = "(expr (expr (expr s) [ (expr 0) ]) [ (expr 1) ])";
  std::string tree = ParserHelper::parsetree(stream);
  REQUIRE(tree.find(expected) != std::string::npos);
}

TEST_CASE("SOP Parser: R2.3 all four slice forms", "[SOP Parser]") {
  std::stringstream stream;
  stream << R"(
      main() {
        var s, x, i, lo, hi;
        x = s[lo:hi];
        x = s[i+1:];
        x = s[:#s];
        x = s[:];
        return 0;
      }
    )";

  REQUIRE(ParserHelper::is_parsable(stream));
}

TEST_CASE("SOP Parser: R2.4 index and slice differ", "[SOP Parser]") {
  std::stringstream indexStream;
  indexStream << R"(main() { var s, x; x = s[1]; return 0; })";
  std::string indexTree = ParserHelper::parsetree(indexStream);

  std::stringstream sliceStream;
  sliceStream << R"(main() { var s, x; x = s[1:2]; return 0; })";
  std::string sliceTree = ParserHelper::parsetree(sliceStream);

  REQUIRE(indexTree.find("(expr (expr s) [ (expr 1) ])") != std::string::npos);
  REQUIRE(sliceTree.find("(expr (expr s) [ (expr 1) : (expr 2) ])") !=
          std::string::npos);
  REQUIRE(indexTree != sliceTree);
}

TEST_CASE("SOP Parser: R2.5 boundary", "[SOP Parser]") {
  std::stringstream stream;
  stream << R"(main() { var s, x; x = s[1:2]; return 0; })";

  REQUIRE(ParserHelper::is_parsable(stream));
}

TEST_CASE("SOP Parser: R2.5 stride rejected", "[SOP Parser]") {
  std::stringstream stream;
  stream << R"(main() { var s, x; x = s[1:2:3]; return 0; })";

  REQUIRE_FALSE(ParserHelper::is_parsable(stream));
}

TEST_CASE("SOP Parser: R2.6 length", "[SOP Parser]") {
  std::stringstream stream;
  stream << R"(
      main() {
        var s, x;
        x = #s;
        x = #(s[1:3]);
        return 0;
      }
    )";

  REQUIRE(ParserHelper::is_parsable(stream));
}

TEST_CASE("SOP Parser: R2.7 boundary", "[SOP Parser]") {
  std::stringstream stream;
  stream << R"(main() { var s, x; x = #s; return 0; })";

  REQUIRE(ParserHelper::is_parsable(stream));
}

TEST_CASE("SOP Parser: R2.7 postfix hash rejected", "[SOP Parser]") {
  std::stringstream stream;
  stream << R"(main() { var s, x; x = s#; return 0; })";

  REQUIRE_FALSE(ParserHelper::is_parsable(stream));
}

/*********************** Precedence and structure (R3) ***********************/

TEST_CASE("SOP Parser: R3.2 length is looser than indexing", "[SOP Parser]") {
  std::stringstream stream;
  stream << R"(main() { var s, x; x = #s[0]; return 0; })";

  // #s[0] is #(s[0]), not (#s)[0].
  std::string expected = "(expr # (expr (expr s) [ (expr 0) ]))";
  std::string tree = ParserHelper::parsetree(stream);
  REQUIRE(tree.find(expected) != std::string::npos);
}

TEST_CASE("SOP Parser: R3.1 indexing composes with application", "[SOP Parser]") {
  std::stringstream stream;
  stream << R"(main() { var s, x; x = f(s)[1]; return 0; })";

  std::string expected = "(expr (expr (expr f) ( (expr s) )) [ (expr 1) ])";
  std::string tree = ParserHelper::parsetree(stream);
  REQUIRE(tree.find(expected) != std::string::npos);
}

TEST_CASE("SOP Parser: R3.3 indexing is tighter than addition", "[SOP Parser]") {
  std::stringstream stream;
  stream << R"(main() { var s, x; x = s[0] + s[1]; return 0; })";

  std::string expected =
      "(expr (expr (expr s) [ (expr 0) ]) + (expr (expr s) [ (expr 1) ]))";
  std::string tree = ParserHelper::parsetree(stream);
  REQUIRE(tree.find(expected) != std::string::npos);
}

TEST_CASE("SOP Parser: R3.4-R3.5 lambda body and nesting", "[SOP Parser]") {
  std::stringstream bodyStream;
  bodyStream << R"(main() { var f; f = (x) => x + 1; return 0; })";
  // The body is x + 1, not ((x) => x) + 1.
  REQUIRE(ParserHelper::parsetree(bodyStream)
              .find("=> (expr (expr x) + (expr 1))") != std::string::npos);

  std::stringstream callStream;
  callStream << R"(main() { var f; f = (x) => g(x); return 0; })";
  // The body is a call; the lambda is not being applied.
  REQUIRE(ParserHelper::parsetree(callStream)
              .find("=> (expr (expr g) ( (expr x) ))") != std::string::npos);

  std::stringstream nestStream;
  nestStream << R"(main() { var h; h = (x) => (y) => x + y; return 0; })";
  // Lambdas nest to the right.
  REQUIRE(ParserHelper::parsetree(nestStream)
              .find("=> (expr ( (nameDeclaration y) ) => (expr (expr x) + (expr y)))") !=
          std::string::npos);
}

/*********************** Ranges and iteration (R4) ***********************/

TEST_CASE("SOP Parser: R4.2 range loops", "[SOP Parser]") {
  std::stringstream stream;
  stream << R"(
      main() {
        var i, x, lo, hi;
        for (i : min() .. hi) { x = i; }
        for (i : lo .. hi by 2*f()) { x = i; }
        return 0;
      }
    )";

  REQUIRE(ParserHelper::is_parsable(stream));
}

TEST_CASE("SOP Parser: R4.1 boundary", "[SOP Parser]") {
  std::stringstream stream;
  stream << R"(main() { var i, x; for (i : 1 .. 5) { x = i; } return 0; })";

  REQUIRE(ParserHelper::is_parsable(stream));
}

TEST_CASE("SOP Parser: R4.1 range not an expression", "[SOP Parser]") {
  std::stringstream stream;
  stream << R"(main() { var x; x = 1 .. 5; return 0; })";

  REQUIRE_FALSE(ParserHelper::is_parsable(stream));
}

TEST_CASE("SOP Parser: R4.3 boundary", "[SOP Parser]") {
  std::stringstream stream;
  stream << R"(main() { var i, x; for (i : 1 .. 5 by 2) { x = i; } return 0; })";

  REQUIRE(ParserHelper::is_parsable(stream));
}

TEST_CASE("SOP Parser: R4.3 two by clauses rejected", "[SOP Parser]") {
  std::stringstream stream;
  stream << R"(main() { var i, x; for (i : 1 .. 5 by 2 by 3) { x = i; } return 0; })";

  REQUIRE_FALSE(ParserHelper::is_parsable(stream));
}

TEST_CASE("SOP Parser: R4.4 for and by reserved", "[SOP Parser]") {
  // Reserving the keywords means they can no longer name a variable.  This is
  // the one deliberate narrowing of TOP; see REQUIREMENTS1.md R4.4.
  std::stringstream forStream;
  forStream << R"(main() { var for; for = 1; return 0; })";
  REQUIRE_FALSE(ParserHelper::is_parsable(forStream));

  std::stringstream byStream;
  byStream << R"(main() { var by; by = 1; return 0; })";
  REQUIRE_FALSE(ParserHelper::is_parsable(byStream));
}

TEST_CASE("SOP Parser: R4.5-R4.7 sequence loops", "[SOP Parser]") {
  std::stringstream stream;
  stream << R"(
      main() {
        var e, s, x;
        for (e : s) { x = e; }
        for (e : &s) { x = e; }
        return 0;
      }
    )";

  REQUIRE(ParserHelper::is_parsable(stream));
}

TEST_CASE("SOP Parser: R4.7 range and sequence loops differ", "[SOP Parser]") {
  std::stringstream rangeStream;
  rangeStream << R"(main() { var i, x; for (i : 1 .. 5) { x = i; } return 0; })";
  std::string rangeTree = ParserHelper::parsetree(rangeStream);

  std::stringstream eachStream;
  eachStream << R"(main() { var e, s, x; for (e : s) { x = e; } return 0; })";
  std::string eachTree = ParserHelper::parsetree(eachStream);

  REQUIRE(rangeTree.find("(nameDeclaration i) : (expr 1) .. (expr 5) )") !=
          std::string::npos);
  REQUIRE(eachTree.find("(nameDeclaration e) : (expr s) )") != std::string::npos);
  REQUIRE(eachTree.find("..") == std::string::npos);
}

TEST_CASE("SOP Parser: R4.6 borrowed subject keeps its ref", "[SOP Parser]") {
  std::stringstream stream;
  stream << R"(main() { var e, s, x; for (e : &s) { x = e; } return 0; })";

  std::string expected = "(nameDeclaration e) : (expr & (expr s)) )";
  std::string tree = ParserHelper::parsetree(stream);
  REQUIRE(tree.find(expected) != std::string::npos);
}

/***************************** Lambdas (R5) *****************************/

TEST_CASE("SOP Parser: R5.1 lambdas", "[SOP Parser]") {
  std::stringstream stream;
  stream << R"(
      main() {
        var f, g, h, x, y;
        f = (x) => x + 1;
        g = (x, y) => f(x) + y;
        h = (x) => (y) => x + y;
        return 0;
      }
    )";

  REQUIRE(ParserHelper::is_parsable(stream));
}

TEST_CASE("SOP Parser: R5.2 boundary", "[SOP Parser]") {
  std::stringstream stream;
  stream << R"(main() { var f; f = (x) => 5; return 0; })";

  REQUIRE(ParserHelper::is_parsable(stream));
}

TEST_CASE("SOP Parser: R5.2 nullary lambda rejected", "[SOP Parser]") {
  std::stringstream stream;
  stream << R"(main() { var f; f = () => 5; return 0; })";

  REQUIRE_FALSE(ParserHelper::is_parsable(stream));
}

TEST_CASE("SOP Parser: R5.3 boundary", "[SOP Parser]") {
  std::stringstream stream;
  stream << R"(main() { var f; f = (x) => x; return 0; })";

  REQUIRE(ParserHelper::is_parsable(stream));
}

TEST_CASE("SOP Parser: R5.3 block body rejected", "[SOP Parser]") {
  std::stringstream stream;
  stream << R"(main() { var f; f = (x) => { return x; }; return 0; })";

  REQUIRE_FALSE(ParserHelper::is_parsable(stream));
}

TEST_CASE("SOP Parser: R5.5 fat arrow is distinct from arrow", "[SOP Parser]") {
  // '->' still belongs to case arms and is not a lambda arrow.
  std::stringstream stream;
  stream << R"(main() { var f, x; f = (x) -> x; return 0; })";

  REQUIRE_FALSE(ParserHelper::is_parsable(stream));
}

/************************* Separation of concerns *************************/

TEST_CASE("SOP Parser: R0.1 parses what later phases will reject", "[SOP Parser]") {
  // Every line here is syntactically well formed and semantically doomed.  The
  // parser's contract is shape, not meaning; Deliverable 3 rejects these.
  std::stringstream stream;
  stream << R"(
      main() {
        var s, x, f;
        s = 3;
        x = s[0];
        x = #f;
        for (x : &7) { s = x; }
        f = (x) => y;
        return 0;
      }
    )";

  REQUIRE(ParserHelper::is_parsable(stream));
}

TEST_CASE("SOP Parser: R0.2 slice bounds are not validated", "[SOP Parser]") {
  std::stringstream stream;
  stream << R"(main() { var s, x; x = s[5:1]; return 0; })";

  REQUIRE(ParserHelper::is_parsable(stream));
}

/**************************** No TOP regression ****************************/

TEST_CASE("SOP Parser: R0.3 TOP still parses", "[SOP Parser]") {
  std::stringstream stream;
  stream << R"(
      short() {
        var x, y, z, p;
        if (x>0) {
          while (y>z) { y = y + 1; }
        } else {
          z = z + 1;
        }
        y = alloc 13;
        x = &y;
        *y = 42;
        z = -1;
        z = 1 == 0;
        z = 1 != 0;
        output z;
        return z;
      }
    )";

  REQUIRE(ParserHelper::is_parsable(stream));
}

/**************************** Malformed input ****************************/

TEST_CASE("SOP Parser: unbalanced bracket rejected", "[SOP Parser]") {
  std::stringstream stream;
  stream << R"(main() { var s; s = [1, 2; return 0; })";

  REQUIRE_FALSE(ParserHelper::is_parsable(stream));
}

TEST_CASE("SOP Parser: empty index rejected", "[SOP Parser]") {
  std::stringstream stream;
  stream << R"(main() { var s, x; x = s[]; return 0; })";

  REQUIRE_FALSE(ParserHelper::is_parsable(stream));
}

TEST_CASE("SOP Parser: range missing an endpoint rejected", "[SOP Parser]") {
  std::stringstream stream;
  stream << R"(main() { var i, x; for (i : 1 ..) { x = i; } return 0; })";

  REQUIRE_FALSE(ParserHelper::is_parsable(stream));
}

TEST_CASE("SOP Parser: by without a step rejected", "[SOP Parser]") {
  std::stringstream stream;
  stream << R"(main() { var i, x; for (i : 1 .. 5 by) { x = i; } return 0; })";

  REQUIRE_FALSE(ParserHelper::is_parsable(stream));
}

TEST_CASE("SOP Parser: lambda missing a body rejected", "[SOP Parser]") {
  std::stringstream stream;
  stream << R"(main() { var f; f = (x) => ; return 0; })";

  REQUIRE_FALSE(ParserHelper::is_parsable(stream));
}

TEST_CASE("SOP Parser: focused error for an unterminated sequence",
          "[SOP Parser]") {
  std::stringstream stream;
  stream << R"(
      main() {
        var s;
        s = [1, 2;
        return 0;
      }
    )";

  REQUIRE_THROWS_WITH(FrontEnd::parse(stream),
                      Catch::Matchers::ContainsSubstring("']'"));
}
