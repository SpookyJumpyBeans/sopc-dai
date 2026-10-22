# Deliverable 3: Oral Exam Artifacts

One program that exercises every SOP construct, and each of its views as this
compiler prints them. Nothing here is drawn by hand, so none of it can drift
from what was submitted. Reproduce with:

```sh
topc --ptype programs/oral_d3.sop
topc --pownership --constraint programs/oral_d3.sop
topc --pborrow --constraint programs/oral_d3.sop
topc --pcallgraph=ascii programs/oral_d3.sop   # writes programs/oral_d3.sop.callgraph.txt
```

## The annotated program

`programs/oral_d3.sop`:

```
readElem(p) { return **p; }                        // reads through a borrow of an owner
size(q) { return #q; }                             // takes a sequence by value: frees it
total(q) { var e, acc; acc = 0; for (e : q) { acc = acc + e; } return acc; }
apply(f, v) { return f(v); }                       // ordinary TOP higher-order code
main() {
  var nums, boxes, part, e, acc, n, g;
  nums = [1, 2, 3];                                // Seq(int): Own, Copy elements
  boxes = [alloc 10, alloc 20];                    // Seq(own&int): Own, owned elements
  part = nums[0:2];                                // a slice: a second named owner
  acc = total(&nums);                              // lend nums to a call
  for (e : &boxes) { acc = acc + readElem(e); }    // lend boxes to a loop; e : borrow&own&int
  acc = acc + readElem(&boxes[0]);                 // lend one owned element to a call
  n = size(part);                                  // move part into size
  g = (x) => x + 1;                                // a lambda value
  return apply(g, acc) + n + #nums;
}
```

## Types (`--ptype`)

```
Functions : {
  apply : ((α<v@4:9>) -> α<f(v)@4:21>,α<v@4:9>) -> α<f(v)@4:21>,
  main : () -> int,
  readElem : (borrow&own&α<(*(*p))@1:21>) -> α<(*(*p))@1:21>,
  size : (Seq(α<#q@2:17>)) -> int,
  total : (borrow&Seq(int)) -> int
}
Lambdas : {
  (x) => (x + 1) @14:6 : (int) -> int
}
Locals for function main : {
  acc : int, boxes : Seq(own&int), e : borrow&own&int, g : (int) -> int,
  n : int, nums : Seq(int), part : Seq(int)
}
Locals for function total : { acc : int, e : int, q : borrow&Seq(int) }
Params for lambda (x) => (x + 1) @14:6 : { x : int }
```

## Ownership, moves, destruction (`--pownership --constraint`)

```
[ownership-result]
  local main.boxes : Own        local main.nums : Own      local main.part : Own
  local main.e : Copy           local size.q : Own         local total.q : Copy
  lambda (x) => (x + 1) @14:6 : Copy
[destruction-summary]
  readElem : 0 destroys
  size : 1 destroy
    line 2    at exit           q
  total : 0 destroys
  apply : 0 destroys
  main : 2 destroys
    line 15   at exit           boxes
    line 15   at exit           nums
[ownership-constraints]
  [move] 7:1 own nums (ownership established by assignment)
  [move] 8:1 own boxes (ownership established by assignment)
  [move] 9:1 own part (ownership established by assignment)
  [move] 13:1 move part (ownership moved via function argument)
  [destroy] 15:2 at exit boxes (still Owned at the return)
  [destroy] 15:2 at exit nums (still Owned at the return)
```

## Borrows (`--pborrow --constraint`)

```
[borrow-constraints]
  [borrow] 10:14 &nums -> approved; direct argument 0 of total
  [loop-borrow] 11:11 &boxes -> approved; for iterable at 11:2
  [borrow] 12:23 &boxes[0] -> approved; direct argument 0 of readElem
```

## Call graph (`--pcallgraph=ascii`)

```
  apply -> {(x) => (x + 1) @14:6}
  main -> {apply, readElem, size, total}
```

---

## Walking the exam's questions with this program

**Types: how a sequence type is built and solved.** `nums = [1, 2, 3]`: each
element is `int`; the literal rule says `[[lit]] = Seq([[1]])` and every element
equals the first, so the literal is `Seq(int)`, and the assignment equates
`nums` with it. For a non-trivial trace, `size(q) { return #q; }`: the length
rule says `[[#q]] = int` and `[[q]] = Seq(a)` for a fresh `a` anchored at `#q`.
Nothing else mentions `a`, so `size : (Seq(a<#q>)) -> int`, generic in the
element. `n = size(part)` instantiates it with a fresh copy of `a`, unified with
`int`. `size` itself stays generic (`topc --ptype --constraint` shows the
instantiation).

**A lambda's type, and how a call to it is checked.** `(x) => x + 1` gets
`([[x]]) -> [[x + 1]]`, which solves to `(int) -> int`. It is the function rule
with the body as the returned value. A call is checked by TOP's ordinary
application rule: `[[callee]] = (args) -> [[call]]`. Inside `apply`, `f(v)` makes
`f : (a) -> b`, and `apply(g, acc)` instantiates `apply` at `(int) -> int`.
That is why `apply`, unchanged TOP code, accepts a lambda: a lambda is just a
value of function type. Calling a one-parameter lambda with two arguments
fails the same rule, as a type mismatch.

