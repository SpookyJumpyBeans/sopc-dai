# SOP Deliverable 4: Run-time Requirements

Scope: what each SOP construct **does when the program runs**: the value it
produces, the order it evaluates its parts in, the inputs on which it fails and
what the program does then, and what it allocates and who releases it. Types,
ownership and the destruction plan are Deliverable 3 (`REQUIREMENTS3.md`); this
document states how the generated code carries them out. The design behind it,
including the sequence layout, is in `SOLUTION-D4.md`.

Every requirement traces to at least one test:

| Kind | Where | Run by |
|---|---|---|
| System (self-checking) | `test/system/selftests/sop-*.top` | `bin/runtests.sh` (`run.py`), each under `--san` with leak detection, with and without `-do` |
| Accepted boundary runs | `test/system/iotests/{seqindex,seqslice,rangestep}*` | `run.py` |
| Run-time errors | `test/system/rterrors/*.top` with `<program>.<case>.{args,expected}` | `run.py` (category `rterrors`) |
| Memory | `test/system/memtests/*.top`, one per matrix row | `bin/run-sop-memory-tests.sh` (also run by `bin/runtests.sh`) |
| IR unit | `test/unit/codegen/SOPCodegenTest.cpp`, cases named `SOP D4 IR: R...` | `ctest` |
| Handout replay | `test/system/sop_d4_handout.py` | by hand: `python3 test/system/sop_d4_handout.py` |

In the tables below a selftest `sop-x` means `test/system/selftests/sop-x.top`,
`rt:p.c` the run-time error case `c` of `rterrors/p.top`, `mem:x` the memory
test `memtests/x.top`, and `IR: R…` the IR unit test of that name.

---

## 0. Global

**R0.1: Every value is one 64-bit word.** As in TOP, an int, a function value,
an owning pointer, a borrow, a sum value and a sequence are each an `i64`; a
pointer is converted with `inttoptr` where it is used. A sequence value is the
address of its block (`SOLUTION-D4.md`, "Representation").

**R0.2: A failed run-time check stops the program at the failing operation.**
The operation's result is never produced. The program prints one line on
standard output beginning `[error] Error: `, prints nothing after it, and
exits with status 255 (the runtime calls `exit(-1)`, as TOP's division check
does). Output printed before the failing operation has already been printed.
The three checks are an index (R3.3), slice bounds (R4.4), and a range step
(R5.2).
*Tests:* every `rterrors` case (each asserts status 255, the exact stdout, and
that the last line is the report); `IR: R3.3` (the failing branch is a call
to a `noreturn` function followed by `unreachable`).

**R0.3: TOP is unchanged.** A program that uses no SOP construct compiles to
the same IR as before this deliverable: no SOP runtime function is declared,
the function table holds only named functions, and calls through a function
value are the single table call. Every existing system and unit test passes.
*Tests:* `IR: R0.3`; the existing golden IR `iotests/fib.top.ll` and
`main.top.ll`; the full existing suite (see `SOLUTION-D4.md`, "TOP did not
regress").

**R0.4: Every accepted program compiles, verifies and links.** The generated
module passes LLVM's verifier, and every block ends in exactly one terminator.
*Tests:* every IR unit test verifies its module; every system test links.

**Non-goals.**
- The text of a run-time error message. Ours names the operation, the values
  and the line (`index 3 is out of bounds for a sequence of length 3 on line
  7`), but only R0.2's shape is required.
- Releasing memory when the program stops on a run-time error or `error`: the
  process exits and the operating system reclaims it.
- Checking that `main`'s command-line arguments fit in 64 bits (`strtoll`
  saturates, as in TOP).
- Running out of memory: `calloc` failing is not checked, as in TOP.

---

## 1. Sequence literals: `[E1, ..., En]`

**R1.1: The value is a new sequence of `n` elements, `E1` first.** Its length
is `n`. `[]` is the empty sequence, of length 0. *Tests:* `sop-seq-basic`,
`IR: R1.3`.

