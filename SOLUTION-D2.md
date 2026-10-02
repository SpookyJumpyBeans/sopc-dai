# Deliverable 2 — Design Note

The representation choices behind the SOP front end, and why each was made.
Requirements are in `REQUIREMENTS2.md`; this records the decisions those
requirements describe.

---

## The seven nodes and what each owns

| Node | Children, in traversal order |
|---|---|
| `ASTSeqExpr` | the element expressions, in source order |
| `ASTSeqIndexExpr` | sequence, then index |
| `ASTSeqSliceExpr` | sequence, then lower bound and upper bound **if written** |
| `ASTSeqLengthExpr` | one operand |
| `ASTLambdaExpr` | the parameter declarations in order, then the body |
| `ASTForRangeStmt` | binder, lower, upper, step **if written**, body |
| `ASTForEachStmt` | binder, subject, body |

All seven follow the shape `ASTBorrowExpr` already established — `getChildren`,
a constructor, accessors, `accept`, `replaceChild`, `print` — so there is one
pattern in the codebase rather than a new one per construct. Statements own
statements; expressions own expressions; nothing is shared between two parents.

### Why the AST is not a copy of the parse tree

The parse tree records how the grammar matched. The AST records what the
program means structurally, and three differences show it:

- **Redundant parentheses vanish.** `#(s[1:3])` has a parenthesized
  subexpression in the parse tree and none in the AST, because indexing binds
  tighter than `#` and the parentheses changed nothing. The printed form is
  therefore `#s[1:3]`, not the text that was written.
- **The loop binder changes category.** The grammar writes it as a
  `nameDeclaration`; the AST stores a variable *reference* (below).
- **Labelled alternatives collapse into typed nodes.** Seven grammar
  alternatives become seven classes with accessors, so a later phase asks
  `getLower()` rather than indexing `ctx->expr()` and recomputing which bound
  it got.

---

## Optional slice bounds: an absent child

`s[lo:hi]`, `s[lo:]`, `s[:hi]` and `s[:]` are all `ASTSeqSliceExpr`. A bound
that was not written is a null `shared_ptr`: `getChildren()` omits it, `accept`
does not traverse it, and `hasLower()` / `hasUpper()` report it.

**The alternative I rejected** was synthesising the missing bound — `0` for an
absent lower, `#s` for an absent upper — which would have made the node a fixed
three-child shape and removed the null checks from every visitor.

It is wrong here, and the reason is the test the deliverable sets for a rewrite:
*can this phase decide what it needs to decide?* Substituting `#s` for the
absent upper bound of `s[lo:]` asserts that the sequence's length is the right
endpoint. That is a claim about what `s` **is** — whether it is a sequence at
all, and if it is borrowed, whose length is being taken. The front end does not
know that; it is read off a solved type in Deliverable 3. Writing `0` for the
lower bound looks safer but commits the same error in miniature: it decides that
slices are zero-based, which is a language-semantics claim this phase has no
business making.

So the absence is **recorded, not resolved**. The cost is a null check in each
visitor that handles slices — four places — and `getChildren()` returning a
variable number of children. That cost is paid where it is visible, rather than
hidden inside a wrong assumption.

The same reasoning applies to the `by` step of a range loop, and it is
represented the same way.

---

## The loop binder is a use, not a declaration

This is the choice with the largest consequence for the least code.

The grammar is `KFOR '(' nameDeclaration ':' expr ... ')' statement`, so the
obvious move is to build an `ASTDeclNode` from that context, as
`visitDeclaration` does for `var`. The AST instead stores an
`ASTVariableExpr` — a *reference* to a name.

The deliverable says the loop introduces no binding: it uses the `var` the
enclosing function already declared, and omitting that declaration is a symbol
error. Those two sentences are a specification of which category the binder
belongs to.

**What building a declaration would have cost.** `LocalNameCollector`'s
`endVisit(ASTDeclNode *)` installs a name into the current function's map. A
binder built as a declaration would therefore have *declared* `e`, and
`for (e : s)` with no `var e;` would have been accepted silently — the exact
program the deliverable requires to be rejected. Catching it would have meant
new code to distinguish loop binders from real declarations and to look the name
up instead of installing it.

**What building a use costs.** Nothing. `endVisit(ASTVariableExpr *)` already
reports an unresolved name, and it produces the required diagnostic verbatim:

```
Symbol error line 7 in column 7: e undeclared in function main
```

There is no symbol-table code for the binder at all. The rule is enforced by
choosing the right representation rather than by adding a check, which is the
general argument for spending effort on representation.

---

## Lambda parameters: ordinary declarations, a separate scope

A lambda parameter is an `ASTDeclNode` — the same node type an ordinary `var`
uses. What differs is scope, not representation.

