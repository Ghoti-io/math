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
"""Write the corpora of the fixed-count decimal digits, the shortest radix
digits, the exact sum and the binary16 conversion.

Usage: gen_corpus_numbers.py OUTPUT_DIR [SEED]

Every reference is exact rational arithmetic (fractions.Fraction: a float is a
rational, so nothing is approximated), and each is checked here against a
second implementation in the Python standard library where there is one: the
decimal module's quantize and `%.*f` / `%.*e` for the fixed counts, `repr` for
radix 10 and float(Fraction) for every radix, math.fsum for the sum, and
struct's "e" format for binary16.  The committed corpora are written with the
default seed; make check-number-corpus regenerates them, requires them
byte-identical, and checks a sample drawn with a fresh seed.

Lines (doubles are their bits in hexadecimal):

    decimal_digits.corpus  MODE COUNT TIE BITS NEGATIVE DIGITS EXPONENT
    radix_digits.corpus    RADIX BITS NEGATIVE DIGITS EXPONENT
    sum.corpus             RESULT VALUE...
    binary16.corpus        BITS HALF

MODE is f (fraction digits) or s (significant digits); TIE is 0 (to even) or 1
(away from zero).
"""

import decimal
import math
import os
import random
import struct
import sys
from fractions import Fraction

SEED = 0x4E75_6D62  # "Numb"
rng = random.Random(int(sys.argv[2]) if len(sys.argv) > 2 else SEED)

DIGITS = "0123456789abcdefghijklmnopqrstuvwxyz"
HALF = Fraction(1, 2)
DBL_MAX = sys.float_info.max
TINY = 5e-324


def bits(x):
    return struct.unpack("<Q", struct.pack("<d", x))[0]


def value(u):
    return struct.unpack("<d", struct.pack("<Q", u))[0]


def random_double():
    """A finite double of any sign and exponent."""
    while True:
        x = value(rng.getrandbits(64))
        if math.isfinite(x):
            return x


def near(x, steps=1):
    out = [x]
    for direction in (math.inf, -math.inf):
        y = x
        for _ in range(steps):
            y = math.nextafter(y, direction)
            if math.isfinite(y):
                out.append(y)
    return out


# ---------------------------------------------------------------- fixed counts

def rounded(q, away):
    """The integer nearest q >= 0."""
    n = q.numerator // q.denominator
    r = q - n
    if r > HALF or (r == HALF and (away or n & 1)):
        n += 1
    return n


def second_fixed(x, exponent, away):
    """The same by the decimal module: |x| quantized to 10**exponent."""
    with decimal.localcontext() as c:
        c.prec = 1500
        d = decimal.Decimal(abs(x)).quantize(
            decimal.Decimal(1).scaleb(exponent),
            rounding=decimal.ROUND_HALF_UP if away else decimal.ROUND_HALF_EVEN)
        return int(d.scaleb(-exponent))


def fraction_digits(x, f, away):
    n = rounded(abs(Fraction(x)) * 10 ** f, away)
    assert n == second_fixed(x, -f, away), (x, f, away)
    if not away:
        assert ("%.*f" % (f, abs(x))).replace(".", "").lstrip("0") == str(n).lstrip("0"), (x, f)
    return str(n), -f


def significant_digits(x, p, away):
    q = abs(Fraction(x))
    if q == 0:
        return "0" * p, 1 - p
    e = len(str(q.numerator)) - len(str(q.denominator))
    while q >= Fraction(10) ** (e + 1):
        e += 1
    while q < Fraction(10) ** e:
        e -= 1
    n = rounded(q / Fraction(10) ** (e - p + 1), away)
    assert n == second_fixed(x, e - p + 1, away), (x, p, away)
    if n == 10 ** p:
        n //= 10
        e += 1
    if not away:
        m, _, exp = ("%.*e" % (p - 1, abs(x))).partition("e")
        assert (m.replace(".", ""), int(exp)) == (str(n), e), (x, p)
    assert len(str(n)) == p
    return str(n), e - p + 1


