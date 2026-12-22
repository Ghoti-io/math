#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-3.0-only
# Copyright (C) 2026 Corey Pennycuff
"""How close a double comes to a nonzero multiple of pi/2: the bound that sizes the
argument reductions of gmath_sin, gmath_cos and gmath_tan (trig.c).

For x = m 2^q with 2^52 <= m < 2^53, |x - k pi/2| = pi/2 |m A - k| with
A = 2^q 2/pi.  Let p0/q0, p1/q1, ... be the convergents of A.  For every m below
q(n+1) and every integer k, |m A - k| >= |qn A - pn| (Lagrange: the convergents are
the best approximations of the second kind).  So with qn the last denominator
below 2^53, |qn A - pn| bounds a whole binade from below, and the smallest over the
binades is the bound; it is attained if that qn (or a multiple of it) is a
significand.  This is the method Kahan used for the same question.

That is for the binades from 2^11 up.  Below, where k = 0 could be the nearest
integer, every multiple of pi/2 is compared with the two doubles around it.  (The
subnormals and everything else below pi/4 have k = 0.)

Integer arithmetic only; pi from Machin's formula.

    python3 tools/oracle/check_closest_multiple.py
"""
from fractions import Fraction
from math import log2
import math
import sys

from gen_cr_constants import pi_half_fixed

BITS = 2400
PI_HALF = Fraction(pi_half_fixed(BITS), 1 << BITS)
LIMIT = Fraction(1, 2 ** 61)          # what trig.c uses, as a distance ...
LIMIT_FRACTION = Fraction(2) ** -62 * Fraction(131, 100)  # ... and as a fraction of pi/2: 2^-61.6


def binade(q):
    """The bound for x = m 2^q, and the m that attains it (or None)."""
    a = Fraction(2) ** q / PI_HALF
    p0, q0, p1, q1 = 0, 1, 1, 0
    x = a
    best = None
    while True:
        whole = x.numerator // x.denominator
        p0, q0, p1, q1 = p1, q1, whole * p1 + p0, whole * q1 + q0
        if q1 >= 1 << 53:
            return best
        best = (abs(q1 * a - p1), q1)
        x = 1 / (x - whole)


def main():
    found = []
    for q in range(11 - 52, 972):
        d, m = binade(q)
        scale = 1
        while m * scale < 1 << 52:
            scale *= 2  # the same x with a larger m belongs to a lower binade
        found.append((d, math.ldexp(m, q), scale == 1))
    k = 1
    while k * PI_HALF < 2 ** 11:
        near = float(k * PI_HALF)
        for x in (math.nextafter(near, 0), near, math.nextafter(near, math.inf)):
            found.append((abs(Fraction(x) / PI_HALF - k), x, True))
        k += 1
    found.sort(key=lambda t: t[0])
    print('closest doubles to a nonzero multiple of pi/2:')
    for d, x, attained in found[:4]:
        print('  %-26s distance 2^%.3f, fraction of pi/2 2^%.3f%s' % (
            x.hex(), log2(d * PI_HALF), log2(d), '' if attained else ' (a lower binade)'))
    d, x, _ = found[0]
    if x != math.ldexp(6381956970095103, 797) or d * PI_HALF < LIMIT or d < LIMIT_FRACTION:
        sys.exit('check_closest_multiple: FAIL: closer than the bounds of trig.c')
    print('check_closest_multiple: every double is further than 2^-61 from every nonzero multiple of pi/2')


if __name__ == '__main__':
    main()
