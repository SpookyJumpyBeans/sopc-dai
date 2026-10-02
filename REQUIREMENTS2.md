# SOP Deliverable 2 — Front-End Requirements

Scope: **AST, symbols, and printing**. Each requirement states what structure
the front end builds, how it prints, what names and scopes it introduces, and
what it deliberately leaves for Deliverables 3–4. Nothing here is a typing,
ownership, or evaluation claim.

Requirement IDs are cited in the test sources, so every requirement traces to at
least one test:

- `test/unit/frontend/SOPASTTest.cpp` — nodes, accessors, traversal order
- `test/unit/frontend/SOPPrinterTest.cpp` — pretty printing and round-trip
- `test/unit/frontend/SOPVisualizerTest.cpp` — `--past`
- `test/unit/semantic/SOPSymbolTest.cpp` — symbols and scopes
- `test/unit/semantic/SOPWeedingTest.cpp` — assignability and borrow targets

Deliverable 1's syntactic requirements are in `REQUIREMENTS1.md`; this document
assumes the forms there already parse. Representation choices and the tradeoffs
behind them are recorded in `SOLUTION-D2.md`.

---

## 0. Global non-goals

**R0.1 — The front end does not type-check.**
Every requirement below describes structure, names, and printing. A program may
build an AST, print, and pass symbol processing, and still be rejected later.
Concretely: `for (e : s)` resolves its binder regardless of whether `s` denotes
a sequence, and whether the binder's value-vs-borrow use is sound is
Deliverable 3's concern.

**R0.2 — The front end does not reason about ownership.**
Which values own a resource, and where they are destroyed, is Deliverable 3's.
`for (e : &s)` builds and prints identically whether or not borrowing `s` there
turns out to be legal.

**R0.3 — The front end does not lower or evaluate.**
Slice bounds are not ordered or range-checked; `s[5:1]` builds and prints.
Lambda capture semantics are Deliverable 4's.

**R0.4 — No regression in the TOP front end.**
Every TOP program that built, printed, and passed symbol processing before this
deliverable still does, with no change to its AST, its printed form, or its
reported symbols.

**R0.5 — No construct is rewritten into others.**
All seven new forms are represented directly, each with its own AST node.
Rewriting `for (e : s)` into an indexed loop would have to decide whether the
subject is an owning reference or a borrow, because the two differ in who frees
it; that mode is read off a solved type and does not exist until Deliverable 3
runs inference. A rewrite that cannot answer its own question builds, prints,
and passes these tests, then fails later. Recorded in full in `SOLUTION-D2.md`.

---

## 1. Sequence literals

**R1.1 — A sequence literal builds a node owning its elements in source order.**
`[e1, ..., en]` builds `ASTSeqExpr` with `n` child expressions. `getChildren()`
returns them in source order, so a post-order visitor reaches `e1` before `en`.

**R1.2 — The element list may be empty.**
`[]` builds an `ASTSeqExpr` with zero children, and is a leaf for traversal.

**R1.3 — Elements print fully parenthesized when binary.**
`[1, 2*2, 3]` prints as `[1, (2 * 2), 3]`, elements separated by `, `. Nesting
is preserved: `[[1, 42], [3]]` prints as `[[1, 42], [3]]`.

**R1.4 — A sequence literal is neither an l-value nor a borrow target.**
See **R7.2** and **R7.4**.

---

## 2. Indexing

**R2.1 — Indexing builds a node owning the sequence and the index.**
`s[i]` builds `ASTSeqIndexExpr` with exactly two children, visited sequence
first, then index.

**R2.2 — Indexing chains left-associatively in the AST.**
`s[0][1]` builds an `ASTSeqIndexExpr` whose sequence child is itself an
`ASTSeqIndexExpr`; the outer node's index is `1`.

**R2.3 — An index prints parenthesized only when it is a binary expression.**
`s[i + 1]` prints as `s[(i + 1)]`; `s[lo]` prints as `s[lo]`; `s[0][1]` prints
as `s[0][1]`, with no parentheses added.

**R2.4 — An index is a borrow target but not an assignment l-value.**
`&s[i]` is accepted; `s[i] = x` is rejected. See **R7.2** and **R7.3**.