def decimal_rows():
    rows = []

    def emit(mode, count, x):
        for tie in (0, 1):
            fn = fraction_digits if mode == "f" else significant_digits
            digits, exponent = fn(x, count, tie == 1)
            rows.append("%s %d %d %x %d %s %d" % (mode, count, tie, bits(x), math.copysign(1, x) < 0, digits, exponent))

    # zeros, extremes and the examples of ECMA-262 and its readers
    for x in (0.0, -0.0, 1.0, -1.0, 0.5, -0.5, 1.5, 2.5, 0.05, 0.005, 1.005, 1.45, -1.45,
              1000000000000000128.0, 1e21, -1e-7, 123.456, 9.995, 99.995, DBL_MAX, -DBL_MAX,
              sys.float_info.min, TINY, -TINY):
        for f in (0, 1, 2, 3, 20, 100):
            emit("f", f, x)
        for p in (1, 2, 3, 17, 100, 101):
            emit("s", p, x)
    # exact halfway cases at a number of fraction digits: an odd t over
    # 2^(f + 1), since t / 2^(f+1) * 10^f = t * 5^f / 2
    for f in range(0, 101):
        for width in (1, rng.randrange(2, 30), 53):
            t = rng.randrange(1 << (width - 1), 1 << width) | 1
            x = math.ldexp(t, -(f + 1))
            assert (Fraction(x) * 10 ** f).denominator == 2
            emit("f", f, -x if rng.random() < 0.3 else x)
    # exact halfway cases at a number of significant digits: an exact decimal
    # ending in 5, asked for one digit fewer than it has
    for _ in range(300):
        if rng.random() < 0.5:
            x = float((rng.randrange(1, 10 ** rng.randrange(1, 14)) * 10 + 5) * 10 ** rng.randrange(0, 3))
        else:
            x = math.ldexp(rng.randrange(1, 1 << rng.randrange(2, 30)) | 1, -rng.randrange(1, 60))
        s = "{:f}".format(decimal.Decimal(x)).replace(".", "").strip("0")
        if s.endswith("5") and 2 <= len(s) <= 102:
            emit("s", len(s) - 1, x)
    # carries: the neighbourhood of powers of ten and of runs of nines
    for k in range(-25, 25):
        for x in near(float("1e%d" % k), 2) + near(float("9.999999e%d" % k)):
            emit("f", rng.choice([0, max(0, -k), max(0, -k + 1), rng.randrange(0, 101)]), x)
            emit("s", rng.randrange(1, 19), x)
    # random doubles, everywhere and at ordinary sizes
    for _ in range(350):
        x = random_double()
        emit("f", rng.randrange(0, 101), x)
        emit("s", rng.randrange(1, 102), x)
        y = rng.uniform(-1e6, 1e6) * 10.0 ** rng.randrange(-12, 12)
        emit("f", rng.randrange(0, 25), y)
        emit("s", rng.randrange(1, 25), y)
    for _ in range(40):  # subnormals
        x = value(rng.randrange(1, 1 << 52))
        emit("f", 100, x)
        emit("s", rng.randrange(1, 102), x)
    return rows


# ---------------------------------------------------------------- radix digits

def spell(n, radix):
    out = []
    while n:
        n, d = divmod(n, radix)
        out.append(DIGITS[d])
    return "".join(reversed(out)) or "0"


def shortest(x, radix):
    """(digits, exponent) of the shortest number in radix that rounds to |x|."""
    a = abs(x)
    if a == 0:
        return "0", 0
    m = bits(a) & ((1 << 52) - 1)
    q = Fraction(a)
    above = Fraction(1 << 1024) if a == DBL_MAX else Fraction(math.nextafter(a, math.inf))
    lo = (Fraction(math.nextafter(a, 0.0)) + q) / 2
    hi = (q + above) / 2
    ends = m & 1 == 0  # a tie rounds to the even significand
    j = int(math.log(a, radix)) + 2
    while True:
        unit = Fraction(radix) ** j
        first = math.ceil(lo / unit)
        last = math.floor(hi / unit)
        if not ends:
            if first * unit == lo:
                first += 1
            if last * unit == hi:
                last -= 1
        if first <= last and last > 0:
            break
        j -= 1
    s = rounded_even(q / unit)
    s = min(max(s, first, 1), last)
    text = spell(s, radix)
    assert not text.endswith("0"), (x, radix, text)
    got = Fraction(s) * unit
    assert float(got) == a, (x, radix, text)  # the second implementation
    if radix == 10:
        t = decimal.Decimal(repr(a)).normalize().as_tuple()
        assert ("".join(map(str, t.digits)), t.exponent) == (text, j), (x, text, j, repr(a))
    return text, j


