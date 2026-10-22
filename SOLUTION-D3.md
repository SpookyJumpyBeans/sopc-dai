# Deliverable 3: Design Note

The decisions behind SOP's semantics, and why each was made. The requirements
are in `REQUIREMENTS3.md`, including the invariant map.

---

## How a sequence type is represented

`Seq(T)` is a new type constructor, `TopSeq`, with one argument: the element
type. It is a `TopCons`, so to the solver it is a functor (`Seq`) with an arity
(1), the same shape as `int` or `->`.

That one choice decided how much code the type side needed. Unification,
closure, fresh instantiation at polymorphic calls, and the copier all work on
functors and children, never on particular types. So they handle `Seq` with no
code of their own. The visitor-based `Substituter` was the one place that
rebuilds each type kind by hand, and it needed one case. Everything else is the
`TopSeq` class (print, equality, `withChildTypes`) and constraint rules for the
seven forms.

The type carries **no ownership mode**. Whether a sequence value is owned or
borrowed is said the way TOP already says it, with `borrow&`: a borrowed
sequence is `borrow&Seq(T)`.

**The alternative I rejected** was to make a sequence a kind of reference,
`ref&(mode)Seq...`, so that "owned" and "borrowed" sequences would be two modes
of one type, as `own&` and `borrow&` are. It looks economical, but it puts the
mode in two places. A borrowed sequence would then be both
`borrow&Seq(...)` and `Seq` in borrow mode, and every rule would have to say
which it meant. It also gets a fact wrong: a sequence *value* is always a
buffer some holder must release, and that is not a mode. Lending is what
`borrow&` already expresses. Keeping `Seq` mode-free makes R1.4 a single line in
the classifier.

**The element type is introduced where the syntax introduces it.** `s[i]` uses
its own type variable as the element type, so `get` prints as
`(Seq(a<s[i]>), int) -> a<s[i]>`. `#s` creates a fresh variable anchored at the
`#s` node and uses it nowhere else, which is how length discards the element
type.

---

## Where classification decides a sequence's class, and what it reads

`OwnershipClassifier::classifyType`, with one new case: a solved type that is a
`TopSeq` is `Own`. It reads only the outermost type constructor, never the
element type.

That is a deliberate asymmetry with what the element type *does* decide.
`Seq(int)` and `Seq(own&int)` are both `Own`, because both are buffers that must
be released. The element type is read elsewhere, by the passes whose questions
are about elements:

| Question | Who answers it | What it reads |
|---|---|---|
| Is the binder `T` or `borrow&T`? | `TypeInference` (after solving) | whether the solved `T` owns |
| May `s[i]` be taken by value? | `BorrowChecker::checkPositions` | `s[i]`'s solved type, and its position |
| May `s[i:j]` copy? | `OwnershipTypeRules::checkSeqSlices` | the slice's element type |
| May this call pass `Seq(T)` by value? | `FunctionEffectSummaries` | the actual's element type, at the call |
| How does a destroy release it? | code generation (D4), from the plan | the owner's type |

Because the classifier says `Own` for every sequence, a sequence of `Copy`
elements is `Own` too, and that is what makes TOP's move analysis apply to it
unchanged. Use after move, assigning over a live owner, and a one-sided move at
a join are all stated for `Own` variables. None of them knows sequences exist.

---

## How destruction handles a sequence whose elements are owned

**One named owner, one destroy, released by type.** `s = [alloc 1, alloc 2]`
performs three allocations, and the plan inserts one destroy, for `s`. That
destroy releases the sequence *as a `Seq(own&int)`*: each element as an
`own&int`, then the buffer. A `Seq(Seq(int))` releases each inner sequence the
same way. So the destruction plan needs no per-element entries. The count in
`[destruction-summary]` is the number of named owners still owned at the exit,
not the number of allocations.

