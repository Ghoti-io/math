#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-3.0-only
#
# Copyright (C) 2026 Corey Pennycuff
#
# This file is part of Ghoti.io Math.
#
# Ghoti.io Math is free software: you can redistribute it and/or modify it
# under the terms of the GNU Lesser General Public License version 3 as
# published by the Free Software Foundation.
"""Show that the sin/cos/tan checks fail on planted defects (CAP-1).

A test that has never been seen to fail may measure nothing.  For each defect
below, this builds a copy of src/elementary with one literal replacement
applied (the replacement must match exactly once and must change the file),
runs a test against the copy, and requires the test named with the plant to
fail.  The unplanted copy is the control: it must pass, which is what makes a
failure mean the defect and not the build.

The families:

  oracle   a defect of the library that changes results, caught by testTrig on the
           oracle's corpus (Trig.CorpusIsCorrectlyRounded unless another test is
           named)
  hash     that a changed result is seen by the committed corpus hash as well,
           which is what the cross-target gate uses
  bound    a defect that correct rounding hides, or nearly: a fast path less
           accurate than it claims is wrong for few arguments, and one that knows
           it is only slow.  Caught by the tests that hold each part to its
           derived error: testTrig_kernel (the table and the sums),
           testTrig_reduce (the three reductions) and testCorrect_rounding_trig (each
           path of each function, and the constants of the slow one)
  corpus   a defect in the oracle's data, not the library: a wrong answer, a
           truncated file and a missing file, which testTrig must refuse
           (the oracle test fails, it does not skip)

What is NOT planted, because no test can see it: one ulp of a low column of the
table, 2^-107 of the value it corrects.  (testTrig_kernel holds those columns to
2^-100, so a wrong or a zeroed one is seen.)

The probe the hash plant builds links the planted trig.o with the library's own
objects for the other functions (PLANT_OTHER_OBJS).  tools/check-planted-elem.py
does the same for atan2, exp, log, pow and hypot.

Run by `make check-planted` from the library directory, with the build's
compile and link flags in the PLANT_* environment variables; PLANT_JOBS plants are
built at a time.  PLANT_ONLY, a regular expression, keeps the plants whose name
matches it (for work on one of them; the gate never sets it).
"""

import math
import os
import re
import shlex
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

env = os.environ
work = Path(env["PLANT_WORK"])
cc = shlex.split(env["PLANT_CC"])
cflags = shlex.split(env["PLANT_CFLAGS"])
cxx = shlex.split(env["PLANT_CXX"])
ldflags = shlex.split(env["PLANT_LDFLAGS"])
cxx_include = shlex.split(env["PLANT_CXX_INCLUDE"])
test_obj = env["PLANT_TEST_OBJ"]
probe_cflags = shlex.split(env["PLANT_PROBE_CFLAGS"])
ld_path = env["PLANT_LD_PATH"]
other_objs = shlex.split(env["PLANT_OTHER_OBJS"])
SRC = Path("src/elementary")
CORPUS = Path("tests/corpus")
ORACLE_TEST = "Trig.CorpusIsCorrectlyRounded"
SOURCES = ("trig.c", "trig_tables.h", "trig_kernel_table.h", "cr_constants.h", "cr_driver.h", "elem_common.h", "fused_choice.h",
           "remaining_mp.h")
JOBS = int(env.get("PLANT_JOBS", "4"))
ONLY = env.get("PLANT_ONLY", "")

failures = []


def fail(msg):
    failures.append(msg)
    print("check-planted: FAIL: %s" % msg, file=sys.stderr)


def stage(name, patches):
    """Copy the sources, apply (file, old, new) patches, return the directory (or None)."""
    d = work / name
    d.mkdir(parents=True)
    for f in SOURCES:
        shutil.copy(SRC / f, d / f)
    for fname, old, new in patches:
        text = (d / fname).read_text()
        if text.count(old) != 1:
            fail("%s: '%s' matches %d times in %s, not once; the plant has rotted" %
                 (name, old, text.count(old), fname))
            return None
        (d / fname).write_text(text.replace(old, new))
        if (d / fname).read_text() == (SRC / fname).read_text():
            fail("%s: the replacement changed nothing" % name)
            return None
    return d


