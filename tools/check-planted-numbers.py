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
"""Show that testDigits, testSum, testHypot_n and testBinary16 fail on planted defects.

For each defect below, a copy of one source file gets one literal replacement
(which must match exactly once), is compiled with the library's flags, and is
linked with the other library objects and the test.  The test must fail.  Each
source unchanged is the control: it must pass.

What is NOT planted, and why: the estimate of the leading power in
radix_shortest.c and the loop that lowers it (the table rounds down, so an
overestimate is at most rare, and the loop that raises it is planted), and the
limit of 2^30 additions between carry propagations in sum.c (a smaller or
larger limit changes no result a test can reach without 2^30 additions; the
propagation itself is planted, and testSum forces it on every addition).

Run by `make check-planted-numbers` from the library directory, with the
build's flags in the PLANT_* environment variables.
"""

import os
import re
import shlex
import shutil
import subprocess
import sys
from pathlib import Path

D, R, S, B = "src/decimal/digits.c", "src/decimal/radix_shortest.c", "src/elementary/sum.c", "src/elementary/binary16.c"
H = "src/elementary/hypot_n.c"
TESTS = {D: "digits", R: "digits", S: "sum", B: "binary16", H: "hypot_n"}

PLANTS = [
    ("digits: away from zero is ignored", D, "return tie == GMATH_DECIMAL_TIE_AWAY || odd;", "return odd && tie < 2;"),
    ("digits: every halfway case goes up", D, "return tie == GMATH_DECIMAL_TIE_AWAY || odd;", "return odd || tie < 2;"),
    ("digits: nothing after a 5 is looked at", D, "if (x->digits[i] != '0') {", "if (x->digits[i] != '0' && i < 0) {"),
    ("digits: a carry keeps the exponent", D, "      lead++;\n", "\n"),
    ("digits: a carry does not lengthen the fraction form", D, "        n++;\n      }", "      }"),
    ("digits: a wrong power of five", D, "1220703125u, 0)", "1220703124u, 0)"),
    ("digits: leading zeros kept", D, "if (length == 0 && nine[j] == '0') {", "if (length < 0 && nine[j] == '0') {"),
    ("digits: a value just below one unit is dropped", D, "} else if (keep >= 0) {", "} else if (keep > 0) {"),
    ("digits: 101 significant digits refused", D, "significant_digits > GMATH_DECIMAL_MAX_SIGNIFICANT", "significant_digits >= GMATH_DECIMAL_MAX_SIGNIFICANT"),
    ("radix: the midpoints never inside", R, "bool inclusive = (m & 1u) == 0;", "bool inclusive = m == 0;"),
    ("radix: the midpoints always inside", R, "bool inclusive = (m & 1u) == 0;", "bool inclusive = m != 0;"),
    ("radix: the gap below a power of two not halved", R, "bool closer_below = frac == 0 && biased > 1;", "bool closer_below = frac == 0 && biased > 2047;"),
    ("radix: a tie judged by the last digit", R, "(radix & 1u) != 0 ? (parity ^ digit) & 1u : digit & 1u", "parity > 1u ? 0u : digit & 1u"),
    ("radix: a tie goes down", R, "(c == 0 && with_digit != 0)", "(c == 0 && with_digit > 1)"),
    ("radix: never raised when both would do", R, "up = c > 0 ||", "up = c > 2 ||"),
    ("radix: the leading power not raised", R, "if (!(inclusive ? c >= 0 : c > 0)) {", "if (c < 2) {"),
    ("sum: ties go up", S, "if (guard && (sticky || (mantissa & 1u) != 0)) {", "if (guard) {"),
    ("sum: the bits below the guard ignored", S, "if (guard && (sticky || (mantissa & 1u) != 0)) {", "if (guard && ((sticky && drop > 4000u) || (mantissa & 1u) != 0)) {"),
    ("sum: the guard's own word ignored", S, "if (below % 32u != 0) {", "if (below % 32u > 31) {"),
    ("sum: the carry scaled wrong", S, "/ INT64_C(4294967296);", "/ INT64_C(2147483648);"),
    ("sum: the third word dropped", S, "sum->word[i + 2] += part2;", "sum->word[i + 2] += part2 * 0;"),
    ("sum: -0 alone gives +0", S, "if (bits != 0x8000000000000000ull) {", "if (bits != 1) {"),
    ("sum: opposite infinities give an infinity", S, "infinities == (GMATH_SUM_PLUS_INFINITY | GMATH_SUM_MINUS_INFINITY))", "infinities == 99u)"),
    ("sum: overflow one binade late", S, "field >= 0x7feu", "field > 0x7feu"),
    ("sum: a rounding carry lost", S, "          field++;\n", "\n"),
    ("sum: the sign lost", S, "sign = 0x8000000000000000ull;\n", "sign = 0;\n"),
    ("sum: the pending count not reset", S, "    sum->pending = 0;\n", "\n"),
    ("hypot: ties go up", H, "(sticky || inexact || (k & 1u) != 0)", "(sticky || inexact || k != 0)"),
    ("hypot: the dropped bits ignored", H, "(sticky || inexact || (k & 1u) != 0)", "(inexact || (k & 1u) != 0)"),
    ("hypot: the root's remainder ignored", H, "(sticky || inexact || (k & 1u) != 0)", "(sticky || (k & 1u) != 0)"),
    ("hypot: a small root truncated", H, "result = q + (above_half ? 1u : 0u);", "result = q;"),
    ("hypot: a carry lost", H, "while (v != 0 && at < GMATH_HYPOT_WORDS) {", "for (int once = 0; once < 2 && at < GMATH_HYPOT_WORDS; once++) {"),
    ("hypot: a NaN beats an infinity", H, "(hypot->seen & SEEN_INFINITY) != 0", "hypot->seen == SEEN_INFINITY"),
    ("binary16: ties go up", B, "(rest == half && (kept & 1u) != 0)", "rest == half"),
    ("binary16: truncated", B, "    kept++;\n", "    kept += 0;\n"),
    ("binary16: rounded through float", B, "  memcpy(&bits, &x, sizeof bits);\n  unsigned sign", "  x = (double) (float) x;\n  memcpy(&bits, &x, sizeof bits);\n  unsigned sign"),
    ("binary16: zero from 2^-25 up", B, "if (e < -25) {", "if (e < -24) {"),
    ("binary16: the subnormal shift one short", B, "42 + (-14 - e)", "42 + (-15 - e)"),
    ("binary16: overflow one binade late", B, "if (e > 15) {", "if (e > 16) {"),
    ("binary16: a NaN made an infinity", B, "0x7e00u | (unsigned) (frac >> 42)", "0x7c00u"),
    ("binary16: a widened NaN left signalling", B, "u |= 0x0008000000000000ull; /* quiet */", "u |= 0;"),
]