**R1.2: The elements are evaluated left to right, each exactly once, before the
sequence is allocated.** *Tests:* `sop-eval-order`, `sop-seq-basic` (`tick`),
`IR: R1.2`; handout `eval-order`.

**R1.3: A literal allocates one block of `n + 1` words.** Word 0 holds `n`,
word `i + 1` holds element `i`. An empty literal is a block of one word holding
0. *Tests:* `IR: R1.3` (both).

**R1.4: The elements are moved in, not copied.** An owned element (an
`own&int`, a sequence, a sum value) now belongs to the sequence, which releases
it (R8.6). Nothing is freed when a literal is built. *Tests:* `mem:owned_elements`,
`sop-seq-sums`.

## 2. Length: `#S`

**R2.1: `#S` is the number of elements of `S`.** It is word 0 of `S`'s block,
read with one load. It never fails. *Tests:* `sop-seq-basic`, `IR: R2.1`.

**R2.2: Each sequence keeps its own length.** The rows of a nested sequence may
have different lengths; each is in that row's own block, so `#*r` of a row
reads the row. *Tests:* `sop-seq-nested`, `rt:index_row.short-row`.

**R2.3: `S` is evaluated once.** An unnamed `S` is released after the read
(R8.7). *Tests:* `IR: R8.7`, `mem:unnamed`.

## 3. Indexing: `S[I]`

**R3.1: `S[I]` is element `I` of `S`, counting from 0.** *Tests:*
`sop-seq-basic`, `sop-seq-nested`, `iotests/seqindex-{0,2}`.

**R3.2: `S` is evaluated first, then `I`, each once; then `I` is checked.**
*Tests:* `sop-eval-order`; handout `eval-order`.

**R3.3: `S[I]` fails exactly when `I < 0` or `I >= #S`.** The program stops as
R0.2 says. For an empty `S` every index fails. The check is one unsigned
comparison `I <u #S`, which also rejects every negative `I`. *Tests:*
`rt:index.just-past-end` (3 of 3), `rt:index.negative` (-1),
`rt:index.largest`, `rt:index_empty.zero`, `rt:index_row.short-row`,
`rt:index_unnamed.past-end`; accepted edges `iotests/seqindex-0`,
`seqindex-2`; `IR: R3.3`.

**R3.4: `&S[I]` is the address of element `I`, checked as R3.3.** A write
through it (`*p = v` in the callee) changes `S`. A failed check stops the
program before the call is made. *Tests:* `sop-seq-basic`,
`rt:index_borrow.past-end`, `IR: R3.4`; handout `seq-slice-copy`.

**R3.5: Indexing allocates and frees nothing**, except that an unnamed `S` is
released (R8.7).

## 4. Slices: `S[L:U]`

**R4.1: `S[L:U]` is a new sequence of the elements `L` to `U - 1` of `S`.** Its
length is `U - L`. *Tests:* `sop-seq-slice`; handout `seq-slice`.

**R4.2: An omitted `L` is 0; an omitted `U` is `#S`.** `S[:]` copies all of
`S`. *Tests:* `sop-seq-slice`, `rt:slice_open.*`, `IR: R4.2`.

**R4.3: `S`, then `L`, then `U` are evaluated, each once; then the bounds are
checked.** *Tests:* `sop-eval-order`; handout `eval-order`.

**R4.4: `S[L:U]` fails exactly when it is not the case that
`0 <= L <= U <= #S`.** The program stops as R0.2 says. So `S[k:k]` is
accepted for every `0 <= k <= #S`, including `k = #S`, and is empty. *Tests:*
`rt:slice.reversed` (2:1), `rt:slice.past-end` (0:4 of 3),
`rt:slice.negative` (-1:2), `rt:slice.empty-past-end` (4:4 of 3),
`rt:slice_open.lower-past-end`, `rt:slice_open.upper-negative`; accepted
edges `iotests/seqslice-{0,3}`; `IR: R4.4`.