def variant(name, patches):
    """stage(), then build the library copy and link it with testTrig's object."""
    d = stage(name, patches)
    if d is None:
        return None
    r = subprocess.run(cc + cflags + ["-c", str(d / "trig.c"), "-o", str(d / "trig.o")],
                       capture_output=True, text=True)
    if r.returncode != 0:
        fail("%s: the planted library does not compile:\n%s" % (name, r.stderr))
        return None
    r = subprocess.run(cxx + ["-o", str(d / "testTrig"), test_obj, str(d / "trig.o")] + ldflags,
                       capture_output=True, text=True)
    if r.returncode != 0:
        fail("%s: the planted test does not link:\n%s%s" % (name, r.stdout, r.stderr))
        return None
    return d


def bound_variant(name, patches, source):
    """stage(), then build tests/unit/<source>, which includes trig.c, against the planted one; the
    library's own functions, which it calls as well, are linked from the planted trig.o."""
    d = stage(name, patches)
    if d is None:
        return None
    text = (Path("tests/unit") / source).read_text()
    inc = '#include "../../src/elementary/trig.c"'
    if text.count(inc) != 1:
        fail("%s: %s no longer includes trig.c by that name" % (name, source))
        return None
    (d / source).write_text(text.replace(inc, '#include "%s"' % (d / "trig.c").resolve()))
    for cmd in (cc + cflags + ["-c", str(d / "trig.c"), "-o", str(d / "trig.o")],
                cxx + cxx_include + ["-c", str(d / source), "-o", str(d / "test.o")],
                cxx + ["-o", str(d / "testBound"), str(d / "test.o"), str(d / "trig.o")] + ldflags):
        r = subprocess.run(cmd, capture_output=True, text=True)
        if r.returncode != 0:
            fail("%s: the planted %s does not build:\n%s%s" % (name, source, r.stdout, r.stderr))
            return None
    return d


def run_test(d, corpus_dir=None):
    e = dict(env)
    e["LD_LIBRARY_PATH"] = ld_path + (":" + e["LD_LIBRARY_PATH"] if e.get("LD_LIBRARY_PATH") else "")
    if corpus_dir is not None:
        e["GMATH_TRIG_CORPUS_DIR"] = str(corpus_dir)
    r = subprocess.run([str(d / "testTrig"), "--gtest_brief=1"], capture_output=True, text=True, env=e)
    failed = sorted(set(re.findall(r"\[\s*FAILED\s*\]\s+(Trig\.\w+)", r.stdout)))
    return r.returncode, failed, r.stdout


def expect_oracle_fails(name, patches, want=ORACLE_TEST):
    d = variant(name, patches)
    if d is None:
        return
    rc, failed, out = run_test(d)
    if rc == 0:
        fail("%s: testTrig passed with the defect planted" % name)
    elif want not in failed:
        fail("%s: testTrig failed (%s) but not %s:\n%s" % (name, failed, want, out[-1500:]))
    else:
        print("  ok   %-52s caught by %s" % (name, want))


def build_probe(d, extra=()):
    exe = d / "corpus-hash"
    r = subprocess.run(cc + probe_cflags + list(extra) + ["tools/corpus-hash.c", str(d / "trig.o")] + other_objs + shlex.split(os.environ["PLANT_DECIMAL_OBJS"]) + ["-o", str(exe), "-lm"],
                       capture_output=True, text=True)
    if r.returncode != 0:
        fail("%s: the probe does not build:\n%s" % (d.name, r.stderr))
        return None
    return exe


def hash_gate(exe, hash_file=CORPUS / "trig.hash"):
    r = subprocess.run(["tools/check-corpus-hash.sh", str(exe), str(CORPUS), str(hash_file)],
                       capture_output=True, text=True)
    return r.returncode, r.stdout + r.stderr


