# SOP Deliverable 3: Semantic Requirements

Scope: **types, ownership, moves, borrows, and destruction** for the SOP
constructs Deliverables 1 and 2 added. For each construct this states what type
it infers and what it requires of its operands, whether its values own a heap
resource, what it moves, which borrows are legal and how long they last, and
what is released and by whom. Code generation is Deliverable 4.

"Accepted" means the program passes the full semantic pipeline, which is what
`topc --pownership` runs. "Rejected" means a semantic error, and each rejection
below names the diagnostic this compiler gives for it.

Every requirement traces to tests:

- `test/unit/semantic/SOPSemanticsTest.cpp`: one or more Catch2 cases per
  requirement, each named for its ID (`SOP D3: R6.5 ...`).
- `test/system/sop_d3_handout.py`: every listing in the handout, replayed
  through `topc` with the handout's flags and compared with its output.

Representation choices are explained in `SOLUTION-D3.md`.

---

## 0. Global

**R0.1: Phase order.** Types are solved first. Ownership classification reads
solved types. Effect summaries and the position rules read the classification.
The move analysis and the destruction plan read all of these. A type mistake can
therefore surface as an ownership symptom, and `--ptype` is the view to check
first.

**R0.2: A sequence's type carries no length and no mode.** `Seq(T)` names only
the element type. Whether a sequence value is owned or borrowed is told by
`borrow&`, exactly as for any other value.

**R0.3: No regression.** Every TOP program types, classifies, moves, and
destroys exactly as before (R10). The whole existing unit suite (703 cases) and
the end-to-end system harness (244 programs) pass unchanged.

**Non-goals.** No code is generated for SOP constructs, and nothing about
bounds is checked: an index or slice outside the sequence is a run-time
question for Deliverable 4. A lambda does not capture (R7.3). There is no
element assignment `s[i] = v`: Deliverable 2's weeding keeps `s[i]` out of
l-value position, so replacing an owned element in place never arises.

---

## 1. Sequence literals: `[E1, ..., En]`

**R1.1: A non-empty literal has type `Seq(T)` where every element has type
`T`.** Nested literals nest: `[[1, 2], [3]] : Seq(Seq(int))`.
*Tests:* R1.1; handout `types/locals`.

**R1.2: The elements must all have one type.** `[1, addone]` is rejected as a
type mismatch by the unifier (`Cannot unify int with ...`).
*Tests:* R1.2; handout `types/reject-heterogeneous`.

**R1.3: An empty literal's element type must be determined within its
function.** `[] : Seq(a)` for a fresh `a`. If after solving the whole program
`a` is still free in the literal's type, it is rejected: *nothing determines the
element type of the empty sequence []*. Any use that fixes it is enough,
for example `s = []; x = s[0] + 1;`. A caller instantiating a generic function
does not count, since each instantiation is a copy and the literal itself stays
undecided. This is not a mismatch: no constraint contradicts, so the solver
alone would accept. It takes a separate check after solving.
*Tests:* R1.3 (both directions); handout `types/reject-empty`.

**R1.4: Every sequence is `Own`, whatever its elements.** A sequence value is a
heap buffer its holder must release, so `Seq(int)` owns exactly as
`Seq(own&int)` does. The element type decides how a destroy releases the
elements (R9.4) and whether an element may be copied out (R2.4, R4.3), not
whether the sequence owns.
*Tests:* R1.4; handout `own/literal`, `own/owned-elements`.

**R1.5: A literal takes ownership of its elements.** An `Own` variable written
as an element is moved into the sequence, exactly as into a constructor
payload. Using it afterwards is a use after move.
*Tests:* R1.5.

**R1.6: An element may not be a borrow.** A sequence outlives the statement that
builds it, so a borrow inside one would outlive its owner's lending. `[q]` where
`q : borrow&Seq(int)` is rejected: *sequence element holds a borrow*. An owned
sequence placed in a literal is moved in, not borrowed (R1.5).
*Tests:* R1.6.

---

## 2. Indexing: `S[I]`

**R2.1: `S : Seq(T)` and `I : int` give `S[I] : T`.** The element type is the
index expression's own type variable, so a generic body reports it by the `S[I]`
that introduced it:
`get(s, i) { return s[i]; }` is `get : (Seq(a<s[i]>), int) -> a<s[i]>`.
*Tests:* R2.1; handout `types/get-len`.