**R4.5: A slice shares no storage with `S`.** Changing either afterwards does
not change the other. It costs one allocation of `U - L + 1` words and a copy
of `U - L` words: time and memory linear in `U - L`, independent of `#S`.
*Tests:* `sop-seq-slice`, `IR: R4.4`; handout `seq-slice-copy`.

**R4.6: The copy is shallow.** Elements are copied as words; that is sound
because a slice's elements are `Copy` (REQUIREMENTS3 R4.3).

**R4.7: The slice is a new owner**, released as any other (R8.8). An unnamed
`S` is released right after the copy (R8.7). *Tests:* `mem:sliced`,
`mem:unnamed`.

## 5. Range loops: `for (X : L .. U by S) B`

**R5.1: `L`, `U` and `S` are each evaluated exactly once, in that order,
before the first iteration.** `S` is 1 when `by` is omitted. Changing a
variable the bounds were computed from does not change the loop. *Tests:*
`sop-range-loop` (`count`, and `n` grown in the body), `sop-eval-order`;
handout `range-mutate`, `eval-order`.

**R5.2: A step of 0 is a run-time error**, raised after the three parts are
evaluated and before the first iteration, even when the range is empty. The
program stops as R0.2 says. *Tests:* `rt:step.zero`, `rt:step_empty.zero`,
`IR: R5`; a loop without `by` has no check (`IR: R5.2`).

**R5.3: The loop runs again while the hidden counter is before the end.** The
counter starts at `L`. With `S > 0` the loop continues while counter `< U`;
with `S < 0`, while counter `> U`. So a range whose end is on the wrong side
of its start for the step's direction (`5 .. 0`, `0 .. 4 by -1`) runs no
iteration, and so does `L == U`. *Tests:* `sop-range-loop` (both directions,
empty, mismatch), `iotests/rangestep-{1,2,-1}`, `IR: R5`; handout `range`.

**R5.4: At the start of each iteration `X` is given the counter.** Assigning
`X` in the body does not change the counter or the number of iterations.
*Tests:* `sop-range-loop`, `IR: R5`; handout `range-mutate`.

**R5.5: The counter advances by `S` unless that passes the largest or smallest
integer, which ends the loop.** No counter value wraps around. *Tests:*
`sop-range-loop` (both ends), `IR: R5`; handout `range-max`.

**R5.6: After the loop `X` holds the last value it was given:** the last
counter value, or whatever the body last assigned it; if no iteration ran, its
value from before the loop. *Tests:* `sop-range-loop`; handout `range`,
`range-binder-after`.

**R5.7: A range loop allocates nothing.**

## 6. Borrowed loops: `for (X : E) B`

**R6.1: `E` is evaluated once, to a borrowed sequence; the sequence and its
length are read once, before the first iteration.** `E` is `&s`, a formal
holding a borrow, or a lent element `&t[i]`. *Tests:* `sop-borrowed-loop`,
`IR: R6`.

**R6.2: The binder has the element type `T`, whatever `T` is, and holds the
element's value.** Over `Seq(int)` it is `int`; over `Seq(Seq(int))` it is
`Seq(int)`; over `Seq(own&int)` it is `own&int`. *Revision of REQUIREMENTS3
R6.2*, which gave a binder over owned elements the type `borrow&T`; this
deliverable's handout settles it as `T` (`r : Seq(int)`, `e : own&int`, read
as `rd(&e)` with `rd(p) { return **p; }`). *Tests:* SOPSemanticsTest `SOP D3:
R6.2 ...` (both), `sop-borrowed-loop`; handout `borrow-iter`, `borrow-iter-own`.

**R6.3: Iterations visit the elements in index order, 0 first.** An empty
sequence runs no iteration. After the loop the binder holds the last element,
or its value from before if no iteration ran. *Tests:* `sop-borrowed-loop`.

**R6.4: The binder never owns.** When `T` owns, the binder is an alias of an
element the sequence still owns: the sequence releases it, once (R8.6), and
nothing releases the binder when the loop ends. The loop allocates and frees
nothing. *Tests:* `IR: R6`, `IR: R6.4`, `mem:nested`, `mem:owned_elements`.

