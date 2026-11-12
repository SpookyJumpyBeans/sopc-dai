#!/usr/bin/env python3
"""Run every program in the Deliverable 4 handout and compare with its runs.

Each listing is built with bin/build.sh twice, plainly and with --san, and
run with each command line the handout shows. A run passes when its stdout is
the handout's, its exit status is the handout's (255 for a failing run), and,
under --san with leak detection, the sanitizer prints nothing.

The wording of a run-time error is ours to choose (REQUIREMENTS4 R0.2): where
the handout shows its error line, any line starting "[error] Error: " in the
same position passes. A second group of programs goes beyond the handout:
closures, unnamed sequences whose elements are still in use, sums holding
sequences, and the ends of the integer range.

Usage: TOPCLANG=/path/to/clang python3 test/system/sop_d4_handout.py [name ...]
(from the repository root, after building; TOPDIR overrides the root).
"""
import os, subprocess, sys, tempfile

ERR = "[error] Error: Execution error, code: -1"

def out(*vals):
    return [f"Program output: {v}" for v in vals]

# name -> (source, [(args, expected_lines, expected_status)])
CASES = {
 "seq-basic": ("""main() { var s;
  s = [10, 20, 30];
  output #s; output s[0]; output s[2];
  return s[1]; }""", [([], out(3, 10, 30, 20), 0)]),
 "seq-nested": ("""rowlen(r) { return #*r; }
cell(r, j) { return (*r)[j]; }
main() { var t;
  t = [[1, 2], [3]];
  output #t; output rowlen(&t[0]); output cell(&t[1], 0);
  return 0; }""", [([], out(2, 2, 3, 0), 0)]),
 "seq-index": ("main(i) { var s; s = [10, 20, 30]; return s[i]; }",
   [(["0"], out(10), 0), (["2"], out(30), 0), (["3"], [ERR], 255), (["-1"], [ERR], 255)]),
 "seq-index-midway": ("""main(i) { var s; s = [10, 20, 30];
  output s[0]; output s[i]; output s[2];
  return 0; }""", [(["1"], out(10, 20, 30, 0), 0), (["5"], out(10) + [ERR], 255)]),
 "top-division": ("main(d) { output 1; return 10 / d; }",
   [(["0"], out(1) + ["[error] Error: division by zero on line 1"], 255)]),
 "seq-slice": ("""main() { var s, a, b, c, d;
  s = [1, 2, 3, 4, 5];
  a = s[1:3]; b = s[:2]; c = s[3:]; d = s[2:2];
  output #a; output a[0]; output a[1];
  output #b; output #c; output c[0]; output #d;
  return #s; }""", [([], out(2, 2, 3, 2, 2, 4, 0, 5), 0)]),
 "seq-slice-bounds": ("main(lo, hi) { var s, u; s = [1, 2, 3]; u = s[lo:hi]; return #u; }",
   [(["0", "3"], out(3), 0), (["1", "1"], out(0), 0), (["2", "1"], [ERR], 255),
    (["0", "4"], [ERR], 255), (["-1", "2"], [ERR], 255)]),
 "seq-slice-copy": ("""set(p, v) { *p = v; return 0; }
main() { var s, u, z;
  s = [1, 2, 3]; u = s[0:2];
  z = set(&s[0], 99);
  output s[0]; output u[0];
  return 0; }""", [([], out(99, 1, 0), 0)]),
 "range": ("""main() { var i;
  for (i : 0 .. 3) { output i; }
  output 100;
  for (i : 0 .. 10 by 3) { output i; }
  output 200;
  for (i : 5 .. 0 by -2) { output i; }
  output 300;
  for (i : 5 .. 0) { output i; }
  output 400;
  for (i : 3 .. 3) { output i; }
  return i; }""", [([], out(0, 1, 2, 100, 0, 3, 6, 9, 200, 5, 3, 1, 300, 400, 1), 0)]),
 "range-step": ("main(k) { var i, n; n = 0; for (i : 0 .. 4 by k) { n = n + 1; } return n; }",
   [(["1"], out(4), 0), (["2"], out(2), 0), (["-1"], out(0), 0), (["0"], [ERR], 255)]),
 "range-mutate": ("""main() { var i, n, c; n = 3; c = 0;
  for (i : 0 .. n) { n = n + 1; c = c + 1; }
  output c;
  for (i : 0 .. 5) { i = i + 10; output i; }
  return n; }""", [([], out(3, 10, 11, 12, 13, 14, 6), 0)]),
 "range-binder-after": ("""main() { var i; i = 42;
  for (i : 0 .. 3) { }
  output i;
  for (i : 7 .. 3) { }
  return i; }""", [([], out(2, 2), 0)]),
 "range-max": ("""main() { var i, n; n = 0;
  for (i : 9223372036854775806 .. 9223372036854775807 by 2) { n = n + 1; }
  return n; }""", [([], out(1), 0)]),
 "eval-order": ("""f(n) { output n; return n; }
main() { var s, i, t, x;
  s = [f(1), f(2), f(3)];
  output 100;
  x = s[f(0)];
  output 200;
  for (i : f(0) .. f(2) by f(1)) { output 50; }
  output 300;
  t = s[f(1):f(3)];
  return #t; }""", [([], out(1, 2, 3, 100, 0, 200, 0, 2, 1, 50, 50, 300, 1, 3, 2), 0)]),
 "borrow-iter": ("""grid(n) { return [[n, n], [n + 1]]; }
rowsum(r) { var e, a; a = 0; for (e : r) { a = a + e; } return a; }
main() { var g, r, tot; g = grid(5); tot = 0;
  for (r : &g) { tot = tot + rowsum(&r); }
  return tot; }""", [([], out(16), 0)]),
 "borrow-iter-own": ("""mk(n) { return [alloc n, alloc n + 1]; }
rd(p) { return **p; }
main() { var s, t, e, acc;
  s = mk(1); t = s; acc = 0;
  for (e : &t) { acc = acc + rd(&e); }
  return acc + #t; }""", [([], out(5), 0)]),
 "lambda": ("""apply(f, v) { return f(v); }
adder() { return (x) => x + 10; }
main() { var g, h, fs;
  g = (x) => x * 2;
  h = adder();
  output apply(g, 4); output h(1); output ((a, b) => a - b)(9, 4);
  fs = [g, h];
  output fs[1](5);
  return 0; }""", [([], out(8, 11, 5, 15, 0), 0)]),
 "fold": ("""fold(s, acc, f) { var e; for (e : s) { acc = f(acc, e); } return acc; }
main() { var s; s = [1, 2, 3, 4];
  output fold(&s, 0, (a, b) => a + b);
  output fold(&s, 1, (a, b) => a * b);
  return #s; }""", [([], out(10, 24, 4), 0)]),
 "mem-returned": ("mk() { return [1, 2, 3]; }\nmain() { var s; s = mk(); return #s; }", [([], out(3), 0)]),
 "mem-moved": ("main() { var s, t; s = [1, 2, 3]; t = s; return #t; }", [([], out(3), 0)]),
 "mem-nested": ("""main() { var m, r, e, acc; m = [[1, 2], [3, 4]]; acc = 0;
  for (r : &m) { for (e : &r) { acc = acc + e; } }
  return acc; }""", [([], out(10), 0)]),
 "mem-copied": ("main() { var s, u; s = [1, 2, 3]; u = s[:]; return #s + #u; }", [([], out(6), 0)]),
 "mem-unnamed": ("mk() { return [4, 5, 6]; }\nmain() { var s; s = [1, 2, 3]; return #mk() + #(s[1:3]) + [7, 8, 9][0]; }",
   [([], out(12), 0)]),
 "mem-slice-unnamed": ("main() { var x; x = [1, 2, 3][0:2]; return #x; }", [([], out(2), 0)]),
 "mem-return-order": ("main() { var s; s = [1, 2, 3]; return s[0] + #s; }", [([], out(4), 0)]),
 "seq-equal": ("""sEq(p, q) { var eq, i;
  eq = #*p == #*q;
  if (eq) { for (i : 0 .. #*p) { if (eq) { eq = (*p)[i] == (*q)[i]; } } }
  return eq; }
main() { var s, u, t, d, e;
  s = [1, 2, 3]; u = s[:]; t = s[0:2]; d = [1, 2, 4]; e = [9, 2, 3];
  if (sEq(&s, &u) == 0) error 1;
  if (sEq(&s, &t)) error 2;
  if (sEq(&t, &s)) error 3;
  if (sEq(&s, &d)) error 4;
  if (sEq(&s, &e)) error 5;
  return 0; }""", [([], out(0), 0)]),
 "smallest": ("main() { var s; s = [1]; return #s; }", [([], out(1), 0)]),
 # ---- beyond the handout ----
 "x-closure": ("main() { var f, g; f = (x) => (y) => x + y; g = f(1); return g(2); }", [([], out(3), 0)]),
 "x-closure-imm": ("main() { return ((x) => ((y) => x + y)(10))(1); }", [([], out(11), 0)]),
 "x-closure-apply": ("apply(f, v) { return f(v); }\nmain() { var mk; mk = (a) => (b) => a * b; output apply(mk(6), 7); return apply((z) => z + 1, 1); }",
   [([], out(42, 2), 0)]),
 "x-closure3": ("main() { var f; f = (a) => (b) => (c) => a * 100 + b * 10 + c; return f(1)(2)(3); }", [([], out(123), 0)]),
 "x-temp-borrow-elem": ("mk() { return [1, 2]; }\nrd(p) { return *p; }\nmain() { var x; x = rd(&mk()[1]); return x; }", [([], out(2), 0)]),
 "x-temp-len-elem": ("mk() { return [[1, 2], [3]]; }\nmain() { var x; x = #(mk()[0]); return x; }", [([], out(2), 0)]),
 "x-temp-index-elem": ("mk() { return [[1, 2], [3]]; }\nmain() { var x; x = mk()[1][0]; return x; }", [([], out(3), 0)]),
 "x-temp-deref-elem": ("mk() { return [alloc 4]; }\nmain() { var x; x = *(mk()[0]); return x; }", [([], out(4), 0)]),
 "x-while-temp": ("mk() { return [1, 2]; }\nmain() { var n; n = 0; while (#mk() > n) { n = n + 1; } return n; }", [([], out(2), 0)]),
 "x-if-temp": ("mk() { return [1, 2]; }\nmain() { var n; n = 0; if (#mk() > 1) { n = 5; } else { n = 6; } return n; }", [([], out(5), 0)]),
 "x-sum-seq": ("type T = Leaf | Node(s);\nmain() { var t, n; t = Node([1, 2, 3]); n = 0; case t of { Leaf -> n = 0; Node(s) -> n = #s; } return n; }", [([], out(3), 0)]),
 "x-sum-seq-wild": ("type T = Leaf | Node(s);\nmain() { var t, n; t = Node([alloc 1, alloc 2]); n = 0; case t of { Leaf -> n = 0; Node(_) -> n = 7; } return n; }", [([], out(7), 0)]),
 "x-sum-seq-kept": ("type T = Leaf | Node(s);\nmain() { var t; t = Node([[1], [2, 3]]); return 0; }", [([], out(0), 0)]),
 "x-seq-of-sums": ("type L = N | C(v);\nmain() { var s; s = [C(alloc 1), N]; return #s; }", [([], out(2), 0)]),
 "x-nested-own": ("rd(p) { return **p; }\nmain() { var m, r, e, acc; m = [[alloc 1], [alloc 2, alloc 3]]; acc = 0;\n for (r : &m) { for (e : &r) { acc = acc + rd(&e); } } return acc; }", [([], out(6), 0)]),
 "x-empty": ("main() { var s, x; s = []; x = 0; if (#s > 0) { x = s[0]; } return #s + x; }", [([], out(0), 0)]),
 "x-iter-empty2": ("main() { var s, e, n; s = [1]; n = 0; e = 9; for (e : &s) { n = n + 1; } return e + n; }", [([], out(2), 0)]),
 "x-pass-return": ("pass(q) { return q; }\nmain() { var s, t; s = [1, 2]; t = pass(s); return #t; }", [([], out(2), 0)]),
 "x-consume": ("size(q) { return #q; }\nmain() { var s; s = [1, 2]; return size(s); }", [([], out(2), 0)]),
 "x-range-min": ("main() { var i, n; n = 0; for (i : 0 - 9223372036854775807 .. 0 - 9223372036854775807 - 1 by 0 - 2) { n = n + 1; } return n; }", [([], out(1), 0)]),
 "x-range-desc": ("main() { var i, n; n = 0; for (i : 10 .. 0 - 1 by 0 - 5) { output i; } return i; }", [([], out(10, 5, 0, 0), 0)]),
 "x-slice-slice": ("main() { var s; s = [1, 2, 3, 4]; output s[1:3][1]; return #(s[1:4][0:2]); }", [([], out(3, 2), 0)]),
 "x-lambda-seq": ("main() { var f; f = (n) => #[n, n, n]; return f(3); }", [([], out(3), 0)]),
 "x-range-temp": ("mk() { return [1, 2, 3]; }\nmain() { var i, n; n = 0; for (i : 0 .. #mk()) { n = n + i; } return n; }", [([], out(3), 0)]),
 "x-elem-borrow-iter": ("main() { var t, e, a; t = [[1, 2], [3, 4, 5]]; a = 0; for (e : &t[1]) { a = a + e; } return a; }", [([], out(12), 0)]),
 "x-mixed-calls": ("inc(n) { return n + 1; }\nmain() { var f, g, k; f = inc; g = (x) => (y) => x + y; k = g(1); return f(1) + k(1) + inc(0); }", [([], out(5), 0)]),
 "x-seq-fun-vals": ("inc(n) { return n + 1; }\nmain() { var fs, t; fs = [inc, (x) => x * 3]; t = 0; return fs[0](1) + fs[1](2); }", [([], out(8), 0)]),
 "x-row-index-oob": ("cell(r, j) { return (*r)[j]; }\nmain(j) { var t; t = [[1, 2], [3]]; return cell(&t[1], j); }",
   [(["0"], out(3), 0), (["1"], [ERR], 255)]),
 "x-big-literal": ("main() { var s, e, a; s = [1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16]; a = 0; for (e : &s) { a = a + e; } return a; }", [([], out(136), 0)]),
 "x-shadow-fn": ("inc(n) { return n + 1; }\nmain() { var f; f = (inc) => inc * 2; return f(5); }", [([], out(10), 0)]),
}