def expect_hash_fails(name, patches):
    d = variant(name, patches)
    if d is None:
        return
    exe = build_probe(d)
    if exe is None:
        return
    rc, out = hash_gate(exe)
    if rc == 0:
        fail("%s: the corpus hash gate passed with the defect planted" % name)
    elif "FAIL" not in out:
        fail("%s: the hash gate failed without saying FAIL:\n%s" % (name, out))
    else:
        print("  ok   %-52s caught by the corpus hash" % name)


def run_bound_test(d, only=None):
    e = dict(env)
    e["LD_LIBRARY_PATH"] = ld_path + (":" + e["LD_LIBRARY_PATH"] if e.get("LD_LIBRARY_PATH") else "")
    cmd = [str(d / "testBound"), "--gtest_brief=1"] + (["--gtest_filter=" + only] if only else [])
    r = subprocess.run(cmd, capture_output=True, text=True, env=e)
    failed = sorted(set(re.findall(r"\[\s*FAILED\s*\]\s+(\w+\.\w+)", r.stdout)))
    return r.returncode, failed, r.stdout


KERNEL = "test_trig_kernel.cpp"
REDUCE = "test_trig_reduce.cpp"
ROUNDING = "test_correct_rounding_trig.cpp"
SUITE = {KERNEL: "TrigKernel.", REDUCE: "TrigReduce.", ROUNDING: "CorrectRoundingTrig."}


def expect_bound_fails(name, patches, source, want):
    want = SUITE[source] + want
    d = bound_variant(name, patches, source)
    if d is None:
        return
    rc, failed, out = run_bound_test(d, want)
    if rc == 0 or want not in failed:
        fail("%s: %s did not fail with the defect planted (exit %d):\n%s" % (name, want, rc, out[-1500:]))
    else:
        print("  ok   %-52s caught by %s" % (name, want))


COLUMNS = ("sin_hi", "sin_lo", "cos_hi", "cos_lo")


def row_patch(k, col, how):
    """A (file, old, new) patch of table row k: column col one ulp up, or zero."""
    text = (SRC / "trig_kernel_table.h").read_text()
    m = re.search(r"^  /\* *%d \*/ \{(.*)\},$" % k, text, re.M)
    if m is None:
        fail("row %d of the table is not where the plant looks" % k)
        return ("trig_kernel_table.h", "", "")
    vals = [v.strip() for v in m.group(1).split(",")]
    i = COLUMNS.index(col)
    vals[i] = "0x0.0p+0" if how == "zero" else math.nextafter(float.fromhex(vals[i]), math.inf).hex()
    return ("trig_kernel_table.h", m.group(0), "  /* %3d */ {%s}," % (k, ", ".join(vals)))


shutil.rmtree(work, ignore_errors=True)
work.mkdir(parents=True)

print("check-planted")

# The control: the unplanted copy builds the same way, passes the oracle test
# and has the committed hash.
ctl = variant("control", [])
if ctl is not None:
    rc, failed, out = run_test(ctl)
    if rc != 0:
        fail("control: testTrig fails on the unplanted copy:\n%s" % out[-1500:])
    else:
        print("  ok   control: the unplanted copy passes testTrig")
    exe = build_probe(ctl)
    if exe is not None:
        rc, out = hash_gate(exe)
        if rc != 0:
            fail("control: the hash gate fails on the unplanted copy:\n%s" % out)
        else:
            print("  ok   control: the unplanted copy has the committed hash")

T = "trig_tables.h"
K = "trig_kernel_table.h"
N = "cr_constants.h"
D = "cr_driver.h"
C = "trig.c"
plants = []


def oracle(name, patches, want=ORACLE_TEST):
    plants.append((name, expect_oracle_fails, (name, patches, want)))


def bound(name, patches, source, want):
    plants.append((name, expect_bound_fails, (name, patches, source, want)))


# ----- defects that change results -----

