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
"""Show that the atan2/exp/log/pow/hypot checks fail on planted defects (CAP-1).

exp stands for exp and expm1, log for log, log1p, log2 and log10, atan2 for asin, acos,
atan and atan2; the hyperbolic functions and their inverses (binary64) are in exp_log.c too.  explog.c, which
holds gmath_exp2 and the float functions, has checks of its own
(check-planted-exp2, -expf, -logf and others); here its tables and its polynomial
are planted.

The companion of check-planted.py for src/elementary/exp_log.c, explog.c,
atan2.c and hypot.c.  A test that has never been seen to fail may measure nothing.  For
each defect below, this builds a copy of src/elementary with one literal
replacement applied (the replacement must match exactly once and must change
the file), links the copy with testElementary's object, and requires the check
named for it to fail.  The unplanted copy is the control: it must pass, which is
what makes a failure mean the defect and not the build.

Six families:

  rounding a defect in a path of the correctly rounded functions, caught by
           testCorrect_rounding or, for the inverse trigonometric functions,
           testCorrect_rounding_inverse, for sinh, cosh, tanh, asinh, acosh
           and atanh testCorrect_rounding_hyperbolic, and for cbrt and hypot
           testCorrect_rounding_roots (the planted sources are compiled into it)

  oracle   a defect that the accuracy check must catch (Elementary.
           CorpusIsWithinOneUlp): a coefficient or table entry wrong by more
           than rounding, a reduction constant, a threshold or a scaling step
           moved
  special  a defect in a branch of the special values or the exceptions, caught
           by the test named (Annex F is tested row by row)
  hash     a defect that changes a few results of the corpus: the committed hash must
           catch it, because a different bit on one target is what the cross-target
           gate exists for
  table    a defect in a table that no corpus input can show, caught by
           testElementary_tables, which checks every row against an independent
           series (built here from the planted copy of the sources)
  corpus   a defect in the oracle's data, not the library: a wrong answer, a
           truncated file, a missing file and a changed hash line, which the
           tests must refuse

What is NOT planted, and why (story 4).  Every defect that moves a result by
less than a rounding for all but a vanishing share of inputs is invisible to any
test that runs the function, however many inputs it has, and is accepted:

  - the high-order polynomial coefficients: the exp kernel's c1 .. c3 (weights
    r^3 .. r^5, r <= 2.7e-3) by one unit in the last place.  That moves a result by
    2^-80 of itself or less, and changes a correctly rounded result for about one
    argument in 2^27 or fewer.  Measured: searching 4e7 random arguments per
    direction, drawn where the coefficient has most weight, found no witness.  A
    coefficient that is wrong by more than that is planted, with the size at which
    the accuracy check sees it (a few times 2^-57 of the result)
  - the Taylor coefficients G1 .. G4 of the arctangent's rows by one unit in the last
    place: they serve the binary32 functions only.  testElementary_tables holds them
    to 2^-50, and tools/oracle/check_atan2f_budget.py to the bit
  - one unit in the last place of the exp kernel's c0: the kernel serves exp2 and
    expf, where such a change moves a result by at most 2^-71 of itself before
    rounding, and no argument of theirs in the corpus shows it.  A c0 wrong by
    2^-36 is planted
  - in the correctly rounded functions, a defect that leaves a fast path within
    its bound: the result is the same by construction.  Such are the last factor
    of zl/(1 + zh) in gmath_cr_log_pair and the last bits of its coefficients.
    So is the product tl z in gmath_arc_fast: a quarter of its bound at most.  The
    low parts of the two sums in its numerator are zero but for one edge, because
    u.hi - F v.hi is itself a double, and the row below the nearest only shortens
    the margin: |T| < 2^-6 is still within the bound
    Without the upper scale limit of atan2 an overflow in the denominator makes the
    pair a NaN, which the fast test refuses, and the slow path answers: slower only
    So is pow's bound without its term in |y log x|: that term is at most 2^-68.5,
    and what is proven, 2^-67 + 2^-69.6, is below the constant 2^-66 alone.
    So are the terms of the hyperbolic bounds that cover the last roundings
    (the 2^-92 |v| of gmath_cr_log_far, the 2^-99 |v| of gmath_cr_log_near, the
    2^-96 r of the exponential form of sinh and cosh, a part of the tanh series
    quotient's bound): the measured error is a fifth of the bound or less, so
    without one of them it is still within half.  The bound 32 times too small
    is planted.  And four terms fewer of the 256-bit series of atanh (2 atanh s,
    |s| < 0.172) leave it within 2^-240, at the edge of what the identities can
    tell; ten fewer are planted
  - the "lo" columns of the tables (exp's 2^(j/128) low parts, log's t_lo, the
    arctangent's atan F lo) by one unit in the last place: each is a rounding
    correction of about 2^-54 of the value, so one ulp of it is 2^-107.  A
    zeroed one is planted and seen
  - the starting table of the reciprocal square root (gmath_hypot's, now the portable gmath_sqrt's: it only starts
    a Newton iteration, which converges to the same value from any start within
    2^-9; an entry that is off by up to 2^-9 changes no result.  A start that is
    wrong by more is seen by testElementary_tables, which checks each entry
  - the thresholds that are margins of the design and not boundaries a result
    can tell: pow's early exit for |y| >= 2^64 (the same overflow or underflow
    follows from the general path, without the spurious exception it would
    raise), atan2's and hypot's scale limits at 2^500 and 2^300 (conservative: a
    limit a little farther gives the same bits), and hypot's exponent gap of 28 moved
    up (the fast path decides those pairs as well; down, it is planted)
  - in hypot and cbrt, a fast-path bound larger than it need be: only slower.  So is
    a square filter of hypot's subnormal path that lets more sums through
  - rows 65 to 127 of the arctangent table, which repeat row 64 and are never
    read: testElementary_tables checks them against row 64

Run by `make check-planted` from the library directory, with the build's
compile and link flags in the PLANT_* environment variables.
"""

import math
import os
import re
import shlex
import shutil
import subprocess
import sys
import threading
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

SRC = Path("src/elementary")
CORPUS = Path("tests/corpus")
ORACLE_TEST = "Elementary.CorpusIsWithinOneUlp"
SOURCES = ("elem_common.h", "fused_choice.h", "exp_log.c", "cr_driver.h", "cr_constants.h", "remaining_mp.h", "explog.c", "explog_tables.h", "logbase_constants.h", "atan2.c", "atan2_table.h", "hypot.c", "hypot_table.h", "sqrt_impl.h", "cr_sqrt.h",
           "trig.c", "trig_tables.h", "trig_kernel_table.h", "cbrt.c", "cbrt_table.h")
OBJECTS = ("exp_log", "explog", "atan2", "hypot")
TABLE_TEST = "tests/unit/test_elementary_tables.cpp"
ROUNDING_TEST = "tests/unit/test_correct_rounding.cpp"
INVERSE_TEST = "tests/unit/test_correct_rounding_inverse.cpp"
HYPERBOLIC_TEST = "tests/unit/test_correct_rounding_hyperbolic.cpp"
ROOTS_TEST = "tests/unit/test_correct_rounding_roots.cpp"
INCLUDED = {TABLE_TEST: ("atan2.c", "explog.c", "hypot.c"), ROUNDING_TEST: ("exp_log.c",), INVERSE_TEST: ("atan2.c", "trig.c"),
            HYPERBOLIC_TEST: ("exp_log.c",), ROOTS_TEST: ("cbrt.c", "hypot.c")}
# the files whose public functions the test also calls
PLANTED_OBJECT = {ROUNDING_TEST: ("exp_log",), INVERSE_TEST: ("atan2",), HYPERBOLIC_TEST: ("exp_log",), ROOTS_TEST: ("cbrt", "hypot")}

failures = []
lock = threading.Lock()


def say(msg, err=False):
    """One write per line, so that the pool's output is not interleaved."""
    with lock:
        (sys.stderr if err else sys.stdout).write(msg + "\n")
        (sys.stderr if err else sys.stdout).flush()


def fail(msg):
    failures.append(msg)
    say("check-planted-elem: FAIL: %s" % msg, err=True)


# ---------------------------------------------------------------------------
# Patches.  A patch is (file, old, new): the text old appears exactly once in
# the file of the staged copy.
# ---------------------------------------------------------------------------

def ulp_step(v, how):
    if how == "up":
        return math.nextafter(v, math.inf)
    if how == "down":
        return math.nextafter(v, -math.inf)
    raise ValueError(how)


def hexf(v):
    return float(v).hex()


def array_line(fname, array):
    text = (SRC / fname).read_text()
    m = re.search(r"^(static const double %s\[[^\]]*\] = \{)([^}]*)(\};)$" % re.escape(array), text, re.M)
    if m is None:
        fail("%s is not in %s where the plant looks" % (array, fname))
        return None
    return m


def coef_patch(fname, array, index, how, delta=None):
    """The patch that changes element `index` of the array: one ulp up or down
    (how = "up" / "down"), or by the relative amount delta (how = "rel")."""
    m = array_line(fname, array)
    if m is None:
        return (fname, "", "")
    vals = [v.strip() for v in m.group(2).split(",")]
    v = float.fromhex(vals[index])
    if how == "rel":
        vals[index] = hexf(v * (1.0 + delta))
    elif how == "abs":
        vals[index] = hexf(v + delta)
    else:
        vals[index] = hexf(ulp_step(v, how))
    return (fname, m.group(0), m.group(1) + ", ".join(vals) + m.group(3))


def define_patch(fname, name, value):
    """The patch that sets a #define to the given text."""
    text = (SRC / fname).read_text()
    m = re.search(r"^#define %s (.*)$" % re.escape(name), text, re.M)
    if m is None:
        fail("%s is not in %s where the plant looks" % (name, fname))
        return (fname, "", "")
    return (fname, m.group(0), "#define %s %s" % (name, value))


def row_patch(fname, array, row, col, how, delta=None):
    """The patch that changes column col of row `row` of the table `array`, whose rows are
    `  /* n */ v, v, ...,` (exp), or `  /* n */ {v, v, ...},` (log, atan2)."""
    text = (SRC / fname).read_text()
    start = text.find(array + "[")
    if start < 0:
        fail("%s is not in %s where the plant looks" % (array, fname))
        return (fname, "", "")
    m = re.compile(r"^  /\* *%d \*/ (\{?)(.*?)(\}?),$" % row, re.M).search(text, start)
    if m is None:
        fail("row %d of %s is not where the plant looks" % (row, fname))
        return (fname, "", "")
    vals = [v.strip() for v in m.group(2).split(",")]
    v = float.fromhex(vals[col])
    if how == "zero":
        vals[col] = "0x0.0p+0"
    elif how == "rel":
        vals[col] = hexf(v * (1.0 + delta))
    elif how == "abs":
        vals[col] = hexf(v + delta)
    else:
        vals[col] = hexf(ulp_step(v, how))
    return (fname, m.group(0), m.group(0).split("*/")[0] + "*/ " + m.group(1) + ", ".join(vals) + m.group(3) + ",")


E = "explog.c"
ET = "explog_tables.h"
A = "atan2.c"
AT = "atan2_table.h"
H = "hypot.c"
HT = "hypot_table.h"
EXPTAB = "gmath_exp_tab"
LOGROWS = "gmath_log_rows"
AROWS = "gmath_atan2_rows"


def rel(bits):
    return 2.0 ** -bits


# The coefficients of each polynomial and the size of the change at which the
# accuracy check sees it: a change of delta in coefficient k moves a result by
# about delta times the weight of the term (r^(k+2) for exp, ...), and the accuracy bound is 2^-57 or so of the result above the measured
# worst, so each delta below is several times that.
EXP_C = [("c0", 0, rel(36)), ("c1", 1, rel(26)), ("c2", 2, rel(18)), ("c3", 3, rel(10))]
ATAN_G = [("G1", 2, rel(44)), ("G2", 3, rel(44)), ("G3", 4, rel(44)), ("G4", 5, rel(44))]

# ---------------------------------------------------------------------------


