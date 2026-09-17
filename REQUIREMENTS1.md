# SOP Deliverable 1 — Syntactic Requirements

Scope: **parsing only**. Each requirement below states what the parser accepts,
what parse structure results, and what it deliberately leaves unchecked for
Deliverables 2–4. Nothing here is a typing, ownership, or evaluation claim.

The grammar is `topg4/TOP.g4` (the build reaches it through the
`src/frontend/TOP.g4` symlink). Requirement IDs are cited in
`test/unit/frontend/SOPParserTest.cpp` so every requirement traces to a test.

---

## 0. Global non-goals

**R0.1 — The parser does not type-check.**
Every requirement below describes shape, not meaning. A form that parses may
still be rejected later. Concretely: `for (e : &s)` parses regardless of
whether `s` denotes a sequence, `#f` parses where `f` is a function, and
`s[0][1]` parses where `s` is an integer. Those are Deliverable 3's concern.

**R0.2 — The parser does not lower or evaluate.**
Slice bounds are not checked for order or range; `s[5:1]` and `s[-1:]` are
syntactic matters only. Whether a lambda captures correctly is Deliverable 4's
concern.

**R0.3 — No regression in TOP.**
Every program legal in TOP before this deliverable remains legal, with one
deliberate exception recorded in **R4.4**.

---

## 1. Sequence literals

**R1.1 — A sequence literal is a bracketed, comma-separated list of expressions.**
`[` *expr* (`,` *expr*)\* `]` parses as a primary expression, yielding a
`seqExpr` node whose children are the element expressions in source order.
Accepts: `s = [1, 2*2, 3];`, `s = [a, f(b), x + 1];`

**R1.2 — The list may be empty.**
`[]` parses and yields a `seqExpr` with zero element children.
Accepts: `s = [];`

**R1.3 — Elements are arbitrary expressions, so literals nest.**
Because each element is a full `expr`, a sequence literal may appear as an
element of another.
Accepts: `t = [[1, 42], [3]];`

**R1.4 — A trailing comma is a parse error.**
The element list is `(expr (',' expr)*)?`, which admits no comma that is not
followed by an element.
Rejects: `s = [1, 2, ];`
Boundary: the minimal accepting neighbour is `s = [1, 2];` — the sole
difference is the comma with no element after it.

*Non-goal:* elements are not required to have a common type, or any type. `[1,
f, &x]` parses.

---

## 2. Indexing, slicing, and length

**R2.1 — Indexing is a postfix operator taking exactly one expression.**
*expr* `[` *expr* `]` yields an `indexExpr` with two children: the subject and
the index.
Accepts: `x = s[0];`, `x = s[i + 1];`

**R2.2 — Indexing chains left-associatively.**
`s[0][1]` parses as `(s[0])[1]`: the `indexExpr` for `[1]` has an `indexExpr`
as its subject. It does **not** parse as a two-dimensional index.
Accepts: `x = s[0][1];`

**R2.3 — A slice is a postfix operator with one colon and two optional bounds.**
*expr* `[` *expr*? `:` *expr*? `]` yields a `sliceExpr`. All four
combinations of present/absent bounds parse.
Accepts: `x = s[lo:hi];`, `x = s[i+1:];`, `x = s[:#s];`, `x = s[:];`

**R2.4 — An index and a slice must not produce the same structure.**
`s[1]` yields `indexExpr`; `s[1:2]` yields `sliceExpr`. They are separate
labelled alternatives, so ANTLR generates distinct `IndexExprContext` and
`SliceExprContext` classes and distinct `visitIndexExpr` / `visitSliceExpr`
entry points. Deliverables 2–4 dispatch on that difference; it is not merely a
textual one.

**R2.5 — A slice has at most one colon.**
A second colon has no production.
Rejects: `x = s[1:2:3];`
Boundary: `x = s[1:2];` accepts. The sole difference is the third component,
so SOP has no stride form.

**R2.6 — Length is a prefix operator.**
`#` *expr* yields a `lengthExpr` with the operand as its single child.
Accepts: `x = #s;`, `x = #(s[1:3]);`