**Ownership: what decided `Own`.** `nums`, `boxes` and `part` are `Own` because
their solved types are `Seq(...)`, and the classifier says every `Seq` is `Own`.
That holds even for `nums`, whose elements are `int`, because a sequence value
is a heap buffer its holder must release whatever it holds. The element type
decides other things: `boxes`' elements are `own&int`, so `boxes[0]` may not be
taken by value, and the loop binder `e` is `borrow&own&int` rather than
`own&int`. `e`, `total.q` and `readElem.p` are `Copy` because a borrow is
`Copy`.

**Moves: what happens to a sequence passed to a function.** `n = size(part)`:
`size`'s formal `q` is `Own`, so the call consumes an `Own` actual. The trace
shows `[move] 13:1 move part (ownership moved via function argument)`. `part`
is not destroyed in `main`. `q` is destroyed at `size`'s exit (`size : 1
destroy`).

**Why a one-path move is rejected, not merged.** Destruction is decided
statically: either `main` ends with a destroy of `s`, or it does not. If `s` is
moved on one path through an `if` and not the other, the right answer at the
exit differs by path. Inserting the destroy double-frees on the moved path, and
leaving it out leaks on the other. There is no single plan, so the join is a
disagreement, and TOP's join rule rejects it.

**Borrows: the two ways a borrow is recorded.** `[borrow] &nums -> direct
argument 0 of total` is a call borrow. It lives until `total` returns, and no
actual of that call may move `nums`. `[loop-borrow] &boxes -> for iterable at
11:2` is a loop borrow. It lives until the loop ends, so the whole body may not
move `boxes`. They share one rule, a borrowed owner must stay alive until its
borrow ends, over two spans: one call, or one loop.

**The borrowed binder for an owned element, and why it is not the element.** `e :
borrow&own&int`. Binding `e` to the element itself (`own&int`) would make it a
second owner of something `boxes` still owns. So `e` is a borrow of the element:
it may be passed on (`readElem(e)`) or read through, never stored, returned, or
taken (`*e`). Over `nums` the binder in `total` is plain `int`, because copying an
`int` out of a sequence creates no second owner.

**Destruction: the plan.** `main` destroys `nums` and `boxes`, the named owners
still owned at its return. `part` gets no destroy in `main`, because it moved
to `size`. `boxes` is three allocations (the buffer and two `alloc`s) and one
destroy, which releases each element as an `own&int` and then the buffer. The
test `SOP D3: R9.1` and the handout replay `own/owned-elements` check a destroy
count.

**A pass I did not change, and why.** Rejecting `t = s; ... s[0]` is TOP's
use-after-move rule, unchanged. It is stated for every `Own` variable, never for
a type, so classifying sequences `Own` was enough to make it apply. Likewise the
unifier reports four of the six type rejections with no new code, because `Seq`
is an ordinary type constructor.

**A representation choice and its rejected alternative.** `Seq(T)` carries no
ownership mode. The alternative, making sequences references with a mode,
puts "borrowed" in two places (`borrow&Seq` and `Seq` in borrow mode), and it
treats as a mode a fact that is not one: a sequence value always owns its
buffer. See `SOLUTION-D3.md`.

**Tracing a requirement to a test.** R6.4 (the owner may not be moved while the
loop borrows it): `SOP D3: R6.4 the owner may not be moved while the loop
borrows it` asserts the diagnostic *is moved while the loop borrows it*. That
is the right thing to assert because it names the rule broken, not merely that
something failed. The same program also breaks the loop-body rule, and a test
asserting only failure would pass for the wrong reason.

**A bug a test exposed.** Closing `[]`'s type produced `μa.Seq(a)`, because the
fresh element variable collided with the name the solver gives the literal's
own variable. `--ptype` printed the right type for `s`, so the early tests
passed. Only the empty-literal check, which asks whether the expression's own
type has free variables, could see it. See `SOLUTION-D3.md`.

---

## The handout's other questions, briefly

- **Which check rejects each type rejection?**
  - `[1, addone]`, `s[s]`, `0 .. s` and `g(1, 2)` are mismatches, from the
    unifier (inherited).
  - `s = []` contradicts nothing but decides nothing. It is rejected by the
    empty-literal check after solving.
  - `x + t` in a lambda is not a type question at all. The symbol table rejects
    it.
- **Where do `#mk()` and `#(s[1:3])`'s sequences die?** Right after the `#`
  that uses them. Each has no name, and that `#` is its only use, so nothing
  can refer to it afterwards. They are listed as `temporary` sites, not
  counted.
- **Why does the element type change whether `size(s)` is accepted?** `size`
  frees `q : Seq(a)` at its exit without knowing `a`. That is harmless for
  `int` elements and leaks for `own&int` ones, so calls are held to `Copy`
  elements.
- **Why does TOP's move analysis already reject three sequence programs?** Its
  rules are stated for `Own` variables, and sequences are `Own`.
- **What do the loop and call rejections share, and what must be known about
  `&s[0]`?** Both say a borrowed owner must outlive its borrow. To apply it
  to `take(s, &s[0])` the compiler must know that `&s[0]` borrows `s`, the
  variable under the index.
- **Which checks reject the three owned-element programs?**
  - `x = s[0]` is a position rule (borrow checker).
  - `keep = e` is a position rule on the borrowed binder (borrow checker).
  - `s[0:1]` is a type read-off (`OwnershipTypeRules`). It cannot be defined
    for owned elements at all, because a slice copies them.
- **Why `&(*p)[0]` for owned elements but `(*p)[0]` for `int`?** Reaching an
  owned element by value would take it, so it must be lent. An `int` is
  copied.
