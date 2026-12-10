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
"""Write tests/corpus/bigint-large.corpus: the operations of bigint.h whose
method changes with size, at sizes past each default threshold of
src/bigint/job.c, with Python's own integers as the oracle.

Usage: gen_corpus_bigint_large.py OUTPUT [SEED]

The format is bigint.corpus's (see gen_corpus_bigint.py), with only the
operations mul, divrem, pow, digits and parse.  The sizes, against the
defaults (GMI_NTT 11,000 limbs of the shorter factor; GMI_DIV 1,536 limbs of
the divisor the quotient needs, or GMI_DIVQ 512 limbs of divisor with a
quotient needing at most a quarter of them; GMI_TO 768 limbs; GMI_FROM 12,000
digits):

  mul     the shorter factor on each side of the transform threshold, and one
          factor more than twice the other;
  divrem  quotients of about GMI_DIV limbs on each side of it, divisors on
          each side of GMI_DIVQ with short quotients, quotients on each side
          of a quarter of the divisor, and dividends just past a divisor;
  pow     results long enough that their squares are transforms;
  digits  values on each side of GMI_TO, and long ones, in radices whose
          chunk leaves the most and the fewest bits unused;
  parse   texts on each side of GMI_FROM digits, long ones, and leading zeros.

The test build with every threshold at its least (check-bigint-subquadratic)
takes this corpus too, so its shapes reach every method in both builds.
"""

import random
import sys

SEED = 0x4C61_7267_6549_6E74  # "LargeInt"
rng = random.Random(int(sys.argv[2]) if len(sys.argv) > 2 else SEED)
sys.set_int_max_str_digits(0)

out_lines = []
DIGITS = '0123456789abcdefghijklmnopqrstuvwxyz'


def hx(v):
    return ('-' if v < 0 else '') + format(abs(v), 'x')


def emit(*fields):
    out_lines.append(' '.join(str(f) for f in fields))


def structured(limbs):
    """A magnitude of exactly `limbs` 32-bit limbs: mostly random limbs, with
    runs of zeros and of all ones, which are where carries and borrows travel."""
    if limbs == 0:
        return 0
    words = [rng.getrandbits(32) for _ in range(limbs)]
    for _ in range(rng.randint(0, 3)):
        start = rng.randrange(limbs)
        run = rng.randint(1, max(1, limbs // 8))
        fill = rng.choice([0, 0xFFFFFFFF])
        for i in range(start, min(limbs, start + run)):
            words[i] = fill
    if words[-1] == 0:
        words[-1] = rng.getrandbits(32) | 1
    return int.from_bytes(b''.join(w.to_bytes(4, 'little') for w in words), 'little')


def signed(limbs):
    v = structured(limbs)
    return -v if rng.random() < 0.5 else v


def tdiv(a, b):
    q = abs(a) // abs(b)
    if (a < 0) != (b < 0):
        q = -q
    return q, a - q * b


def digits_of(a, radix):
    if a == 0:
        return '0'
    m = abs(a)
    if radix == 10:
        s = str(m)
    else:
        s = to_radix(m, radix)
    return ('-' if a < 0 else '') + s


def to_radix(m, radix):
    """m in radix, by halving the exponent (Python's own divmod underneath)."""
    if m < radix ** 64:
        s = []
        while m:
            m, r = divmod(m, radix)
            s.append(DIGITS[r])
        return ''.join(reversed(s)) or '0'
    k = 64
    while radix ** (2 * k) <= m:
        k *= 2
    hi, lo = divmod(m, radix ** k)
    return to_radix(hi, radix) + to_radix(lo, radix).rjust(k, '0')


# Multiply.
mul_shapes = [(10999, 11000), (11000, 11000), (11000, 16000), (4096, 4097)]
for an, bn in mul_shapes:
    a, b = signed(an), signed(bn)
    emit('mul', hx(a), hx(b), hx(a * b))
for limbs in (2049, 11000):
    ones = (1 << (32 * limbs)) - 1
    emit('mul', hx(ones), hx(-ones), hx(-ones * ones))

# Divide.
div_shapes = [(1535 + 1533, 1535), (1536 + 1534, 1536), (1700 + 1800, 1700), (5000, 3001),
              (7000, 3500), (511 + 20, 511), (512 + 20, 512), (2000 + 125, 2000),
              (2000 + 600, 2000), (2100, 2000), (3000, 2990), (3001, 3000), (5000, 300)]
for an, bn in div_shapes:
    a, b = signed(an), signed(bn)
    q, r = tdiv(a, b)
    emit('divrem', hx(a), hx(b), hx(q), hx(r))
# A quotient whose every limb is all ones, and a remainder of b - 1.
b = structured(1600)
for a in (b * ((1 << (32 * 1600)) - 1) + b - 1, b * (1 << (32 * 300)), b * b - 1):
    q, r = tdiv(a, b)
    emit('divrem', hx(a), hx(b), hx(q), hx(r))
b = (1 << (32 * 1600)) - 1
a = (1 << (32 * 3300)) - 1
q, r = tdiv(a, b)
emit('divrem', hx(-a), hx(b), hx(-q), hx(-r))

# Power.
for a, e in ((3, 100000), (-7, 50001), ((1 << 32) - 5, 3000), (12345678901, 8000)):
    emit('pow', hx(a), hx(e), hx(a ** e))

# Digits out, then back in (the test reads each digits row both ways).
for radix in (10, 3, 7, 12, 24, 36, 31):
    for limbs in (767, 768, 769, 1000):
        a = signed(limbs)
        emit('digits', radix, hx(a), digits_of(a, radix))
for radix, limbs in ((10, 4000), (10, 8192), (3, 3000), (36, 3000)):
    a = signed(limbs)
    emit('digits', radix, hx(a), digits_of(a, radix))
# A power of the radix, and one less: a run of zeros and a run of the top digit.
for radix in (10, 24):
    p = radix ** 9000
    for a in (p, p - 1, -(p + 1)):
        emit('digits', radix, hx(a), digits_of(a, radix))

# Digits in.
for radix in (10, 3, 7, 24, 36, 16):
    for n in (11999, 12000, 12001, 15000):
        text = rng.choice(DIGITS[1:radix]) + ''.join(rng.choice(DIGITS[:radix]) for _ in range(n - 1))
        text = '0' * rng.choice([0, 0, 3, 900]) + text
        text = ''.join(ch.upper() if rng.random() < 0.3 else ch for ch in text)
        emit('parse', radix, text, hx(int(text, radix)))
for radix, n in ((10, 20000), (10, 70000), (36, 20000), (3, 40000)):
    text = rng.choice(DIGITS[1:radix]) + ''.join(rng.choice(DIGITS[:radix]) for _ in range(n - 1))
    emit('parse', radix, text, hx(int(text, radix)))
for radix, n in ((10, 20000), (7, 15000)):
    emit('parse', radix, DIGITS[radix - 1] * n, hx(radix ** n - 1))
    emit('parse', radix, '1' + '0' * n, hx(radix ** n))

with open(sys.argv[1], 'w', newline='\n') as f:
    f.write('# bigint-large.corpus: written by tools/oracle/gen_corpus_bigint_large.py; do not edit\n')
    for line in out_lines:
        f.write(line + '\n')