**That only works if the destroy knows `T`**, and that is the reason for R8.2. A
generic callee `size(q) { return #q; }` destroys `q : Seq(a)` at its exit. It
is compiled once for every `a`, so it can free the buffer and cannot free the
elements. The effect summaries record that `size` frees a `Seq(a)` formal it
neither returns nor passes on, and hold every call to `Copy` elements. With
`int` elements nothing leaks. With `own&int` elements the call is rejected and
the repairs are the two the handout shows: lend the sequence (`&s`, so the
caller still owns it and its destroy knows `T`), or return it (`pass(q)`, so the
caller owns it again).

**Owned elements never leave except by borrow.** An element taken by value would
be a second owner (R2.4). A slice of owned elements would copy every one of them
(R4.3). A borrowed loop over owned elements binds `borrow&T`, never `T` (R6.2).
So a sequence of owned elements is always released whole, by its one owner's
destroy.

**Unnamed sequences** (`#mk()`, `#(s[1:3])`, `[1, 2][0]`) have no name to attach
a destroy to. The plan records each as a `temporary` site, destroyed right
after its one use. Nothing can refer to it afterwards, since it has no name and
the expression that used it was its only use. These appear in the site list
under `[destruction-summary]` and not in the count.

---

## An ambiguous question: what is a borrowed loop's binder in a generic body?

`for (e : q)` binds `e : T` when `T` is `Copy` and `borrow&T` when `T` owns.
The handout shows both concrete cases. It does not say what happens when `T` is
still a type variable, in a body like:

```
count(q) { var e, n; n = 0; for (e : q) { n = n + 1; } return n; }
```

The body cannot know whether the elements own. The options I saw:

1. **Always bind a borrow** (`borrow&T`), whatever `T` turns out to be. That is
   safe, but it changes the binder's type at `Copy` instances. `total` would no
   longer type `acc + e`, since `e` would be `borrow&int`. That contradicts the
   handout's `total : (borrow&Seq(int)) -> int`.
2. **Reject generic iteration** unless the element type is pinned in the body.
   That is sound but needlessly strict: `count` is fine for every `Copy`
   element type.
3. **Bind by value, and make it the caller's question.** Treat the binder as `T`
   and record on the formal that the elements must be `Copy`, judged at each
   call the way TOP already judges a generic body that dereferences a borrowed
   formal (`read(p) { return *p; }`).

**I chose 3.** It agrees with the handout at every concrete type: `total` keeps
`borrow&Seq(int)`, and `readElem(e)` sees `borrow&own&int`. It reuses an
existing mechanism rather than inventing one: a requirement on a formal, passed
up through generic callers and decided where the instance is known. The same
requirement covers the three other places a generic body needs `Copy`
elements: taking one by value, slicing, and freeing a `Seq(a)` formal. So there
is one rule with four reasons, not four rules. The cost is that the error comes
at the call (*callee 'count' iterates by value over formal 'q'...*) rather than
in the body, which is where TOP reports its own generic requirements too.

---

## A bug the tests exposed, and why earlier tests missed it

The first version gave `[]` the type `Seq(a)` with `a` anchored at the literal's
own AST node. Every `--ptype` probe looked right, but the empty-literal check
never fired. Tracing it showed that closing `[[ [] ]]` produced
`μa.Seq(a)`, a recursive type with no free variables, so the check saw a
determined type.

The cause was a naming collision in the closure. When the solver closes an
unsolved variable, it renames it to the unnamed alpha of its node. The fresh
element variable *was* that alpha. So the closure found the variable inside its
own solution and wrapped it in `μ` to break what looked like a cycle. Slices had
the same latent bug. `#s` did not, because `#s` itself is `int`.

Earlier tests missed it because they read types through `--ptype`, which prints
the declaration's type (`s : Seq(a<[]>)`, correct). Only the expression's own
type was wrong, and only a check that asked for free variables in it could
notice. The fix names those two element variables (`TopAlpha(node, "elem")`) so
they cannot collide. The R1.3 tests assert both directions, rejected when
undetermined and accepted when a use fixes it, so the check provably runs.