oracle("reduction/skipped", [(C, "#define GMATH_PIO4 0x1.921fb54442d18p-1", "#define GMATH_PIO4 0x1p20")])
oracle("reduction/the half quadrant not taken back", [(C, "0x3ff0000000000000ull | f2) - 1.5;", "0x3ff0000000000000ull | f2) - 1.0;")])
oracle("reduction/only the first 96 bits of the turn kept", [(C, "  uint32_t top = t[6] + 0x20000000u;", "  t[3] = t[2] = 0;\n  uint32_t top = t[6] + 0x20000000u;")])
oracle("reduction/pi/2 low word dropped", [(C, "d.hi * GMATH_PIO2_LO + lo * GMATH_PIO2_HI", "lo * GMATH_PIO2_HI")])
oracle("reduction/a word of 2/pi wrong", [(T, "0x06492eeau", "0x06492eebu")])
oracle("quadrant/sign of the sine and cosine", [(C, "^ (((uint64_t)n & 2) << 62);", "^ (((uint64_t)n & 0) << 62);")])
oracle("quadrant/sign of the tangent", [(C, "*sign = rs ^ ((uint64_t)odd << 63);", "*sign = rs;")])
oracle("quadrant/sine loses the remainder's sign", [(C, "*sign = (rs & (odd - 1))", "*sign = (rs & (odd & 2))")])
oracle("quadrant/cosine one quadrant off", [(C, "gmath_trig_sin_fast(gmath_double(ab), 1, &sign, &err)", "gmath_trig_sin_fast(gmath_double(ab), 3, &sign, &err)")])
oracle("tiny/threshold 2^-20", [(C, "#define GMATH_TRIG_TINY 0x1p-27", "#define GMATH_TRIG_TINY 0x1p-20")])
oracle("tiny/threshold 2^-26", [(C, "#define GMATH_TRIG_TINY 0x1p-27", "#define GMATH_TRIG_TINY 0x1p-26")])
oracle("tiny/cosine raises nothing", [(C, "(void)gmath_cr_tiny(1.0); /* inexact */", "(void)0;")], "Trig.FlagsNextToZeroAreThoseOfTheRounding")
oracle("tiny/no flag for a subnormal", [(D, "(void)gmath_underflow(0);", "(void)0;")], "Trig.FlagsNextToZeroAreThoseOfTheRounding")
oracle("kernel/row off by one", [(C, "[gmath_bits(t) & (GMATH_TRIG_ROWS - 1)]", "[(gmath_bits(t) + 1) & (GMATH_TRIG_ROWS - 1)]")])
oracle("kernel/remainder tail dropped", [(C, " + l * (qh - ph * b)))", " + (l * 0.0) * (qh - ph * b)))")])
oracle("kernel/cosine with the sign of the sine", [(C, "uint64_t flip = odd << 63;", "uint64_t flip = 0 * odd;")])
oracle("kernel/quotient not corrected", [(C, "gmath_fast_two_sum(q, rest / den.hi)", "gmath_fast_two_sum(q, 0.0 * rest / den.hi)")])
oracle("kernel/quotient remainder's sign", [(C, "(num.lo - q * den.lo)", "(num.lo + q * den.lo)")])
for k, col in ((1, "sin_hi"), (37, "cos_hi"), (100, "sin_hi"), (150, "cos_hi"), (200, "sin_hi"), (0, "cos_hi")):
    oracle("table/row %d %s up one ulp" % (k, col), [row_patch(k, col, "up")])

# The limits of the fast reductions, set too high.
oracle("fast/limit 2^24 not 2^20", [(C, "#define GMATH_CW_LIMIT 0x1p20", "#define GMATH_CW_LIMIT 0x1p24")])
oracle("fast/limit 2^40 not 2^20", [(C, "#define GMATH_CW_LIMIT 0x1p20", "#define GMATH_CW_LIMIT 0x1p40")])
oracle("wide/limit 2^34 not 2^30", [(C, "#define GMATH_CW2_LIMIT 0x1p30", "#define GMATH_CW2_LIMIT 0x1p34")])
oracle("wide/limit 2^50 not 2^30", [(C, "#define GMATH_CW2_LIMIT 0x1p30", "#define GMATH_CW2_LIMIT 0x1p50")])

