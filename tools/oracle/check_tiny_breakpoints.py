#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-3.0-only
# Copyright (C) 2026 Corey Pennycuff
"""How close log1p x and expm1 x, |x| <= 2^-51, sin x and asin x, |x| <= 2^-24,
cos x, tan x and atan x, |x| <= 2^-25, sinh x and asinh x, |x| <= 2^-25, cosh x,
|x| <= 2^-22, and tanh x and atanh x, |x| <= 2^-21, come to the midpoint of two
doubles.

The published worst cases cover these functions above those bounds.  Below, the value
is x (or, for cos, 1) plus a small term, and only a few midpoints are in reach: this
finds the closest approach by exact rational arithmetic.

For x = f 2^E, 1 <= f < 2, the distance from x (or 1) to the value is c x^n (1 + O(x)),
with c x^n = x^2/2 for log1p, expm1, cos and cosh, x^3/6 for sin, asin, sinh and
asinh, and x^3/3 for tan, atan, tanh and atanh.  The
midpoints lie at multiples of 2^(E-54) from x (the odd half units, and the quarter
unit below a power of two), and for cos and cosh at multiples of 2^-54 from 1.  The value
passes the multiple j at f^n = j 2^(E-54-nE) / c (j 2^(-54-nE) / c for cos), and between
two such f the distance to every multiple changes monotonically with f, so the
closest arguments are the doubles next to a crossing or to an end of the binade.
The higher terms move a crossing by less than x/2 of itself (x^2 for the
trigonometric and hyperbolic functions and their inverses), which is under two units
of f.

Where the script starts no search is needed below: x (or 1) is the result
(gmath_cr_tiny in cr_driver.h, for |x| < 2^-54, in trig.c |x| < 2^-27, in atan2.c
|x| < 2^-30, and for the hyperbolic functions in exp_log.c |x| < 2^-27).

    python3 tools/oracle/check_tiny_breakpoints.py
"""
from collections import namedtuple
from fractions import Fraction
from math import log2
import struct
import sys

Function = namedtuple('Function', 'n c from_one top low limit')
FUNCTIONS = {  # the value for low <= |x| <= top is no closer than limit, relatively
    'log1p': Function(2, Fraction(1, 2), False, -51, -54, 109),
    'expm1': Function(2, Fraction(1, 2), False, -51, -54, 109),
    'sin': Function(3, Fraction(1, 6), False, -24, -27, 108),
    'cos': Function(2, Fraction(1, 2), True, -25, -27, 108),
    'tan': Function(3, Fraction(1, 3), False, -25, -27, 108),
    'asin': Function(3, Fraction(1, 6), False, -24, -30, 108),
    'atan': Function(3, Fraction(1, 3), False, -25, -30, 108),
    'sinh': Function(3, Fraction(1, 6), False, -25, -27, 108),
    'cosh': Function(2, Fraction(1, 2), True, -22, -27, 109),
    'tanh': Function(3, Fraction(1, 3), False, -21, -27, 109),
    'asinh': Function(3, Fraction(1, 6), False, -25, -27, 108),
    'atanh': Function(3, Fraction(1, 3), False, -21, -27, 109),
}


def value(name, x):
    """The function to about 2^-450 of itself, from its Taylor series."""
    if name in ('tan', 'tanh'):
        return value('sin' + name[3:], x) / value('cos' + name[3:], x)
    if name in ('asin', 'atan', 'asinh', 'atanh'):
        total, power, c = Fraction(0), x, Fraction(1)
        for n in range(1, 22, 2):
            alternating = Fraction((-1) ** (n // 2))
            total += power * {'asin': c, 'atan': alternating, 'asinh': alternating * c, 'atanh': 1}[name] / n
            c *= Fraction(n, n + 1)
            power *= x * x
        return total
    total, power, factorial = Fraction(name in ('cos', 'cosh')), Fraction(1), 1
    for n in range(1, 22):
        power *= x
        factorial *= n
        if name == 'expm1':
            total += power / factorial
        elif name == 'log1p':
            total += (power if n % 2 else -power) / n
        elif name in ('sinh', 'cosh'):
            if n % 2 == (name == 'sinh'):
                total += power / factorial
        elif n % 2 == (name == 'sin'):
            total += (-1) ** (n // 2) * power / factorial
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


def root(a, n):
    """floor(a^(1/n)) for an integer a >= 0."""
    low, high = 0, 1 << (a.bit_length() // n + 1)
    while high - low > 1:
        middle = (low + high) // 2
        if middle ** n <= a:
            low = middle
        else:
            high = middle
    return low


def significands(fn, e):
    """The significands (as integers of 53 bits) next to a crossing or an end."""
    one = 1 << 52
    out = set(range(one, one + 8)) | set(range(2 * one - 8, 2 * one))
    step = Fraction(2) ** ((0 if fn.from_one else e) - 54 - fn.n * e) / fn.c
    j = 1
    while j * step < 2 ** fn.n:
        if j * step >= 1:
            f = root(int(j * step * one ** fn.n), fn.n)
            out |= set(range(f - 8, f + 10))
        j += 1
    return sorted(m for m in out if one <= m < 2 * one)


def main():
    failed = False
    for name, fn in FUNCTIONS.items():
        found = []
        for e in range(fn.low, fn.top + 1):
            for m in significands(fn, e) if e < fn.top else [1 << 52]:
                for sign in (1, -1) if name in ('log1p', 'expm1') else (1,):
                    x = sign * Fraction(m, 1 << 52) * Fraction(2) ** e
                    found.append((distance(value(name, x)), x))
        found.sort()
        print('%s: closest to a midpoint for 2^%d <= |x| <= 2^%d:' % (name, fn.low, fn.top))
        for d, x in found[:4]:
            print('  %s  %-28s 2^%.2f of the value' % (struct.pack('>d', float(x)).hex(), float(x).hex(), log2(d)))
        if found[0][0] < Fraction(1, 2 ** fn.limit):
            print('check_tiny_breakpoints: FAIL: an argument of %s is closer than 2^-%d' % (name, fn.limit))
            failed = True
    if failed:
        sys.exit(1)
    print('check_tiny_breakpoints: a relative accuracy of 2^-109 decides every one of log1p and expm1, '
          '2^-108 of sin, cos, tan, asin, atan, sinh and asinh, and 2^-109 of cosh, tanh and atanh')


if __name__ == '__main__':
    main()