def main():
    env = os.environ
    work = Path(env["PLANT_WORK"])
    cc = shlex.split(env["PLANT_CC"])
    cflags = shlex.split(env["PLANT_CFLAGS"])
    cxx = shlex.split(env["PLANT_CXX"])
    ldflags = shlex.split(env["PLANT_LDFLAGS"])
    obj_dir = Path(env["PLANT_OBJ_DIR"])
    test_dir = Path(env["PLANT_TEST_OBJ_DIR"])
    objects = shlex.split(env["PLANT_OBJS"])
    run_env = dict(env)
    run_env["LD_LIBRARY_PATH"] = env["PLANT_LD_PATH"]
    run_env.pop("GMATH_NUMBER_CORPUS_DIR", None)
    failures = []

    def fail(message):
        failures.append(message)
        sys.stderr.write("check-planted-numbers: FAIL: %s\n" % message)

    def build_and_run(name, source, patch):
        d = work / re.sub(r"[^a-z0-9]+", "-", name.lower()).strip("-")
        d.mkdir(parents=True)
        text = Path(source).read_text()
        if patch is not None:
            old, new = patch
            if text.count(old) != 1:
                fail("%s: the text matches %d times in %s, not once; the plant has rotted" % (name, text.count(old), source))
                return None
            text = text.replace(old, new)
        copy = d / Path(source).name
        copy.write_text(text)
        planted = d / (copy.stem + ".o")
        r = subprocess.run(cc + cflags + ["-I", str(Path(source).parent), "-c", str(copy), "-o", str(planted)],
                           capture_output=True, text=True)
        if r.returncode != 0:
            fail("%s: the planted copy does not compile:\n%s" % (name, r.stderr))
            return None
        replaced = os.path.normpath(obj_dir / Path(source).relative_to("src").with_suffix(".o"))
        others = [o for o in objects if os.path.normpath(o) != replaced]
        if len(others) != len(objects) - 1:
            fail("%s: %s is not one of the library's objects" % (name, replaced))
            return None
        test = d / "test"
        r = subprocess.run(cxx + ["-o", str(test), str(test_dir / ("test_%s.o" % TESTS[source])), str(planted)] + others + ldflags,
                           capture_output=True, text=True)
        if r.returncode != 0:
            fail("%s: the planted test does not link:\n%s%s" % (name, r.stdout, r.stderr))
            return None
        return subprocess.run([str(test), "--gtest_brief=1"], capture_output=True, text=True, env=run_env, timeout=600)

    shutil.rmtree(work, ignore_errors=True)
    work.mkdir(parents=True)
    for source in TESTS:
        r = build_and_run("control " + Path(source).stem, source, None)
        if r is not None and r.returncode != 0:
            fail("control %s: the unplanted copy fails:\n%s" % (source, r.stdout[-2000:]))
    for name, source, old, new in PLANTS:
        r = build_and_run(name, source, (old, new))
        if r is None:
            continue
        if r.returncode == 0:
            fail("%s: the test passed with the defect planted" % name)
            continue
        failed = sorted(set(re.findall(r"\[\s*FAILED\s*\]\s+(\w+\.\w+)", r.stdout)))
        if not failed and not (r.returncode < 0 or r.returncode >= 128):
            fail("%s: the test ended with %d and named no failed test:\n%s" % (name, r.returncode, r.stdout[-2000:]))
            continue
        print("  ok   %-56s caught by %s" % (name, ", ".join(failed) or "a signal"))
    if failures:
        sys.stderr.write("check-planted-numbers: %d failure(s)\n" % len(failures))
        return 1
    print("check-planted-numbers: all %d plants seen, %d controls pass" % (len(PLANTS), len(TESTS)))
    return 0


sys.exit(main())