# Each function with its fast path trusted always, and with a slow path that is another
# function's.
for fn, slow, other in (("sin", "gmath_trig_sin_mp(x, 0)", "gmath_trig_sin_mp(x, 1)"),
                        ("cos", "gmath_trig_sin_mp(x, 1)", "gmath_trig_sin_mp(x, 0)"),
                        ("tan", "gmath_trig_tan_mp(x)", "rm_neg(gmath_trig_tan_mp(x))")):
    call = "return gmath_trig_slow_result(%s);" % slow
    oracle("path/%s trusts its fast path" % fn, [(C, call, "if (err < 0.0) " + call)])
    oracle("path/%s has a wrong slow path" % fn, [(C, call, "return gmath_trig_slow_result(%s);" % other)])
oracle("path/sin, slow, sign of the argument", [(C, "    n = -n & 3;", "    n = n & 3;")])
oracle("path/sin and cos, slow, sign of the quadrant", [(C, "return (n & 2) ? rm_neg(v) : v;", "return v;")])
oracle("path/tan, slow, sign of the quadrant", [(C, "(n & 1) ? rm_neg(rm_div(c, s))", "(n & 1) ? rm_div(c, s)")])

# ----- defects that only a bound shows -----

# The fast path: bounds claimed too small, and errors above the derived ones.
bound("bound/sin's too small", [(C, "z * 0x1p-49 + 0x1p-78", "z * 0x1p-52 + 0x1p-81")], ROUNDING, "SinFastPathStaysWithinItsBound")
bound("bound/cos's too small", [(C, "z * 0x1p-49 + 0x1p-78", "z * 0x1p-52 + 0x1p-81")], ROUNDING, "CosFastPathStaysWithinItsBound")
bound("bound/tan's too small", [(C, "z * 0x1p-48 + 0x1p-77", "z * 0x1p-52 + 0x1p-81")], ROUNDING, "TanFastPathStaysWithinItsBound")
bound("bound/table low columns not used, sin", [(C, "((pl + ql * b)", "((0.0 * pl + ql * b)")], ROUNDING, "SinFastPathStaysWithinItsBound")
bound("bound/tan ignores the denominator's low part", [(C, "(num.lo - q * den.lo)", "(num.lo - q * (0.0 * den.lo))")], ROUNDING, "TanFastPathStaysWithinItsBound")
ROWS = "EveryRowMeetsTheErrorBound"
bound("kernel/cos series one term short", [(C, "(1.0 / 24.0 + z * (-1.0 / 720.0))", "(1.0 / 24.0 + z * (-0.0 / 720.0))")], KERNEL, ROWS)
bound("kernel/sin series one term short", [(C, "(1.0 / 120.0 + z * (-1.0 / 5040.0))", "(1.0 / 120.0 + z * (-0.0 / 5040.0))")], KERNEL, ROWS)
bound("kernel/1/24 wrong in its 24th bit", [(C, "(1.0 / 24.0 + z", "(1.0 / 24.000001 + z")], KERNEL, ROWS)
bound("kernel/low part of the product dropped", [(C, "((s.lo + t.lo)", "((s.lo + 0.0 * t.lo)")], KERNEL, ROWS)
bound("kernel/row index not masked", [(C, "[gmath_bits(t) & (GMATH_TRIG_ROWS - 1)]", "[gmath_bits(t) & (4 * GMATH_TRIG_ROWS - 1)]")], KERNEL, "TheRowIndexIsInRangeForEveryReducedArgument")
ROW = "TableRowsMatchAnIndependentSeries"
bound("table/row 5 sin_lo zeroed", [row_patch(5, "sin_lo", "zero")], KERNEL, ROW)
bound("table/row 150 cos_lo zeroed", [row_patch(150, "cos_lo", "zero")], KERNEL, ROW)
bound("table/row 240 cos_hi up one ulp (unreachable)", [row_patch(240, "cos_hi", "up")], KERNEL, ROW)