**R2.2: The index must be an int.** `s[s]` is a type mismatch.
*Tests:* R2.2; handout `types/reject-index`.

**R2.3: Indexing reads its sequence; it does not move it.** `S` is a use (a
moved `S` is a use after move, R8.5). A `Copy` element is copied out by value.
*Tests:* R2.3, R3.2.

**R2.4: An owned element may not be taken by value.** `S[I]` whose type is `Own`
may appear only under `&` (lent) or `*` (read through). Anywhere its value
would be taken (assigned, returned, passed, placed in a literal, computed with)
it is rejected: *an owned element may not be taken by value; borrow it
(&s[0])*. Copying it out would leave two owners of one element. This is a
position rule, the same kind as TOP's rule that `*p` of an owned referent is
not taken. It covers nested sequences, whose elements are sequences and so
`Own`.
*Tests:* R2.4 (assignment, call argument, nested); handout
`elem/reject-take-owned`.

**R2.5: `&S[I]` lends one element for one call.** It is an approved call
argument, recorded as a direct borrow, and lives until that call returns.
*Tests:* R2.5; handout `elem/readElem-index`, `borrow/provenance-direct`.

**R2.6: Lending an element lends its sequence.** For the life of a call that
borrows `&s[i]`, no actual of the same call may move `s`:
`take(s, &s[0])` is rejected: *s is moved while the call ... borrows it*. To
produce this, the compiler must know that `&s[i]` borrows *`s`*, the variable
under the index, and not merely some value.
*Tests:* R2.6; handout `iter/reject-call-move`.

**R2.7: A generic body that takes an element by value needs `Copy` elements.**
In `first(p) { return (*p)[0]; }` the element type is a variable, so the body
cannot know. The requirement goes on the formal and is judged at each call. A
call with owned elements is rejected (*callee 'first' takes an element of
formal 'p'...*), and a call that is itself generic passes the requirement to
its own formal.
*Tests:* R2.7.

**R2.8: Reaching an owned element through a borrowed sequence takes one more
borrow.** `readOne(&(*p)[0])` is accepted. `(*p)[0]` alone would take the
owned element by value (R2.4). In `first` the same expression needed no `&`
because the element was `Copy`.
*Tests:* R2.8; handout `elem/firstOwn`.

---

## 3. Length: `#S`

**R3.1: `S : Seq(a)` for any `a` gives `#S : int`.** The element type is a fresh
variable that appears nowhere else, so length discards it:
`len : (Seq(a<#s>)) -> int`, and `#*p` works on a borrowed sequence of any
element type.
*Tests:* R3.1; handout `types/get-len`, `iter/read-through`.

**R3.2: Length reads its operand; it neither moves nor borrows it beyond the
expression.**
*Tests:* R3.2.

---

## 4. Slices: `S[L:U]`

**R4.1: A slice is a new sequence of the same type, owned by whoever holds
it.** `S[L:U] : Seq(T)` when `S : Seq(T)`. Bound to a name, it is a second
named owner with its own destroy.
*Tests:* R4.1; handout `own/slice`.

**R4.2: Bounds that are written must be ints; either may be omitted.**
*Tests:* R4.2.

**R4.3: A slice of owned elements is rejected.** A slice copies the elements it
covers. A copy of an owned element is a second owner of it, so the operation
has no meaning for `Own` elements, wherever the slice appears: *a copying slice
would duplicate owned elements*. This is read off the slice's type alone, a
different check from R2.4's position rule.
*Tests:* R4.3; handout `elem/reject-owned-slice`.

**R4.4: A generic slice needs `Copy` elements.** Judged at each call, as R2.7.
*Tests:* R4.4.

---

## 5. Range loops: `for (X : L .. U by S) B`

**R5.1: The binder, both bounds, and the step are ints.** A non-int bound is a
type mismatch. The binder is a local the function already declared (Deliverable
2, R6.5).
*Tests:* R5.1; handout `types/range-lambda`, `types/reject-range-bound`.

**R5.2: A range loop is a loop.** Its body may run any number of times, so, as
for `while`, the body may not change which owners are live: no outer owner is
moved inside, and no owner acquired inside survives an iteration.
*Tests:* R5.2.