def main():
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
    trig_obj = env["PLANT_TRIG_OBJ"]
    obj_dir = Path(env["PLANT_OBJ_DIR"])
    jobs = int(env.get("PLANT_JOBS", "4"))

    def stage(name, patches):
        """Copy the sources, apply (file, old, new) patches, return the directory (or None)."""
        d = work / name
        d.mkdir(parents=True)
        for f in SOURCES:
            shutil.copy(SRC / f, d / f)
        for fname, old, new in patches:
            text = (d / fname).read_text()
            if old == "" or text.count(old) != 1:
                fail("%s: '%s' matches %d times in %s, not once; the plant has rotted" % (name, old, text.count(old) if old else 0, fname))
                return None
            (d / fname).write_text(text.replace(old, new))
            if (d / fname).read_text() == (SRC / fname).read_text():
                fail("%s: the replacement changed nothing" % name)
                return None
        return d

    DEPENDS = {"exp_log": ("exp_log.c", "explog_tables.h", "logbase_constants.h", "cr_driver.h", "cr_constants.h", "remaining_mp.h", "elem_common.h",
                           "cr_sqrt.h", "sqrt_impl.h", "hypot_table.h"),
               "explog": ("explog.c", "explog_tables.h", "logbase_constants.h", "elem_common.h"),
               "atan2": ("atan2.c", "atan2_table.h", "cr_driver.h", "cr_constants.h", "remaining_mp.h", "sqrt_impl.h", "hypot_table.h", "elem_common.h",
                         "cr_sqrt.h"),
               "hypot": ("hypot.c", "hypot_table.h", "sqrt_impl.h", "elem_common.h", "cr_driver.h", "remaining_mp.h")}

    def variant(name, patches):
        """stage(), then build the library objects the patches touch (the others are the build's own)
        and link them with testElementary's."""
        d = stage(name, patches)
        if d is None:
            return None
        patched = {p[0] for p in patches}
        objs = []
        for o in OBJECTS:
            if patched & set(DEPENDS[o]):
                r = subprocess.run(cc + cflags + ["-c", str(d / (o + ".c")), "-o", str(d / (o + ".o"))], capture_output=True, text=True)
                if r.returncode != 0:
                    fail("%s: the planted library does not compile:\n%s" % (name, r.stderr))
                    return None
                objs.append(str(d / (o + ".o")))
            else:
                objs.append(str(obj_dir / (o + ".o")))
        # hypot's exact path is gmath_hypot_result, in the build's own hypot_n object; the build's own
        # exp_log object, where it is used, calls the copies in exp_log_fused (fused_choice.h)
        r = subprocess.run(cxx + ["-o", str(d / "testElementary"), test_obj] + objs + [str(obj_dir / "hypot_n.o"), str(obj_dir / "exp_log_fused.o")] + ldflags,
                           capture_output=True, text=True)
        if r.returncode != 0:
            fail("%s: the planted test does not link:\n%s%s" % (name, r.stdout, r.stderr))
            return None
        (d / "objs.txt").write_text("\n".join(objs))
        return d

    def table_variant(name, patches, test=TABLE_TEST):
        """stage(), then build a test that includes the sources against the planted ones.  The binary
        of a rounding test also links the library, with the planted source in it: the test calls the
        public functions as well as the paths it includes."""
        d = stage(name, patches)
        if d is None:
            return None
        text = Path(test).read_text()
        for f in INCLUDED[test]:
            inc = '#include "../../src/elementary/%s"' % f
            if text.count(inc) != 1:
                fail("%s: %s no longer includes %s by that name" % (name, test, f))
                return None
            text = text.replace(inc, '#include "%s"' % (d / f).resolve())
        (d / "test_elementary_tables.cpp").write_text(text)
        library = []
        if test in PLANTED_OBJECT:
            planted = PLANTED_OBJECT[test]
            for o in planted:
                r = subprocess.run(cc + cflags + ["-c", str(d / (o + ".c")), "-o", str(d / (o + ".o"))], capture_output=True, text=True)
                if r.returncode != 0:
                    fail("%s: the planted library does not compile:\n%s" % (name, r.stderr))
                    return None
            library = [str(d / (o + ".o")) for o in planted] + [str(obj_dir / (source.stem + ".o")) for source in sorted(SRC.glob("*.c"))
                                                                if source.stem not in planted]
        elif "hypot.c" in INCLUDED[test]:
            library = [str(obj_dir / "hypot_n.o")]  # hypot's exact path is gmath_hypot_result
        r = subprocess.run(cxx + cxx_include + ["-c", str(d / "test_elementary_tables.cpp"), "-o", str(d / "test_elementary_tables.o")], capture_output=True, text=True)
        if r.returncode != 0:
            fail("%s: the planted table test does not compile:\n%s" % (name, r.stderr))
            return None
        r = subprocess.run(cxx + ["-o", str(d / "testElementaryTables"), str(d / "test_elementary_tables.o")] + library + ldflags, capture_output=True, text=True)
        if r.returncode != 0:
            fail("%s: the planted table test does not link:\n%s%s" % (name, r.stdout, r.stderr))
            return None
        return d

    def run_env(corpus_dir=None):
        e = dict(env)
        e["LD_LIBRARY_PATH"] = ld_path + (":" + e["LD_LIBRARY_PATH"] if e.get("LD_LIBRARY_PATH") else "")
        if corpus_dir is not None:
            e["GMATH_TRIG_CORPUS_DIR"] = str(corpus_dir)
        return e

    def run_test(d, corpus_dir=None):
        r = subprocess.run([str(d / "testElementary"), "--gtest_brief=1"], capture_output=True, text=True, env=run_env(corpus_dir))
        failed = sorted(set(re.findall(r"\[\s*FAILED\s*\]\s+(Elementary\.\w+)", r.stdout)))
        return r.returncode, failed, r.stdout

    def expect_test_fails(name, patches, wanted=(ORACLE_TEST,)):
        d = variant(name, patches)
        if d is None:
            return
        rc, failed, out = run_test(d)
        if rc == 0:
            fail("%s: testElementary passed with the defect planted" % name)
        elif not any(w in failed for w in wanted):
            fail("%s: testElementary failed (%s) but not %s:\n%s" % (name, failed, "/".join(wanted), out[-1500:]))
        else:
            say("  ok   %-52s caught by %s" % (name, ", ".join(failed)))

    def build_probe(d):
        exe = d / "corpus-hash"
        objs = (d / "objs.txt").read_text().split("\n")
        rest = [str(obj_dir / (source.stem + ".o")) for source in sorted(SRC.glob("*.c"))
                if source.stem not in OBJECTS and source.stem != "trig"]
        r = subprocess.run(cc + probe_cflags + ["tools/corpus-hash.c"] + objs + rest + [trig_obj] + shlex.split(os.environ["PLANT_DECIMAL_OBJS"]) + ["-o", str(exe), "-lm"], capture_output=True, text=True)
        if r.returncode != 0:
            fail("%s: the probe does not build:\n%s" % (d.name, r.stderr))
            return None
        return exe

    def hash_gate(exe, hash_file=CORPUS / "trig.hash"):
        r = subprocess.run(["tools/check-corpus-hash.sh", str(exe), str(CORPUS), str(hash_file)], capture_output=True, text=True)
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
            say("  ok   %-52s caught by the corpus hash" % name)

    def expect_table_test_fails(name, patches, wanted):
        d = table_variant(name, patches)
        if d is None:
            return
        r = subprocess.run([str(d / "testElementaryTables"), "--gtest_brief=1"], capture_output=True, text=True, env=run_env())
        failed = sorted(set(re.findall(r"\[\s*FAILED\s*\]\s+(ElementaryTables\.\w+)", r.stdout)))
        if r.returncode == 0:
            fail("%s: testElementary_tables passed with the defect planted" % name)
        elif wanted not in failed:
            fail("%s: testElementary_tables failed (%s) but not %s:\n%s" % (name, failed, wanted, r.stdout[-1500:]))
        else:
            say("  ok   %-52s caught by %s" % (name, wanted))

    shutil.rmtree(work, ignore_errors=True)
    work.mkdir(parents=True)

    print("check-planted-elem")

    # Every plant is an independent build in its own directory: they are queued and run in a pool.
    tasks = []

    def queued(f):
        def wrapper(*a, **k):
            tasks.append(lambda: f(*a, **k))
        return wrapper

    expect_test_fails = queued(expect_test_fails)
    expect_hash_fails = queued(expect_hash_fails)
    expect_table_test_fails = queued(expect_table_test_fails)

    @queued
    def expect_rounding_test_fails(name, patches, *wanted, test=ROUNDING_TEST):
        d = table_variant(name, patches, test)
        if d is None:
            return
        r = subprocess.run([str(d / "testElementaryTables"), "--gtest_brief=1"], capture_output=True, text=True, env=run_env())
        failed = sorted(set(re.findall(r"\[\s*FAILED\s*\]\s+CorrectRounding(?:Inverse|Hyperbolic|Roots)?\.(\w+)", r.stdout)))
        if r.returncode == 0:
            fail("%s: %s passed with the defect planted" % (name, Path(test).stem))
        elif not any(w in failed for w in wanted):
            fail("%s: %s failed (%s) but not %s:\n%s" % (name, Path(test).stem, failed, "/".join(wanted), r.stdout[-1500:]))
        else:
            say("  ok   %-52s caught by %s" % (name, ", ".join(failed)))

    # The control: the unplanted copy builds the same way, passes the tests and has the committed hash.
    ctl = variant("control", [])
    if ctl is not None:
        rc, failed, out = run_test(ctl)
        if rc != 0:
            fail("control: testElementary fails on the unplanted copy:\n%s" % out[-1500:])
        else:
            print("  ok   control: the unplanted copy passes testElementary")
        exe = build_probe(ctl)
        if exe is not None:
            rc, out = hash_gate(exe)
            if rc != 0:
                fail("control: the hash gate fails on the unplanted copy:\n%s" % out)
            else:
                print("  ok   control: the unplanted copy has the committed hash")

    # ----- oracle: exp -----
    expect_test_fails("exp/L1 wrong in its last bit", [define_patch(ET, "GMATH_EXP_L1", "0x1.62e42fe800001p-8")])
    expect_test_fails("exp/L2 off by 2^-30", [coef_define(ET, "GMATH_EXP_L2", rel(30))])
    for j in (0, 1, 37, 64, 100, 127):
        expect_test_fails("exp/table row %d hi up one ulp" % j, [row_patch(ET, EXPTAB, j, 0, "up")])
    for j in (5, 100):
        expect_test_fails("exp/table row %d lo zeroed" % j, [row_patch(ET, EXPTAB, j, 1, "zero")])

    # ----- oracle: log -----
    expect_test_fails("log/LN2_HI wrong in its last bit", [coef_define(ET, "GMATH_LN2_HI", rel(35))])
    expect_test_fails("log/LN2_LO off by 2^-8", [coef_define(ET, "GMATH_LN2_LO", rel(8))])
    for j in (0, 33, 74, 75, 127):
        expect_test_fails("log/row %d c up one ulp" % j, [row_patch(ET, LOGROWS, j, 0, "up")])
    for j in (3, 74, 100):
        expect_test_fails("log/row %d t_hi off by 2^-41" % j, [row_patch(ET, LOGROWS, j, 1, "abs", 2.0 ** -41)])
    for j in (20, 110):
        expect_test_fails("log/row %d t_lo zeroed" % j, [row_patch(ET, LOGROWS, j, 2, "zero")])

    # ----- oracle: atan2 -----
    for j in (8, 21, 40, 64):
        expect_test_fails("atan2/row %d atan hi up one ulp" % j, [row_patch(AT, AROWS, j, 0, "up")])
    for j in (21, 40):
        expect_test_fails("atan2/row %d atan lo zeroed" % j, [row_patch(AT, AROWS, j, 1, "zero")])
    expect_test_fails("atan2/pi/2 low part dropped", [define_patch(AT, "GMATH_PIO2_LO", "0x0p+0")])
    expect_test_fails("atan2/pi low part dropped", [define_patch(AT, "GMATH_PI_LO", "0x0p+0")])
    range_test = ("Elementary.Atan2RangeFlagsReflectFinalAngle",)
    expect_test_fails("atan2/reflected tiny quotient underflows", [(A,
        "      if (octant != 0) {\n",
        "      volatile double quotient = u.hi / v.hi;\n      (void)quotient;\n      if (octant != 0) {\n")], wanted=range_test)
    expect_test_fails("atan2/reflected constant silently loses inexact", [(A,
        "return gmath_arc_constant(reflect_hi[octant], ys);",
        "return gmath_double(gmath_bits(reflect_hi[octant]) | ys);")], wanted=range_test)
    expect_test_fails("atan2/significand of a subnormal not normalized", [(A, "  if (ab < 0x0010000000000000ull) {\n    ab = gmath_bits(gmath_double(ab) * 0x1p54);", "  if (ab == 0) {\n    ab = gmath_bits(gmath_double(ab) * 0x1p54);")])
    expect_test_fails("atan2/reflection sign table", [(A, "static const uint64_t reflect_sign[4] = {0, GMATH_SIGN_BIT, GMATH_SIGN_BIT, 0};", "static const uint64_t reflect_sign[4] = {0, GMATH_SIGN_BIT, 0, 0};")])
    expect_test_fails("atan2/reflection constants", [(A, "static const double reflect_hi[4] = {0.0, GMATH_PIO2_HI, GMATH_PI_HI, GMATH_PIO2_HI};", "static const double reflect_hi[4] = {0.0, GMATH_PIO2_HI, GMATH_PI_HI, GMATH_PI_HI};")])
    expect_test_fails("atan2/octant ignores the sign of x", [(A, "unsigned octant = (unsigned)((xb >> 62) & 2u) | (unsigned)steep;", "unsigned octant = (unsigned)steep;")])

    # ----- oracle: hypot -----
    expect_test_fails("hypot/s0 (the square root) off by 1 per cent", [(H, "double s0 = gmath_sqrt_impl(s1 + lower);", "double s0 = 1.01 * gmath_sqrt_impl(s1 + lower);")])
    expect_test_fails("hypot/lower part dropped", [(H, "double lower = (2.0 * (ah * al + bh * bl) + (al * al + bl * bl)) + lead.lo;", "double lower = (2.0 * (ah * al + bh * bl)) + lead.lo;")])
    expect_test_fails("hypot/cross terms dropped", [(H, "double lower = (2.0 * (ah * al + bh * bl) + (al * al + bl * bl)) + lead.lo;", "double lower = ((al * al + bl * bl)) + lead.lo;")])
    expect_test_fails("hypot/lead.lo dropped", [(H, "double lower = (2.0 * (ah * al + bh * bl) + (al * al + bl * bl)) + lead.lo;", "double lower = (2.0 * (ah * al + bh * bl) + (al * al + bl * bl));")])
    expect_test_fails("hypot/c cut at 27 bits", [define_patch(H, "GMATH_HYPOT_LOW27", "0x3ffffffull")])
    expect_test_fails("hypot/b negligible below 2^-19", [(H, "if (abits - bbits >= ((uint64_t)28 << 52)) {", "if (abits - bbits >= ((uint64_t)20 << 52)) {")])
    expect_test_fails("hypot/scale limit 2^1000", [define_patch(H, "GMATH_HYPOT_LIMIT", "0x1p1000")])
    expect_test_fails("hypot/residual without the lower part", [(H, "double resid = (s1 - v.hi * v.hi) + lower;", "double resid = (s1 - v.hi * v.hi);")])
    expect_test_fails("hypot/correction denominator c alone", [(H, "v.lo = resid / (v.hi + s0);", "v.lo = resid / (v.hi + v.hi);")])

    # ----- special: exp, log, pow, atan2, hypot branches -----
    sp = lambda name, patches, *tests: expect_test_fails(name, patches, wanted=tests)
    X = "exp_log.c"
    log_end = "\n  }\n  return x; /* +infinity */\n}\n\ndouble gmath_log(double x) {"  # of the special values the logarithms share
    sp("special/exp(-inf) is not zero", [(X, "return x > 0 ? x : 0.0;", "return x;")], "Elementary.ExpSpecialValuesOverflowUnderflowAndSubnormals")
    sp("special/exp(NaN) is not quiet", [(X, "return gmath_nan_of(x);\n  }\n  if (ab == GMATH_INF_BITS) {\n    return x > 0 ? x : 0.0;", "return x;\n  }\n  if (ab == GMATH_INF_BITS) {\n    return x > 0 ? x : 0.0;")], "Elementary.ExpSpecialValuesOverflowUnderflowAndSubnormals", "Elementary.NonFiniteArgumentsGiveTheSameQuietNan", ORACLE_TEST)
    sp("special/exp overflow raises no exception", [(X, "    return gmath_overflow(0);\n  }\n  if (x < GMATH_CR_EXP_UNDER) {", "    return gmath_double(GMATH_INF_BITS);\n  }\n  if (x < GMATH_CR_EXP_UNDER) {")], "Elementary.ExpExceptions")
    sp("special/exp underflow raises no exception", [(X, "    return gmath_underflow(0);\n  }\n  return gmath_cr_exp_finite(x);", "    return 0.0;\n  }\n  return gmath_cr_exp_finite(x);")], "Elementary.ExpExceptions")
    sp("special/log(0) is invalid, not divide-by-zero", [(X, "  if ((xb & GMATH_ABS_MASK) == 0) {\n    return gmath_div_by_zero(GMATH_SIGN_BIT);", "  if ((xb & GMATH_ABS_MASK) == 0) {\n    return gmath_invalid();")], "Elementary.LogSpecialValuesAndExceptions")
    sp("special/log(-1) is -inf", [(X, "    return gmath_invalid();" + log_end, "    return gmath_div_by_zero(GMATH_SIGN_BIT);" + log_end)], "Elementary.LogSpecialValuesAndExceptions")
    sp("special/log(+inf) is NaN", [(X, log_end, log_end.replace("return x;", "return gmath_invalid();"))], "Elementary.LogSpecialValuesAndExceptions")
    sp("special/pow(x, 0) is NaN for NaN", [(X, "  if (ay == 0 || xb == one) {\n    return 1.0;\n  }", "  if (ay == 0 && ax == GMATH_INF_BITS) {\n    return 1.0;\n  }\n  if (xb == one) {\n    return 1.0;\n  }")], "Elementary.PowSpecialValues")
    sp("special/pow(1, NaN) is NaN", [(X, "  if (ay == 0 || xb == one) {\n    return 1.0;\n  }", "  if (ay == 0) {\n    return 1.0;\n  }")], "Elementary.PowSpecialValues", ORACLE_TEST)
    sp("special/pow(-1, inf) is NaN", [(X, "    if (ax == one) {\n      return 1.0; /* pow(-1, +-inf) */\n    }", "    if (ax == one) {\n      return gmath_invalid();\n    }")], "Elementary.PowSpecialValues")
    sp("special/pow(0.5, inf) is inf", [(X, "    int below = ax < one;", "    int below = ax > one;")], "Elementary.PowSpecialValues")
    sp("special/pow(0, -inf) raises nothing", [(X, "      return ax == 0 ? gmath_div_by_zero(0) : gmath_double(GMATH_INF_BITS);", "      return gmath_double(GMATH_INF_BITS);")], "Elementary.PowSpecialValues", "Elementary.PowExceptions", ORACLE_TEST)
    sp("special/pow odd integer taken for even", [(X, "  return ((m >> sh) & 1) ? 1 : 2;", "  return ((m >> sh) & 1) ? 2 : 1;")], "Elementary.PowSpecialValues", ORACLE_TEST)
    sp("special/pow integer test misses 2^53 and up", [(X, "  if (e >= 1023 + 53) {\n    return 2;\n  }", "  if (e >= 1023 + 53) {\n    return 0;\n  }")], "Elementary.PowSpecialValues", ORACLE_TEST)
    sp("special/pow negative base, non-integer exponent, not NaN", [(X, "  if (xsign && yc == 0) {\n    return gmath_invalid();\n  }", "  if (xsign && yc == 0) {\n    return gmath_div_by_zero(0);\n  }")], "Elementary.PowSpecialValues", "Elementary.PowExceptions", ORACLE_TEST)
    sp("special/pow(-0, odd) loses the sign", [(X, "  uint64_t rsign = xsign & (0 - (uint64_t)(yc == 1));", "  uint64_t rsign = 0;")], "Elementary.PowSpecialValues", ORACLE_TEST)
    sp("special/pow(-inf, y) ignores y's sign", [(X, "    if (!ysign) {\n      return gmath_double(GMATH_INF_BITS | rsign);\n    }\n    return gmath_double(rsign);\n  }\n  if (ax == 0) {", "    if (ysign) {\n      return gmath_double(GMATH_INF_BITS | rsign);\n    }\n    return gmath_double(rsign);\n  }\n  if (ax == 0) {")], "Elementary.PowSpecialValues")
    sp("special/pow(+-0, y < 0) is not infinite", [(X, "    if (ysign) {\n      return gmath_div_by_zero(rsign);\n    }\n    return gmath_double(rsign);", "    if (ysign) {\n      return gmath_double(rsign);\n    }\n    return gmath_div_by_zero(rsign);")], "Elementary.PowSpecialValues", "Elementary.PowExceptions")
    sp("special/pow(-1, finite) is +1", [(X, "    return gmath_double(one | rsign); /* pow(-1, finite y) */", "    return gmath_double(one); /* pow(-1, finite y) */")], "Elementary.PowSpecialValues", ORACLE_TEST)
    sp("special/pow huge y raises a spurious exception", [(X, "  if (ay >= gmath_bits(GMATH_CR_POW_Y_LARGE)) {", "  if (0) {")], "Elementary.PowExceptions")
    sp("special/pow overflow with the wrong sign for x > 1", [(X, "    return ((ax > one) == (ysign == 0)) ? gmath_overflow(rsign) : gmath_underflow(rsign);", "    return ((ax > one) != (ysign == 0)) ? gmath_overflow(rsign) : gmath_underflow(rsign);")], "Elementary.PowSpecialValues", ORACLE_TEST)
    sp("special/pow tiny y raises underflow", [(X, "  if (ay < gmath_bits(GMATH_CR_POW_Y_SMALL)) {", "  if (0) {")], "Elementary.PowExceptions")
    sp("special/pow rounds to 1 exactly for a tiny y", [(X, "    (void)gmath_cr_tiny(1.0); /* inexact */\n    return 1.0;", "    return 1.0;")], "Elementary.PowExceptions")
    sp("special/pow exact subnormal not looked for", [(X, "if (w.hi < 0 && gmath_cr_pow_exact(x, y, &value)) {", "if (w.hi > 0 && gmath_cr_pow_exact(x, y, &value)) {")], "Elementary.PowExceptions")
    sp("special/pow exact subnormal underflows", [(X, "&& rm_cmp(rm_raw(bits, 52, 1023), value) != 0) {", "&& rm_nonzero(value)) {")], "Elementary.PowExceptions")
    sp("special/pow midpoint of two subnormals raises nothing", [(X, "&& rm_cmp(rm_raw(bits, 52, 1023), value) != 0) {", "&& !rm_nonzero(value)) {")], "Elementary.PowExceptions")
    sp("special/pow negative base loses the sign", [(X, "gmath_cr_pow_positive(gmath_double(ax), y)) | rsign);", "gmath_cr_pow_positive(gmath_double(ax), y)));")], "Elementary.PowSpecialValues", ORACLE_TEST)
    sp("special/atan2(+-0, -0) is +-0", [(A, "    return gmath_double(xneg ? (gmath_bits(GMATH_PI_HI) | ys) : ys);\n  }\n  if (ax == 0) {", "    return gmath_double(ys);\n  }\n  if (ax == 0) {")], "Elementary.Atan2QuadrantsAndSignedZeros", ORACLE_TEST)
    sp("special/atan2(inf, -inf) is pi/4", [(A, "gmath_bits(xneg ? GMATH_3PIO4 : GMATH_PIO4)", "gmath_bits(GMATH_PIO4)")], "Elementary.Atan2QuadrantsAndSignedZeros", ORACLE_TEST)
    sp("special/atan2(y, +-0) is not +-pi/2", [(A, "    return gmath_double(gmath_bits(GMATH_PIO2_HI) | ys);\n  }\n  if (ay == GMATH_INF_BITS) {", "    return gmath_double(gmath_bits(GMATH_PIO4) | ys);\n  }\n  if (ay == GMATH_INF_BITS) {")], "Elementary.Atan2QuadrantsAndSignedZeros", ORACLE_TEST)
    sp("special/atan2(y, -inf) is 0", [(A, "  /* ax is infinite, y finite and nonzero */\n  return gmath_double(xneg ? (gmath_bits(GMATH_PI_HI) | ys) : ys);\n}", "  /* ax is infinite, y finite and nonzero */\n  return gmath_double(ys);\n}")], "Elementary.Atan2QuadrantsAndSignedZeros", ORACLE_TEST)
    sp("special/atan2(NaN, y) is not quiet", [(A, "    return gmath_nan_of(ax > GMATH_INF_BITS ? x : y);", "    return ax > GMATH_INF_BITS ? x : y;")], "Elementary.Atan2QuadrantsAndSignedZeros", "Elementary.NonFiniteArgumentsGiveTheSameQuietNan", ORACLE_TEST)
    sp("special/hypot(inf, NaN) is NaN", [(H, "    if (xb == GMATH_INF_BITS || yb == GMATH_INF_BITS) {\n      return gmath_double(GMATH_INF_BITS);\n    }\n", "")], "Elementary.HypotSpecialValues", ORACLE_TEST)
    sp("special/hypot(x, 0) loses x", [(H, "  if (bbits == 0) {\n    return a;", "  if (bbits == 0) {\n    return gmath_double(bbits);")], "Elementary.HypotSpecialValues", ORACLE_TEST)
    sp("special/hypot overflow is silent", [(H, "  return unscale == 1.0 ? result : result * unscale;", "  return unscale == 1.0 ? result : (result * unscale > 1.7976931348623157e308 ? 1.7976931348623157e308 : result * unscale);")], "Elementary.HypotSpecialValues", ORACLE_TEST)
    sp("special/hypot across the gap raises nothing", [(H, "    return gmath_cr_tiny(a);", "    return a;")], "Elementary.HypotSpecialValues")
    sp("special/hypot subnormal result without underflow", [(H, "  if (bits < 0x0010000000000000ull) {\n    (void)gmath_underflow(0);\n  }\n  return gmath_double(bits);", "  return gmath_double(bits);")], "Elementary.HypotSpecialValues")
    sp("special/hypot exact subnormal result raises inexact", [(H, "  if (hypot_maybe_square(abits, bbits) || !hypot_units(abits, bbits, &bits)) {", "  if (!hypot_units(abits, bbits, &bits)) {")], "Elementary.HypotSpecialValues")

    # ----- correct rounding: the two paths of exp_log.c -----
    X = "exp_log.c"
    R = lambda name, old, new, *tests: expect_rounding_test_fails("rounding/" + name, [(X, old, new)], *tests)
    test_fails = lambda fn: "if (!gmath_cr_test(v.hi, v.lo, err, &y)) {\n    return gmath_cr_slow_result(" + fn
    trusted = lambda fn: (test_fails(fn), test_fails(fn).replace("&y)) {", "&y) && err < 0) {"))
    exp_bound, log_bound = "ExpFastPathStaysWithinItsBound", "LogFastPathStaysWithinItsBound"
    expm1_bound, log1p_bound = "Expm1FastPathStaysWithinItsBound", "Log1pFastPathStaysWithinItsBound"
    log2_bound, log10_bound = "Log2FastPathStaysWithinItsBound", "Log10FastPathStaysWithinItsBound"

    R("exp bound far too small", "#define GMATH_CR_EXP_ERROR 0x1p-66", "#define GMATH_CR_EXP_ERROR 0x1p-90", exp_bound, "NearMidpointsTakeTheSlowPath")
    R("exp fast path trusted for every argument", "if (!gmath_cr_test(v.hi, v.lo, e, &y)) {", "if (!gmath_cr_test(v.hi, v.lo, e, &y) && e < 0) {", "ExpCorpusBitForBit")
    R("exp Taylor term r^6/720 wrong", "r * (1.0 / 720.0)", "r * (1.0 / 600.0)", exp_bound)
    R("exp reduced argument's low part dropped", "double rl = red.lo;", "double rl = 0.0 * red.lo;", exp_bound)
    R("exp table's low part dropped", "double tl = gmath_exp_tab[2 * j + 1];", "double tl = 0.0 * gmath_exp_tab[2 * j + 1];", exp_bound)
    R("exp subnormal result rounded twice", "if (k <= -1022 && (k < -1022", "if (k <= -1080 && (k < -1022", "ExpCorpusBitForBit")
    R("exp magic number 2^52 not 1.5 * 2^52", "#define GMATH_CR_MAGIC 0x1.8p52", "#define GMATH_CR_MAGIC 0x1.0p52", "ExpCorpusBitForBit")
    R("exp overflow scale in one step", "  if (k >= 1023) {", "  if (k >= 4000) {", "ExpCorpusBitForBit")
    R("exp certain overflow at 709", "#define GMATH_CR_EXP_OVER 710.0", "#define GMATH_CR_EXP_OVER 709.0", "ExpCorpusBitForBit")
    R("exp slow series too short", "for (unsigned i = 32; i > 0; --i) {", "for (unsigned i = 24; i > 0; --i) {", "ExpSlowPathMeetsItsBound")
    R("exp slow squared twice", "for (int i = 0; i < 3; ++i) {", "for (int i = 0; i < 2; ++i) {", "ExpCorpusBitForBit")

    R("expm1 fast paths trusted for every argument", *trusted("gmath_cr_expm1_mp"), "Expm1CorpusBitForBit")
    R("expm1 series bound far too small", "* 0x1p-49 +\n         gmath_double(gmath_bits(v.hi) & GMATH_ABS_MASK) * 0x1p-99;", "* 0x1p-80 +\n         gmath_double(gmath_bits(v.hi) & GMATH_ABS_MASK) * 0x1p-99;", expm1_bound)
    R("expm1 series bound without its last term", "* 0x1p-49 +\n         gmath_double(gmath_bits(v.hi) & GMATH_ABS_MASK) * 0x1p-99;", "* 0x1p-49;", expm1_bound, "NearMidpointsTakeTheSlowPath")
    R("expm1 series term x^10/10! wrong", "x * (1.0 / 3628800.0)", "x * (1.0 / 2.0)", expm1_bound)
    R("expm1 series term x^3/6 wrong by 2^-45", "p = 1.0 / 6.0 + ((x *", "p = (1.0 + 0x1p-45) / 6.0 + ((x *", expm1_bound)
    R("expm1 series x^2 low part dropped", "(s.lo + 0.5 * sq.lo) + c3", "s.lo + c3", expm1_bound)
    R("expm1 series taken up to 1/4", "#define GMATH_CR_EXPM1_SERIES 0x1p-5", "#define GMATH_CR_EXPM1_SERIES 0x1p-2", expm1_bound)
    R("expm1 low part of exp x dropped", "h.lo + w.lo * scale", "h.lo", expm1_bound)
    R("expm1 low part of exp x - 1 dropped", "h.lo + w.lo * scale", "w.lo * scale", expm1_bound)
    R("expm1 without the 1 from 2^20 on", "if (n >= 100) {", "if (n >= 20) {", expm1_bound, "Expm1CorpusBitForBit")
    R("expm1 slow series too short", "for (unsigned i = 50; i > 1; --i) {", "for (unsigned i = 40; i > 1; --i) {", "Expm1SlowPathMeetsItsBound")
    R("expm1 slow series taken up to 4", "if (x >= 0.5 || x <= -0.5) {", "if (x >= 4.0 || x <= -4.0) {", "Expm1SlowPathMeetsItsBound")
    R("expm1 slow as exp x - 1 everywhere", "if (x >= 0.5 || x <= -0.5) {", "if (x != 0.0) {", "Expm1SlowPathMeetsItsBound")

    R("log fast path trusted for every argument", *trusted("gmath_cr_log_mp"), "LogCorpusBitForBit")
    R("log bound far too small", "* 0x1p-49 +\n         gmath_double(gmath_bits(v.hi) & GMATH_ABS_MASK) * 0x1p-76;", "* 0x1p-80 +\n         gmath_double(gmath_bits(v.hi) & GMATH_ABS_MASK) * 0x1p-76;", log_bound)
    R("log Taylor term zh^7/7 wrong", "double p = (1.0 / 7.0", "double p = (1.0 / 6.5", log_bound)
    R("log zl dropped", "+ zl * (1.0 - zh * (1.0 - zh));", "+ 0.0 * zl;", log_bound)
    R("log zl not divided by 1 + zh", "+ zl * (1.0 - zh * (1.0 - zh));", "+ zl;", log_bound)
    R("log zh^2 low part dropped", "- 0.5 * sq.lo) + c3;", "- 0.0 * sq.lo) + c3;", log_bound)
    R("log low half of m dropped", "double ml = m - mh;", "double ml = m - m;", log_bound, "LogCorpusBitForBit")
    R("log slow series too short", "for (int i = 49; i >= 0; --i) {", "for (int i = 8; i >= 0; --i) {", "LogCorpusBitForBit")
    R("log slow series short of its bound", "for (int i = 49; i >= 0; --i) {", "for (int i = 40; i >= 0; --i) {", "LogSlowPathsMeetTheirBound", "Log1pSlowPathMeetsItsBound")
    R("log slow m not centered on 1", "y.e + (y.w[7] > 0xb504f333u)", "y.e", "LogSlowPathsMeetTheirBound")
    R("log split mask one bit short", "#define GMATH_CR_LOG_LOW_MASK 0x3ffffffull", "#define GMATH_CR_LOG_LOW_MASK 0x1ffffffull", log_bound)
    R("log index not masked to the table", "& ((1u << GMATH_LOG_ROW_BITS) - 1u)];", "& ((1u << (GMATH_LOG_ROW_BITS + 1)) - 1u)];", "LogRowsAreInRangeForEveryArgument")
    R("log subnormal exponent off by one", "adj = -52;", "adj = -53;", "LogCorpusBitForBit")

    R("log1p fast path trusted for every argument", *trusted("gmath_cr_log1p_mp"), "Log1pCorpusBitForBit")
    R("log1p rounding error of 1 + x dropped", "v.lo + s.lo / s.hi", "v.lo", log1p_bound, "Log1pCorpusBitForBit")
    R("log1p z = x taken up to 1/16", "gmath_bits(0x1p-7)", "gmath_bits(0x1p-4)", log1p_bound)
    R("log1p z = x never taken", "gmath_bits(0x1p-7)", "gmath_bits(0x1p-50)", log1p_bound)
    R("log1p without the 1 from 2^40 on", "if (x < 0x1p100) {", "if (x < 0x1p40) {", log1p_bound, "Log1pCorpusBitForBit")
    R("log1p slow from a rounded 1 + x", "rm_add(rm_uint(1), rm_raw(gmath_bits(x), 52, 1023))", "rm_raw(gmath_bits(1.0 + x), 52, 1023)", "Log1pCorpusBitForBit")

    pow_corpus, pow_bound, pow_near = "PowCorpusBitForBit", "PowFastPathStaysWithinItsBound", "PowNearMidpointsTakeTheSlowPath"
    pow_found, pow_claims = "PowExactCasesAreFound", "PowExactClassifierNeitherMissesNorInvents"
    R("pow fast path trusted for every argument", "return v.hi * (GMATH_CR_EXP_ERROR", "return 0.0 * v.hi * (GMATH_CR_EXP_ERROR", pow_corpus)
    R("pow bound of y log x far too small", "#define GMATH_CR_POW_LOG_ERROR 0x1p-78", "#define GMATH_CR_POW_LOG_ERROR 0x1p-90", pow_bound)
    R("pow fast logarithm for log's own bound", "gmath_pair v = gmath_cr_log_pair(e, m, row);", "double unused;\n  gmath_pair v = gmath_cr_log_fast(e, m, row, &unused);", pow_bound)
    R("pow log term zh^8/8 wrong", "(1.0 / 7.0 + zh * (-1.0 / 8.0))) + z4 * p", "(1.0 / 7.0 + zh * (-1.0 / 7.5))) + z4 * p", pow_bound)
    R("pow log term zh^11/11 subtracted", "z2 * (1.0 / 11.0)", "z2 * (-1.0 / 11.0)", pow_bound)
    R("pow log 1/3 rounded", "zh * GMATH_CR_THIRD_LO - 0.25", "0.0 * zh - 0.25", pow_bound)
    R("pow log zh^4/4 rounded", "- 0.25 * sq.lo);", "- 0.0 * sq.lo);", pow_bound)
    R("pow log low part of zh/3 - zh^2/4 dropped", "sq.hi * g.lo + sq.lo * g.hi;", "sq.lo * g.hi;", pow_bound)
    R("pow log low part of zh^2 dropped from the cube", "sq.hi * g.lo + sq.lo * g.hi;", "sq.hi * g.lo;", pow_bound)
    R("pow log low part of the cube dropped", "(s3.lo + (c3.lo - 0.5 * sq.lo))", "(s3.lo + (0.0 * c3.lo - 0.5 * sq.lo))", pow_bound)
    R("pow log low part of zh^2/2 dropped", "(s3.lo + (c3.lo - 0.5 * sq.lo))", "(s3.lo + (c3.lo - 0.0 * sq.lo))", pow_bound)
    R("pow log rounding of A + zh dropped", "((s1.lo + s2.lo) + (s3.lo +", "((0.0 * s1.lo + s2.lo) + (s3.lo +", pow_bound)
    R("pow log rounding of the third sum dropped", "((s1.lo + s2.lo) + (s3.lo +", "((s1.lo + s2.lo) + (0.0 * s3.lo +", pow_bound)
    R("pow log zl dropped", "z.lo * (1.0 - zh", "0.0 * z.lo * (1.0 - zh", pow_bound)
    R("pow log zl not divided by 1 + zh", "z.lo * (1.0 - zh * (1.0 - zh * (1.0 - zh)))", "z.lo", pow_bound)
    R("pow y times the low part of log x dropped", "  w.lo += y * v.lo;\n", "  w.lo += 0.0 * v.lo;\n", pow_bound)
    R("pow low part of y log x not in the exponential", "xl - nd * GMATH_EXP_L2);", "0.0 * xl - nd * GMATH_EXP_L2);", pow_bound)
    R("pow is 1 below 2^-45", "#define GMATH_CR_POW_TINY 0x1p-55", "#define GMATH_CR_POW_TINY 0x1p-45", pow_corpus)
    R("pow is 1 for y below 2^-50", "#define GMATH_CR_POW_Y_SMALL 0x1p-65", "#define GMATH_CR_POW_Y_SMALL 0x1p-50", pow_corpus)
    R("pow exact cases left to the slow path", "  if (gmath_cr_pow_exact(x, y, &value)) {\n", "  if (gmath_cr_pow_exact(x, y, &value) && y == 0) {\n", pow_corpus)
    R("pow exact cases never found", "(y < 0 ? -E : E) * (int)N);\n  return 1;", "(y < 0 ? -E : E) * (int)N);\n  return 0;", pow_claims, pow_found)
    R("pow exact for a negative y of any x", "if (y < 0 && s != 1) {", "if (y < 0 && s == 0) {", pow_found, pow_claims)
    R("pow exact with an odd exponent of 2 halved", "if ((E & 1) != 0 || s == 0) {", "if (s == 0) {", pow_claims)
    R("pow exact exponent of 2 not halved", "    E /= 2;\n", "    E /= 1;\n", pow_found)
    R("pow exact root of a number that is no square", "return r * r == m ? r : 0;", "return r;", pow_claims)
    R("pow exact roots only up to 2^26", "uint64_t b = 1ull << 26;", "uint64_t b = 1ull << 25;", pow_found)
    R("pow exact without the midpoints", "power > 0x003fffffffffffffull / s", "power > 0x001fffffffffffffull / s", pow_found)
    R("pow exact of 55 bits", "power > 0x003fffffffffffffull / s", "power > 0x007fffffffffffffull / s", pow_found)
    R("pow exact with an even y taken for its odd part", "  N <<= F; /*", "  N <<= 0; /*", pow_found)
    R("pow exact power of two for a negative y inverted", "(y < 0 ? -E : E) * (int)N", "E * (int)N", pow_claims)
    expect_rounding_test_fails("rounding/pow exact subnormal x one binade off", [("cr_driver.h", "    f = 1;\n  }\n  *e = f - 1075;", "    f = 0;\n  }\n  *e = f - 1075;")], pow_found)
    R("pow slow bound too coarse", "#define GMATH_CR_POW_MP_ERROR 238", "#define GMATH_CR_POW_MP_ERROR 150", pow_corpus)
    R("pow slow logarithm short of what y magnifies", "for (int i = 49; i >= 0; --i) {", "for (int i = 45; i >= 0; --i) {", "PowSlowPathMeetsItsBound")
    R("pow slow from the fast logarithm", "gmath_cr_log_mp(rm_raw(gmath_bits(x), 52, 1023))));", "rm_raw(gmath_bits(gmath_log(x)), 52, 1023)));", pow_corpus)

    R("log2 fast path trusted for every argument", *trusted("gmath_cr_log_rebase_mp(x, gmath_cr_inv_ln2)"), "Log2CorpusBitForBit")
    R("log10 fast path trusted for every argument", *trusted("gmath_cr_log_rebase_mp(x, gmath_cr_inv_ln10)"), "Log10CorpusBitForBit")
    R("log2 and log10 error not scaled", "  *err *= ih;\n", "  *err *= 0.125;\n", log2_bound, log10_bound)
    R("log2 and log10 reciprocal's low part dropped", "(v.hi * il + v.lo * ih)", "(0.0 * il + v.lo * ih)", log2_bound, log10_bound)
    R("log2 and log10 low part of log x dropped", "(v.hi * il + v.lo * ih)", "(v.hi * il)", log2_bound, log10_bound)
    R("log2 and log10 product rounded", "p.lo + (v.hi * il", "0.0 * p.lo + (v.hi * il", log2_bound, log10_bound)

    C = lambda name, old, new, *tests: expect_rounding_test_fails("rounding/" + name, [("cr_constants.h", old, new)], *tests)
    C("ln2 constant wrong in word 6", "0xd1cf79abu", "0xd1cf79acu", "TheLn2ConstantIsItsSeries")
    C("1/ln2 constant wrong in word 0", "0xd1a13247u", "0xd2a13247u", "LogSlowPathsMeetTheirBound")
    C("1/ln10 constant wrong in word 0", "0xf78ea53cu", "0xf88ea53cu", "LogSlowPathsMeetTheirBound")
    expect_rounding_test_fails("rounding/rounding test always satisfied", [("cr_driver.h", "return low == high;", "return low == high || e > 0;")], "ExpCorpusBitForBit", "LogCorpusBitForBit")

    # ----- correct rounding: the two paths of atan2.c -----
    I = lambda name, old, new, *tests: expect_rounding_test_fails("inverse/" + name, [(A, old, new)], *tests, test=INVERSE_TEST)
    asin_bound, acos_bound, atan_bound, atan2_bound = ("%sFastPathStaysWithinItsBound" % f for f in ("Asin", "Acos", "Atan", "Atan2"))
    asin_corpus, acos_corpus, atan_corpus, atan2_corpus = ("%sCorpusBitForBit" % f for f in ("Asin", "Acos", "Atan", "Atan2"))
    near = "NearMidpointsTakeTheSlowPath"
    by_sine, by_sum = "SlowPathMeetsItsBoundBySineAndCosine", "SlowPathMeetsItsBoundByTheAdditionTheorem"
    by_unit, by_root = "SlowPathOfAsinAndAcosMeetsItsBound", "SlowSquareRootMeetsItsBound"
    below_tie, below_quotient = "Atan2BelowAMidpointOfSubnormalsRoundsDown", "Atan2OfTinyQuotientsIsJustBelowTheQuotient"
    raises, both_sides = "Atan2OfTinyQuotientsRaisesWhatTheResultSays", "Atan2IsTheSameOnBothSidesOfTheGap"

    for f, call, corpus in (("asin", "gmath_arc_unit_mp(x, 0)", asin_corpus), ("acos", "gmath_arc_unit_mp(x, 1)", acos_corpus),
                            ("atan", "gmath_arc_atan2_mp(x, 1.0)", atan_corpus)):
        I(f + " fast path trusted for every argument", "err, &y)) {\n    return gmath_arc_slow_result(" + call, "err, &y) && err < 0) {\n    return gmath_arc_slow_result(" + call, corpus)
    I("atan2 fast path trusted for every argument", "if (!gmath_cr_test(w.hi, w.lo, err, &r)) {", "if (!gmath_cr_test(w.hi, w.lo, err, &r) && err < 0) {", atan2_corpus)
    I("bound of the series far too small", "* 0x1p-50 + w.hi * 0x1p-97;", "* 0x1p-60 + w.hi * 0x1p-97;", atan_bound)
    I("bound of the pairs far too small", "* 0x1p-50 + w.hi * 0x1p-97;", "* 0x1p-50 + w.hi * 0x1p-105;", acos_bound, near)
    I("halves of v + F u added as if u's were below v", "gmath_pair d1 = gmath_two_sum(v.hi, f * uh);", "gmath_pair d1 = gmath_fast_two_sum(v.hi, f * uh);", "Atan2FastPathHoldsNextToTheDiagonal")
    I("numerator without the low part of u", "(u.lo - f * v.lo);", "(0.0 * u.lo - f * v.lo);", asin_bound, acos_bound)
    I("numerator without the low part of v", "(u.lo - f * v.lo);", "(u.lo - 0.0 * v.lo);", asin_bound, acos_bound)
    I("denominator without its low parts", "  den.lo = (d1.lo + den.lo) + (v.lo + f * u.lo);", "  den.lo = 0.0 * d1.lo;", atan2_bound)
    I("denominator without the low part of v", "(v.lo + f * u.lo);", "(0.0 * v.lo + f * u.lo);", asin_bound, acos_bound)
    I("denominator without the low part of u", "(v.lo + f * u.lo);", "(v.lo + 0.0 * u.lo);", asin_bound, acos_bound)
    I("quotient's remainder dropped", "a.lo += row[1] + ((tl - tl * z) + c);", "a.lo += row[1] + (0.0 * tl + c);", atan_bound)
    I("quotient's remainder without its rounded product", "(((num.hi - p.hi) - p.lo) +", "((num.hi - p.hi) +", atan_bound)
    I("table's low part dropped", "a.lo += row[1] + ((tl", "a.lo += 0.0 * row[1] + ((tl", atan_bound)
    I("reflection's low part dropped", "b.lo += reflect_lo[octant] +", "b.lo += 0.0 * reflect_lo[octant] +", acos_bound)
    I("row above the nearest", "u.hi / v.hi * 64.0 + GMATH_ATAN2_MAGIC;", "u.hi / v.hi * 64.0 + 1.0 + GMATH_ATAN2_MAGIC;", atan_bound)
    I("series term T^3/3 wrong by 2^-45", "(-1.0 / 3.0 + z *", "((-1.0 - 0x1p-45) / 3.0 + z *", atan_bound)
    I("series term T^7/7 wrong", "z * (-1.0 / 7.0 +", "z * (-1.0 / 6.5 +", atan_bound)
    I("series term T^9/9 dropped", "+ z * (1.0 / 9.0))));", "+ z * 0.0)));", atan_bound)
    I("1 - x^2 without the low part of x^2", "s = gmath_fast_two_sum(s.hi, s.lo - sq.lo);", "s = gmath_fast_two_sum(s.hi, s.lo);", asin_bound, acos_bound)
    I("1 - x^2 rounded", "- gg.lo) + s.lo) / (2.0 * g.hi);", "- gg.lo) + 0.0 * s.lo) / (2.0 * g.hi);", asin_bound, acos_bound)
    I("square root's remainder without its rounded square", "((s.hi - gg.hi) - gg.lo)", "(s.hi - gg.hi)", asin_bound, acos_bound)
    I("acos of a negative argument not reflected", "2u * (unsigned)negative + (unsigned)!steep", "2u * (unsigned)(negative && ax > 1.0) + (unsigned)!steep", acos_corpus)
    I("asin and atan are x below 2^-26", "#define GMATH_ARC_TINY 0x1p-30", "#define GMATH_ARC_TINY 0x1p-26", asin_corpus, atan_corpus)
    I("acos is pi/2 below 2^-50", "#define GMATH_ARC_COS_TINY 0x1p-60", "#define GMATH_ARC_COS_TINY 0x1p-50", acos_corpus)
    I("atan is pi/2 from 2^51 on", "#define GMATH_ARC_LARGE 0x1p54", "#define GMATH_ARC_LARGE 0x1p51", atan_corpus)

    for name, old, new in (("slow square root one step short", "for (int i = 0; i < 3; ++i) {", "for (int i = 0; i < 2; ++i) {"),
                           ("slow square root of an odd exponent", "rmp m = rm_scale(a, -2 * k);", "rmp m = rm_scale(a, -a.e);")):
        expect_rounding_test_fails("inverse/" + name, [("cr_sqrt.h", old, new)], by_root, test=INVERSE_TEST)
    I("slow series four terms short", "for (int i = 23; i >= 0; --i) {", "for (int i = 19; i >= 0; --i) {", by_sine, by_sum)
    I("slow angle halved five times and doubled six", "for (int i = 0; i < 6; ++i) {", "for (int i = 0; i < 5; ++i) {", by_sine)
    expect_rounding_test_fails("inverse/slow angle halved only five times", [(A, "for (int i = 0; i < 6; ++i) {", "for (int i = 0; i < 5; ++i) {"),
        (A, "rm_scale(rm_mul(t, sum), 6);", "rm_scale(rm_mul(t, sum), 5);")], by_sine, by_sum, test=INVERSE_TEST)
    I("slow angle of a negative x from pi/2", "rm_sub(rm_scale(gmath_cr_pi_half, 1), angle)", "rm_sub(gmath_cr_pi_half, angle)", by_sine)
    I("slow asin loses the sign", "  return rx.s ? rm_neg(angle) : angle;", "  return angle;", asin_corpus)
    I("slow bound too coarse to tell", "gmath_cr_slow_result(v, GMATH_CR_MP_ERROR)", "gmath_cr_slow_result(rm_raw(gmath_bits(gmath_double(rm_pack(v, 40, 1023) << 12)), 52, 1023), GMATH_CR_MP_ERROR)", atan_corpus, atan2_corpus)
    expect_rounding_test_fails("inverse/pi constant wrong in word 0", [("cr_constants.h", "0x3b139b22u", "0x3c139b22u")], by_sum, test=INVERSE_TEST)

    I("atan2 of a quotient below 2^-25 taken from the quotient", "#define GMATH_ATAN2_GAP 55", "#define GMATH_ATAN2_GAP 25", atan2_corpus)
    I("atan2 midpoints left to the quotient's rounding", "if (gap <= -1022 && gmath_atan2_tie(u, v)) {", "if (gap <= -5000 && gmath_atan2_tie(u, v)) {", below_tie, atan2_corpus)
    I("atan2 midpoints looked for one binade off", "return eu - ev == -1075 && p % q == 0;", "return eu - ev == -1074 && p % q == 0;", below_tie)
    I("atan2 midpoints only for a divisor that is a power of two", "return eu - ev == -1075 && p % q == 0;", "return eu - ev == -1075 && q == 1 && p % q == 0;", below_tie, atan2_corpus)
    I("atan2 quotient rounded twice", "gmath_atan2_scaled(mu, -60) / gmath_atan2_scaled(mv, -60 - gap)", "mu / mv * gmath_double((uint64_t)(gap + 1022 > 0 ? gap + 1022 : 0) << 52)", below_quotient, atan2_corpus)
    I("atan2 gap not limited", "  if (gap < -1080) {\n    gap = -1080;\n  }\n", "", below_quotient, atan2_corpus)
    I("atan2 exact quotient raises nothing", "return gmath_cr_tiny(gmath_atan2_scaled(mu, -60) / gmath_atan2_scaled(mv, -60 - gap));", "return gmath_atan2_scaled(mu, -60) / gmath_atan2_scaled(mv, -60 - gap);", raises)
    I("atan2 scaled only from 2^-1060 down", "ub < gmath_bits(0x1p-500)", "ub < gmath_bits(0x1p-1060)", "Atan2IsTheSameAtEveryScale", atan2_corpus)
    # ----- correct rounding: the hyperbolic functions and their inverses in exp_log.c -----
    HY = lambda name, old, new, *tests: expect_rounding_test_fails("hyperbolic/" + name, [(X, old, new)], *tests, test=HYPERBOLIC_TEST)
    hb = {f: (f.capitalize() + "FastPathStaysWithinItsBound", f.capitalize() + "CorpusBitForBit") for f in ("sinh", "cosh", "tanh", "asinh", "acosh", "atanh")}
    twice, sums, tsum = "SinhAndCoshOfTwiceAnArgument", "SinhAndCoshOfExactSums", "TanhOfExactSumsAndAsSinhOverCosh"
    asinh_id, acosh_id, atanh_id, tiny = "AsinhOfSinh", "AcoshAsAsinhAndCoshOfAcosh", "AtanhSumsAndTanhOfAtanh", "TinyArgumentsRoundAsTheSeries"
    refused = "HardCasesAreRefusedByTheFastTest"
    # every fast path trusted: the corpus sees the hard cases come out wrong
    HY("sinh and cosh fast path trusted for every argument", "if (gmath_cr_test(v.hi, v.lo, err, &y)) {\n    return k == 0", "if (gmath_cr_test(v.hi, v.lo, err, &y) || err > 0) {\n    return k == 0", hb["sinh"][1], hb["cosh"][1])
    for f in ("tanh", "asinh", "acosh", "atanh"):
        HY(f + " fast path trusted for every argument", "if (!gmath_cr_test(v.hi, v.lo, err, &y)) {\n    y = gmath_cr_slow_result(gmath_cr_%s_mp(" % f,
           "if (!gmath_cr_test(v.hi, v.lo, err, &y) && err < 0) {\n    y = gmath_cr_slow_result(gmath_cr_%s_mp(" % f, hb[f][1])
    # the fast paths: each term and each bound
    HY("sinh series term x^5/120 dropped", "gmath_fast_two_sum(s1.hi, t5.hi);\n  double lo = ((s1.lo + s2.lo) + (t3.lo + t5.lo)) + c7;", "gmath_fast_two_sum(s1.hi, 0.0 * t5.hi);\n  double lo = ((s1.lo + s2.lo) + (t3.lo + 0.0 * t5.lo)) + c7;", hb["sinh"][0])
    HY("sinh series low part of x^3/6 dropped", "(t3.lo + t5.lo)) + c7;", "(0.0 * t3.lo + t5.lo)) + c7;", hb["sinh"][0], hb["tanh"][0])
    HY("sinh series 1/7! wrong", "p = 1.0 / 5040.0 + ((z *", "p = 1.0 / 5000.0 + ((z *", hb["sinh"][0])
    HY("sinh series bound far too small", "* 0x1p-47 +\n         gmath_double(gmath_bits(v.hi) & GMATH_ABS_MASK) * 0x1p-98;", "* 0x1p-60 +\n         gmath_double(gmath_bits(v.hi) & GMATH_ABS_MASK) * 0x1p-98;", hb["sinh"][0])
    HY("cosh series low part of x^4/24 dropped", "(0.5 * sq.lo + t4.lo)) + c6;", "(0.5 * sq.lo + 0.0 * t4.lo)) + c6;", hb["cosh"][0])
    HY("cosh series low part of x^2 dropped", "(0.5 * sq.lo + t4.lo)) + c6;", "(0.0 * sq.lo + t4.lo)) + c6;", hb["cosh"][0])
    HY("cosh series 1/8! wrong", "1.0 / 720.0 + ((z * (1.0 / 40320.0)", "1.0 / 720.0 + ((z * (1.0 / 40000.0)", hb["cosh"][0])
    HY("cosh series bound without its relative part", "*err = c6 * 0x1p-47 + v.hi * 0x1p-98;", "*err = c6 * 0x1p-47;", hb["cosh"][0])
    HY("1/e^x without its low part", "    t.lo = il * scale;", "    t.lo = 0.0 * il;", hb["sinh"][0], hb["cosh"][0])
    HY("1/e^x left out from k = 30 on", "  if (k < 60) {", "  if (k < 30) {", hb["sinh"][0], hb["cosh"][0])
    HY("e^x without its low part in the sum", "(r.lo + v.lo) + t.lo);", "(r.lo + 0.0 * v.lo) + t.lo);", hb["sinh"][0], hb["cosh"][0])
    HY("sinh and cosh from e^x halved twice", "  *scale_k = k - 1;", "  *scale_k = k - 2;", hb["sinh"][1], hb["cosh"][1])
    HY("sinh and cosh from exponentials bound 32 times too small", "*err = e + r.hi * 0x1p-96;", "*err = (e + r.hi * 0x1p-96) * 0x1p-5;", hb["sinh"][0], hb["cosh"][0])
    HY("tanh quotient of the series bound 32 times too small", "*err = v.hi * (es / s.hi + ec) + v.hi * 0x1p-99;", "*err = (v.hi * (es / s.hi + ec) + v.hi * 0x1p-99) * 0x1p-5;", hb["tanh"][0])
    HY("tanh denominator w + 1", "gmath_pair d = gmath_two_sum(2.0, w.hi);", "gmath_pair d = gmath_two_sum(1.0, w.hi);", hb["tanh"][1])
    HY("tanh denominator without the low part of w", "  d.lo += w.lo;\n", "", hb["tanh"][0])
    HY("tanh bound of w not scaled down", "*err = 2.0 * ew / (d.hi * d.hi) + v.hi * 0x1p-99;", "*err = 2.0 * ew / (d.hi * d.hi * 64.0) + v.hi * 0x1p-99;", hb["tanh"][0])
    HY("quotient pairs without the low part of the divisor", "- qh * b.lo) / b.hi;", ") / b.hi;", hb["tanh"][0], hb["atanh"][0])
    expect_rounding_test_fails("hyperbolic/square root pairs without the remainder's low part", [("cr_sqrt.h", "(((a.hi - gg.hi) - gg.lo) + a.lo) / (2.0 * r.hi);", "((a.hi - gg.hi) + a.lo) / (2.0 * r.hi);")],
                               hb["asinh"][0], hb["acosh"][0], test=HYPERBOLIC_TEST)
    HY("logarithm of a pair without its low part", "gmath_pair v = gmath_cr_log_of_pair(s, err);", "s.lo = 0.0;\n  gmath_pair v = gmath_cr_log_of_pair(s, err);", hb["asinh"][0], hb["acosh"][0], hb["atanh"][0])
    HY("asinh and acosh for large x without 1/(4x^2)", "v.lo + c * (0.25 / (x * x))", "v.lo + c * (0.0 / (x * x))", hb["asinh"][0], hb["acosh"][0])
    HY("asinh and acosh for large x are log x", "gmath_cr_log_fast(e + 1, m, row, err);", "gmath_cr_log_fast(e, m, row, err);", hb["asinh"][1], hb["acosh"][1])
    HY("asinh small argument without the low part of x^2/(1 + r)", "w = gmath_fast_two_sum(w.hi, w.lo + t.lo);", "w = gmath_fast_two_sum(w.hi, w.lo);", hb["asinh"][0])
    HY("asinh 1 + x^2 without its low part", "  q.lo += sq.lo;\n", "", hb["asinh"][0])
    HY("acosh 2t + t^2 without its low part", "  a.lo += sq.lo;\n", "", hb["acosh"][0])
    HY("acosh 1 + w without the low part of the root", "s = gmath_fast_two_sum(s.hi, s.lo + r.lo);\n  return gmath_cr_log_far(s, err);\n}\n\n/*\n * acosh x for", "s = gmath_fast_two_sum(s.hi, s.lo);\n  return gmath_cr_log_far(s, err);\n}\n\n/*\n * acosh x for", hb["acosh"][0])
    HY("atanh 1 + q without the low part of q", "s = gmath_fast_two_sum(s.hi, s.lo + q.lo);", "s = gmath_fast_two_sum(s.hi, s.lo);", hb["atanh"][0])
    HY("atanh not halved", "  v.hi *= 0.5;\n  v.lo *= 0.5;\n", "", hb["atanh"][1])
    # the edges and the special arms
    HY("sinh and tanh are x below 2^-26", "#define GMATH_CR_HYP_TINY 0x1p-27", "#define GMATH_CR_HYP_TINY 0x1p-25", hb["sinh"][1], hb["tanh"][1])
    HY("series used up to 1", "#define GMATH_CR_HYP_SERIES 0.5", "#define GMATH_CR_HYP_SERIES 1.0", hb["sinh"][0], hb["cosh"][0], hb["tanh"][0])
    HY("overflow one double early", "#define GMATH_CR_HYP_OVER 0x1.633ce8fb9f87ep9", "#define GMATH_CR_HYP_OVER 0x1.633ce8fb9f87dp9", hb["sinh"][1], hb["cosh"][1])
    HY("tanh is 1 from 19 on", "#define GMATH_CR_TANH_ONE 0x1.319999999999ap4", "#define GMATH_CR_TANH_ONE 0x1.3p4", hb["tanh"][1])
    HY("logarithms near 1 used up to 2^-6", "#define GMATH_CR_ARC_NEAR 0x1.fp-8", "#define GMATH_CR_ARC_NEAR 0x1p-6", hb["asinh"][0], hb["acosh"][0], hb["atanh"][0])
    HY("asinh and acosh as log 2x from 2^10 on", "#define GMATH_CR_ARC_LARGE 0x1p26", "#define GMATH_CR_ARC_LARGE 0x1p10", hb["asinh"][0], hb["acosh"][0])
    HY("cosh of a tiny argument is 1 plus an ulp", "    return 1.0;\n  }\n  if (ab > GMATH_INF_BITS) {\n    return gmath_nan_of(x);\n  }\n  if (ab == GMATH_INF_BITS) {\n    return gmath_double(GMATH_INF_BITS);", "    return 1.0 + 0x1p-52;\n  }\n  if (ab > GMATH_INF_BITS) {\n    return gmath_nan_of(x);\n  }\n  if (ab == GMATH_INF_BITS) {\n    return gmath_double(GMATH_INF_BITS);", hb["cosh"][1], tiny)
    HY("sinh loses its sign", "gmath_cr_sinh_cosh_finite(gmath_double(ab), 0)) | (xb & GMATH_SIGN_BIT));", "gmath_cr_sinh_cosh_finite(gmath_double(ab), 0)));", hb["sinh"][1])
    HY("acosh of 1 is not 0", "  if (xb == 0x3ff0000000000000ull) {\n    return 0.0;", "  if (xb == 0x3ff0000000000000ull) {\n    return 0x1p-1074;", hb["acosh"][1])
    HY("atanh's pole a NaN", "return gmath_div_by_zero(xb & GMATH_SIGN_BIT); /* the pole */", "return gmath_invalid(); /* the pole */", hb["atanh"][1])
    # the slow paths, and an identity for each kind of error
    HY("slow sinh and cosh series six terms short", "for (unsigned i = 26; i > 0; --i) {", "for (unsigned i = 20; i > 0; --i) {", twice, sums, asinh_id)
    HY("slow sinh series a little high", "return cosh ? sum : rm_mul(xx, sum);", "return cosh ? sum : rm_add(rm_mul(xx, sum), rm_scale(rm_mul(xx, sum), -200));", asinh_id)
    HY("slow cosh series a little high", "return cosh ? sum : rm_mul(xx, sum);", "return cosh ? rm_add(sum, rm_scale(sum, -200)) : rm_mul(xx, sum);", twice, sums)
    HY("slow sinh and cosh from e^x a little high", "return rm_scale(cosh ? rm_add(e, r) : rm_sub(e, r), -1);", "return rm_scale(rm_add(cosh ? rm_add(e, r) : rm_sub(e, r), rm_scale(e, -200)), -1);", twice, sums, asinh_id)
    HY("slow 1/e^x a little high", "rmp r = rm_div(one, e);", "rmp r = rm_div(rm_add(one, rm_scale(one, -200)), e);", twice, sums)
    HY("slow tanh from e^2x a little high", "return rm_div(rm_sub(e, one), rm_add(e, one));", "return rm_div(rm_add(rm_sub(e, one), rm_scale(e, -200)), rm_add(e, one));", tsum)
    HY("slow tanh series a little high", "return rm_div(gmath_cr_sinh_cosh_mp(x, 0), gmath_cr_sinh_cosh_mp(x, 1));", "return rm_div(rm_add(gmath_cr_sinh_cosh_mp(x, 0), rm_scale(gmath_cr_sinh_cosh_mp(x, 0), -200)), gmath_cr_sinh_cosh_mp(x, 1));", tsum, atanh_id)
    HY("slow asinh small a little high", "return rm_scale(gmath_cr_atanh2_mp(rm_div(xx, root)), -1);", "return rm_scale(rm_add(gmath_cr_atanh2_mp(rm_div(xx, root)), rm_scale(xx, -200)), -1);", asinh_id, acosh_id)
    HY("slow asinh large a little high", "  return gmath_cr_log_mp(rm_add(xx, root));\n}\n\n/* asinh x outside", "  return rm_add(gmath_cr_log_mp(rm_add(xx, root)), rm_scale(xx, -200));\n}\n\n/* asinh x outside", asinh_id, acosh_id)
    HY("slow acosh near 1 a little high", "return gmath_cr_atanh2_mp(rm_div(w, rm_add(w, rm_uint(2))));", "return rm_add(gmath_cr_atanh2_mp(rm_div(w, rm_add(w, rm_uint(2)))), rm_scale(w, -200));", acosh_id)
    HY("slow acosh large a little high", "  return gmath_cr_log_mp(rm_add(xx, root));\n}\n\n/* acosh x for", "  return rm_add(gmath_cr_log_mp(rm_add(xx, root)), rm_scale(rm_uint(1), -200));\n}\n\n/* acosh x for", acosh_id)
    HY("slow atanh small a little high", "return rm_scale(gmath_cr_atanh2_mp(xx), -1);", "return rm_scale(rm_add(gmath_cr_atanh2_mp(xx), rm_scale(xx, -200)), -1);", atanh_id)
    HY("slow atanh large a little high", "return rm_scale(gmath_cr_log_mp(rm_div(rm_add(one, xx), rm_sub(one, xx))), -1);", "return rm_scale(rm_add(gmath_cr_log_mp(rm_div(rm_add(one, xx), rm_sub(one, xx))), rm_scale(one, -200)), -1);", atanh_id)
    expect_rounding_test_fails("hyperbolic/slow square root one step short", [("cr_sqrt.h", "for (int i = 0; i < 3; ++i) {", "for (int i = 0; i < 2; ++i) {")],
                               asinh_id, acosh_id, test=HYPERBOLIC_TEST)
    HY("slow series of atanh ten terms short", "  for (int i = 49; i >= 0; --i) {\n    sum = rm_add(rm_over(one, (unsigned)(2 * i + 1)), rm_mul(s2, sum));", "  for (int i = 39; i >= 0; --i) {\n    sum = rm_add(rm_over(one, (unsigned)(2 * i + 1)), rm_mul(s2, sum));", asinh_id, atanh_id)
    hrc = table_variant("hyperbolic-control", [], HYPERBOLIC_TEST)
    if hrc is not None:
        r = subprocess.run([str(hrc / "testElementaryTables"), "--gtest_brief=1"], capture_output=True, text=True, env=run_env())
        if r.returncode != 0:
            fail("control: testCorrect_rounding_hyperbolic fails on the unplanted copy:\n%s" % r.stdout[-1500:])
        else:
            print("  ok   control: the unplanted copy passes testCorrect_rounding_hyperbolic")
    itc = table_variant("inverse-control", [], INVERSE_TEST)
    if itc is not None:
        r = subprocess.run([str(itc / "testElementaryTables"), "--gtest_brief=1"], capture_output=True, text=True, env=run_env())
        if r.returncode != 0:
            fail("control: testCorrect_rounding_inverse fails on the unplanted copy:\n%s" % r.stdout[-1500:])
        else:
            print("  ok   control: the unplanted copy passes testCorrect_rounding_inverse")
    # ----- rounding: cbrt and hypot, caught by testCorrect_rounding_roots -----
    RT = lambda name, fname, old, new, *tests: expect_rounding_test_fails(name, [(fname, old, new)], *tests, test=ROOTS_TEST)
    C = "cbrt.c"
    cbrt_path, cbrt_bound, cbrt_cubes = "CbrtCorpusBitForBitThroughEachPath", "CbrtFastPathWithinHalfItsBound", "CbrtOfEveryExactCube"
    hypot_path, hypot_bound, hypot_ties = "HypotCorpusBitForBitThroughEachPath", "HypotFastPathWithinHalfItsBound", "HypotTiesAreDecidedExactly"
    hypot_flags = "HypotExceptionsFollowTheResult"
    RT("roots/cbrt bound 2^-100", C, "#define GMATH_CBRT_ERROR 0x1p-80", "#define GMATH_CBRT_ERROR 0x1p-100", cbrt_bound)
    RT("roots/cbrt fast path trusted", C, "if (!gmath_cr_test(v.hi, v.lo, GMATH_CBRT_ERROR * v.hi, &root) && cbrt_above_midpoint(a, root)) {",
       "if ((void)gmath_cr_test(v.hi, v.lo, GMATH_CBRT_ERROR * v.hi, &root), 0) {", cbrt_path)
    RT("roots/cbrt second-order term dropped", C, "v.lo = t - (t * t) * (3.0 * (y * inverse));", "v.lo = t;", cbrt_path, cbrt_bound)
    RT("roots/cbrt midpoint comparison reversed", C, "rm_mul(rm_mul(t, t), t)) > 0;", "rm_mul(rm_mul(t, t), t)) < 0;", cbrt_path, "CbrtMidpointCubesAreNeverDoubles")
    RT("roots/cbrt cubes not recognized", C, "if (((0x9249249249249249ull >> zeros) & 1u) == 0) {", "if (1) {", cbrt_cubes)
    RT("roots/cbrt cube check skipped", C, "return root * root * root == odd;", "return 1;", cbrt_path, cbrt_cubes)
    RT("roots/cbrt cube's power of two dropped", C, "c <<= cbrt_trailing(n) / 3u;", "c <<= 0;", cbrt_path, cbrt_cubes)
    RT("roots/hypot bound 2^-90", H, "#define GMATH_HYPOT_ERROR 0x1p-73", "#define GMATH_HYPOT_ERROR 0x1p-90", hypot_bound)
    RT("roots/hypot unit bound 2^-40", H, "#define GMATH_HYPOT_UNIT_ERROR 0x1p-21", "#define GMATH_HYPOT_UNIT_ERROR 0x1p-40", hypot_bound)
    RT("roots/hypot fast path trusted", H, "if (v.lo != 0 && !gmath_cr_test(v.hi, v.lo, GMATH_HYPOT_ERROR * v.hi, &result)) {",
       "if (v.lo != 0 && ((void)gmath_cr_test(v.hi, v.lo, GMATH_HYPOT_ERROR * v.hi, &result), 0)) {", hypot_path, hypot_ties)
    RT("roots/hypot units fast path trusted", H, "  if (!gmath_cr_test(t.hi, t.lo + n.lo, GMATH_HYPOT_UNIT_ERROR, &r)) {\n    return 0;",
       "  if ((void)gmath_cr_test(t.hi, t.lo + n.lo, GMATH_HYPOT_UNIT_ERROR, &r), 0) {\n    return 0;", hypot_path)
    RT("roots/hypot units not rounded at 1", H, "gmath_fast_two_sum(n.hi < 0x1p52 ? 0x1p52 : 0.0, n.hi);", "gmath_fast_two_sum(0.0, n.hi);", hypot_path)
    RT("roots/hypot exact path of one leg", H, "  (void)gmath_hypot_add(&sum, b);\n", "  (void)gmath_hypot_add(&sum, 0.0 * b);\n", hypot_path)
    RT("roots/hypot exact path overflow silent", H, "    return gmath_bits(result) == GMATH_INF_BITS ? gmath_overflow(0) : result;", "    return result;", hypot_flags)
    RT("roots/hypot exact subnormal results inexact", H, "  if (hypot_maybe_square(abits, bbits) || !hypot_units(abits, bbits, &bits)) {",
       "  if (!hypot_units(abits, bbits, &bits)) {", hypot_flags)
    RT("roots/hypot square filter modulo 63 wrong", H, "#define GMATH_HYPOT_SQUARES63 0x0402483012450293ull", "#define GMATH_HYPOT_SQUARES63 0x0402483012450292ull", hypot_flags)
    RT("roots/hypot inexact normal result from the exact path", H, "      return gmath_cr_tiny(gmath_double(bits)); /* normal: inexact */", "      return gmath_double(bits);", "HypotSubnormalLegsTakingTheExactPath")
    otc = table_variant("roots-control", [], ROOTS_TEST)
    if otc is not None:
        r = subprocess.run([str(otc / "testElementaryTables"), "--gtest_brief=1"], capture_output=True, text=True, env=run_env())
        if r.returncode != 0:
            fail("control: testCorrect_rounding_roots fails on the unplanted copy:\n%s" % r.stdout[-1500:])
        else:
            print("  ok   control: the unplanted copy passes testCorrect_rounding_roots")
    rtc = table_variant("rounding-control", [], ROUNDING_TEST)
    if rtc is not None:
        r = subprocess.run([str(rtc / "testElementaryTables"), "--gtest_brief=1"], capture_output=True, text=True, env=run_env())
        if r.returncode != 0:
            fail("control: testCorrect_rounding fails on the unplanted copy:\n%s" % r.stdout[-1500:])
        else:
            print("  ok   control: the unplanted copy passes testCorrect_rounding")

    # ----- hash: one ulp of a table entry -----
    for j, col, how in ((8, "atan F hi", "down"), (40, "atan F hi", "up")):
        expect_hash_fails("table/atan2 row %d %s %s one ulp" % (j, col, how), [row_patch(AT, AROWS, j, 0, how)])

    # ----- table: a table that no corpus input can show wrong -----
    TT = lambda name, patches, which: expect_table_test_fails(name, patches, "ElementaryTables." + which)
    ktc = table_variant("table-control", [])
    if ktc is not None:
        r = subprocess.run([str(ktc / "testElementaryTables"), "--gtest_brief=1"], capture_output=True, text=True, env=run_env())
        if r.returncode != 0:
            fail("control: testElementary_tables fails on the unplanted copy:\n%s" % r.stdout[-1500:])
        else:
            print("  ok   control: the unplanted copy passes testElementary_tables")
    TT("table/exp row 3 lo zeroed", [row_patch(ET, EXPTAB, 3, 1, "zero")], "ExpTableMatchesTwoToTheJOver128")
    TT("table/exp row 100 hi down one ulp", [row_patch(ET, EXPTAB, 100, 0, "down")], "ExpTableMatchesTwoToTheJOver128")
    TT("table/log row 40 t_lo up one ulp", [row_patch(ET, LOGROWS, 40, 2, "up")], "LogRowsAreMinusLogOfTheirMultiplier")
    TT("table/log row 10 c has 27 bits", [row_patch(ET, LOGROWS, 10, 0, "up")], "LogRowsAreMinusLogOfTheirMultiplier")
    TT("table/log offset pattern shifted", [define_patch(ET, "GMATH_LOG_OFF", "0x3FE6B00000000000ULL")], "LogRowsAreMinusLogOfTheirMultiplier")
    TT("table/log row 74 c not 1", [row_patch(ET, LOGROWS, 74, 0, "up")], "LogRowsAreMinusLogOfTheirMultiplier")
    TT("table/atan2 row 30 lo zeroed", [row_patch(AT, AROWS, 30, 1, "zero")], "Atan2RowsAreTheTaylorSeriesOfArctangent")
    TT("table/atan2 row 3 hi up one ulp", [row_patch(AT, AROWS, 3, 0, "up")], "Atan2RowsAreTheTaylorSeriesOfArctangent")
    TT("table/atan2 row 100 differs from row 64", [row_patch(AT, AROWS, 100, 2, "up")], "Atan2RowsAreTheTaylorSeriesOfArctangent")
    for j in (8, 40, 56):
        for label, col, delta in ATAN_G:
            TT("table/atan2 row %d %s off by %g" % (j, label, delta), [row_patch(AT, AROWS, j, col, "rel", delta)], "Atan2RowsAreTheTaylorSeriesOfArctangent")
    TT("table/hypot start row 5 off by 1%", [(HT, hypot_row(5)[0], hypot_row(5)[1])], "HypotReciprocalSquareRootStart")
    TT("table/hypot start row 300 off by 1%", [(HT, hypot_row(300)[0], hypot_row(300)[1])], "HypotReciprocalSquareRootStart")
    TT("table/exp poly c3 off by 2^-6 (the table test sees it)", [coef_patch(ET, "gmath_exp_poly", 3, "rel", rel(6))], "ExpPolynomialOverTheReducedRange")
    for label, k, delta in EXP_C:
        TT("table/exp poly %s off by %g" % (label, delta), [coef_patch(ET, "gmath_exp_poly", k, "rel", delta)], "ExpPolynomialOverTheReducedRange")
    TT("table/exp magic number 2^52 not 1.5 * 2^52", [define_patch(E, "GMATH_EXP_MAGIC", "0x1.0p52")], "ConstantsAreTheirDefinitions")
    TT("table/log2f Taylor quadratic wrong", [(E, "double p = z + (z * z) * (-0.5 + z *", "double p = z + (z * z) * (-0.25 + z *")], "Log2FloatKernelHasSubUlpReserve")
    TT("table/L1 not 30 bits", [define_patch(ET, "GMATH_EXP_L1", "0x1.62e42fe800001p-8")], "ConstantsAreTheirDefinitions")
    TT("table/ln2 low part dropped", [define_patch(ET, "GMATH_LN2_LO", "0x0p+0")], "ConstantsAreTheirDefinitions")

    # ----- corpus: the oracle's data is wrong or missing -----
    def corpus_variant(name, edit):
        d = work / name
        shutil.copytree(CORPUS, d)
        edit(d)
        return d

    @queued
    def expect_corpus_refused(name, edit):
        d = corpus_variant("corpus-" + name, edit)
        rc, failed, out = run_test(ctl, d)
        if rc == 0:
            fail("corpus/%s: testElementary passed on a damaged corpus" % name)
        elif ORACLE_TEST not in failed:
            fail("corpus/%s: testElementary failed (%s) but not the oracle test" % (name, failed))
        else:
            say("  ok   %-52s refused by %s" % ("corpus/" + name, ORACLE_TEST))

    def wrong_answer(fn):
        def edit(d):
            lines = (d / (fn + ".corpus")).read_text().split("\n")
            i = next(k for k, l in enumerate(lines) if not l.startswith("#") and l.strip() and k > 600)
            f = lines[i].split()
            f[-2] = "%016x" % (int(f[-2], 16) + 3)
            lines[i] = " ".join(f)
            (d / (fn + ".corpus")).write_text("\n".join(lines))
        return edit

    def short_file(fn):
        def edit(d):
            lines = (d / (fn + ".corpus")).read_text().split("\n")
            (d / (fn + ".corpus")).write_text("\n".join(lines[:200]) + "\n")
        return edit

    def missing_file(fn):
        def edit(d):
            (d / (fn + ".corpus")).unlink()
        return edit

    def empty_file(fn):
        def edit(d):
            (d / (fn + ".corpus")).write_text("# nothing\n")
        return edit

    def wrong_infinity(d):
        # an expected overflow that the library answers with a finite number: change r of the first 'inf' result of exp to DBL_MAX
        lines = (d / "exp.corpus").read_text().split("\n")
        for i, l in enumerate(lines):
            f = l.split()
            if len(f) == 3 and f[1] == "7ff0000000000000" and not l.startswith("#"):
                f[1] = "7fefffffffffffff"
                lines[i] = " ".join(f)
                break
        (d / "exp.corpus").write_text("\n".join(lines))

    if ctl is not None:
        d = corpus_variant("corpus-control", lambda d: None)
        rc, failed, out = run_test(ctl, d)
        if rc != 0:
            fail("corpus control: a copy of the committed corpus fails testElementary:\n%s" % out[-1500:])
        else:
            print("  ok   control: a copy of the committed corpus passes testElementary")
        for fn in ("atan2", "exp", "log", "pow", "hypot"):
            expect_corpus_refused("%s one wrong answer (3 ulp)" % fn, wrong_answer(fn))
            expect_corpus_refused("%s truncated file" % fn, short_file(fn))
            expect_corpus_refused("%s missing file" % fn, missing_file(fn))
            expect_corpus_refused("%s empty file" % fn, empty_file(fn))
        expect_corpus_refused("exp expected infinity answered finite", wrong_infinity)

        # The committed hash file: a changed hash, a changed count, a changed per-function line, an emptied file and a missing one.
        exe = work / "control" / "corpus-hash"
        real = (CORPUS / "trig.hash").read_text()
        real_count = re.search(r"^count (\d+)", real, re.M).group(1)
        fn_line = re.search(r"^fn pow (\w+) (\d+)", real, re.M)
        cases = (("changed hash", "hash 0000000000000000\ncount %s\n" % real_count),
                 ("changed count", re.sub(r"^count \d+", "count 1", real, flags=re.M)),
                 ("changed fn hash", real.replace("fn pow " + fn_line.group(1), "fn pow 0000000000000000")),
                 ("changed fn count", real.replace("fn pow %s %s" % (fn_line.group(1), fn_line.group(2)), "fn pow %s 1" % fn_line.group(1))),
                 ("no fn lines", re.sub(r"^fn .*\n", "", real, flags=re.M)),
                 ("emptied file", ""), ("missing file", False))
        for label, content in cases:
            hf = work / ("hash-" + label.replace(" ", "-"))
            if content is False:
                hf = work / "no-such-hash-file"
            else:
                hf.write_text(content)
            rc, out = hash_gate(exe, hf)
            if rc == 0:
                fail("hash file/%s: the gate passed" % label)
            else:
                say("  ok   %-52s refused by check-corpus-hash" % ("hash file/" + label))

    with ThreadPoolExecutor(max_workers=jobs) as pool:
        for fut in [pool.submit(t) for t in tasks]:
            fut.result()

    if failures:
        print("check-planted-elem: %d failure(s)" % len(failures), file=sys.stderr)
        sys.exit(1)
    print("check-planted-elem: every planted defect is caught, and the control passes")


def coef_define(fname, name, delta):
    """The patch that changes a #define'd hexadecimal constant by the relative amount delta."""
    text = (SRC / fname).read_text()
    m = re.search(r"^#define %s (\S+)$" % re.escape(name), text, re.M)
    if m is None:
        fail("%s is not in %s where the plant looks" % (name, fname))
        return (fname, "", "")
    v = float.fromhex(m.group(1))
    return (fname, m.group(0), "#define %s %s" % (name, hexf(v * (1.0 + delta))))


def hypot_row(i):
    """The patch text that changes row i of the hypot starting table by one per cent."""
    text = (SRC / HT).read_text()
    body = re.search(r"gmath_hypot_rsqrt\[[^\]]*\] = \{\n(.*)\};", text, re.S).group(1)
    toks = re.findall(r"-?0x[0-9a-fp.+-]+", body)
    old = toks[i]
    new = hexf(float.fromhex(old) * 1.01)
    return (old, new)


if __name__ == "__main__":
    main()