**The alternative I rejected** was a dedicated `ASTLambdaParam` type. It would
have made the distinction visible in the tree and let `endVisit(ASTDeclNode *)`
stay untouched. I did not take it because the distinction it encodes is not a
property of the node — a parameter and a local declare a name the same way, and
the difference is *which map the name goes into*, which is a fact about the
traversal's position, not about the node. A second declaration type would have
had to be handled by every visitor that handles declarations, for a difference
only the symbol collector cares about.

So the scope lives in the collector: a stack of maps, pushed on entering a
lambda and popped on leaving.

- **Why a stack and not one map.** Lambdas nest. `(x) => (y) => x + y` has two
  scopes alive at once, and the body's `x` resolves to the outer one.
- **How a parameter is told from a local.** Any declaration reached while the
  stack is non-empty is a formal of the innermost lambda. That is sound because
  a lambda body is an *expression*: the only declarations inside one are its own
  formals, or a nested lambda's, and a nested lambda pushes its scope first.
- **Resolution** searches the stack innermost-outward, then the function's
  locals, then globals.
- **Uniqueness** is checked against the innermost scope only, which is exactly
  why `(a, a) => a` is an error while the same name in another lambda or another
  function is fine. The flat no-shadowing model scopes locals per function;
  lambda parameters add a scope per lambda, so these are distinct scopes rather
  than shadowing.

The `ASTCaseArm` binding mechanism already in the collector is the precedent
this follows.

### Designating a lambda in `--psym`

A lambda has no name, so `--psym` designates it by its normalized source text
and position: `(a, b) => (a + b) @3:8`. That required
`PrettyPrinter::toSource`, which renders a subtree to a string, because a node's
own `print()` would give `(a+b)` — `ASTBinaryExpr::print` emits no spaces — where
the report must show `(a + b)`. Two lambdas with identical text are separated by
their positions.

---

## Source locations

Every new node records the line and column of its first token, set in the
builder from `ctx->getStart()`. Three things need them: the symbol and weeding
diagnostics, the lambda designation above, and Deliverable 3, which will report
type errors against these nodes. The loop binder is given the location of its
`nameDeclaration` rather than of the `for`, so an undeclared binder is reported
at the name and not at the keyword.

---

## Nothing was rewritten

All seven constructs are represented directly. The deliverable asks what a
rewrite would have to decide and where that information comes from, so, for the
one that is most temptingly rewritable:

**`for (e : s)` into an indexed `while`.** The shape is mechanical — a counter,
a bound of `#s`, an element read per iteration — and it would have cost no new
statement nodes.

It cannot be done here. The loop over a borrowed sequence, `for (e : &s)`,
differs from the loop over an owned one in who frees the sequence and whether
the binder is a copy or an alias into it. That distinction is the reference's
*mode*: `own&` versus `borrow&`. The mode is read off the inferred type, and
type inference runs in Deliverable 3. A front end that emitted an indexed loop
would have to pick one reading, and picking either is a guess:

- assume owned, and borrowed iteration frees a sequence the caller still owns;
- assume borrowed, and owned iteration never frees anything.

The rewrite would build, print, satisfy every test in this deliverable, and fail
in Deliverable 3 — which is precisely the failure mode the deliverable warns
about. So `ASTForEachStmt` keeps its subject exactly as written, borrow node and
all, and leaves the question to the phase that can answer it.

---

## Weeding: two questions, and the table that settles them

Assignability and borrowability are separate predicates because neither set
contains the other:

| | assignable | borrowable |
|---|---|---|
| `x` | yes | yes |
| `*p` | yes | **no** |
| `s[i]` | **no** | yes |
| `#s`, `s[i:j]`, `[1,2]` | no | no |

I did not design this table; I discovered half of it. The first implementation
defined `isBorrowTarget` as "everything assignable, plus an index", and
`CheckAssignableTest`'s *address of pointer* case failed: TOP already rejected
`&(*p)` while accepting `*p = e`. The two questions had differed since before
SOP, in the opposite direction to the one SOP introduces. A single predicate
could not express either row.

Why an index is borrowable but not assignable: `s[i]` names one element that
already exists in memory, so a reference to it is a reference to something. A
slice names a range rather than a single location, a length names a computed
integer, and a literal names a value with no storage — a reference to any of
those would need storage invented for it. Assigning to `s[i]` is a different
matter: it would replace an element in place, and whether that is a move, a copy
or a replacement of an owned value depends on the element's type, so SOP leaves
it out of the language rather than letting the front end guess.

**Why this belongs before types.** Each decision needs the node and its shape,
and nothing else — no solved type, no path through the function, no call site.
In the course's classification of ownership facts that is a *position* fact, not
a read-off of an inferred type, which is what makes it decidable here.