**R5.3: In the CFG, a `for` takes a `while`'s two edges.** Its terminator kind is
`For`: true into the body (whose end returns to the loop block), false past it.
*Tests:* R5.3.

---

## 6. Borrowed iteration: `for (X : E) B`

**R6.1: Only a borrowed sequence is iterated.** `E : borrow&Seq(T)`. That is
`&s` for an owned `s`, or a formal that already holds a borrow, which needs no
further `&` (`total(q)` infers `q : borrow&Seq(int)`). Iterating an owned
sequence directly is a type mismatch, since an owned sequence is not a
borrowed one. The unifier reports it: *Cannot unify Seq(int) with
borrow&Seq(...)*.
*Tests:* R6.1 (both); handout `iter/reject-owned-iterable`,
`iter/total-types`.

> *Revised in Deliverable 4 (REQUIREMENTS4 R6.2, R6.5):* the binder has the
> element type `T` in both cases (`e : own&int`, `r : Seq(int)`), and a binder
> over owned elements is an alias that is lent (`&e`) or read through, never
> taken, and used only inside its loop. R6.2 and R6.3 below are the
> Deliverable 3 rule as first written.

**R6.2: The binder is the element when the element is `Copy`, and a borrow of it
when the element owns.** `X : T` if `T` is `Copy`. `X : borrow&T` if `T` is
`Own`. Over `Seq(int)` the binder is `int`. Over `Seq(own&int)` it is
`borrow&own&int`. In both cases the binder is `Copy`. The rule depends on the
solved `T`, so it is decided after the function's other constraints are solved.
*Tests:* R6.2, R6.5; handout `iter/borrowed`, `elem/readElem-loop-types`.

**R6.3: What the body may do with the binder.** A `Copy` element binder (`int`)
is an ordinary value: it may be computed with, stored, returned. A borrowed
binder may be passed on (a call argument, as `readElem(e)`) or read through
(`**e`), and nothing else. Storing it (`keep = e`), returning it, or placing it
in a literal is rejected: *a borrowed binder may not be stored; it may only be
passed on*. Taking `*e` by value takes the owned element itself and is rejected
as a move out of a borrow. These uses are deliberately left out (non-goals):
the binder names an element the sequence still owns, which is what TOP's
call-argument borrow is, held for a span of statements.
*Tests:* R6.3 (both directions); handout `elem/reject-store-binder`.

**R6.4: The borrow lasts for the whole loop, and the owner must stay alive for
it.** `&s` as the iterable is approved and recorded as a *loop borrow*, which
lives until the loop ends (a call-argument borrow lives until its call
returns). While it lives, `s` may not be moved: *s is moved while the loop
borrows it*. This is R2.6's rule (a borrowed owner must stay alive until the
borrow ends) with a loop body as the span instead of a call.
*Tests:* R6.4 (both); handout `iter/reject-loop-move`,
`borrow/provenance-loop`.

**R6.5: The sequence survives its loop.** Iterating moves nothing. The owner is
live after the loop and is destroyed where it would have been without it.
*Tests:* R6.5; handout `iter/borrowed` (`main : 1 destroy`).

**R6.6: A loop body may not change ownership** (as R5.2).
*Tests:* R6.6 (both).

**R6.7: A generic body that iterates with a by-value binder needs `Copy`
elements.** When `T` is still a variable the binder is `T` itself, which is
sound only for a `Copy` instance. Judged at each call, as R2.7.
*Tests:* R6.7 (both).

---

## 7. Lambdas: `(X1, ..., Xn) => E`

**R7.1: A lambda has the type of a function of its parameters returning its
body.** `([[X1]], ..., [[Xn]]) -> [[E]]`, inferred, never written. It has its own
entry in `--ptype` (`Lambdas`) and its own parameter scope (`Params for
lambda`), designated by its source text and position.
*Tests:* R7.1; handout `types/range-lambda`.

**R7.2: Every call through a lambda is checked by the application rule.**
Calling a one-parameter lambda with two arguments is a type mismatch. A lambda
passed to a higher-order function needs nothing new. `apply(f, v) { return
f(v); }` is generic in `f`'s type, `apply : ((a) -> b, a) -> b`, and the call
`apply(g, 41)` instantiates it at `(int) -> int`. That is why ordinary TOP code
accepts a lambda.
*Tests:* R7.1, R7.2; handout `types/reject-arity`.