**R2.7 — Length is prefix only; there is no postfix `#`.**
Rejects: `x = s#;`
Boundary: `x = #s;` accepts. The sole difference is the operator's position.

*Non-goal:* the subject of an index, slice, or `#` is not required to be a
sequence. `#3` and `f(x)[0]` parse.

---

## 3. Precedence and associativity

The new operators are placed inside the existing left-recursive `expr` rule, so
they inherit TOP's documented ordering — postfix, unary, multiplicative,
additive, relational, equality — rather than introducing a second convention.

**R3.1 — Indexing and slicing bind at the postfix level, with function application.**
`f(s)[1]` parses as `(f(s))[1]`. Application and indexing are mutually
left-associative, so call-then-index and index-then-call both chain naturally.

**R3.2 — `#` binds at the unary prefix level, looser than postfix.**
`#s[0]` parses as `#(s[0])`, **not** `(#s)[0]`.

*Justification.* This is the C convention the grammar's own comment already
states, and it is the relationship TOP already gives `*p()`, which the existing
`TOP Parser: fun app higher precedence than deref` test pins. Choosing the
opposite would have made SOP's prefix operator behave unlike TOP's two existing
prefix operators (`*`, `&`) for no gain. The alternative reading remains
expressible as `(#s)[0]`.

**R3.3 — Indexing and slicing bind tighter than arithmetic.**
`s[0] + s[1]` parses as `(s[0]) + (s[1])`.

**R3.4 — A lambda body extends as far as possible.**
The body is a full `expr`, so `(x) => x + 1` has body `x + 1`, not
`((x) => x) + 1`. Consequently a lambda is the loosest-binding form in an
expression, and `f = (x) => g(x);` has body `g(x)` — a call inside the body,
not the lambda itself being applied.

**R3.5 — Lambdas nest to the right.**
`(x) => (y) => x + y` parses as `(x) => ((y) => x + y)`, which follows from
R3.4 without a separate associativity declaration.

---

## 4. Ranges and iteration

**R4.1 — A range is not an expression.**
`..` appears only inside a `for` header. There is no `expr` alternative
producing a range, so a range cannot be assigned, passed, or nested.
Rejects: `x = 1 .. 5;`
Boundary: `for (i : 1 .. 5) { x = i; }` accepts. The sole difference is the
context, which is the point: the range form is a property of the loop header,
not a value.

**R4.2 — A range loop iterates a lower bound to an upper bound, with an optional step.**
`for` `(` *name* `:` *expr* `..` *expr* (`by` *expr*)? `)` *statement* yields a
`forRangeStmt`. Bounds and step are arbitrary expressions.
Accepts: `for (i : min() .. hi) { x = i; }`,
`for (i : lo .. hi by 2*f()) { x = i; }`

**R4.3 — At most one `by`.**
The step clause is optional and not repeated.
Rejects: `for (i : 1 .. 5 by 2 by 3) { x = i; }`
Boundary: `for (i : 1 .. 5 by 2) { x = i; }` accepts.

**R4.4 — `for` and `by` are reserved words.**
Both are lexed as keywords, so neither may be used as an identifier. This is
the one deliberate narrowing of TOP permitted by R0.3: a TOP program naming a
variable `for` or `by` is no longer legal SOP. No existing TOP unit test or
system program does so, so no test required updating.

*Alternative considered and rejected:* making `by` a contextual keyword, legal
as an identifier outside a loop header. This was rejected because it buys
backwards compatibility nobody is using at the cost of a lexer that cannot be
read locally.

**R4.5 — A sequence loop iterates a subject expression.**
`for` `(` *name* `:` *expr* `)` *statement* yields a `forEachStmt`.
Accepts: `for (e : s) { x = e; }`

**R4.6 — The subject may be any expression, including a borrow.**
`&s` is TOP's existing `refExpr` and is an ordinary `expr`, so it needs no
special production.
Accepts: `for (e : &s) { x = e; }`