# The reductions of the fast path: the parts of pi/2, the steps and the floors.
EVERY = "EveryBinadeAgreesAndIsTaken"
NEAR = "NearMultiplesOfPiOver2Agree"
FLOOR = "DeclinesUnderTheFloorAndTheExactReductionTakesOver"
bound("fast/P1 wrong in its last bit", [(T, "#define GMATH_CW_P1 0x1.921fb54400000p+0", "#define GMATH_CW_P1 0x1.921fb54480000p+0")], REDUCE, EVERY)
bound("fast/P2 wrong in its last bit", [(T, "#define GMATH_CW_P2 0x1.0b4611a600000p-34", "#define GMATH_CW_P2 0x1.0b4611a640000p-34")], REDUCE, EVERY)
bound("fast/P3 wrong in its 8th hex digit", [(T, "#define GMATH_CW_P3 0x1.3198a2e000000p-69", "#define GMATH_CW_P3 0x1.3198a2f000000p-69")], REDUCE, NEAR)
bound("fast/P4 dropped", [(T, "#define GMATH_CW_P4 0x1.b839a252049c1p-104", "#define GMATH_CW_P4 0x0p+0")], REDUCE, FLOOR)
bound("fast/tail t4 dropped from lo", [(C, "double lo = (a.lo + b.lo) - nd * GMATH_CW_P4;", "double lo = a.lo + b.lo;")], REDUCE, FLOOR)
bound("fast/floor 2^-62", [(C, "#define GMATH_CW_MIN_R 0x1p-55", "#define GMATH_CW_MIN_R 0x1p-62")], REDUCE, FLOOR)
WIDE = "WideEveryBinadeAgreesAndIsTaken"
WORST = "WideWorstCasesAboveTheFloorAgree"
bound("wide/Q1 wrong in its last bit", [(T, "#define GMATH_CW2_Q1 0x1.921fb40000000p+0", "#define GMATH_CW2_Q1 0x1.921fb00000000p+0")], REDUCE, WIDE)
bound("wide/Q2 wrong in its last bit", [(T, "#define GMATH_CW2_Q2 0x1.4442d00000000p-24", "#define GMATH_CW2_Q2 0x1.4442c00000000p-24")], REDUCE, WIDE)
bound("wide/Q3 wrong in its last bit", [(T, "#define GMATH_CW2_Q3 0x1.8469880000000p-48", "#define GMATH_CW2_Q3 0x1.8469800000000p-48")], REDUCE, WIDE)
bound("wide/Q4 wrong in its last bit", [(T, "#define GMATH_CW2_Q4 0x1.8cc5180000000p-72", "#define GMATH_CW2_Q4 0x1.8cc5100000000p-72")], REDUCE, WORST)
bound("wide/Q5 dropped", [(T, "#define GMATH_CW2_Q5 -0x1.fc8f8c0000000p-97", "#define GMATH_CW2_Q5 0x0p+0")], REDUCE, WORST)
bound("wide/Q6 dropped", [(C, "(c.lo - nd * GMATH_CW2_Q6)", "c.lo")], REDUCE, WORST)
bound("wide/step Q2 dropped", [(C, "double s2 = d - nd * GMATH_CW2_Q2;", "double s2 = d;")], REDUCE, WIDE)
bound("wide/tail e dropped from lo", [(C, "double lo = (a.lo + b.lo) + (c.lo - nd * GMATH_CW2_Q6);", "double lo = 0.0;")], REDUCE, WIDE)
EXACT = "TheExactReductionMeetsItsBound"
TURNS = "TheTurnsAreThoseOfTheWholeProduct"
bound("exact/window one word short", [(C, "    uint64_t low = m0 * g;", "    g = i == 0 ? 0 : g;\n    uint64_t low = m0 * g;")], REDUCE, EXACT)
bound("exact/window one bit off", [(C, "- 1075 + 62;", "- 1075 + 63;")], REDUCE, TURNS)
bound("exact/carry between the words dropped", [(C, "    carry = (low >> 32) + (sum >> 32);", "    carry = low >> 32;")], REDUCE, TURNS)
bound("exact/third piece of the fraction dropped", [(C, "  double lo = d.lo + d0;", "  double lo = d.lo + 0.0 * d0;")], REDUCE, EXACT)
bound("exact/half a quadrant not added", [(C, "  uint32_t top = t[6] + 0x20000000u;", "  uint32_t top = t[6];")], REDUCE, EXACT)
bound("exact/low half of the fraction dropped", [(C, "(d.hi * GMATH_PIO2_LO + lo * GMATH_PIO2_HI)", "(d.hi * GMATH_PIO2_LO + 0.0 * lo)")], REDUCE, EXACT)

