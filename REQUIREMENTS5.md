# Deliverable 5 Requirements: Language-Informed Optimization of Sequence Accesses

This deliverable adds two transformations that use facts topc's analyses
already establish, which LLVM cannot recover from the generated IR. **T1**
removes the bounds check from range-loop accesses the loop proves in bounds.
**T2** makes a read-only slice a view of its source instead of a copy. The
language does not change. The approved proposal is `PROPOSAL-D5.pdf`. The user
documentation is `docs/sop-optimization.md`. The design, evaluation and
failure analysis are in `WRITEUP-D5.pdf`.

**Claim.** A check is removed only when the loop's bounds prove the index in
bounds and the indexed sequence cannot be replaced in the loop. A copy is
elided only when the slice is only read and its source outlives it. So
programs built with `--opt=none`, `std` and `sop` produce the same output,
run-time errors, exit status, and exactly-once releases.

## Where the tests are

| Kind | Location | Run by |
|---|---|---|
| Unit (facts and IR) | `test/unit/codegen/SOPOptTest.cpp`, cases `SOP D5: R...` | `ctest` |
| Opt tests | `test/system/opttests/<name>.top` with `.popt` (expected remarks), `.expected` (output), `.status`, `.args` | `run.py`, entries `opttest.<name>.{popt,none,std,sop}` |
| Controls | `OPT_CONTROLS` in `test/system/run.py` | `run.py`, entries `optcontrol.<name>.<rule>` |
| Unchanged IR | every selftest with no candidate | `run.py`, entries `optsame.<name>` |
| Whole suites at `sop` | every selftest, iotest and run-time error test | `run.py`, entries `*.sop` |
| Memory | every `test/system/memtests` program, at default and `--opt=sop`; `views.top` is new | `bin/run-sop-memory-tests.sh` |
| Benchmarks | `bench/*.top` | `bin/run-sop-bench.sh`; results in `bench/RESULTS.md` |

All of these run under `bin/runtests.sh`, except the benchmarks.

A *place* is a local `x` (a declared variable or a formal that owns its
value), or `*p` for a formal `p` whose type is a borrow. The *root* of a place
is `x` or `p`. The owner of a place is *only read* in a region when, in that
region:

- `x` appears only as `x[k]`, `#x`, `x[a:b]` or `&x` (no callee can free or
  replace what it borrows);
- `p` appears only as `*p`, or as an argument passed on to a call.

## 0. Levels and inspection

**R0.1: `--opt=none|std|sop` selects the optimization level.** `none` is the
same as `--do`. `std` runs LLVM's `-O2` pipeline (`Optimizer::optimizeStandard`).
`sop` applies T1 and T2 during code generation, then runs `-O2`. Without
`--opt`, topc behaves exactly as in Deliverable 4. Any other level is an error.
*Tests:* every `opttest.*.{none,std,sop}`; `SOP D5: R3.1 without --opt=sop the
D4 code is generated`.

**R0.2: `--popt` prints one line per candidate, in source order:**
`line:column: T1|T2 applied|withheld: ...`. An applied line names the fact
used; a withheld line names the first condition that failed and where.
Candidates are each access `P[i]` indexed by a range loop's binder (T1), and
each assignment of a slice to a variable (T2). *Tests:* every
`opttest.*.popt`; `R0.2 remarks are in source order, one per candidate`.

**R0.3: every instruction a transformation produces carries `!sop.opt`
metadata naming the transformation and the fact.** *Tests:* `R1.1 a canonical
loop over a local drops the check`, `R2.5 a view allocates nothing and copies
nothing`, `R2.7 T1 applies to a loop over a view of a borrowed source`.

**R0.4: the three levels agree.** Each opttest prints the same output, exits
with the same status, and draws no sanitizer report at `none`, `std` and
`sop`. *Tests:* `opttest.*.{none,std,sop}` (24 programs, 7 of them stopping
with a run-time error).

## 1. T1: bounds-check elimination

**R1.1: the loop shape.** The loop is `for (i : L .. U [by S])` with `L` an
integer literal `>= 0`, `S` absent or an integer literal `> 0`, and `U` of the
form `#P` for a place `P`. Otherwise every access keeps its check. The remark
names the failing bound. *Tests:* `R1.1 a canonical loop over a local drops the
check`, `R1.1 a literal lower bound >= 0 and a positive step qualify`, `R1.1
the loop shape withholds T1 (step, lower, upper)`; opttests `t1_local`,
`t1_step`, `n1_bound`, `n1_shape`.

**R1.2: borrowed places.** `*p` for a borrowed formal `p` is a place, because
D3 rejects overwriting an owned value through a borrow. *Tests:* `R1.2 a
borrowed *p is a place, and passing p on is a read`; opttests `t1_borrowed`,
`t1_nested`.