def rounded_even(q):
    return rounded(q, False)


def radix_rows():
    rows = []
    common = [0.0, -0.0, 1.0, -1.0, 0.5, 1.5, 2.5, 0.25, 0.1, -0.1, 1 / 3, 2 / 3, 100.0, 255.0,
              1e21, 1e-7, 2.0 ** 53, 2.0 ** 53 - 1, 2.0 ** 53 + 2, 2.0 ** 60, -2.0 ** 100,
              DBL_MAX, -DBL_MAX, sys.float_info.min, TINY, math.pi, -math.e]
    for radix in range(2, 37):
        values = list(common)
        for _ in range(60):
            values.append(random_double())
        for _ in range(40):
            values.append(rng.uniform(-1000, 1000))
        for _ in range(15):
            values += near(math.ldexp(1.0, rng.randrange(-1074, 1024)))
        for _ in range(12):
            k = rng.randrange(-int(1074 / math.log2(radix)) + 2, int(1023 / math.log2(radix)))
            values += near(float(Fraction(radix) ** k))
        for _ in range(10):
            values.append(value(rng.randrange(1, 1 << 52)))  # subnormals
        for _ in range(15):
            values.append(float(rng.randrange(1, 1 << rng.randrange(2, 80))))
        # halves of powers of the radix: an exact tie at every length when the
        # radix is odd
        for k in range(-6, 7):
            values.append(float(Fraction(radix) ** k / 2))
        for x in values:
            digits, exponent = shortest(x, radix)
            rows.append("%d %x %d %s %d" % (radix, bits(x), math.copysign(1, x) < 0, digits, exponent))
    return rows


# ---------------------------------------------------------------- exact sum

def exact_sum(values):
    """Math.sumPrecise by exact rationals, as bits."""
    nan = any(math.isnan(v) for v in values)
    plus = math.inf in values
    minus = -math.inf in values
    if nan or (plus and minus):
        return 0x7FF8000000000000
    if plus or minus:
        return bits(math.inf if plus else -math.inf)
    total = sum((Fraction(v) for v in values), Fraction(0))
    if total == 0:
        return bits(-0.0) if all(bits(v) == 1 << 63 for v in values) else 0
    try:
        out = float(total)
    except OverflowError:
        out = math.inf if total > 0 else -math.inf
    else:
        try:
            assert math.fsum(values) == out, values  # the second implementation
        except OverflowError:
            pass  # fsum overflows on an intermediate total
    return bits(out)


def sum_rows():
    cases = [
        [], [-0.0], [-0.0, -0.0], [0.0], [-0.0, 0.0], [1.0, -1.0], [-1.0, 1.0, -0.0],
        [math.inf], [-math.inf], [math.inf, -math.inf], [math.nan], [1.0, math.nan, 2.0],
        [math.inf, 1.0, math.inf], [-math.inf, DBL_MAX, DBL_MAX], [DBL_MAX, DBL_MAX, -math.inf],
        [0.1] * 10, [1e100, 1.0, -1e100], [1e308, 1e308, -1e308], [DBL_MAX, DBL_MAX],
        [-DBL_MAX, -DBL_MAX], [DBL_MAX, DBL_MAX, -DBL_MAX, -DBL_MAX, TINY],
        [DBL_MAX, 2.0 ** 970], [DBL_MAX, 2.0 ** 970, -TINY], [DBL_MAX, 2.0 ** 969],
        [-DBL_MAX, -2.0 ** 970], [1.0, 2.0 ** -53], [1.0, 2.0 ** -53, TINY],
        [1.0, 2.0 ** -53, -TINY], [1.0 + 2.0 ** -52, 2.0 ** -53], [TINY, TINY, -TINY],
        [sys.float_info.min, -TINY], [sys.float_info.min - TINY, TINY],
        [2.0 ** 53, 1.0, 1.0], [2.0 ** 53, 1.0, -TINY],
    ]
    # ties and near ties at every size, hidden behind values that cancel
    for _ in range(400):
        e = rng.randrange(-1020, 1020)
        big = math.ldexp(rng.randrange(1 << 52, 1 << 53), e - 52)
        half = math.ldexp(1.0, e - 53)
        nudge = rng.choice([0.0, TINY, -TINY, math.ldexp(1.0, max(-1074, e - 110)), -math.ldexp(1.0, max(-1074, e - 90))])
        sign = rng.choice([1.0, -1.0])
        noise = [random_double() for _ in range(rng.randrange(0, 4))]
        row = [sign * big, sign * half, sign * nudge] + noise + [-v for v in noise]
        rng.shuffle(row)
        cases.append(row)
    # massive cancellation and widely mixed exponents
    for _ in range(300):
        row = [random_double() for _ in range(rng.randrange(1, 40))]
        row += [-v for v in row if rng.random() < 0.8]
        rng.shuffle(row)
        cases.append(row)
    # many values of one sign and size, so that words carry repeatedly
    for count in (100, 1000, 3000):
        for e in (-1074, -500, 0, 900):
            x = math.ldexp((1 << 53) - 1, e - (52 if e > -1074 else 0)) if e > -1074 else value((1 << 52) - 1)
            cases.append([x] * count)
            cases.append([-x] * count)
    # totals around overflow reached through larger intermediates
    for _ in range(60):
        row = [DBL_MAX] * rng.randrange(1, 6)
        row += [-DBL_MAX] * (len(row) - 1)
        row += [math.ldexp(1.0, rng.randrange(968, 972)), rng.choice([0.0, -TINY, TINY])]
        rng.shuffle(row)
        cases.append(row)
    # subnormal totals
    for _ in range(100):
        cases.append([value(rng.randrange(1, 1 << 53)) * rng.choice([1, -1]) for _ in range(rng.randrange(2, 8))])
    return [" ".join(["%x" % exact_sum(c)] + ["%x" % bits(v) for v in c]) for c in cases]