**R4.7 — Range loops and sequence loops must not produce the same structure.**
They are separate labelled alternatives, generating `ForRangeStmtContext` and
`ForEachStmtContext` and the corresponding visitor entry points.

*Non-goals:* the loop variable is not declared, scoped, or typed by the parser
(R0.1). Whether the subject of `for (e : s)` is iterable, and whether `&s`
borrows legally, are Deliverable 3's concerns. Whether bounds are integers, and
whether a zero or negative step terminates, are not syntactic questions.

---

## 5. Lambdas

**R5.1 — A lambda is a parenthesised parameter list, `=>`, and an expression body.**
`(` *name* (`,` *name*)\* `)` `=>` *expr* yields a `lambdaExpr` whose children
are the parameter `nameDeclaration`s and the body expression.
Accepts: `f = (x) => x + 1;`, `g = (x, y) => f(x) + y;`

**R5.2 — At least one parameter is required.**
The parameter list is `nameDeclaration (',' nameDeclaration)*` — not optional.
Rejects: `f = () => 5;`
Boundary: `f = (x) => 5;` accepts. The sole difference is the empty parameter
list, so SOP has no nullary lambda.

**R5.3 — The body is an expression, not a block.**
There is no statement body and therefore no `return` inside a lambda.
Rejects: `f = (x) => { return x; };`
Boundary: `f = (x) => x;` accepts. The sole difference is the braces.

**R5.4 — Parameters are names, not patterns or expressions.**
Each parameter is a `nameDeclaration` (a single `IDENTIFIER`), which is what
lets the parser tell `(x, y) => ...` from a parenthesised expression: `(x, y)`
has no reading as an `expr`.

**R5.5 — `=>` is distinct from `->`.**
TOP's `ARROW` (`->`) introduces a case arm and is unchanged. `FATARROW` (`=>`)
is a new token. Neither collides with `=` or `==`: all four are distinct
strings and the lexer's longest-match rule separates them without ordering
constraints.

*Non-goals:* arity is not checked against use sites, parameters are not typed,
and capture is not analysed. `f = (x) => y;` parses with `y` free.

---

## 6. Traceability

| Requirement | Positive test | Negative test |
|---|---|---|
| R1.1–R1.3 | `SOP Parser: R1.1-R1.3 sequence literals` | — |
| R1.4 | `SOP Parser: R1.4 boundary` | `SOP Parser: R1.4 trailing comma rejected` |
| R2.1–R2.2 | `SOP Parser: R2.1-R2.2 indexing` | — |
| R2.3 | `SOP Parser: R2.3 all four slice forms` | — |
| R2.4 | `SOP Parser: R2.4 index and slice differ` | — |
| R2.5 | `SOP Parser: R2.5 boundary` | `SOP Parser: R2.5 stride rejected` |
| R2.6 | `SOP Parser: R2.6 length` | — |
| R2.7 | `SOP Parser: R2.7 boundary` | `SOP Parser: R2.7 postfix hash rejected` |
| R3.1–R3.3 | `SOP Parser: R3.x precedence` | — |
| R3.4–R3.5 | `SOP Parser: R3.4-R3.5 lambda body and nesting` | — |
| R4.1 | `SOP Parser: R4.1 boundary` | `SOP Parser: R4.1 range not an expression` |
| R4.2 | `SOP Parser: R4.2 range loops` | — |
| R4.3 | `SOP Parser: R4.3 boundary` | `SOP Parser: R4.3 two by clauses rejected` |
| R4.4 | — | `SOP Parser: R4.4 for and by reserved` |
| R4.5–R4.7 | `SOP Parser: R4.5-R4.7 sequence loops` | — |
| R5.1 | `SOP Parser: R5.1 lambdas` | — |
| R5.2 | `SOP Parser: R5.2 boundary` | `SOP Parser: R5.2 nullary lambda rejected` |
| R5.3 | `SOP Parser: R5.3 boundary` | `SOP Parser: R5.3 block body rejected` |
| R0.1–R0.2 | `SOP Parser: R0.1 parses what later phases will reject` | — |
| R0.3 | `SOP Parser: R0.3 TOP still parses` | — |
