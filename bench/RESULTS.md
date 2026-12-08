# Benchmark results (Deliverable 5)

Produced by `bin/run-sop-bench.sh` on the development machine: WSL 2 (Ubuntu
24.04) under Windows 11, LLVM 22, topc built in Debug mode. Linking uses
clang without `-O`, so every difference comes from the IR topc emits. Times
are in milliseconds, over 11 runs.

| program | level | median ms | min ms | allocations | copied bytes | checks | IR insts |
|---|---|---:|---:|---:|---:|---:|---:|
| fold | none | 267 | 114 | 1 | 0 | 1 | 266 |
| fold | std | 145 | 84 | 1 | 0 | 2 | 193 |
| fold | sop | 142 | 65 | 1 | 0 | 0 | 184 |
| windows | none | 246 | 140 | 2460001 | 157440000 | 1 | 276 |
| windows | std | 101 | 66 | 2460001 | 157440000 | 0 | 146 |
| windows | sop | 18 | 14 | 1 | 0 | 0 | 141 |
| rows | none | 186 | 128 | 6 | 0 | 3 | 245 |
| rows | std | 7 | 5 | 6 | 0 | 0 | 211 |
| rows | sop | 8 | 7 | 6 | 0 | 0 | 211 |
| prefix | none | 136 | 104 | 1 | 0 | 1 | 196 |
| prefix | std | 35 | 33 | 1 | 0 | 0 | 115 |
| prefix | sop | 33 | 32 | 1 | 0 | 0 | 115 |
| bsearch | none | 183 | 166 | 1 | 0 | 2 | 210 |
| bsearch | std | 228 | 135 | 1 | 0 | 2 | 124 |
| bsearch | sop | 348 | 198 | 1 | 0 | 2 | 124 |

## How noisy the timings are

`bsearch` compiles to byte-identical IR at `std` and `sop`: no transformation
applies, and `topc --popt` prints nothing for it. Its two rows differ by 120 ms
at the median and 63 ms at the minimum anyway. That gap is the noise of this
machine. Timing differences smaller than that mean nothing. The structural
columns are exact and repeat on every run.

## Reading each row

**windows: T2 wins, by allocations and by time.** Every call to `win` takes an
8-element slice. Built by default, or with `std`, each call allocates a 9-word
block and copies 64 bytes: 2,460,000 allocations and 157 MB copied over the
run. LLVM's `-O2` keeps them. It cannot drop a `calloc` whose block is read
in a loop and then freed, and it does not know the copy is never written.
With `sop` the window is a view: one allocation in the whole run (the
literal), no bytes copied, and the median falls from 101 ms to 18 ms. The loop
over the window is T1 too, so it has no check either.

**fold: T1 removes what -O2 keeps.** The step function is chosen at run time,
so every iteration makes an indirect call. To LLVM that call may write any
memory, so it reloads the sequence and its length after each call and keeps
the check. Loop unswitching even duplicates the loop, which is why `std` shows
2 checks to `none`'s 1. `sop` emits none, with 9 fewer instructions. The
indirect call costs far more than the check, so the time gain (84 to 65 ms at
the minimum, 145 to 142 at the median) is within the noise. The structural
count is the evidence here.

**rows and prefix: LLVM already succeeds, and sop does no harm.** Here `-O2`
inlines the work into `main`, where the sequence is a literal of known length
and nothing in the loop writes memory. It then removes the checks by itself
(0 checks at `std`), and for `rows` it hoists the whole computation out of the
repetition loop (186 ms to 7 ms). T1 still fires in both (see `--popt`), but
on code LLVM would have cleaned up anyway, so `std` and `sop` end up with the
same instruction counts and times within the noise. These rows are why the
transformations target what LLVM cannot see. When everything is inlined and
constant, SOP's facts add nothing.

**bsearch: the deliberate non-improver.** The index is a computed midpoint,
not a range loop's binder, so T1 does not apply and there is no slice. Its IR
is identical at `std` and `sop`, as the table and `--popt` confirm.

## Reproducing

```sh
TOPCLANG=clang bin/run-sop-bench.sh     # BENCH_RUNS=n to change the run count
```