`for (e : &s)` also had to become a legal borrow position. Before SOP a borrow
could appear only as an immediate function argument, so borrowed iteration was
rejected outright and `programs/borrow_iter.sop` could not pass the front end.
Lending a sequence to a loop is the second position where a borrow is the
point, so the subject joins call arguments on the approved list. Storing a
borrow in a variable stays rejected, and whether the subject really owns a
sequence is still a question for Deliverable 3.

---

## The tradeoff I would flag first

**Variable-arity children.** `getChildren()` on a slice returns one, two or
three nodes, and on a range loop four or five. Every generic walk over the AST
therefore sees a shape that depends on the source, and a visitor that popped a
fixed number of results off a stack would be wrong — the pretty printer pops
conditionally on `hasLower()` / `hasUpper()` for exactly this reason, and
getting that wrong is a silent misprint rather than a crash.

A fixed arity with synthesised bounds would have removed that hazard. I chose
the variable arity anyway, because the hazard is local and checkable — four
visitors, each with a test asserting the traversal order for every combination
of present bounds — whereas a synthesised bound is a wrong claim about the
language embedded in the tree, and it would have been found in Deliverable 3,
not here.

---

## Validation

Unit tests: **212 frontend cases / 404 assertions**, **218 semantic cases / 522
assertions**, all passing. TOP's own suites are unchanged, which is **R0.4**.

Line coverage of the new and modified files, from `bin/gencov.sh`:

| File | Lines | Covered |
|---|---:|---:|
| `ASTSeqIndexExpr.cpp` | 16 | 100.0% |
| `ASTSeqSliceExpr.cpp` | 28 | 100.0% |
| `ASTSeqLengthExpr.cpp` | 14 | 100.0% |
| `ASTForRangeStmt.cpp` | 28 | 100.0% |
| `ASTForEachStmt.cpp` | 19 | 100.0% |
| `CheckAssignable.cpp` | 38 | 100.0% |
| `ASTBuilder.cpp` | 460 | 99.6% |
| `ASTSeqExpr.cpp` | 30 | 96.7% |
| `SymbolTable.cpp` | 119 | 95.0% |
| `ASTLambdaExpr.cpp` | 32 | 93.8% |
| `BorrowChecker.cpp` | 321 | 92.2% |
| `ASTVisualizer.cpp` | 275 | 90.5% |
| `LocalNameCollector.cpp` | 91 | 82.4% |
| `PrettyPrinter.cpp` | 306 | 72.2% |

Whole project: 88.0% of lines, 89.4% of functions.

Every new node file is at or above 93.8%, and the weeding check that implements
the rule this deliverable turns on is at 100%.

`PrettyPrinter.cpp`'s 72.2% needs explaining, and the explanation was checked
rather than assumed. All **85** of its uncovered lines fall *before* the line
where the SOP section begins; **none** are in the new code. They are TOP's
algebraic-data printing, which SOP does not touch:

| Uncovered in | Lines |
|---|---:|
| `endVisit(ASTCaseArm)` | 21 |
| `patternToString` helper | 22 |
| `endVisit(ASTSumCtorExpr)` | 8 |
| `endVisit(ASTSumVariant)` | 8 |
| `endVisit(ASTCaseStmt)` | 8 |
| `endVisit(ASTSumTypeDecl)` | 4 |
| `visit(ASTCaseStmt)` | 3 |
| `visit`/`endVisit(ASTDestroyStmt)` | 5 |
| `endVisit(ASTErrorStmt)`, `endVisit(ASTReturnStmt)` | 6 |

The file reported 72.2% both before and after the SOP printer tests were added,
which is the same fact from the other direction: the new alternatives did not
contribute to the gap.

The one place where "mostly pre-existing" turned out to be false was
`LocalNameCollector.cpp`, where the uncovered lines included
`LocalNameCollector::build` — a function this deliverable had orphaned, not an
untested TOP path. It is wired back in. That is the argument for reading which
lines are uncovered rather than only the percentage.

### Reproducing the coverage run

`bin/gencov.sh` finds its gcov reader by looking for `llvm-cov` on `PATH` or in
a Homebrew prefix. On a Linux box with versioned LLVM binaries there is only
`llvm-cov-22`, so the wrapper execs an empty string and every capture fails with
a permission error. The wrapper already accepts an override, so:

```sh
LLVM_COV=/usr/lib/llvm-22/bin/llvm-cov sh bin/gencov.sh
```

Stale `.gcda` files from an earlier build of different code also break both
coverage capture and CTest's test discovery, with errors about mismatched
counter counts. `find build -name '*.gcda' -delete` before rebuilding.