# The slow path: series, window, coefficients and constants.
ADD = "SlowPathMeetsItsBoundByTheAdditionTheorem"
PI = "SlowPathMeetsItsBoundNextToMultiplesOfPi"
bound("slow/series six terms short", [(C, "for (unsigned i = 28; i > 0; --i)", "for (unsigned i = 22; i > 0; --i)")], ROUNDING, ADD)
bound("slow/window five words short", [(C, "#define GMATH_TRIG_WINDOW_MP 13", "#define GMATH_TRIG_WINDOW_MP 8")], ROUNDING, PI)
bound("slow/quadrant of a negative argument", [(C, "    n = -n & 3;", "    n = n & 3;")], ROUNDING, ADD)
bound("slow/quadrant not counted for the cosine", [(C, "int n = gmath_trig_reduce_mp(x, &r) + shift;", "int n = (gmath_trig_reduce_mp(x, &r) & 1) + shift;")], ROUNDING, ADD)
WORD = "EveryWordOfTwoOverPiIsRight"
bound("slow/last word of 2/pi rounded up", [(T, "0x14a06840u", "0x14a06841u")], ROUNDING, WORD)
bound("slow/a word deep in 2/pi wrong", [(T, "0x8a5292eau", "0x8a5292ebu")], ROUNDING, WORD)
bound("slow/pi/2 wrong in its last bit", [(N, "0x3b139b22u, 0x020bbea6u", "0x3b139b23u, 0x020bbea6u")], ROUNDING, "ThePiConstantsAreRight")
bound("slow/pi/2 wrong in its 200th bit, addition theorem", [(N, "0x3b139b22u, 0x020bbea6u", "0x3b139b22u, 0x030bbea6u")], ROUNDING, ADD)
bound("slow/test always satisfied", [(D, "return low == high;", "return low == high || e > 0;")], ROUNDING, "NearMidpointsTakeTheSlowPath")

if ONLY:
    plants = [p for p in plants if re.search(ONLY, p[0])]
    print("  PLANT_ONLY: %d plants" % len(plants))
else:
    for source in (KERNEL, REDUCE, ROUNDING):
        d = bound_variant("control-" + source, [], source)
        if d is not None:
            rc, failed, out = run_bound_test(d)
            if rc != 0:
                fail("control: %s fails on the unplanted copy:\n%s" % (source, out[-1500:]))
            else:
                print("  ok   control: the unplanted copy passes %s" % source)
    # A result one unit off, for one row of the table, moves the committed hash.
    plants.append(("hash", expect_hash_fails, ("hash/row 100 sin_hi up one ulp", [row_patch(100, "sin_hi", "up")])))
with ThreadPoolExecutor(max_workers=JOBS) as pool:
    for f in [pool.submit(fn, *args) for _, fn, args in plants]:
        f.result()

# Corpus-class defects: the oracle's data is wrong or missing.
def corpus_variant(name, edit):
    d = work / name
    shutil.copytree(CORPUS, d)
    edit(d)
    return d

