// Deliverable 4: unit tests over the IR this code generator emits for SOP.
//
// Each test compiles a small program through the whole front end and semantic
// analysis, checks that the module verifies, and then reads the IR of one
// function for the instructions a requirement in REQUIREMENTS4.md calls for:
// a sequence allocation, a length read, a bounds check, a loop, and a release.
// The IR is read without optimization, exactly as `topc --do --asm` prints it.

#include "ASTHelper.h"
#include "CodeGenerator.h"
#include "SemanticAnalysis.h"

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
  std::shared_ptr<llvm::Module> module;
};

Compiled compile(const std::string &source) {
  std::stringstream stream(source);
  auto ast = ASTHelper::build_ast(stream);
  auto analysis = SemanticAnalysis::analyze(ast.get());
  auto module = CodeGenerator::generate(ast.get(), analysis.get(), "sop");
  std::string errors;
  llvm::raw_string_ostream os(errors);
  INFO(errors);
  REQUIRE_FALSE(llvm::verifyModule(*module, &os));
  return {ast, analysis, module};
}

/* The IR of one function ("main" is emitted as _top_main). */
std::string irOf(const Compiled &c, const std::string &name) {
  auto *fn = c.module->getFunction(name == "main" ? "_top_main" : name);
  REQUIRE(fn != nullptr);
  std::string text;
  llvm::raw_string_ostream os(text);
  fn->print(os);
  return text;
}

std::string irOf(const Compiled &c) {
  std::string text;
  llvm::raw_string_ostream os(text);
  c.module->print(os, nullptr);
  return text;
}

/* Position of \p needle in \p hay, which must contain it. */
std::size_t at(const std::string &hay, const std::string &needle) {
  auto pos = hay.find(needle);
  INFO("looking for: " << needle << "\nin:\n" << hay);
  REQUIRE(pos != std::string::npos);
  return pos;
}

} // namespace

// ---------------------------------------------------------------------------
// R1: allocation
// ---------------------------------------------------------------------------

TEST_CASE("SOP D4 IR: R1.3 a literal of n elements is one block of n + 1 words",
          "[SOP][D4][codegen]") {
  auto c = compile("main() { var s; s = [10, 20, 30]; return #s; }");
  auto ir = irOf(c, "main");
  REQUIRE_THAT(ir, ContainsSubstring("call ptr @calloc(i64 4, i64 8)"));
  // The length goes into word 0, then each element into word i + 1.
  REQUIRE_THAT(ir, ContainsSubstring("store i64 3, ptr %seq.new"));
  REQUIRE_THAT(ir, ContainsSubstring("store i64 10, ptr %seq.elem.addr"));
  REQUIRE_THAT(ir, ContainsSubstring("getelementptr inbounds i64, ptr %seq.new, i64 3"));
}

TEST_CASE("SOP D4 IR: R1.3 an empty literal is a block holding only its length",
          "[SOP][D4][codegen]") {
  auto c = compile("main() { var s; s = []; return #s + s[0]; }");
  auto ir = irOf(c, "main");
  REQUIRE_THAT(ir, ContainsSubstring("call ptr @calloc(i64 1, i64 8)"));
  REQUIRE_THAT(ir, ContainsSubstring("store i64 0, ptr %seq.new"));
}