**R7.3: A lambda does not capture.** Inside a lambda body the names in scope are
its own parameters, those of enclosing lambdas, and function names. A local of
the enclosing function is rejected by the symbol table: *t is not in scope
inside the lambda*. This is a name question decided before types exist.
*Tests:* R7.3; handout `types/reject-capture`.

**R7.4: A call through a function-typed variable resolves to every callable that
can flow there, lambdas included.** The call graph records the lambdas a call
may reach, and each lambda has an effect summary.
*Tests:* R7.4.

**R7.5: A lambda takes and returns `Copy` values only.** A lambda body is an
expression, with no statement at which an owned parameter could be destroyed or
a moved one accounted for. An owned parameter or result is rejected (*lambda
parameter 'q' is owned*, *lambda result is owned*). Owned values go through
named functions. A lambda is itself `Copy`, like any function value.
*Tests:* R7.5.

---

## 8. Sequences across calls

**R8.1: Passing an owned sequence by value moves it to the callee.** The callee's
formal is `Own` and is destroyed there unless returned or passed on. The caller's
variable is moved, recorded in the move trace as *ownership moved via function
argument*.
*Tests:* R8.1; handout `own/by-value`.

**R8.2: A generic callee cannot release owned elements.** A callee that frees a
`Seq(a)` formal (it neither returns it nor passes it on) can release the buffer
but not elements of a type it does not know. So every call must pass `Copy`
elements. With owned elements the call is rejected: *owned sequence passed by
value to formal 'q' of 'size' ... its elements would never be freed; pass a
borrow (&s) or return the sequence*. The same `size(s)` with `int` elements is
accepted. The call shape is identical; what differs is whether an element owns
anything. A generic caller that passes the formal on inherits the requirement.
*Tests:* R8.2 (direct and inherited); handout `own/reject-generic-drop`.

**R8.3: Lending instead keeps the caller the owner.** `size(&s)`: the formal is a
`Copy` borrow, the callee destroys nothing, and the caller destroys `s`.
*Tests:* R8.3; handout `own/repair-borrow`.

**R8.4: Returning it makes the caller the owner again.** `t = pass(s)`: `s` is
moved in, the result is a fresh owner `t`, the callee destroys nothing, and the
caller destroys `t` only.
*Tests:* R8.4; handout `own/repair-return`.

**R8.5: A moved sequence may not be used.** `t = s; ... s[0]` is rejected,
because `s` was moved to `t`: *variable 's' used after move*.
*Tests:* R8.5; handout `own/reject-use-after-move`.

**R8.6: A live sequence may not be overwritten.** `s = [1, 2]; s = [3, 4];`
would never free the first, and is rejected.
*Tests:* R8.6; handout `own/reject-overwrite`.

**R8.7: Ownership must agree at every join.** A sequence moved on one path
through an `if` and not the other is rejected rather than merged. Whether to
destroy it at the exit must be decided statically, and the two paths would
decide differently.
*Tests:* R8.7; handout `own/reject-one-path`.

R8.5 to R8.7 are TOP's move analysis rules, unchanged. They apply to sequences
because they are stated for every `Own` variable, and R1.4 makes every sequence
one.

---

## 9. Destruction

**R9.1: Each named owner still `Own`ed where its function returns gets exactly one
destroy there.** This is what `[destruction-summary]` counts: destroy statements
attached to names. It does not count allocations, unnamed temporaries, or
anything that happens at run time.
*Tests:* R9.1; handout `own/literal`, `own/owned-elements`.

**R9.2: An unnamed sequence is destroyed right after its one use.** A literal, a
slice, or a call result that is never bound, used as the operand of `#` or the
sequence of `[i]` or `[i:j]`, is destroyed immediately after that use. Nothing
can refer to it afterwards, because it has no name and that expression was its
only use. The destruction plan lists each one as a `temporary` site. In
`return #mk() + #(s[1:3]);` the result of `mk()` dies after `#mk()` and the
slice after `#(s[1:3])`, while `s` is the one named owner. Three sequences are
allocated and one destroy is counted.
*Tests:* R9.2; handout `own/unnamed`.

**R9.3: A moved owner gets no destroy; its new owner does.**
*Tests:* R9.3, R8.4.