---

## 3. Slices

**R3.1 — A slice builds a node owning the sequence and up to two bounds.**
`s[lo:hi]` builds `ASTSeqSliceExpr` owning the sequence and both bounds.

**R3.2 — A missing bound is an absent child, not a substitute.**
`s[i+1:]` has no upper-bound child, `s[:#s]` no lower, `s[:]` neither.
`getChildren()` omits absent bounds, so a visitor never reaches a bound that was
not written, and the node reports which bounds are present through its
accessors. No zero literal, length expression, or sentinel node is synthesized:
filling in a missing bound would mean knowing the sequence's length, which is
not a fact this phase has.

**R3.3 — A slice stays structurally distinct from an index.**
`s[0]` builds `ASTSeqIndexExpr`; `s[0:]`, `s[:0]`, and `s[:]` build
`ASTSeqSliceExpr`. No slice builds an index node however many bounds are
missing, and no index builds a slice node. This distinction is what lets `s[i]`
be a borrow target while `s[i:j]` is not (**R7.4**).

**R3.4 — A slice prints its colon and only the bounds present.**
`s[lo:hi]`, `s[(i + 1):]`, `s[:#s]`, `s[:]`. Bounds follow **R2.3**'s
parenthesization rule.

**R3.5 — A slice is neither an l-value nor a borrow target.**
See **R7.2** and **R7.4**.

---

## 4. Length

**R4.1 — Length builds a node owning one operand.**
`#s` builds `ASTSeqLengthExpr` with exactly one child.

**R4.2 — Length prints without parentheses around an index or slice operand.**
`#s` prints as `#s`, and `#(s[1:3])` prints as `#s[1:3]`: the written
parentheses were redundant, because indexing and slicing bind tighter than `#`,
so the AST records no parenthesis node and the printer adds none. The printed
form reparses to the same structure (**R6.3**).

**R4.3 — Length is neither an l-value nor a borrow target.**
`#s = x` is rejected as a non-l-value, `&#s` as a borrow target. See **R7.2**
and **R7.4**.

---

## 5. Lambdas

**R5.1 — A lambda builds a node owning its parameters and its body.**
`(x, y) => body` builds `ASTLambdaExpr` owning the parameter declarations in
source order, followed by the body expression. Traversal reaches the parameters
in order, then the body.

**R5.2 — Parameters are ordinary declaration nodes.**
A lambda parameter is an `ASTDeclNode`, the same node an ordinary `var`
declaration uses. What differs is scope, not representation (**R6.6**).

**R5.3 — A lambda body is an expression, parenthesized when binary.**
`(x) => x + 1` prints as `(x) => (x + 1)`.

**R5.4 — Nested lambdas keep their nesting.**
`(x) => (y) => x + y` builds an `ASTLambdaExpr` whose body is an
`ASTLambdaExpr`, and prints as `(x) => (y) => (x + y)`.

---

## 6. Iteration, printing, and scopes

**R6.1 — A range loop owns binder, bounds, optional step, and body.**
`for (i : lo .. hi by step) body` builds `ASTForRangeStmt` owning the binder,
the low bound, the high bound, the step when written, and the body statement. An
absent `by` step is an absent child, as in **R3.2**.

**R6.2 — A sequence loop owns binder, subject, and body.**
`for (e : s) body` and `for (e : &s) body` build `ASTForEachStmt`. The subject
is kept exactly as written, so a borrowed subject keeps its `ASTBorrowExpr`; the
loop does not unwrap it, because whether that borrow is appropriate is
Deliverable 3's question.

**R6.3 — Printing is idempotent.**
Running `--psource` on printed output yields identical text, verified on at
least three mixed SOP programs.

**R6.4 — Loops print with a canonical block body.**
`for (i : lo .. hi by (2 * f()))` on its own line, then the body as a block on
the following lines, matching TOP's `while` layout.

**R6.5 — A for-loop binder is a use of an existing local, not a new binding.**
The loop introduces no scope and no declaration. The binder is represented as a
variable reference, so it resolves against the enclosing function's locals like
any other use, and a binder with no enclosing `var` declaration is a symbol
error: `Symbol error line L in column C: e undeclared in function main`.
Resolution happens regardless of whether the sequence expression would
type-check, which is deferred to Deliverable 3.

