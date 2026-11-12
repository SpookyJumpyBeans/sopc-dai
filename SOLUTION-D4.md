# Deliverable 4: Design Note

How SOP programs run: the representation of a sequence, how the run-time
checks and the loops work, how sequences and closures are released, and how
TOP was kept unchanged. The requirements, with the tests for each and the
memory-safety matrix, are in `REQUIREMENTS4.md`.

The code generation is in `src/codegen/CodeGenSOP.cpp`, with small hooks in
`CodeGenVisitor.cpp` (dispatch, the function table, calls, releasing a
sequence by type, and where unnamed sequences are released). The runtime
library gained three error reporters and a closure registry.

---

## Representation

Every value is one `i64`, as in TOP. A sequence is the address of one heap
block of `i64` words: word 0 is the length, words 1 to n the elements.

```
s = [10, 20, 30]

  s : i64 ──► ┌────┬────┬────┬────┐
              │ 3  │ 10 │ 20 │ 30 │      calloc(4, 8)
              └────┴────┴────┴────┘
               w0   w1   w2   w3
```

- **Length:** `#s` is one load of word 0: `inttoptr s`, then `load i64`.
- **Element `i`:** `getelementptr inbounds i64, ptr block, i64 (i + 1)`, then a
  load (or, under `&`, the address itself).

A nested sequence stores the addresses of its rows as its elements, and each
row is a sequence with its own word 0. So the rows of `t` can have different
lengths, and each length is kept in the row it describes:

```
t = [[1, 2], [3]]

  t ──► ┌───┬──────┬──────┐
        │ 2 │  r0  │  r1  │
        └───┴──┬───┴──┬───┘
               │      └──► ┌───┬───┐
               │           │ 1 │ 3 │        #(*r) for t[1] reads this 1
               ▼           └───┴───┘
             ┌───┬───┬───┐
             │ 2 │ 1 │ 2 │                  #(*r) for t[0] reads this 2
             └───┴───┴───┘
```

`[[1, 2], [3, 4]]` is the same with two three-word rows. An empty sequence is
a one-word block holding 0, so `#s` and the bounds check need no special case.

**Why it is a shared decision.** The layout is a contract between every piece
of code that touches a sequence: the literal writes word 0 and the elements at
`i + 1`, `#` reads word 0, indexing and the borrowed loop compute `i + 1`, the
slice copies from word `lo + 1`, and the destroy functions walk words 1 to n
before freeing the block. If any of them disagreed (say the destroy assumed
the length was stored at the end), the program would read an element as a
length or free the wrong words. Our runtime library never looks inside a
sequence; were a helper added there (a slice routine, say), it would have to
be compiled against the same layout.

**The alternative I rejected** was a two-part handle: a header block
`{length, pointer to elements}` with the elements in a second allocation. It
makes a slice that shares storage cheap (a new header over the same elements),
but SOP slices copy, and sharing would have needed reference counts to know
when the elements may be freed. It also costs two allocations, two frees and
an extra load per access. A single block keeps one allocation per sequence,
which is also what makes "released exactly once" one `free` per sequence.

---

## Run-time checks

An index, slice bounds and a range step depend on values the compiler does not
know: `main(i) { ... s[i] ... }` reads `i` from the command line, and the
length of a sequence returned by a call is not part of its type
(`Seq(T)` carries no length, REQUIREMENTS3 R0.2). So the semantic analyses
cannot decide them, and the generated code checks them just before the
operation, as TOP's division checks its divisor.

**How a check fails.** The check is a comparison and a conditional branch to a
failure block that calls a runtime reporter and ends in `unreachable`:

```llvm
  %index.inbounds = icmp ult i64 %i, %seq.len      ; also rejects i < 0
  br i1 %index.inbounds, label %index.ok, label %index.fail
index.fail:
  call void @_top_index_error(i64 5, i64 %i, i64 %seq.len)   ; line, index, length
  unreachable
index.ok:
  ...the element is read only here...
```

`_top_index_error`, `_top_slice_error` and `_top_step_error` are declared
`noreturn`. Each prints one `[error] Error: ...` line naming the operation,
the values and the source line, and calls `exit(-1)`, so the program stops
with status 255 and prints nothing after the failing operation. The index
check is one unsigned comparison: a negative index, as an unsigned number, is
larger than any length. A slice checks `0 <= lo`, `lo <= hi`, `hi <= #s`.