**R1.3: the binder is only read in the body.** It is never assigned, never
lent (`&i`), and never the binder of an inner loop. *Tests:* `R1.3 a binder
that is assigned, lent or rebound withholds T1`; opttests `n1_assigned`,
`n1_lent` (both must stop with an index error); control
`optcontrol.n1_assigned.opt-binder-reads`.

**R1.4: the owner of `P` is only read in the body.** *Tests:* `R1.4 an owner
moved in the body withholds T1`, `R1.4 lending the owner (&s) is a read and
keeps T1`; opttest `n1_rebound` (must stop with an index error); control
`optcontrol.n1_rebound.opt-owner-reads`.

**R1.5: the access indexes the bound's place.** `s[i]` in a loop bounded by
`#u` keeps its check. *Tests:* `R1.5 an access to another sequence than the
bound's is checked`; opttest `n1_other_seq` (must stop with an index error);
control `optcontrol.n1_other_seq.opt-bound-place`.

**R1.6: an access inside a lambda is withheld.** A lambda's parameters could
shadow the binder. Shown by construction in `SequenceOptFacts::rangeLoop`. SOP
lambdas cannot name a loop's locals, so no accepted program reaches it.

**R1.7: only the proven access changes.** Other accesses in the loop (`s[k]`,
`s[i - 1]`), slices, the step check, and the loop's control flow are generated
as before. *Tests:* `R1.7 only the proven access loses its check`; opttests
`t1_two_loops`, `t1_nested` (the row's own index keeps its check).

## 2. T2: read-only slice views

**R2.1: the pattern.** `t = P[L:U]`, with `L` or `U` possibly omitted, where
`t` is a variable declared with `var` and `P` is a place. A slice of an
unnamed sequence, or into a parameter, stays a copy. *Tests:* `R2.1 a slice of
an unnamed sequence is not a view`; opttests `t2_local`, `t2_borrowed`,
`t2_open`.

**R2.2: one decision per variable.** `t` is assigned exactly once in its
function, and that assignment is a top-level statement of the function, so it
runs before every use on every path. A slice on one path only is rejected by
D3 before T2 runs. Slices on two paths are two assignments and stay copies.
`t` is therefore a view on every path or a copy on every path, never a mix
(the question from the proposal feedback). *Tests:* `R2.2 a slice on both
paths is two assignments: copies`, `R2.2 a slice on one path only is rejected
before T2 runs`, `R2.2 one top-level slice is a view on every path`; opttests
`n2_paths`, `t2_paths`.

**R2.3: `t` is only read.** Every later use of `t` is `#t`, `t[k]` (not under
`&`), or the subject of `for (e : &t)`. All uses come after the slice, and
none is inside a lambda. Passing `t` on, returning it, lending it (`&t`), or
slicing it keeps the copy. *Tests:* `R2.3 a view passed on or returned stays a
copy`, `R2.3 the source of another slice is a copy, the slice a view`;
opttests `n2_passed` (control `optcontrol.n2_passed.opt-view-uses`),
`n2_returned`, `n2_lent`, `n2_reslice`.

**R2.4: the source outlives the view.** The owner of `P` is only read from the
slice's own bounds to the end of the function. A borrowed `*p` belongs to the
caller and outlives the call. *Tests:* `R2.4 a source moved while the view is
live keeps the copy`; opttest `n2_moved` (control
`optcontrol.n2_moved.opt-owner-reads`, which must draw a sanitizer report).

**R2.5: what a view is.** `P`, `L` and `U` are evaluated and checked exactly
as for a copying slice (REQUIREMENTS4 R4.3, R4.4), so a bad slice fails with
the same message. Then `t` is the address of `P`'s element `L` and the length
`U - L`. No block is allocated and nothing is copied. `#t` reads the length,
`t[k]` is checked against `#t` (unless R1 proves it), and `for (e : &t)` visits
the span. *Tests:* `R2.5 a view allocates nothing and copies nothing`, `R2.5 a
view keeps the slice check and its own index check`; opttests `t2_bad_slice`,
`t2_view_index` (both must stop with the D4 error), `t2_empty`.

**R2.6: a view owns nothing.** No destroy is emitted for `t`, and the
source's owner releases its block exactly once. *Tests:* `R2.6 a view is never
released; its source once`; memtest `views` at `--opt=sop`.

**R2.7: composition.** T1 applies to range loops over a view (`for (i : 0 ..
#t) ... t[i]`), and a slice of a copy can be a view of that copy. *Tests:*
`R2.7 T1 applies to a loop over a view of a borrowed source`; opttests
`t2_borrowed`, `top_mixed`, `n2_reslice`.

## 3. What must not change

**R3.1: a program with no candidate gets the same code.** Its `--popt` is
empty, and its IR is byte-identical at `--opt=std` and `--opt=sop`. Every TOP
program is such a program. *Tests:* `optsame.*` (every selftest with no
candidate), `R3.1 a TOP program has no candidates and the same IR`.

**R3.2: no regression.** Every selftest, iotest and run-time error test passes
at the default level and again at `--opt=sop`. All D4 memory tests stay clean
at both. *Tests:* `run.py` (`*.sop` entries), `bin/run-sop-memory-tests.sh`.

**R3.3: the language is unchanged.** The same programs are accepted and
rejected with the same messages: the transformations run only after semantic
analysis succeeds, and never change it. *Tests:* the whole suite.

**R3.4: an existing TOP feature next to the transformations.** Sum types,
`case`, and owning pointers in a program whose slices and loops are
transformed behave as before. *Tests:* opttest `top_mixed`.

## 4. Evidence that the tests can fail

**R4.1: every legality condition matters.** Switching each one off
(`TOPC_UNSAFE_DISABLE=opt-bound-place`, `opt-binder-reads`, `opt-owner-reads`,
`opt-view-uses`) makes at least one opttest fail at `--opt=sop`. It either
reads out of bounds instead of stopping, or draws a sanitizer report.
*Tests:* `optcontrol.*` (5 controls).

**R4.2: benchmarks.** `bin/run-sop-bench.sh` reports, at each level, the
median and minimum wall-clock time over 11 runs, the allocations and bytes
copied during the run, and the checks and instructions left in the optimized
IR. *Results:* `bench/RESULTS.md`.

## Out of scope

- Any change to the language, its type system, or its ownership rules.
- Loops with a negative or computed step, or a non-literal lower bound.
- Hoisting or merging checks outside the canonical loop.
- Lending a view to a function (`&t`): the callee expects a whole sequence
  block, and a view would need a second representation of borrowed
  sequences.
- Views of slices of owned elements (D3 rejects those slices), escape
  analysis, stack allocation, and direct-call conversion. Named calls already
  become direct calls under LLVM, because the function table is constant.

## Coverage matrix

Rows are the rules. Columns are the kinds of evidence. ✓ marks a test that
exercises the rule. ✗ marks a test of the rule's negative (the transformation
must be withheld, or the program must fail as before).

| Rule | unit | opttest applied | opttest near miss | run-time error kept | sanitizer | control |
|---|---|---|---|---|---|---|
| R0.1 levels | ✓ | ✓ all | ✓ all | | ✓ | |
| R0.2 remarks | ✓ | ✓ all `.popt` | ✓ all `.popt` | | | |
| R0.3 metadata | ✓ | | | | | |
| R1.1 loop shape | ✓ ✗ | `t1_local`, `t1_step` | `n1_bound`, `n1_shape` | | ✓ | |
| R1.2 borrowed place | ✓ | `t1_borrowed`, `t1_nested` | | | ✓ | |
| R1.3 binder read-only | ✗ | | `n1_assigned`, `n1_lent` | ✓ ✓ | ✓ | `opt-binder-reads` |
| R1.4 owner read-only | ✓ ✗ | `t1_local` | `n1_rebound` | ✓ | ✓ | `opt-owner-reads` |
| R1.5 same place | ✗ | | `n1_other_seq` | ✓ | ✓ | `opt-bound-place` |
| R1.7 only that access | ✓ | `t1_two_loops`, `t1_nested` | | | | |
| R2.1 pattern | ✓ ✗ | `t2_local`, `t2_open` | | | ✓ | |
| R2.2 one decision | ✓ ✗ ✗ | `t2_paths` | `n2_paths` | | ✓ | |
| R2.3 read-only view | ✓ ✗ | `t2_borrowed` | `n2_passed`, `n2_returned`, `n2_lent`, `n2_reslice` | | ✓ | `opt-view-uses` |
| R2.4 source outlives | ✗ | `t2_local` | `n2_moved` | | ✓ | `opt-owner-reads` |
| R2.5 slice check kept | ✓ ✓ | `t2_empty` | | `t2_bad_slice`, `t2_view_index` | ✓ | |
| R2.6 no release | ✓ | memtest `views` | | | ✓ leak + double free | |
| R2.7 composition | ✓ | `t2_borrowed`, `top_mixed`, `n2_reslice` | | | ✓ | |
| R3.1 same IR | ✓ | | | | | `optsame.*` |
| R3.2 no regression | | all suites at `sop` | | all rterrors at `sop` | ✓ | |
| R3.4 TOP feature | | `top_mixed` | | | ✓ | |