TEST_CASE("SOP D4 IR: R1.2 elements are evaluated before the block is allocated",
          "[SOP][D4][codegen]") {
  auto c = compile(R"(
    f(n) { return n; }
    main() { var s; s = [f(1), f(2)]; return #s; }
  )");
  auto ir = irOf(c, "main");
  auto secondCall = ir.rfind("call i64 %function.ptr");
  REQUIRE(secondCall != std::string::npos);
  REQUIRE(secondCall < at(ir, "@calloc"));
}

// ---------------------------------------------------------------------------
// R2: length
// ---------------------------------------------------------------------------

TEST_CASE("SOP D4 IR: R2.1 a length read is a load of word 0",
          "[SOP][D4][codegen]") {
  auto c = compile("main() { var s; s = [1, 2]; return #s; }");
  auto ir = irOf(c, "main");
  REQUIRE_THAT(ir, ContainsSubstring("%seq.block = inttoptr i64"));
  REQUIRE_THAT(ir, ContainsSubstring("%seq.len = load i64, ptr %seq.block"));
  // #s never fails: no check, no runtime call.
  REQUIRE_THAT(ir, !ContainsSubstring("_top_index_error"));
}

// ---------------------------------------------------------------------------
// R3, R4: bounds checks
// ---------------------------------------------------------------------------

TEST_CASE("SOP D4 IR: R3.3 an index is checked with one unsigned comparison",
          "[SOP][D4][codegen]") {
  auto c = compile("main(i) { var s; s = [10, 20, 30]; return s[i]; }");
  auto ir = irOf(c, "main");
  REQUIRE_THAT(ir, ContainsSubstring("%index.inbounds = icmp ult i64"));
  REQUIRE_THAT(ir, ContainsSubstring(
                       "br i1 %index.inbounds, label %index.ok, label %index.fail"));
  // The failing branch reports and stops: a call that never returns, then
  // unreachable, so the program goes no further.
  auto fail = at(ir, "index.fail:");
  auto report = at(ir, "call void @_top_index_error(i64 1,");
  REQUIRE(fail < report);
  REQUIRE(report < ir.find("unreachable", report));
  // The element is loaded only on the passing branch.
  REQUIRE(at(ir, "index.ok:") < at(ir, "%seq.elem = load"));

  auto *decl = c.module->getFunction("_top_index_error");
  REQUIRE(decl != nullptr);
  REQUIRE(decl->doesNotReturn());
}

TEST_CASE("SOP D4 IR: R3.4 a lent element is its address, checked the same way",
          "[SOP][D4][codegen]") {
  auto c = compile(R"(
    set(p, v) { *p = v; return 0; }
    main(i) { var s, z; s = [1, 2]; z = set(&s[i], 9); return s[0]; }
  )");
  auto ir = irOf(c, "main");
  auto check = at(ir, "@_top_index_error");
  auto address = at(ir, "%addrOfPtr = ptrtoint ptr %seq.elem.addr");
  REQUIRE(check < address);
}

TEST_CASE("SOP D4 IR: R4.4 a slice checks 0 <= lo <= hi <= #s and copies the span",
          "[SOP][D4][codegen]") {
  auto c = compile(
      "main(lo, hi) { var s, u; s = [1, 2, 3]; u = s[lo:hi]; return #u; }");
  auto ir = irOf(c, "main");
  REQUIRE_THAT(ir, ContainsSubstring("%slice.lo.ok = icmp sge i64"));
  REQUIRE_THAT(ir, ContainsSubstring("%slice.order.ok = icmp sle i64"));
  REQUIRE_THAT(ir, ContainsSubstring("%slice.hi.ok = icmp sle i64"));
  REQUIRE_THAT(ir, ContainsSubstring(
                       "br i1 %slice.inbounds, label %slice.ok, label %slice.fail"));
  REQUIRE_THAT(ir, ContainsSubstring("call void @_top_slice_error(i64 1,"));
  // R4.5: a new block of hi - lo elements, filled by one copy.
  auto len = at(ir, "%slice.len = sub i64");
  auto alloc = ir.find("@calloc", len);
  REQUIRE(alloc != std::string::npos);
  REQUIRE(ir.find("call void @llvm.memcpy", alloc) != std::string::npos);
}

TEST_CASE("SOP D4 IR: R4.2 an omitted bound is 0 or the length",
          "[SOP][D4][codegen]") {
  auto c = compile("main() { var s, u; s = [1, 2, 3]; u = s[:]; return #u; }");
  auto ir = irOf(c, "main");
  // s[:] copies #s elements starting at word 1.
  REQUIRE_THAT(ir, ContainsSubstring("%slice.len = sub i64 %seq.len, 0"));
}

// ---------------------------------------------------------------------------
// R5, R6: loops
// ---------------------------------------------------------------------------

TEST_CASE("SOP D4 IR: R5 a range loop tests direction, and stops on overflow",
          "[SOP][D4][codegen]") {
  auto c = compile(
      "main(k) { var i, n; n = 0; for (i : 0 .. 4 by k) { n = n + 1; } return n; }");
  auto ir = irOf(c, "main");
  // R5.2: a step of zero is a run-time error, before the first test.
  auto stepCheck = at(ir, "%step.nonzero = icmp ne i64");
  REQUIRE_THAT(ir, ContainsSubstring("call void @_top_step_error(i64 1)"));
  // R5.3: continue while i < end going up, i > end going down.
  auto header = at(ir, "range.header");
  REQUIRE(stepCheck < header);
  REQUIRE_THAT(ir, ContainsSubstring("%range.up = icmp sgt i64 %k"));
  REQUIRE_THAT(ir, ContainsSubstring("%range.below = icmp slt i64 %range.i"));
  REQUIRE_THAT(ir, ContainsSubstring("%range.above = icmp sgt i64 %range.i"));
  REQUIRE_THAT(ir, ContainsSubstring("%range.more = select i1 %range.up"));
  // R5.4: the binder gets the hidden counter at the top of the body.
  REQUIRE_THAT(ir, ContainsSubstring("store i64 %range.i, ptr %i"));
  // R5.5: the step is added with an overflow check that ends the loop.
  REQUIRE_THAT(ir, ContainsSubstring("@llvm.sadd.with.overflow.i64"));
  REQUIRE_THAT(ir, ContainsSubstring("br i1 %range.overflow, label %range.exit"));
}

TEST_CASE("SOP D4 IR: R5.2 a range without `by` has no step check",
          "[SOP][D4][codegen]") {
  auto c = compile(
      "main() { var i, n; n = 0; for (i : 0 .. 3) { n = n + i; } return n; }");
  auto ir = irOf(c, "main");
  REQUIRE_THAT(ir, !ContainsSubstring("_top_step_error"));
  REQUIRE_THAT(ir, ContainsSubstring("range.header"));
}

TEST_CASE("SOP D4 IR: R6 a borrowed loop reads the sequence once and binds each element",
          "[SOP][D4][codegen]") {
  auto c = compile(R"(
    total(q) { var e, acc; acc = 0; for (e : q) { acc = acc + e; } return acc; }
    main() { var s; s = [1, 2, 3]; return total(&s); }
  )");
  auto ir = irOf(c, "total");
  // The subject is the address of the slot holding the sequence.
  auto seq = at(ir, "%each.seq = load i64, ptr %each.slot");
  auto len = at(ir, "%seq.len = load i64");
  auto header = at(ir, "each.header");
  REQUIRE(seq < header);
  REQUIRE(len < header);
  REQUIRE_THAT(ir, ContainsSubstring("%each.more = icmp slt i64 %each.k, %seq.len"));
  REQUIRE_THAT(ir, ContainsSubstring("store i64 %each.elem, ptr %e"));
  // Iterating releases nothing.
  REQUIRE_THAT(ir, !ContainsSubstring("@free"));
  REQUIRE_THAT(ir, !ContainsSubstring("_top_destroy"));
}

TEST_CASE("SOP D4 IR: R6.4 the binder over owned elements is never released",
          "[SOP][D4][codegen]") {
  auto c = compile(R"(
    rd(p) { return **p; }
    main() { var s, e, acc; s = [alloc 1, alloc 2]; acc = 0;
      for (e : &s) { acc = acc + rd(&e); } return acc; }
  )");
  auto ir = irOf(c, "main");
  // One destroy, of s, after the loop; nothing frees e.
  const std::string destroyCall = "call void @\"_top_destroy_seq.own&int\"";
  auto exit = at(ir, "each.exit");
  auto destroy = at(ir, destroyCall);
  REQUIRE(exit < destroy);
  REQUIRE(ir.find("_top_destroy_seq", destroy + destroyCall.size()) ==
          std::string::npos);
  REQUIRE_THAT(ir, !ContainsSubstring("@free"));
}

// ---------------------------------------------------------------------------
// R8: release
// ---------------------------------------------------------------------------

TEST_CASE("SOP D4 IR: R8.2 a named owner is released after the return value",
          "[SOP][D4][codegen]") {
  auto c = compile("main() { var s; s = [1, 2, 3]; return s[0] + #s; }");
  auto ir = irOf(c, "main");
  auto value = at(ir, "%add = add i64");
  auto destroy = at(ir, "call void @_top_destroy_seq(i64 %s.val)");
  auto ret = at(ir, "ret i64 %add");
  REQUIRE(value < destroy);
  REQUIRE(destroy < ret);
}

TEST_CASE("SOP D4 IR: R8.6 Copy elements free only the block",
          "[SOP][D4][codegen]") {
  auto c = compile("main() { var s; s = [1, 2]; return #s; }");
  auto ir = irOf(c, "_top_destroy_seq");
  REQUIRE_THAT(ir, ContainsSubstring("define internal void @_top_destroy_seq(i64 %seq)"));
  REQUIRE_THAT(ir, ContainsSubstring("call void @free(ptr %seq.block)"));
  REQUIRE_THAT(ir, !ContainsSubstring("elem.header"));
}

TEST_CASE("SOP D4 IR: R8.6 owned elements are released before their block",
          "[SOP][D4][codegen]") {
  auto c = compile(
      "main() { var s; s = [[alloc 1], [alloc 2, alloc 3]]; return #s; }");
  auto outer = irOf(c, "_top_destroy_seq.Seq(own&int)");
  // Each row by its own destroy function, then the outer block.
  auto row = at(outer, "call void @\"_top_destroy_seq.own&int\"(i64 %elem)");
  auto block = at(outer, "call void @free(ptr %seq.block)");
  REQUIRE(row < block);
  auto inner = irOf(c, "_top_destroy_seq.own&int");
  auto box = at(inner, "call void @free(ptr %destroyPtr)");
  REQUIRE(box < at(inner, "call void @free(ptr %seq.block)"));
}

TEST_CASE("SOP D4 IR: R8.7 an unnamed sequence is released right after its read",
          "[SOP][D4][codegen]") {
  auto c = compile(R"(
    mk() { return [4, 5, 6]; }
    main() { var x; x = #mk(); return x; }
  )");
  auto ir = irOf(c, "main");
  auto read = at(ir, "%seq.len = load i64");
  auto destroy = at(ir, "call void @_top_destroy_seq(i64 %call.result)");
  auto store = at(ir, "store i64 %seq.len, ptr %x");
  REQUIRE(read < destroy);
  REQUIRE(destroy < store);
}

TEST_CASE("SOP D4 IR: R8.7 an unnamed sequence lent by element lives through the call",
          "[SOP][D4][codegen]") {
  auto c = compile(R"(
    mk() { return [1, 2]; }
    rd(p) { return *p; }
    main() { var x; x = rd(&mk()[1]); return x; }
  )");
  auto ir = irOf(c, "main");
  auto call = ir.rfind("call i64 %function.ptr");
  auto destroy = at(ir, "call void @_top_destroy_seq(");
  REQUIRE(call < destroy);
}

TEST_CASE("SOP D4 IR: R8.4 a returned sequence is not released by its maker",
          "[SOP][D4][codegen]") {
  auto c = compile(R"(
    mk() { return [1, 2, 3]; }
    main() { var s; s = mk(); return #s; }
  )");
  REQUIRE_THAT(irOf(c, "mk"), !ContainsSubstring("_top_destroy"));
  REQUIRE_THAT(irOf(c, "main"), ContainsSubstring("call void @_top_destroy_seq("));
}

// ---------------------------------------------------------------------------
// R7: lambdas
// ---------------------------------------------------------------------------

TEST_CASE("SOP D4 IR: R7.1 a lambda is a function in the table after the named ones",
          "[SOP][D4][codegen]") {
  auto c = compile("apply(f, v) { return f(v); }\n"
                   "main() { var g; g = (x) => x * 2; return apply(g, 4); }");
  auto ir = irOf(c);
  // Named after its source position, line 2 column 20.
  REQUIRE_THAT(ir, ContainsSubstring(
                       "@_top_ftable = internal constant [3 x ptr] "
                       "[ptr @apply, ptr @_top_main, ptr @lambda.2.20]"));
  REQUIRE_THAT(ir, ContainsSubstring("define internal i64 @lambda.2.20(i64 %x)"));
  // Its value is its table index, like a function name.
  REQUIRE_THAT(irOf(c, "main"), ContainsSubstring("store i64 2, ptr %g"));
  // No lambda captures, so calls are the plain table call.
  REQUIRE_THAT(ir, !ContainsSubstring("call.is.index"));
}

TEST_CASE("SOP D4 IR: R7.3 a capturing lambda is a closure record",
          "[SOP][D4][codegen]") {
  auto c = compile(
      "main() { var f, g; f = (x) => (y) => x + y; g = f(1); return g(2); }");
  auto ir = irOf(c);
  // The inner lambda takes the record first, and unpacks x from word 1.
  REQUIRE_THAT(ir, ContainsSubstring("@lambda.1.30(i64 %closure, i64 %y)"));
  REQUIRE_THAT(ir, ContainsSubstring("%x.captured = load i64"));
  // The outer lambda builds the record: the inner lambda's table index (the
  // table is [_top_main, outer, inner], so 2), then x.
  auto outer = irOf(c, "lambda.1.23");
  REQUIRE_THAT(outer, ContainsSubstring("call ptr @_top_closure_new(i64 2)"));
  REQUIRE_THAT(outer, ContainsSubstring("store i64 2, ptr %closure.new"));
  REQUIRE_THAT(outer, ContainsSubstring("store i64 %x2, ptr %capture.addr"));
  // A call tells a table index from a record by the table size.
  auto main = irOf(c, "main");
  REQUIRE_THAT(main, ContainsSubstring("%call.is.index = icmp ult i64"));
  REQUIRE_THAT(main, ContainsSubstring("%call.value = phi i64"));
}

// ---------------------------------------------------------------------------
// R0.3: TOP is unchanged
// ---------------------------------------------------------------------------

TEST_CASE("SOP D4 IR: R0.3 a TOP program uses none of the SOP machinery",
          "[SOP][D4][codegen]") {
  auto c = compile(R"(
    inc(n) { return n + 1; }
    main() { var p, f, x; p = alloc 4; f = inc; x = f(*p); return x; }
  )");
  auto ir = irOf(c);
  REQUIRE_THAT(ir, ContainsSubstring(
                       "@_top_ftable = internal constant [2 x ptr] "
                       "[ptr @inc, ptr @_top_main]"));
  for (const char *sop : {"_top_destroy_seq", "_top_index_error",
                          "_top_slice_error", "_top_step_error",
                          "_top_closure_new", "call.is.index", "lambda."}) {
    INFO(sop);
    REQUIRE_THAT(ir, !ContainsSubstring(sop));
  }
}