def main():
    here = os.path.dirname(os.path.abspath(__file__))
    root = os.environ.get("TOPDIR", os.path.normpath(os.path.join(here, "../..")))
    env_build = dict(os.environ, TOPDIR=root)
    only = sys.argv[1:]
    work = tempfile.mkdtemp(prefix="d4-")
    fails = 0
    runs_checked = 0
    for name, (src, runs) in CASES.items():
        if only and name not in only:
            continue
        path = os.path.join(work, name + ".top")
        open(path, "w").write(src + "\n")
        for san in (False, True):
            flags = ["--san"] if san else []
            b = subprocess.run([root + "/bin/build.sh", *flags, path], cwd=work,
                               capture_output=True, text=True, env=env_build)
            if b.returncode != 0:
                print(f"FAIL {name}{' san' if san else ''}: build\n{b.stdout}{b.stderr}")
                fails += 1
                break
            for args, exp, status in runs:
                env = dict(os.environ, ASAN_OPTIONS="detect_leaks=1")
                r = subprocess.run([os.path.join(work, name), *args], cwd=work,
                                   capture_output=True, text=True, env=env)
                got = r.stdout.splitlines()
                # The wording of a run-time error is ours (a non-goal): match
                # only that the program reports an error in that position.
                if exp and exp[-1] == ERR and got and got[-1].startswith("[error] Error: "):
                    got = got[:-1] + [ERR]
                runs_checked += 1
                bad = []
                if got != exp: bad.append(f"stdout {got} != {exp}")
                if r.returncode != status: bad.append(f"status {r.returncode} != {status}")
                if san and ("Sanitizer" in r.stderr): bad.append("sanitizer:\n" + r.stderr[:3000])
                if bad:
                    fails += 1
                    print(f"FAIL {name}{' san' if san else ''} {args}: " + "; ".join(bad))
    print(f"{runs_checked - fails}/{runs_checked} runs reproduced "
          f"({len(CASES)} programs, each built plain and with --san)")
    sys.exit(1 if fails else 0)


if __name__ == "__main__":
    main()