The checks can be switched off (`TOPC_UNSAFE_DISABLE=bounds-check` or
`range-step-check`), as TOP's `division-check` can; that is how one can see
that the run-time error tests depend on them.

## How a range loop decides to continue

`for (i : L .. U by S) B` evaluates `L`, `U`, `S` once (S is 1 without `by`),
fails if `S` is 0, and keeps a hidden counter in its own stack slot, so the
body can assign `i` without changing the iteration:

```
            counter = L
header:     more = (S > 0) ? counter < U : counter > U
            if !more goto exit
body:       i = counter;  B
latch:      {next, overflow} = llvm.sadd.with.overflow(counter, S)
            if overflow goto exit
advance:    counter = next;  goto header
```

- **Both directions** are the `select` in the header: up while below the end,
  down while above it.
- **A direction mismatch** (`5 .. 0`, or `0 .. 4 by -1`) fails the header test
  the first time, so the body never runs and `i` keeps its old value.
- **A step past the largest integer** is caught by the overflow bit, not by
  the comparison: `9223372036854775806 .. 9223372036854775807 by 2` runs once,
  then `counter + 2` overflows and the loop ends rather than wrapping to a
  negative counter that would still be below the end.
- **The binder after the loop** is whatever it was last given, because the
  loop only ever writes it at the top of the body.

## The borrowed loop and its binder

`for (e : E) B` evaluates `E` to the address of the slot holding the
sequence (`&s`, or a formal that holds such an address), loads the sequence
and its length once, and keeps a hidden index. Each iteration loads element k
and **stores the element's value in the binder** (`store i64 %each.elem, ptr
%e`).

When the elements own something (`e : own&int`, `r : Seq(int)`), the binder
holds a copy of the element's pointer, not the element. The sequence still
owns it, and releases it once when the sequence itself is released. The
binder is never Owned in the move analysis, so the destruction plan has no
entry for it and nothing frees it when the loop ends. The semantic rules
(REQUIREMENTS4 R6.5) make that safe: the binder may be lent (`rd(&e)`), read
through, or inspected, but never moved, stored, or used after the loop, so no
second owner of an element can exist.

This changed one Deliverable 3 decision. D3 typed such a binder `borrow&T`
(the D3 handout showed `e : borrow&own&int` with `readElem(e)`); the D4
handout gives it the element type `T` and reads it with `rd(&e)`. The type
side is now one line (the binder unifies with `T`), and the "not an owner"
part moved to where it is enforced, the position rules, which already had the
same notion for a `case *p` binding.

---

## Releasing sequences

**By type.** `emitDestroyValue` gained a sequence case. It calls a destroy
function generated once per element type. For `Copy` elements every sequence
shares `@_top_destroy_seq`, which frees the block. For owned elements,
`@"_top_destroy_seq.own&int"` (or `.Seq(int)`, or a sum type's name) loops over
words 1 to n, destroys each element by its type (freeing a box, calling the
row's or the sum's destroy function), and then frees the block. This is how a
sum value whose payload owns something is released, applied to n payloads.

**When.** Deliverable 3's destruction plan says where; code generation follows
it:

- *Named owners* get a destroy statement at their function's exit. Those are
  emitted **after** the return value is computed and immediately before `ret`,
  so `return s[0] + #s` reads `s` and then releases it. In the other order
  AddressSanitizer reports a heap-use-after-free on the read.
- *Moved* and *returned* sequences need nothing extra: the move analysis put
  the destroy on the new owner.