**R9.4: Destroying a sequence destroys its elements by their type.** The
destroy of a `Seq(T)` releases each element as a `T` (each `own&int`, each inner
sequence) and then the buffer. So one destroy of a named owner accounts for
every allocation it holds: `[alloc 1, alloc 2]` is three allocations and one
destroy. A sequence of sequences is one named owner. Code generation (D4)
executes this plan, and R8.2 is what keeps it possible: a body that does not
know `T` cannot release a `T`.
*Tests:* R9.4, R9.1.

---

## 10. TOP is unchanged

**R10.1: Owned sequences are not compared.** `==` and `!=` on `Own` operands are
rejected by TOP's comparison rule, and sequences are `Own`.
*Tests:* R10.1.

**R10.2: TOP programs type and own exactly as before.**
*Tests:* R10.2, plus the full existing suite.

---

## Invariant map

Each invariant, the check that enforces it, and whether this deliverable
changed that pass.

| # | Invariant | Enforced by | Changed? |
|---|---|---|---|
| I1 | Operands have the types their operators require (homogeneous literal, int index, int bounds, borrowed iterable, call arity) | Unifier (`TypeInference`), from `TypeConstraintVisitor` rules | Rules added; solver **unchanged** |
| I2 | Every empty literal's element type is determined | `TypeInference::checkEmptyLiteralsDetermined` | New |
| I3 | A lambda names only its parameters and functions | `LocalNameCollector` (symbol table) | Changed |
| I4 | Every sequence is `Own` | `OwnershipClassifier` | One case added |
| I5 | No slice of owned elements | `OwnershipTypeRules::checkSeqSlices` (type read-off) | New |
| I6 | Lambdas take and return `Copy` only | `OwnershipTypeRules::checkLambdas` (type read-off) | New |
| I7 | No borrow inside a sequence | `OwnershipTypeRules::checkBorrowComponents` | Extended |
| I8 | An owned element is lent, never taken by value | `BorrowChecker::checkPositions` (position) | Extended |
| I9 | A borrowed binder is only passed on or read through | `BorrowChecker::checkPositions` (position) | Extended |
| I10 | A generic body's element demands are met at every call | `FunctionEffectSummaries::resolveRequirements` | Extended |
| I11 | No use, or second move, after a move | `MoveAnalysis` (`checkUse`, `consumeVar`) | **Unchanged** rule |
| I12 | No assignment over a live owner | `MoveAnalysis::analyzeAssign` | **Unchanged** rule |
| I13 | Ownership agrees at every join | `MoveAnalysis::joinStates` | **Unchanged** |
| I14 | A loop body leaves ownership unchanged | `MoveAnalysis::assertLoopInvariant` | Reused for `for` |
| I15 | A borrowed owner stays alive until its borrow ends (call or loop) | `MoveAnalysis` (`heldBorrows`, `loopBorrows`) | Extended |
| I16 | `==` compares `Copy` values only | `OwnershipTypeRules::checkComparisons` | **Unchanged** |
| I17 | Every owner is destroyed exactly once: at exit if still owned, or at its one use if unnamed | `MoveAnalysis` destruction plan, applied by `DestructionPass` | Plan extended; `DestructionPass` **unchanged** |
| I18 | A call through a variable resolves to every function and lambda that can reach it | `CallGraph` (`CFAnalyzer`, `LambdaFlow`) | `LambdaFlow` new |

**Passes this deliverable did not have to change, and why that is possible.**

- **The unifier** (I1) needed no new code. `Seq` is an ordinary type
  constructor (functor `Seq`, one argument), so unification, closure, copying
  and fresh instantiation handle it generically. Four of the six type
  rejections in the handout are therefore reported by machinery this
  deliverable inherits.
- **The move analysis's use-after-move, assign-over-live, and join rules**
  (I11 to I13) needed no change to reject `t = s; ... s[0]`, `s = [..]; s =
  [..]`, and a one-sided move. Those rules are stated for every `Own` variable,
  never for a particular type. Once the classifier says a sequence is `Own`
  (I4), they apply to it as they apply to an owning pointer or a sum.
- **`checkComparisons`** (I16) rejects `s == t` for the same reason.
- **`DestructionPass`** (I17) inserts a destroy for every name in the plan's
  exit list. It never looks at what kind of value it is destroying.
