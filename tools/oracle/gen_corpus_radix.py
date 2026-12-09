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
"""Write tests/corpus/radix.corpus: integers written in radix 2 to 36 and the
double each rounds to, for gmath_radix_to_double and gmath_radix_parse.

Usage: gen_corpus_radix.py OUTPUT [SEED]

The reference is exact: the value is a Python integer, and it is rounded to a
double here with integer arithmetic (the top 53 bits, the next bit and whether
anything below is nonzero, ties to even).  That rounding is checked against
Python's own int-to-float conversion, a second implementation, on every value
it accepts.  The committed corpus is written with the default seed;
make check-radix-corpus regenerates it, requires it byte-identical, and checks
a sample drawn with a fresh seed.

Each line is:

    RADIX TEXT BITS FLAGS

TEXT is the digits as given to the function (leading zeros and either case
mixed in), BITS the expected double's bits in hexadecimal and FLAGS the
expected GMATH_DECIMAL_ flags (1 inexact, 2 overflow).

The values are chosen at the rounding boundaries: every double has a
neighbourhood of integers that round to it, and the values just below, at and
just above each midpoint between two doubles are where a reader goes wrong.
Around the largest double, the midpoint 2^1024 - 2^970 rounds to infinity.
Midpoints near 2^1024 are given with bit 0 alone deciding the tie, so the
nonzero bit is a thousand binary digits below the ones rounded.
"""

import random
import sys

SEED = 0x5261_6469_78  # "Radix"
rng = random.Random(int(sys.argv[2]) if len(sys.argv) > 2 else SEED)

DIGITS = "0123456789abcdefghijklmnopqrstuvwxyz"
INF_BITS = 0x7FF0000000000000


def reference(v):
    """(bits, flags) of v >= 0 rounded to the nearest double, ties to even."""
    if v == 0:
        return 0, 0
    n = v.bit_length()
    if n <= 53:
        m, shift, inexact = v, 0, False
    else:
        shift = n - 53
        m = v >> shift
        guard = (v >> (shift - 1)) & 1
        sticky = (v & ((1 << (shift - 1)) - 1)) != 0
        inexact = bool(guard or sticky)
        if guard and (sticky or (m & 1)):
            m += 1
            if m == 1 << 53:
                m >>= 1
                shift += 1
    e = m.bit_length() - 1 + shift
    if e >= 1024:
        return INF_BITS, 3
    frac = (m << (52 - (m.bit_length() - 1))) & ((1 << 52) - 1)
    bits = ((e + 1023) << 52) | frac
    flags = 1 if inexact else 0
    # A second implementation: Python's own conversion.
    import struct
    f = float(v)
    assert struct.unpack("<Q", struct.pack("<d", f))[0] == bits, v
    assert (int(f) != v) == inexact, v
    return bits, flags


def overflow_check(v):
    """Python refuses what rounds to infinity; the reference must agree."""
    try:
        float(v)
        return False
    except OverflowError:
        return True


def spell(v, radix, width=0):
    if v == 0:
        s = "0"
    else:
        out = []
        while v:
            v, d = divmod(v, radix)
            out.append(DIGITS[d])
        s = "".join(reversed(out))
    if width > len(s):
        s = "0" * (width - len(s)) + s
    if rng.random() < 0.3:
        s = "".join(c.upper() if rng.random() < 0.5 else c for c in s)
    return s


def boundary_values():
    """Integers at and around midpoints between adjacent doubles."""
    vals = []
    for e in list(range(53, 1024, 37)) + [54, 63, 64, 100, 1022, 1023]:
        # a random double with leading bit at 2^e: m * 2^(e-52), m in [2^52, 2^53)
        for _ in range(2):
            m = rng.randrange(1 << 52, 1 << 53)
            ulp = 1 << (e - 52)
            base = m * ulp
            half = ulp // 2
            for d in (0, 1, -1, half, half - 1, half + 1, ulp - 1):
                if half == 0 and d in (half, half - 1, half + 1):
                    continue
                vals.append(base + d)
            # an even and an odd significand exactly at the tie
            vals.append((m | 1) * ulp + half)
            vals.append((m & ~1) * ulp + half)
    # the largest double and its neighbourhood
    top = ((1 << 53) - 1) << 971
    tie = top + (1 << 970)
    for d in (-1, 0, 1):
        vals.append(top + d)
        vals.append(tie + d)
    vals += [1 << 1024, (1 << 1024) - 1, (1 << 1024) + 1, 1 << 1100]
    # exact small values, and 2^53 + 1 (the first integer that rounds)
    vals += [0, 1, 2, 35, 36, (1 << 53) - 1, 1 << 53, (1 << 53) + 1, (1 << 53) + 3,
             (1 << 64) - 1, 1 << 64]
    return vals


def main():
    out = open(sys.argv[1], "w")
    lines = 0

    def emit(radix, text, v):
        nonlocal lines
        bits, flags = reference(v) if not overflow_check(v) else (INF_BITS, 3)
        if bits == INF_BITS:
            assert overflow_check(v) and reference_overflow(v), v
        out.write("%d %s %x %d\n" % (radix, text, bits, flags))
        lines += 1

    def reference_overflow(v):
        n = v.bit_length()
        if n > 1024:
            return True
        # rounds up to 2^1024 exactly when at or past the tie
        return v >= ((1 << 53) - 1) * (1 << 971) + (1 << 970)

    vals = boundary_values()
    for radix in range(2, 37):
        for v in vals:
            emit(radix, spell(v, radix), v)
        # leading zeros
        for v in rng.sample(vals, 8):
            emit(radix, spell(v, radix, rng.randrange(1, 80)), v)
        # random lengths up to well past what 1024 bits needs
        for _ in range(20):
            n = rng.randrange(1, 300)
            text = "".join(DIGITS[rng.randrange(radix)] for _ in range(n))
            emit(radix, text, int(text, radix))
        # a midpoint and its neighbours at the top of the range, where the
        # only bit that breaks the tie is bit 0 (1,000 binary digits, 200
        # base-36 ones), behind up to 3,000 leading zeros
        for _ in range(3):
            e = rng.randrange(960, 1024)
            m = rng.randrange(1 << 52, 1 << 53)
            mid = (2 * m + 1) << (e - 53)  # between m and m + 1 times 2^(e-52)
            for d in (-1, 0, 1):
                emit(radix, spell(mid + d, radix, rng.randrange(0, 3000)), mid + d)
    # one very long input: a hundred thousand digits, infinity
    emit(16, "1" + "0" * 100000, 1 << 400000)
    # and a long run of zeros before a small value
    emit(7, "0" * 100000 + "6", 6)
    out.close()
    sys.stderr.write("%d lines\n" % lines)


if __name__ == "__main__":
    main()