def expect_corpus_refused(name, edit):
    d = corpus_variant("corpus-" + name, edit)
    rc, failed, out = run_test(ctl, d)
    if rc == 0:
        fail("corpus/%s: testTrig passed on a damaged corpus" % name)
    elif ORACLE_TEST not in failed:
        fail("corpus/%s: testTrig failed (%s) but not the oracle test" % (name, failed))
    else:
        print("  ok   %-52s refused by %s" % ("corpus/" + name, ORACLE_TEST))

def wrong_answer(d):
    lines = (d / "sin.corpus").read_text().split("\n")
    i = next(k for k, l in enumerate(lines) if not l.startswith("#") and l.strip() and k > 600)
    f = lines[i].split()
    f[1] = "%016x" % (int(f[1], 16) + 1)
    lines[i] = " ".join(f)
    (d / "sin.corpus").write_text("\n".join(lines))

def short_file(d):
    lines = (d / "cos.corpus").read_text().split("\n")
    (d / "cos.corpus").write_text("\n".join(lines[:200]) + "\n")

def missing_file(d):
    (d / "tan.corpus").unlink()

def empty_file(d):
    (d / "sin.corpus").write_text("# nothing\n")

if ctl is not None and not ONLY:
    # The control for these: the unplanted corpus, copied, passes.
    d = corpus_variant("corpus-control", lambda d: None)
    rc, failed, out = run_test(ctl, d)
    if rc != 0:
        fail("corpus control: a copy of the committed corpus fails testTrig:\n%s" % out[-1500:])
    else:
        print("  ok   control: a copy of the committed corpus passes testTrig")
    expect_corpus_refused("one wrong answer (1 ulp)", wrong_answer)
    expect_corpus_refused("truncated file", short_file)
    expect_corpus_refused("missing file", missing_file)
    expect_corpus_refused("empty file", empty_file)

    # The committed hash file: a changed hash, an emptied file and a missing one.
    exe = work / "control" / "corpus-hash"
    real_count = re.search(r"^count (\d+)", (CORPUS / "trig.hash").read_text(), re.M).group(1)
    for label, content in (("changed hash", "hash 0000000000000000\ncount %s\n" % real_count),
                           ("changed count", None),
                           ("emptied file", ""), ("missing file", False)):
        hf = work / ("hash-" + label.replace(" ", "-"))
        if content is False:
            hf = work / "no-such-hash-file"
        elif content is None:
            real = (CORPUS / "trig.hash").read_text()
            hf.write_text(re.sub(r"count \d+", "count 1", real))
        else:
            hf.write_text(content)
        rc, out = hash_gate(exe, hf)
        if rc == 0:
            fail("hash file/%s: the gate passed" % label)
        else:
            print("  ok   %-52s refused by check-corpus-hash" % ("hash file/" + label))

# The skip rule of the fresh-sample check: with no container engine it skips
# loudly (exit 3), and GHOTI_ORACLE_REQUIRED=1 makes the same situation a
# failure (exit 1).  Never a quiet pass.
for required, want_rc, label in (("", 3, "skips loudly without the engine"),
                                 ("1", 1, "fails when the oracle is required")):
    e = dict(env)
    e["GHOTI_CONTAINER_ENGINE"] = "/nonexistent/engine"
    e.pop("GHOTI_ORACLE_REQUIRED", None)
    if required:
        e["GHOTI_ORACLE_REQUIRED"] = required
    r = subprocess.run([sys.executable, "tools/oracle/oracle.py", "fresh", "--out",
                        str(work / "fresh-never"), "--seed", "1"], capture_output=True, text=True, env=e)
    if r.returncode != want_rc or ("SKIPPED" not in r.stderr if want_rc == 3 else "UNAVAILABLE" not in r.stderr):
        fail("oracle fresh sample %s: exit %d (want %d): %s" % (label, r.returncode, want_rc, r.stderr.strip()))
    else:
        print("  ok   %-52s oracle.py fresh %s" % ("oracle/" + ("required" if required else "optional"), label))

if failures:
    print("check-planted: %d failure(s)" % len(failures), file=sys.stderr)
    sys.exit(1)
print("check-planted: every planted defect is caught, and the control passes")
