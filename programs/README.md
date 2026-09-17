# SOP example programs

Six small programs exercising the Deliverable 1 syntax. Each names the
requirements it covers in a header comment; see `REQUIREMENTS1.md` at the
repository root.

| Program | Exercises |
|---|---|
| `seq_index.sop` | a sequence literal with indexing, nested literals, chained index, `#` |
| `range_loop.sop` | a range loop, with and without a computed `by` step |
| `borrow_iter.sop` | borrowed-sequence iteration, `for (e : &s)` |
| `lambda_value.sop` | a lambda value, including a curried lambda |
| `seq_with_lambda.sop` | sequence syntax and lambdas together, with a slice |
| `parses_but_ill_typed.sop` | parses, and is intended to fail later semantic analysis |

They use the `.sop` extension rather than `.top` so they are not picked up by
the existing `test/**/*.top` system-test globs; they are examples, not system
tests.

All six parse under the SOP grammar and are **rejected** by the unmodified TOP
grammar, which is the evidence that each one genuinely uses new syntax rather
than being a TOP program in disguise.

`parses_but_ill_typed.sop` is the one that matters for the oral exam's
separation-of-concerns question: every line in it is syntactically well formed
and semantically doomed, and its header comment names which later deliverable
catches each error.