**R6.5: What a program may do with a binder over owned elements** (checked
before code is generated, so no run-time check is needed). In the loop body it
may be lent (`&e`), read through (`*e`, `**…`), or inspected (`#r`, `r[i]`,
`r[i:j]`, `&r[i]`); it may not be taken or passed by value, stored, or
assigned (*'e' is a loop binder over owned elements ...*). Outside every loop
that binds it the name may not be used at all, since its owner may have been
released since (*... may be used only inside that loop's body*). *Tests:*
SOPSemanticsTest `SOP D3: R6.3 ...` (both).

## 7. Lambdas: `(X1, ..., Xn) => E`

**R7.1: A lambda is a function value like a named function.** Each lambda is
compiled once, to an internal function `lambda.<line>.<column>`, and given a
slot in the function table after the named functions. Its value is that slot's
index, so `apply`, a variable, a sequence element, or a direct call
`((a, b) => a - b)(9, 4)` calls it the way they call a named function.
*Tests:* `sop-lambda`, `IR: R7.1`; handout `lambda`, `fold`.

**R7.2: A call to a lambda evaluates the function value, then the arguments
left to right, then the body**, exactly as a TOP call.

**R7.3: A lambda that names a parameter of an enclosing lambda captures that
parameter's value when the lambda is evaluated.** (REQUIREMENTS3 R7.3 puts
enclosing lambdas' parameters in scope.) Its value is then a closure record,
`[table index | captured values]`, and its function takes the record as an
extra first argument. *Tests:* `sop-lambda` (curried, three levels, immediate,
through `apply`, in a sequence), `IR: R7.3`.

**R7.4: Closure records are released by the runtime, all at program exit.** A
function value is `Copy`, so no owner exists to release one earlier. *Tests:*
`mem:closures`.

**R7.5: A call through a function value tests for a closure only if the
program has a capturing lambda.** A value below the table size is an index; any
other is a record's address. Programs without one keep TOP's call (R0.3).
*Tests:* `IR: R7.1`, `IR: R7.3`, `IR: R0.3`.

## 8. Releasing sequences

**R8.1: Every sequence is released exactly once.** Released means its elements
are released by their type (R8.6), then its block is freed. A program that
ends normally has released every sequence and every closure record: it runs
clean under AddressSanitizer with leak detection.
*Tests:* every memory test; every selftest (run under `--san`).

**R8.2: A named owner still owned when its function returns is released
there, after the return value is computed.** `return s[0] + #s` reads `s`,
then releases it; the other order is a heap-use-after-free that the sanitizer
reports. *Tests:* `IR: R8.2`, `mem:return_order`; handout `mem-return-order`.

**R8.3: A moved sequence is released by its new owner**, never by the old one.
*Tests:* `mem:moved`.

**R8.4: A returned sequence is released by the caller that receives it**, not
by the function that built it. *Tests:* `mem:returned`, `IR: R8.4`.

**R8.5: A sequence passed by value is released by the callee**, at its exit,
unless it returns or passes it on. *Tests:* `mem:passed`.

**R8.6: Releasing a sequence releases its owned elements first, by their
type**: each `own&T` is freed, each inner sequence or sum value is released by
its own release; a sequence of `Copy` elements frees only its block.
*Tests:* `mem:nested`, `mem:owned_elements`, `sop-seq-sums`, `IR: R8.6` (both).

**R8.7: A sequence that is never named is released at its one use.** A
literal, slice or call result used as the operand of `#`, or as the sequence of
`S[I]` or `S[L:U]`, is released right after that read when what was read is a
value of its own (a length, a `Copy` element, a copy). When what was read is
still part of it (an owned element such as a row, or an element's address
under `&`), it is released when the enclosing statement is complete: after the
call that borrows the element returns, after the row's length is read.
In a `while` condition that is once per evaluation.
*Tests:* `mem:unnamed`, `mem:unnamed_owned`, `sop-temporaries`, `IR: R8.7`
(both).

**R8.8: A slice is its own owner**, released as R8.2 to R8.5 say, whatever
happens to the sequence it was copied from. *Tests:* `mem:sliced`.

**R8.9: A sequence in a sum value is released with it**: by the case arm that
binds it, by a match that discards it with `_`, or by the sum's release.
*Tests:* `mem:sum_payload`, `sop-seq-sums`.

**R8.10: A loop binder is never released** (R6.4).

## 9. Fixes to the semantic analyses that running programs exposed

**R9.1: R6.2 and R6.5 above** (the binder's type, and what may be done with an
owned-element binder).

**R9.2: Comparing elements of a generic borrowed sequence is accepted.**
`(*p)[i] == (*q)[i]` in a generic body is an element taken by value, so
REQUIREMENTS3 R2.7 already holds every caller to `Copy` elements; the
comparison rule no longer rejects it as undecidable. The handout's `sEq` runs.
*Tests:* `sop-seq-equal`, `sop-seq-equal-nested`; handout `seq-equal`.

**R9.3: Analysis time is linear in the number of sequential `if`s.** The
effect summaries kept two copies of every compared operand at each join, so a
function with `n` sequential `if`s took time and memory `2^n` (one with 25
exhausted memory). *Tests:* every selftest (`sop-range-loop` has 25).

---

## Order of evaluation, in one place

| Construct | Parts, in order | Times each | Check |
|---|---|---|---|
| `[E1, ..., En]` | `E1`, ..., `En`, then allocation | once | none |
| `#S` | `S` | once | none |
| `S[I]` | `S`, `I` | once | `0 <= I < #S`, after both |
| `S[L:U]` | `S`, `L`, `U` | once | `0 <= L <= U <= #S`, after all three |
| `for (X : L .. U by S)` | `L`, `U`, `S` | once, before the first iteration | `S != 0`, after all three |
| `for (X : E)` | `E`, then the sequence and its length | once | none |
| `f(A1, ..., An)` | `f`, `A1`, ..., `An` | once | none |

---

## Memory-safety matrix

Each way a sequence can end its life, the test that exercises it, and where the
generated code releases it. Every test runs under AddressSanitizer with leak
detection in `bin/run-sop-memory-tests.sh`, which first checks that switching
a release off (`TOPC_UNSAFE_DISABLE=destroy-at-exit` or
`free-unbound-sequence`) makes LeakSanitizer report, so that a clean run means
something.

| Life ends by | Test | Released where (generated code) | Req. |
|---|---|---|---|
| Returned | `mem:returned` | not in the function that returns it; in the caller, by the destroy at the caller's exit (`call @_top_destroy_seq` before `ret`) | R8.4 |
| Moved (`t = s`) | `mem:moved` | once, by the destroy of the new owner `t` at its function's exit; `s` gets none | R8.3 |
| Passed by value | `mem:passed` | in the callee, by the destroy of its formal at the callee's exit | R8.5 |
| Nested (rows owned by a sequence) | `mem:nested` | inside the outer sequence's destroy function, `@"_top_destroy_seq.Seq(int)"`: each row, then the outer block | R8.6 |
| Copied by a slice | `mem:sliced` | the slice is a separate block with its own destroy at its owner's exit; the source is released where it would be anyway | R8.8 |
| Never named | `mem:unnamed` | right after the read that uses it: after the load of `#`, the element load, or the slice's copy | R8.7 |
| Never named, element still in use | `mem:unnamed_owned` | at the end of the enclosing statement, after the call or read that uses the element | R8.7 |
| Owning its elements | `mem:owned_elements` | the owner's destroy calls `@"_top_destroy_seq.own&int"`, which frees each box, then the block | R8.6 |
| In a sum payload | `mem:sum_payload` | at the end of the arm that binds it, where `_` discards it, or in the sum's destroy function | R8.9 |
| Read by the return value | `mem:return_order` | after the return value is computed, immediately before `ret` | R8.2 |
| (Closure records) | `mem:closures` | by the runtime, at exit | R7.4 |
