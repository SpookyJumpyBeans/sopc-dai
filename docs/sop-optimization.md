# SOP sequence optimizations (`--opt=sop`)

topc can use what it knows about SOP programs to make sequence accesses
cheaper. The language does not change: every program means what it meant
before, and the same programs are accepted and rejected. Only the generated
code changes, and only where a fact the compiler has already established makes
the change invisible.

## Optimization levels

| flag | what runs |
|---|---|
| (none) | the hand-picked passes of earlier deliverables, as before |
| `--opt=none` | no optimization, the same as `--do` |
| `--opt=std` | LLVM's standard `-O2` pipeline |
| `--opt=sop` | the two transformations below, then `-O2` |

`--do` still turns off every LLVM pass. With `--opt=sop --do` the
transformations apply but LLVM does nothing afterwards, which is the easiest
way to read their effect in the IR.

## The two facts

1. **A sequence never changes after it is built.** SOP has no element
   assignment (`s[i] = v` is rejected), and the length lives in the block's
   first word, which nothing writes after the sequence is made.
2. **A place gets a new sequence only through its owner.** Deliverable 3
   rejects assigning to a variable that still owns a value, and rejects
   overwriting an owned value through a borrow. So `*p` for a borrowed
   parameter `p` holds one sequence for the whole call, and a local `x` can
   hold another only after `x` is moved.

LLVM sees neither. Every value reaches it as an `i64`, and any call may write
any memory as far as it knows.

## T1: bounds-check elimination

```
for (i : L .. #P) B          // L a literal >= 0; no `by`, or a positive literal
```

Each access `P[i]` in `B` loses its check when:

- `P` is a local `x`, or `*p` for a borrowed parameter `p`, and is the same
  place the bound reads;
- `B` only reads `i`: it never assigns `i`, lends it (`&i`), or rebinds it in
  an inner loop;
- `B` only reads the owner: `x` appears only as `x[k]`, `#x`, `x[a:b]` or
  `&x` (no call can free what it borrows). `p` appears only as `*p`, or passed
  on to a call.

Then `0 <= L <= i < #P` at every access. Other accesses in the loop, slices,
and the step check are unchanged.

## T2: read-only slice views

```
t = P[L:U];
```

`t` gets no block of its own when:

- `t` is a declared local, assigned exactly once, by this statement, which is
  a top-level statement of its function;
- every later use of `t` is `#t`, `t[k]`, or `for (e : &t)`;
- the owner of `P` (a local, or the caller for a borrowed `*p`) is only read
  from the slice to the end of the function.

`P`, `L` and `U` are evaluated and checked exactly as for a copy, so a bad
slice fails with the same error. Then `t` is the address of `P`'s element `L`
plus the length `U - L`. Nothing is allocated, copied, or released for `t`,
and `t[k]` is checked against `#t` (unless T1 proves it).

**One decision per variable.** `t` is a view on every path or a copy on every
path. A slice on only one path of an `if` is already rejected by Deliverable 3
(`t` would be owned on one path and not the other). Slices on both paths are
two assignments, so `t` stays a copy. A single top-level slice comes before
every use, so the view exists wherever `t` is read.

**What keeps the copy.** Passing `t` to a function, returning it, or lending
it (`&t`). A callee receives a whole sequence block with its length word in
front, and a view has no such block.

## Seeing what happened

`topc --popt prog.top` prints one line per candidate, in source order:

```
20:2: T2 applied: made w a view of (*month)[(7*k):((7*k)+7)] with no copy: w is only read (6 uses), and *month is borrowed for the whole call
22:34: T1 applied: removed the bounds check on w[i]: 0 <= i < #w at every access, and w is only read in the loop
14:12: T1 withheld: kept the bounds check on s[i]: the owner s is used as g(s) at line 12, which may move it or rebind it
```

In the IR (`--asm`), every instruction a transformation produced carries
`!sop.opt` metadata naming it, e.g. `!{!"T1: bounds check removed, 0 <= i < #P"}`.

## Examples

`demo5.top` reads each week of a month through a view. `test/system/opttests`
has a program for every rule and every near miss. `bench/` has the
benchmarks, with results and explanations in `bench/RESULTS.md`. The
requirements are in `REQUIREMENTS5.md`.
