#!/usr/bin/env python3
"""Run every program in the Deliverable 3 handout through topc and compare.

The handout gives the semantics as listings produced by the reference
implementation. This replays each one through this build of topc with the
same flags and checks what the handout shows:

  - accepted programs pass (--pownership is the full semantic check), and
    each line of the handout's view appears in topc's output, with the source
    positions that decorate type variables removed exactly as the handout
    removed them;
  - rejected programs fail with a semantic error, and the diagnostic says
    what the handout says the rejection is for.

Usage: python3 test/system/sop_d3_handout.py [path/to/topc]
"""

import os
import re
import subprocess
import sys
import tempfile

TOPC = sys.argv[1] if len(sys.argv) > 1 else "build/src/topc"

# (name, program, flags, expected) where expected is either
#   ("accept", [lines that must appear in the output])
#   ("reject", [substrings that must appear in the diagnostic])
CASES = [
    # ---- Types: what the new constructs infer -----------------------------
    ("types/locals", """main() { var s, t, x, u, n;
  s = [1, 2, 3]; t = [[1, 2], [3]];
  x = s[0]; u = s[0:2]; n = #u; return x + n; }""", ["--ptype"],
     ("accept", ["n : int", "s : Seq(int)", "t : Seq(Seq(int))",
                 "u : Seq(int)", "x : int"])),
    ("types/get-len", """get(s, i) { return s[i]; }
len(s) { return #s; }
main() { return 0; }""", ["--ptype"],
     ("accept", ["get : (Seq(α<s[i]>),int) -> α<s[i]>",
                 "len : (Seq(α<#s>)) -> int"])),
    ("types/range-lambda", """apply(f, v) { return f(v); }
main() { var g, i, acc; acc = 0;
  for (i : 0 .. 3) { acc = acc + i; }
  g = (x) => x + 1; return apply(g, 41) + acc; }""", ["--ptype"],
     ("accept", ["apply : ((α<v>) -> α<f(v)>,α<v>) -> α<f(v)>",
                 "main : () -> int",
                 "Lambdas : {", "(x) => (x + 1) @4:6 : (int) -> int",
                 "acc : int", "g : (int) -> int", "i : int",
                 "Params for lambda (x) => (x + 1) @4:6 : {", "x : int"])),
    ("types/reject-heterogeneous", """addone(x) { return x + 1; }
main() { var s; s = [1, addone]; return 0; }""", ["--pownership"],
     ("reject", ["Cannot unify int with"])),
    ("types/reject-empty", "main() { var s; s = []; return 0; }",
     ["--pownership"],
     ("reject", ["nothing determines the element type"])),
    ("types/reject-index", "main() { var s, x; s = [1, 2]; x = s[s]; return x; }",
     ["--pownership"], ("reject", ["Cannot unify Seq("])),
    ("types/reject-range-bound",
     "main() { var s, i; s = [1]; for (i : 0 .. s) { } return 0; }",
     ["--pownership"], ("reject", ["Cannot unify Seq("])),
    ("types/reject-arity", "main() { var g; g = (x) => x + 1; return g(1, 2); }",
     ["--pownership"], ("reject", ["Cannot unify (", "with ("])),
    ("types/reject-capture",
     "main() { var g, t; t = 1; g = (x) => x + t; return 0; }",
     ["--pownership"], ("reject", ["t is not in scope inside the lambda"])),

    # ---- Ownership: who owns a sequence, and who releases it --------------
    ("own/literal", "main() { var s; s = [1, 2, 3]; return s[0]; }",
     ["--pownership"],
     ("accept", ["[ownership-result]", "function main : Copy",
                 "local main.s : Own", "[destruction-summary]",
                 "main : 1 destroy"])),
    ("own/owned-elements", "main() { var s; s = [alloc 1, alloc 2]; return 0; }",
     ["--pownership"], ("accept", ["local main.s : Own", "main : 1 destroy"])),
    ("own/slice", "main() { var s, u; s = [1,2,3]; u = s[0:2]; return s[0] + u[0]; }",
     ["--pownership"],
     ("accept", ["local main.s : Own", "local main.u : Own",
                 "main : 2 destroys"])),
    ("own/unnamed", """mk() { return [4, 5, 6]; }
main() { var s; s = [1, 2, 3]; return #mk() + #(s[1:3]); }""", ["--pownership"],
     ("accept", ["local main.s : Own", "mk : 0 destroys", "main : 1 destroy"])),
    ("own/by-value", """size(q) { return #q; }
main() { var s, n; s = [1, 2, 3]; n = size(s); return n; }""",
     ["--pownership", "--constraint"],
     ("accept", ["local main.s : Own", "local size.q : Own",
                 "size : 1 destroy", "main : 0 destroys",
                 "[ownership-constraints]",
                 "[move] 2:1 move s (ownership moved via function argument)"])),
    ("own/reject-generic-drop", """size(q) { return #q; }
main() { var s, n; s = [alloc 1, alloc 2]; n = size(s); return n; }""",
     ["--pownership"],
     ("reject", ["owned sequence passed by value to formal 'q' of 'size' on "
                 "line 2: the callee does not know the element type, so its "
                 "elements would never be freed; pass a borrow (&s) or return "
                 "the sequence"])),
    ("own/repair-borrow", """size(p) { return #*p; }
main() { var s, n; s = [alloc 1, alloc 2]; n = size(&s); return n; }""",
     ["--pownership"],
     ("accept", ["local main.s : Own", "local size.p : Copy",
                 "size : 0 destroys", "main : 1 destroy"])),
    ("own/repair-return", """pass(q) { return q; }
main() { var s, t, n; s = [alloc 1, alloc 2]; t = pass(s); n = #t;
  return n - 2; }""", ["--pownership"],
     ("accept", ["local main.s : Own", "local main.t : Own",
                 "pass : 0 destroys", "main : 1 destroy"])),
    ("own/reject-use-after-move",
     "main() { var s, t, x; s = [1, 2]; t = s; x = s[0]; return x; }",
     ["--pownership"], ("reject", ["variable 's' used after move"])),
    ("own/reject-overwrite", "main() { var s; s = [1, 2]; s = [3, 4]; return 0; }",
     ["--pownership"], ("reject", ["variable 's' assigned while still owned"])),
    ("own/reject-one-path", """size(q) { return #q; }
main() { var s, r, n; s = [1, 2]; n = 1; r = 0;
  if (n > 0) { r = size(s); } return r; }""", ["--pownership"],
     ("reject", ["one path leaves it Moved and the other leaves it Owned"])),

    # ---- Elements, iteration, and borrows ---------------------------------
    ("iter/borrowed", """main() { var s, e, acc; s = [1, 2, 3]; acc = 0;
  for (e : &s) { acc = acc + e; } return acc + #s; }""", ["--pownership"],
     ("accept", ["local main.e : Copy", "local main.s : Own",
                 "main : 1 destroy"])),
    ("iter/total-types", """total(q) { var e, acc; acc = 0; for (e : q) { acc = acc + e; } return acc; }
main() { var s; s = [1, 2, 3]; return total(&s) + #s; }""", ["--ptype"],
     ("accept", ["main : () -> int", "total : (borrow&Seq(int)) -> int"])),
    ("iter/total-ownership", """total(q) { var e, acc; acc = 0; for (e : q) { acc = acc + e; } return acc; }
main() { var s; s = [1, 2, 3]; return total(&s) + #s; }""", ["--pownership"],
     ("accept", ["local main.s : Own", "local total.e : Copy",
                 "local total.q : Copy"])),
    ("iter/read-through", """len2(p) { return #*p; }
first(p) { return (*p)[0]; }
main() { var s; s = [5, 6, 7]; return len2(&s) + first(&s); }""", ["--ptype"],
     ("accept", ["len2 : (borrow&Seq(α<#(*p)>)) -> int",
                 "first : (borrow&Seq(α<(*p)[0]>)) -> α<(*p)[0]>"])),
    ("iter/reject-owned-iterable",
     "main() { var s, e, acc; s = [1, 2]; acc = 0; for (e : s) { acc = acc + e; } return acc; }",
     ["--pownership"], ("reject", ["Cannot unify Seq(", "with borrow&Seq("])),
    ("iter/reject-loop-move",
     "main() { var s, e, t; s = [1, 2]; for (e : &s) { t = s; } return 0; }",
     ["--pownership"], ("reject", ["s' is moved while the loop borrows it"])),
    ("iter/reject-call-move", """take(x, q) { return #x; }
main() { var s, n; s = [1, 2]; n = take(s, &s[0]); return n; }""",
     ["--pownership"], ("reject", ["s' is moved while the call", "borrows it"])),
    ("elem/reject-take-owned",
     "main() { var s, x; s = [alloc 1, alloc 2]; x = s[0]; return 0; }",
     ["--pownership"],
     ("reject", ["an owned element may not be taken by value; borrow it (&s[0])"])),
    ("elem/reject-store-binder",
     "main() { var s, e, keep; s = [alloc 1]; for (e : &s) { keep = e; } return 0; }",
     ["--pownership"],
     # Deliverable 4 revised the binder of owned elements to the element's
     # own type (an alias, lent as &e); see REQUIREMENTS4.md R6.2.
     ("reject", ["is a loop binder over owned elements"])),
    ("elem/reject-owned-slice",
     "main() { var s, u; s = [alloc 1, alloc 2]; u = s[0:1]; return 0; }",
     ["--pownership"],
     ("reject", ["a copying slice would duplicate owned elements"])),
    ("elem/readElem-index", """readElem(p) { return **p; }
main() { var s, x; s = [alloc 1, alloc 2]; x = readElem(&s[0]); return x; }""",
     ["--pownership"], ("accept", ["main : 1 destroy"])),
    ("elem/readElem-loop-types", """readElem(p) { return **p; }
main() { var s, e, acc; s = [alloc 1, alloc 2]; acc = 0;
  for (e : &s) { acc = acc + readElem(&e); } return acc; }""", ["--ptype"],
     ("accept", ["e : own&int"])),
    ("elem/readElem-loop", """readElem(p) { return **p; }
main() { var s, e, acc; s = [alloc 1, alloc 2]; acc = 0;
  for (e : &s) { acc = acc + readElem(&e); } return acc; }""", ["--pownership"],
     ("accept", ["main : 1 destroy"])),
    ("elem/firstOwn", """readOne(q) { return **q; }
firstOwn(p) { return readOne(&(*p)[0]); }
main() { var s; s = [alloc 1, alloc 2]; return firstOwn(&s) - 1; }""",
     ["--pownership"], ("accept", ["main : 1 destroy"])),
    ("borrow/provenance-direct", """readElem(p) { return **p; }
main() { var s, x; s = [alloc 1, alloc 2]; x = readElem(&s[0]); return x; }""",
     ["--pborrow", "--constraint"],
     ("accept", ["[borrow] 2:56 &s[0] -> approved; direct argument 0 of readElem"])),
    ("borrow/provenance-loop", """readElem(p) { return **p; }
main() { var s, e, acc; s = [alloc 1, alloc 2]; acc = 0;
  for (e : &s) { acc = acc + readElem(&e); } return acc; }""",
     ["--pborrow", "--constraint"],
     ("accept", ["[loop-borrow] 3:11 &s -> approved; for iterable at 3:2"])),
]

# The handout drops the source positions that decorate type variables:
# α<s[i]@1:19> is shown as α<s[i]>.
POSITION = re.compile(r"@\d+:\d+(?=>)")


def run(program, flags):
    with tempfile.NamedTemporaryFile("w", suffix=".sop", delete=False) as f:
        f.write(program + "\n")
        path = f.name
    try:
        proc = subprocess.run([TOPC, *flags, path], capture_output=True,
                              text=True)
        return proc.returncode, proc.stdout, proc.stderr
    finally:
        os.unlink(path)


def main():
    failures = 0
    for name, program, flags, (verdict, expected) in CASES:
        code, out, err = run(program, flags)
        text = POSITION.sub("", out) if verdict == "accept" else err
        problems = []
        if verdict == "accept" and code != 0:
            problems.append("rejected: " + err.strip().splitlines()[0])
        if verdict == "reject" and code == 0:
            problems.append("accepted, expected a rejection")
        for line in expected:
            if line not in text:
                problems.append("missing: " + line)
        status = "ok  " if not problems else "FAIL"
        print(f"{status} {name}")
        for p in problems:
            print(f"       {p}")
        failures += bool(problems)
    print(f"\n{len(CASES) - failures}/{len(CASES)} handout listings reproduced")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
