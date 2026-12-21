#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-3.0-only
# Copyright (C) 2026 Corey Pennycuff
"""How close log1p x and expm1 x come to the midpoint of two doubles, |x| <= 2^-51.

The published worst cases of log1p cover |x| > 2^-51.  Below, both functions are
x -+ x^2/2 + ..., so the value sits next to x, and only a few midpoints are in
reach: this finds the closest approach by exact rational arithmetic.

For x = f 2^E, 1 <= f < 2, the distance from x to the value is f^2 2^(2E-1) (1 +
O(x)), and the midpoints lie at multiples of 2^(E-54) from x (the odd half units,
and the quarter unit below a power of two).  The value passes the multiple q at
f^2 = q 2^(-E-53), and between two such f the distance to every multiple changes
monotonically with f, so the closest arguments are the doubles next to a
crossing or to an end of the binade.  The higher terms move a crossing by less
than x/2 of itself, which is under two units of f.

|x| < 2^-54 needs no search: x is the result (gmath_cr_tiny in exp_log.c).

    python3 tools/oracle/check_tiny_breakpoints.py
"""
from fractions import Fraction
from math import isqrt, log2
import struct
import sys

REQUIRED = Fraction(1, 2 ** 109)


def value(name, x):
    """The function to about 2^-450 of itself, from its Taylor series."""
    total, power, factorial = Fraction(0), Fraction(1), 1
    for n in range(1, 10):
        power *= x
        factorial *= n
        total += power / factorial if name == 'expm1' else (power if n % 2 else -power) / n
    return total


def distance(v):
    """The distance from v to the nearest midpoint, relative to v."""
    v = abs(v)
    e = v.numerator.bit_length() - v.denominator.bit_length()
    if v < Fraction(2) ** e:
        e -= 1
    unit = Fraction(2) ** (e - 52)
    low = v // unit * unit
    midpoints = [low - (unit / 4 if low == Fraction(2) ** e else unit / 2), low + unit / 2, low + 3 * unit / 2]
    return min(abs(v - m) for m in midpoints) / v


def significands(e):
    """The significands (as integers of 53 bits) next to a crossing or an end."""
    one = 1 << 52
    out = set(range(one, one + 8)) | set(range(2 * one - 8, 2 * one))
    q = 1
    while Fraction(q) * Fraction(2) ** (-e - 53) < 4:
        square = Fraction(q) * Fraction(2) ** (-e - 53)
        if square >= 1:
            f = isqrt(int(square * one * one))
            out |= set(range(f - 8, f + 10))
        q += 1
    return sorted(m for m in out if one <= m < 2 * one)


def main():
    failed = False
    for name in ('log1p', 'expm1'):
        found = []
        for e in (-54, -53, -52, -51):
            for m in significands(e) if e < -51 else [1 << 52]:
                for sign in (1, -1):
                    x = sign * Fraction(m, 1 << 52) * Fraction(2) ** e
                    found.append((distance(value(name, x)), x))
        found.sort()
        print('%s: closest to a midpoint for |x| <= 2^-51:' % name)
        for d, x in found[:4]:
            print('  %s  %-28s 2^%.2f of the value' % (struct.pack('>d', float(x)).hex(), float(x).hex(), log2(d)))
        failed |= found[0][0] < REQUIRED
    if failed:
        sys.exit('check_tiny_breakpoints: FAIL: an argument is closer than 2^-109')
    print('check_tiny_breakpoints: a relative accuracy of 2^-109 decides every one')


if __name__ == '__main__':
    main()
