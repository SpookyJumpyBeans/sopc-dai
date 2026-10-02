# Deliverable 2 — Oral Exam Artifacts

The two artifacts the deliverable says to bring, both produced by the compiler
in this repository rather than drawn by hand, so neither can drift from what was
submitted.

Reproduce them with:

```sh
topc --past=ascii programs/oral_nested.sop   # writes programs/oral_nested.sop.ast.txt
topc --psym programs/oral_scopes.sop
```

---

## 1. The AST for a sequence and a lambda nested inside loops

Source (`programs/oral_nested.sop`):

```
main() {
  var s, e, i, x, f, lo, hi;
  s = [1, 2*2, 3];
  f = (a) => a + 1;
  for (i : lo .. hi by 2) {
    for (e : &s) {
      x = f(e) + #s[lo:];
    }
  }
  return 0;
}
```

`topc --past=ascii`, abridged to the statements that matter:

```
Program
└── function[0]: Function: main
    ├── declaration[0]: DeclarationStmt: var s, e, i, x, f, lo, hi;
    ├── statement[0]: AssignStmt
    │   ├── lhs: VariableExpr: s
    │   └── rhs: SeqExpr: [1, (2*2), 3]
    │       ├── element[0]: IntegerLiteral: 1
    │       ├── element[1]: BinaryExpr: *
    │       │   ├── lhs: IntegerLiteral: 2
    │       │   └── rhs: IntegerLiteral: 2
    │       └── element[2]: IntegerLiteral: 3
    ├── statement[1]: AssignStmt
    │   ├── lhs: VariableExpr: f
    │   └── rhs: LambdaExpr: (a) => (a+1)
    │       ├── parameter[0]: Declaration: a
    │       └── body: BinaryExpr: +
    │           ├── lhs: VariableExpr: a
    │           └── rhs: IntegerLiteral: 1
    ├── statement[2]: ForRangeStmt
    │   ├── binder: VariableExpr: i
    │   ├── lower: VariableExpr: lo
    │   ├── upper: VariableExpr: hi
    │   ├── step: IntegerLiteral: 2
    │   └── body: BlockStmt
    │       └── statement[0]: ForEachStmt
    │           ├── binder: VariableExpr: e
    │           ├── subject: BorrowExpr
    │           │   └── borrowed: VariableExpr: s
    │           └── body: BlockStmt
    │               └── statement[0]: AssignStmt
    │                   ├── lhs: VariableExpr: x
    │                   └── rhs: BinaryExpr: +
    │                       ├── lhs: CallExpr
    │                       │   ├── callee: VariableExpr: f
    │                       │   └── argument[0]: VariableExpr: e
    │                       └── rhs: SeqLengthExpr: #s[lo:]
    │                           └── operand: SeqSliceExpr: s[lo:]
    │                               ├── sequence: VariableExpr: s
    │                               └── lower: VariableExpr: lo
    └── statement[3]: ReturnStmt
        └── value: IntegerLiteral: 0
```

### Four things to point at in this tree

**The binders are `VariableExpr`, not `Declaration`.** `binder: VariableExpr: i`
and `binder: VariableExpr: e`. Compare `parameter[0]: Declaration: a` on the
lambda, which *is* a declaration. The loops use names; the lambda introduces one.
That difference is the whole reason an undeclared loop binder is an error with no
symbol-table code written for it (**R6.5**).

**`SeqSliceExpr: s[lo:]` has two children, not three.** `sequence` and `lower`,
and no `upper` edge at all — the absent bound is not a null child that got
visited, it is not in the tree (**R3.2**). Notice the surviving bound is labelled
`lower`, which the visualizer has to work out from `hasLower()` because the index
alone cannot say which bound a single child is.

**`subject: BorrowExpr` is intact.** The loop did not unwrap `&s`. Whether
borrowing there is right depends on the reference's mode, `own&` versus
`borrow&`, which is read off a solved type in Deliverable 3 (**R6.2**, **R0.2**).

**`#s[lo:]` is two nodes, not three.** `SeqLengthExpr` directly over
`SeqSliceExpr`, with nothing between them, because indexing and slicing bind
tighter than `#` and the source needed no parentheses. Had the source written
`#(s[lo:])` this tree would be identical, which is why it prints back as
`#s[lo:]` (**R4.2**).

---

## 2. Scope table for lambdas inside and around a loop

Source (`programs/oral_scopes.sop`):

```
main() {
  var s, e, acc, add, scale;        // line 2
  s = [1, 2, 3];
  acc = 0;
  add = (a, b) => a + b;            // line 5, column 8
  for (e : s) {                     // line 6
    acc = add(acc, e);
  }
  scale = (e) => (k) => e * k;      // line 9, columns 10 and 17
  return acc;
}
```

`topc --psym`, verbatim:

```
Functions : {main}
Lambdas : {(a, b) => (a + b) @5:8, (e) => (k) => (e * k) @9:10, (k) => (e * k) @9:17}
Locals for function main : {acc, add, e, s, scale}
Params for lambda (a, b) => (a + b) @5:8 : {a, b}
Params for lambda (e) => (k) => (e * k) @9:10 : {e}
Params for lambda (k) => (e * k) @9:17 : {k}
```

### Which binder lives in which scope

| Name | Scope | Introduced by | Visible to |
|---|---|---|---|
| `main` | global | the function | everything |
| `s`, `acc`, `add`, `scale` | `main`'s locals | `var` on line 2 | all of `main`, including lambda bodies |
| `e` | **`main`'s locals** | `var` on line 2 | all of `main` |
| `a`, `b` | lambda `@5:8` | its parameter list | that lambda's body only |
| `e` | lambda `@9:10` | its parameter list | that lambda and the one nested in it |
| `k` | lambda `@9:17` | its parameter list | that lambda's body only |

### The three questions this table answers

**Why is the loop's `e` a local and not a new binding?** It is listed under
`Locals for function main`, put there by the `var` on line 2. The `for` on line 6
introduces no scope; it reads a name that already exists. Delete `e` from line 2
and the program is rejected (**R6.5**).

**`e` appears twice in this table — is that shadowing?** No, and the flat
no-shadowing model is exactly why. `main`'s `e` is a local; the `e` at `@9:10` is
a parameter of a different scope. They are two names in two scopes, not one name
hiding another, which is the same reason the same name may be reused in two
functions. Inside the lambda at `@9:10`, a use of `e` resolves to the parameter
because scopes are searched innermost-outward — but nothing was hidden, because
the lambda is a different scope rather than a nested block of `main`.

**Why is `(a, a) => a` rejected when this is all legal?** Uniqueness is checked
within *one* parameter list. `a` and `b` are distinct within `@5:8`; `e` at
`@9:10` and `k` at `@9:17` are in different lists, so neither collides. Two
`a`s in one list collide, and the error names the position:

```
Symbol error line 1 in column 24: a duplicated in lambda parameter list
```

Note also that the two nested lambdas are separate entries with separate
parameter sets, and that the outer one is designated by its whole text
`(e) => (k) => (e * k)` while the inner is `(k) => (e * k)`. Designating a
lambda by text alone would not distinguish two identical lambdas, which is why
the position is part of the designation (**R6.7**).