### A second one: a diagnostic that changed between runs

`for (i : 0 .. 2) { t = s; }` breaks the loop-body rule twice: `s` is moved
inside the body, and `t` is still owned at the end of an iteration. The test for
R5.2 passed under `ctest`, which runs each case in its own process, and then
failed when the same cases ran together in one process. Which variable got
reported depended on memory addresses. The loop check, and the join check at an
`if`, walked their variables as a `std::set` of declaration pointers, so the
first violation reported was the declaration that happened to sit lower in
memory.

Both checks are TOP's own. The rule itself was correct, since the program is
rejected either way, but a diagnostic that differs between runs cannot be
asserted on. Both now walk variables in name order. The Deliverable 3 tests
pass in five randomized orders in one process, and the existing suite and the
system harness are unchanged.

---

## Lambdas in the call graph

Deliverable 2 did not lift lambdas to top-level functions, so a lambda had to
become a callable the call graph and the summaries know about. CFA's cubic
solver is a template over its token type. `LambdaFlow` runs the same analysis
with lambdas as tokens: a lambda flows into the variables it is assigned to,
into the formals of the named functions it is passed to, and out through
returns. A call through a variable then resolves to the named functions CFA
finds *and* the lambdas `LambdaFlow` finds. `apply`'s `f(v)` resolves to
`(x) => (x + 1) @4:6` in `--pcallgraph`. Each lambda also gets an effect
summary.

Lambdas take and return `Copy` values only (R7.5). A lambda body is an
expression, so there is no statement to attach a destroy to. That keeps each
lambda summary trivial (it consumes nothing) and keeps calls through a variable
consistent: any named function that can reach the same call has the same,
`Copy`, parameter types.

---

## Validation

- **Unit tests:** 60 Catch2 cases in `SOPSemanticsTest.cpp`, each named for its
  requirement. The whole suite is 763 cases, all passing.
- **Handout replay:** `python3 test/system/sop_d3_handout.py build/src/topc`
  replays the handout's 36 listings through `topc` with the handout's flags, and
  all 36 reproduce. Each accepted listing's view lines appear in the output,
  with the handout's own position-stripping applied, and each rejection fails
  with the stated reason.
- **No regression:** the end-to-end system harness passes 244 of 244.

Coverage of the files this deliverable changed, from the same
lcov steps as `bin/gencov.sh`:

| File | Lines | Covered |
|---|---:|---:|
| `MoveAnalysis.cpp` | 492 | 97.6% |
| `TypeConstraintVisitor.cpp` | 259 | 97.3% |
| `LambdaFlow.cpp` (new) | 91 | 96.7% |
| `BorrowChecker.cpp` | 413 | 96.1% |
| `LocalNameCollector.cpp` | 84 | 94.0% |
| `Substituter.cpp` | 79 | 92.4% |
| `SymbolTable.cpp` | 117 | 92.3% |
| `OwnershipClassifier.cpp` | 64 | 90.6% |
| `ControlFlowGraph.cpp` | 116 | 89.7% |
| `CallGraph.cpp` | 122 | 89.3% |
| `FunctionEffectSummaries.cpp` | 661 | 89.1% |
| `CFGBuilder.cpp` | 186 | 88.2% |
| `TopSeq.cpp` (new) | 23 | 87.0% |
| `OwnershipTypeRules.cpp` | 241 | 86.7% |
| `TypeInference.cpp` | 240 | 78.3% |

Whole project: 91.6% of lines, 95.2% of functions.

`TypeInference.cpp` is the low one, and the reason is not new code. Its
uncovered lines are `runMono` (a monomorphic mode the driver never selects) and
the display of sum-type declarations in `--ptype`, both TOP's.

The uncovered lines in these files are almost all TOP's pre-existing paths and
debug-logging statements, which run only at high verbosity. In the new code
they are defensive branches marked `LCOV_EXCL`, and the toggle that disables the
temporary-sequence mechanism.