- *Unnamed sequences* (`#mk()`, `#(s[1:3])`, `[7, 8, 9][0]`) are in the plan's
  `temporarySequences`. The code for `#`, `S[I]` and `S[L:U]` releases such an
  `S` right after reading it, when what was read is a value of its own (a
  length, a `Copy` element, a slice's copy). When what was read is still part
  of `S` (an owned row in `#(grid()[0])`, a box in `*(boxes()[1])`, an
  element's address in `rd(&mk()[1])`), releasing it right away would free
  what is about to be used. Those are queued and released when the enclosing
  statement is complete, or after a `while` or `if` condition (so a loop
  condition releases its sequence once per evaluation).

## Lambdas

**As a value.** Deliverable 2 did not lift lambdas, so the code generator does
it: before the function table is built, every lambda is collected in source
order, compiled to an internal function `lambda.<line>.<column>`, and given a
slot after the named functions. A lambda's value is its slot index, exactly
what a function name evaluates to, so `apply(f, v) { return f(v); }` calls it
through the table with no change to TOP's call.

```llvm
@_top_ftable = internal constant [3 x ptr] [ptr @fold, ptr @_top_main, ptr @lambda.4.21]
```

**Capturing.** REQUIREMENTS3 R7.3 puts an enclosing lambda's parameters in
scope, so `(x) => (y) => x + y` is accepted and its inner lambda needs `x`
after the outer one has returned. Such a lambda's value is a closure record
from the runtime, `[table index | captured values]`, and its function takes
the record as an extra first argument and unpacks the captures into locals of
the same names. A call tells the two kinds apart without a tag: a value below
the table size is an index, anything else is a record's address. That test is
emitted only in programs that have a capturing lambda, so TOP programs keep
their single table call. A function value is `Copy`, so there is no owner to
free a record; the runtime keeps every record it makes and frees them all at
exit.

---

## IR walkthrough

The program (`topc --do --asm walk.top`, run as `./walk 1`, prints 10 then 6):

```
1  fold(s, acc, f) { var e; for (e : s) { acc = f(acc, e); } return acc; }
2  main(i) { var s;
3    s = [1, 2, 3, 4];
4    output fold(&s, 0, (a, b) => a + b);
5    return s[i] + #s; }
```

**The table** (line 4's lambda is slot 2):

```llvm
@_top_ftable = internal constant [3 x ptr] [ptr @fold, ptr @_top_main, ptr @lambda.4.21]
```

**`main`, block `entry`: line 3, the allocation.** One block of five words,
the length in word 0, the elements after it, the address stored in `s`:

```llvm
  %seq.new = call ptr @calloc(i64 5, i64 8)
  store i64 4, ptr %seq.new, align 4
  %seq.elem.addr = getelementptr inbounds i64, ptr %seq.new, i64 1
  store i64 1, ptr %seq.elem.addr, align 4
  ...                                              ; words 2..4 hold 2, 3, 4
  %seq.value = ptrtoint ptr %seq.new to i64
  store i64 %seq.value, ptr %s, align 4
```

**Line 4: `fold` with a lambda argument.** `fold` is slot 0. `&s` is the
address of `s`'s stack slot; the lambda's value is the constant 2, its slot:

```llvm
  %function.ptr = load ptr, ptr @_top_ftable, align 8
  %addrOfPtr = ptrtoint ptr %s to i64
  %call.result = call i64 %function.ptr(i64 %addrOfPtr, i64 0, i64 2)
  %0 = call i64 @_top_output(i64 %call.result)
```

**`fold`, block `entry`: line 1's `for (e : s)` header part.** `s` holds the
address of `main`'s slot; the sequence and its length are read once:

```llvm
  %s4 = load i64, ptr %s1, align 4
  %each.slot = inttoptr i64 %s4 to ptr
  %each.seq = load i64, ptr %each.slot, align 4
  %seq.block = inttoptr i64 %each.seq to ptr
  %seq.len = load i64, ptr %seq.block, align 4      ; the length read
  store i64 0, ptr %each.index, align 4
```

**`each.header1`: does the loop run again?** `k < length`.

**`each.body1`: bind `e`, then `acc = f(acc, e)`.** `f` is 2, so the table
call reaches `@lambda.4.21`, which computes `a + b`:

```llvm
  %seq.word = add i64 %each.k, 1
  %seq.elem.addr = getelementptr inbounds i64, ptr %seq.block, i64 %seq.word
  %each.elem = load i64, ptr %seq.elem.addr, align 4
  store i64 %each.elem, ptr %e, align 4             ; the binder holds the element
  %f5 = load i64, ptr %f3, align 4
  %function.table.slot = getelementptr inbounds [3 x ptr], ptr @_top_ftable, i64 0, i64 %f5
  %function.ptr = load ptr, ptr %function.table.slot, align 8
  %call.result = call i64 %function.ptr(i64 %acc6, i64 %e7)
  store i64 %call.result, ptr %acc2, align 4
```

**`each.latch1`** adds 1 to the index; **`each.exit1`** returns `acc`. `fold`
releases nothing: `s` is a borrow.

**`main`, line 5: the bounds check.** `s[i]` loads the length and compares;
`index.fail` reports line 5 and stops, `index.ok` reads the element:

```llvm
  %seq.len = load i64, ptr %seq.block, align 4
  %index.inbounds = icmp ult i64 %i5, %seq.len
  br i1 %index.inbounds, label %index.ok, label %index.fail
index.fail:
  call void @_top_index_error(i64 5, i64 %i5, i64 %seq.len)
  unreachable
index.ok:
  %seq.word = add i64 %i5, 1
  %seq.elem.addr6 = getelementptr inbounds i64, ptr %seq.block, i64 %seq.word
  %seq.elem = load i64, ptr %seq.elem.addr6, align 4
```

**Line 5, `#s`, then the release.** The return value is computed first; then
the destroy statement the destruction pass placed for `s` runs; then `ret`:

```llvm
  %seq.len9 = load i64, ptr %seq.block8, align 4     ; #s
  %add = add i64 %seq.elem, %seq.len9
  %s.val = load i64, ptr %s, align 4
  call void @_top_destroy_seq(i64 %s.val)            ; the release
  ret i64 %add
```

`@_top_destroy_seq` frees the block (the elements are `int`); a sequence of
`own&int` would call `@"_top_destroy_seq.own&int"`, which frees each box
first.

---

## Bugs the tests exposed, and how I found the cause

**A self-checking test that never finished compiling.** `sop-range-loop.top`
made `topc` exhaust memory, and under WSL took the whole VM down. Each loop in
it compiled alone. Timing `topc` on generated programs showed the cost doubled
with every sequential `if` and did not grow with loops at all, and the
per-pass flags located it: `--ptype` was instant, `--pborrow` was not. That
pointed at the effect summaries, whose join for an `if` appended both
branches' lists of compared operands. Both branches start from the same state,
so every entry made before the `if` was copied twice: 2^n entries after n
`if`s. The fix keeps the left list and adds only the right branch's new
entries. 120 statements now take 0.16 s. (The code is upstream topc's; TOP
programs rarely have 25 `if`s in one function, and SOP self-checking tests do.)

**Two handout programs rejected before code generation.** The borrowed loops
`for (r : &g) { ... rowsum(&r) }` and `for (e : &t) { ... rd(&e) }` failed to
type, because Deliverable 3 typed an owned-element binder `borrow&T`. That led
to the binder revision above.

**The handout's `sEq` rejected.** `(*p)[i] == (*q)[i]` was reported as an
undecidable comparison. An element compared is an element taken by value,
which REQUIREMENTS3 R2.7 already turns into a `Copy`-elements requirement on
`p` and `q`; the comparison rule now defers to it (REQUIREMENTS4 R9.2).

---

## How I established that TOP did not regress

- **The whole existing suite passes**: all 244 system tests and every unit
  test, unchanged except three Deliverable 3 cases that asserted the old SOP
  binder rule (`borrow&own&int`, `readElem(e)`), which were rewritten for the
  revised rule; no TOP test changed. The system tests include golden IR files
  (`iotests/fib.top.ll`, `main.top.ll`) compared line by line, so a change to
  the IR of a TOP program fails a test.
- **Every SOP path is guarded so a TOP program never takes it.** Lambdas add
  table slots only if there are lambdas; the closure test at calls is emitted
  only if a lambda captures; the unnamed-sequence queue is empty unless a
  sequence was read. The IR unit test `R0.3` compiles a TOP program with an
  `alloc`, a function value and an indirect call, and checks that none of the
  SOP functions, labels or table slots appear.
- **The two semantic changes are confined.** The binder rule applies only to
  `for (e : E)`, which TOP does not have. The comparison change only skips
  operands that are `S[I]`, which TOP does not have. The summary fix changes
  how a list is joined, not what it contains.

After this deliverable: 788 unit tests, 288 system tests, 11 memory tests with
their controls, and all 138 runs of the handout replay
(`test/system/sop_d4_handout.py`, 57 programs, each plain and under the
sanitizer) pass.