# ---------------------------------------------------------------- binary16

def half_value(h):
    return struct.unpack("<e", struct.pack("<H", h))[0]


def to_half(x):
    """binary16 bits of x, rounded once."""
    if math.isnan(x):
        return ((bits(x) >> 48) & 0x8000) | 0x7E00 | ((bits(x) >> 42) & 0x3FF)
    sign = 0x8000 if math.copysign(1, x) < 0 else 0
    a = abs(x)
    if math.isinf(a) or a >= 65520:
        return sign | 0x7C00
    q = Fraction(a)
    e = -14
    while q >= Fraction(2) ** (e + 1):
        e += 1
    n = rounded(q / Fraction(2) ** (e - 10), False)
    # n counts units of 2^(e - 10); 1024 to 2047 are normal numbers of this
    # binade, and a smaller n is a subnormal
    out = sign | (((e + 14) << 10) + n)
    assert out == struct.unpack("<H", struct.pack("<e", x))[0], x  # the second implementation
    return out


def binary16_rows():
    values = [0.0, -0.0, math.inf, -math.inf, 65504.0, 65519.999999999993, 65520.0, -65520.0,
              65536.0, 1e300, -1e300, 2.0 ** -24, 2.0 ** -25, math.nextafter(2.0 ** -25, 1),
              2.0 ** -26, TINY, -TINY, 1.00048828125000022204, 2.0 ** -14, DBL_MAX]
    for _ in range(1500):
        h = rng.randrange(0, 0x7C00)
        low = half_value(h)
        high = half_value(h + 1) if h + 1 < 0x7C00 else 65536.0
        mid = (low + high) / 2
        sign = rng.choice([1.0, -1.0])
        for x in (mid, math.nextafter(mid, 0), math.nextafter(mid, math.inf), rng.uniform(low, high)):
            values.append(sign * x)
    for _ in range(1000):
        values.append(random_double())
        values.append(rng.uniform(-70000, 70000))
        values.append(value(rng.getrandbits(64) | 0x7FF0000000000000))  # infinities and NaNs
    return ["%x %x" % (bits(x), to_half(x)) for x in values]


def main():
    out = sys.argv[1]
    for name, make in (("decimal_digits", decimal_rows), ("radix_digits", radix_rows),
                       ("sum", sum_rows), ("binary16", binary16_rows)):
        rows = make()
        with open(os.path.join(out, name + ".corpus"), "w", newline="\n") as f:
            f.write("".join(r + "\n" for r in rows))
        sys.stderr.write("%s: %d lines\n" % (name, len(rows)))


if __name__ == "__main__":
    main()