**R6.6 — Lambda parameters are scoped to the lambda.**
They are reported under the lambda's own designation in `--psym` and do not
appear among the enclosing function's locals. A name may therefore be a lambda
parameter in one place and an unrelated local or parameter elsewhere.

**R6.7 — `--psym` reports each lambda by normalized text and position.**
A lambda is designated by its printed form followed by `@line:column`, for
example `(a, b) => (a + b) @3:8`. Two sections are added: `Lambdas : {...}`,
and per lambda `Params for lambda <designation> : {...}`. A lambda is not a
function and is never listed under `Functions`.

**R6.8 — Parameter names are unique within one parameter list.**
`(a, a) => a` is rejected:
`Symbol error line L in column C: a duplicated in lambda parameter list`.
The rule is per list. The same name in two different lambdas, or in two
different functions, is legal: the flat no-shadowing model scopes locals per
function and lambda parameters per lambda, so these are distinct scopes rather
than shadowing.

**R6.9 — Source locations are preserved on every new node.**
Each node records the line and column of its first token, because later
diagnostics and **R6.7**'s designation depend on them.

---

## 7. Weeding: two different questions

**R7.1 — Assignability and borrowability are decided separately.**
The front end asks two questions of an expression — may it be assigned to, and
may it be borrowed — and neither answer implies the other. They are implemented
as two predicates, not one predicate with a mode, because neither set of
expressions contains the other:

| | assignable | borrowable |
|---|---|---|
| `x` | yes | yes |
| `*p` | yes | **no** |
| `s[i]` | **no** | yes |
| `#s`, `s[i:j]`, `[1,2]` | no | no |

The `*p` row predates SOP: TOP already rejected `&(*p)` while accepting
`*p = e`. The `s[i]` row is what SOP adds, in the opposite direction. A single
predicate could not express either row, let alone both.

**R7.2 — Assignment l-values are variables and dereferences only.**
`x = e` and `*p = e` are accepted. Rejected, each as
`Assignment error on line L: <expr> not an l-value`: `s[i] = x`, `#s = x`,
`s[1:3] = x`, `[1,2] = x`.

**R7.3 — A sequence element is a legal borrow target; a dereference is not.**
`&s[i]` is accepted, so an element may be read (`x = s[i]`) or borrowed and
mutated through the borrow, even though it may not be assigned directly
(**R7.2**). `&(*p)` stays rejected, as before SOP: it would re-borrow what `p`
already refers to, adding nothing.

**R7.4 — Length, slices, and sequence literals are not borrow targets.**
Rejected, each as `Address of error on line L: <expr> not an l-value`: `&#s`,
`&s[1:3]`, `&[1,2,3]`. Indexing names one existing element, so there is
something in memory to refer to. A slice names a range rather than a single
element, a length names a computed integer, and a literal names a value with no
storage — none of which the front end can hand out a reference to without
inventing storage.

Deciding this needs only the node and its shape, with no appeal to a solved
type, to the statements before it, or to a call site. In the course's
classification of ownership facts that is a *position* fact rather than a
read-off of an inferred type, which is why it is decidable here and does not
wait for Deliverable 3. By contrast, whether the thing borrowed is `own&` or
`borrow&` is a read-off of the inferred mode and is therefore not a question
this phase can ask (**R0.2**).

**R7.5 — Borrowed iteration is a legal borrow position.**
Before SOP a borrow could appear only as an immediate function argument, and
anything else was rejected as a position error. `for (e : &s)` is the second
position where lending is the whole point, so the subject of a sequence loop
joins call arguments as an approved position. Storing a borrow in a variable
stays rejected. Like **R7.1**, this is decided from the node and its parent.

**R7.6 — Weeding does not check what a borrow is later used for.**
Whether a borrow outlives its referent, aliases another, or appears where a
value is required is Deliverable 3's concern. In particular, whether the
subject of `for (e : &s)` really owns a sequence is read off a solved type and
is not asked here.
