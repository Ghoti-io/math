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
"""Write tests/corpus/bigint.corpus: generated operands and the answer of
every arbitrary-precision operation of bigint.h, computed with Python's own
integers, an implementation that shares nothing with the library's.

Usage: gen_corpus_bigint.py OUTPUT [SEED]

The committed corpus is written with the default seed.  The output depends
only on this file and the seed (Python's random.getrandbits is stable across
versions), so make check-bigint-corpus regenerates it and requires the
committed file to be byte-identical, then checks a sample drawn with a fresh
seed.

Each line is an operation and its operands and answers, separated by spaces.
An integer is written in hexadecimal with a leading '-' when negative.

    add A B R        sub A B R          mul A B R
    divrem A B Q R   (Q truncated toward zero, R with the sign of A)
    pow A E R        shl A S R          (R = floor(A * 2^S), S signed decimal)
    and A B R        or A B R           xor A B R        not A R
    cmp A B O        (O: -1, 0 or 1)
    asuint N A R     asint N A R        (N decimal)
    todbl A BITS F   (BITS: the double's bits in hexadecimal; F: 1 inexact,
                      2 overflow)
    cmpd A BITS O    (O: -1, 0, 1, or 2 for a NaN)
    fromdbl BITS R
    digits RADIX A TEXT          (TEXT: A in RADIX, lowercase, '-' if negative)
    parse RADIX TEXT R           (TEXT: digits only, mixed case, leading zeros)
"""

import math
import random
import struct
import sys

SEED = 0x4269_6749_6E74  # "BigInt"
rng = random.Random(int(sys.argv[2]) if len(sys.argv) > 2 else SEED)

out_lines = []


def hx(v):
    return ('-' if v < 0 else '') + format(abs(v), 'x')


def emit(*fields):
    out_lines.append(' '.join(str(f) for f in fields))


def structured(limbs):
    """A magnitude of exactly `limbs` 32-bit limbs, its limbs drawn from the
    values that sit on boundaries (0, 1, all ones, the top bit) or at random."""
    if limbs == 0:
        return 0
    v = 0
    for i in range(limbs):
        r = rng.random()
        if r < 0.15:
            l = 0
        elif r < 0.25:
            l = 0xFFFFFFFF
        elif r < 0.30:
            l = 0x80000000
        elif r < 0.35:
            l = 0x7FFFFFFF
        elif r < 0.40:
            l = 1
        else:
            l = rng.getrandbits(32)
        v |= l << (32 * i)
    top = v >> (32 * (limbs - 1))
    if top == 0:
        v |= (rng.getrandbits(32) | 1) << (32 * (limbs - 1))
    return v


def signed(limbs):
    v = structured(limbs)
    return -v if rng.random() < 0.5 else v


def edge_values():
    vals = [0, 1, -1, 2, -2]
    for k in (31, 32, 33, 63, 64, 65, 95, 96, 97, 127, 128, 129, 1023, 1024, 1025, 1056):
        for d in (-1, 0, 1):
            vals.append((1 << k) + d)
            vals.append(-((1 << k) + d))
    for limbs in (1, 2, 3, 4, 31, 32, 33, 34, 64, 65):
        ones = (1 << (32 * limbs)) - 1
        vals += [ones, -ones, ones + 1, -(ones + 1)]
    return vals


def tdiv(a, b):
    q = abs(a) // abs(b)
    if (a < 0) != (b < 0):
        q = -q
    return q, a - q * b


def tc_op(op, a, b):
    if op == 'and':
        return a & b
    if op == 'or':
        return a | b
    return a ^ b


def as_uint(n, a):
    return a % (1 << n) if n > 0 else 0


def as_int(n, a):
    if n == 0:
        return 0
    u = a % (1 << n)
    return u - (1 << n) if u >= (1 << (n - 1)) else u


def dbl_bits(d):
    return struct.unpack('<Q', struct.pack('<d', d))[0]


def bits_dbl(b):
    return struct.unpack('<d', struct.pack('<Q', b))[0]


def to_double(a):
    """Correctly rounded int -> float (CPython rounds half to even), the
    overflow threshold being 2^1024 - 2^970, and the flags."""
    try:
        d = float(a)
    except OverflowError:
        return (-math.inf if a < 0 else math.inf), 3
    f = 0 if int(d) == a else 1
    return d, f


def digits_of(a, radix):
    if a == 0:
        return '0'
    s = []
    m = abs(a)
    while m:
        m, r = divmod(m, radix)
        s.append('0123456789abcdefghijklmnopqrstuvwxyz'[r])
    return ('-' if a < 0 else '') + ''.join(reversed(s))


def sizes(n, small_max, big=()):
    out = [rng.randint(0, small_max) for _ in range(n)]
    return out + list(big)


# --- binary arithmetic and bitwise -------------------------------------------

def pairs():
    ev = edge_values()
    for a in ev:
        for b in rng.sample(ev, 6):
            yield a, b
    for _ in range(1500):
        yield signed(rng.randint(0, 12)), signed(rng.randint(0, 12))
    for _ in range(80):
        yield signed(rng.randint(0, 60)), signed(rng.randint(0, 60))


for a, b in pairs():
    emit('add', hx(a), hx(b), hx(a + b))
    emit('sub', hx(a), hx(b), hx(a - b))
    emit('cmp', hx(a), hx(b), (a > b) - (a < b))
    for op in ('and', 'or', 'xor'):
        emit(op, hx(a), hx(b), hx(tc_op(op, a, b)))
    emit('not', hx(a), hx(~a))

# Multiply: every size up to well past the schoolbook threshold (32 limbs),
# unequal shapes (one factor many times the other), and a few large squares,
# so that every Karatsuba level and every piece shape is taken.
mul_shapes = [(i, j) for i in range(0, 6) for j in range(0, 6)]
mul_shapes += [(rng.randint(1, 40), rng.randint(1, 40)) for _ in range(300)]
mul_shapes += [(rng.randint(30, 140), rng.randint(30, 140)) for _ in range(150)]
mul_shapes += [(rng.randint(1, 8), rng.randint(100, 700)) for _ in range(60)]
mul_shapes += [(rng.randint(33, 70), rng.randint(200, 900)) for _ in range(40)]
mul_shapes += [(n, n) for n in (31, 32, 33, 34, 63, 64, 65, 66, 67, 127, 128, 129, 130, 255,
                                256, 257, 511, 512, 513, 1000, 1025, 2049)]
mul_shapes += [(700, 1401), (1500, 3001)]
for an, bn in mul_shapes:
    a, b = signed(an), signed(bn)
    emit('mul', hx(a), hx(b), hx(a * b))
for limbs in (1, 2, 32, 33, 64, 65, 129, 300):
    ones = (1 << (32 * limbs)) - 1
    emit('mul', hx(ones), hx(ones), hx(ones * ones))
    emit('mul', hx(-ones), hx(ones + 2), hx(-ones * (ones + 2)))


# Divide: random shapes, structured limbs, and cases that make Algorithm D's
# estimate too large so that its add-back step runs (found by simulating the
# estimate here: a selection, not an answer).
def needs_add_back(u, v):
    n = (v.bit_length() + 31) // 32
    if n < 2 or u < v:
        return False
    s = 32 - (v >> (32 * (n - 1))).bit_length()
    u <<= s
    v <<= s
    m = (u.bit_length() + 31) // 32 - n
    B = 1 << 32
    vl = [(v >> (32 * i)) & 0xFFFFFFFF for i in range(n)]
    for j in range(m, -1, -1):
        top = (u >> (32 * (j + n - 2))) & ((1 << 96) - 1)
        u2, u1, u0 = top >> 64, (top >> 32) & 0xFFFFFFFF, top & 0xFFFFFFFF
        qhat, rhat = divmod(u2 * B + u1, vl[n - 1])
        while qhat >= B or qhat * vl[n - 2] > rhat * B + u0:
            qhat -= 1
            rhat += vl[n - 1]
            if rhat >= B:
                break
        part = (u >> (32 * j)) % (1 << (32 * (n + 1)))
        if part < qhat * v:
            return True
        q = part // v
        u -= (q * v) << (32 * j)
    return False


div_cases = []
for a in edge_values():
    for b in rng.sample(edge_values(), 10):
        if b != 0:
            div_cases.append((a, b))
for _ in range(700):
    an = rng.randint(0, 40)
    bn = rng.randint(1, 40)
    div_cases.append((signed(an), signed(bn) or 1))
for _ in range(30):
    div_cases.append((signed(rng.randint(100, 400)), signed(rng.randint(2, 200)) or 3))
found = 0
tries = 0
while found < 150 and tries < 400000:
    tries += 1
    bn = rng.randint(2, 6)
    an = bn + rng.randint(0, 6)
    b = structured(bn)
    a = structured(an)
    if needs_add_back(a, b):
        found += 1
        div_cases.append((a if rng.random() < 0.5 else -a, b if rng.random() < 0.5 else -b))
assert found == 150, 'too few add-back cases'
for a, b in div_cases:
    q, r = tdiv(a, b)
    emit('divrem', hx(a), hx(b), hx(q), hx(r))

# Power: small and medium bases, negative bases, powers of two, exponents that
# take every square-and-multiply pattern.
for _ in range(250):
    a = signed(rng.randint(0, 3))
    e = rng.randint(0, 40)
    emit('pow', hx(a), hx(e), hx(a ** e))
for _ in range(40):
    a = signed(rng.randint(1, 6))
    e = rng.randint(30, 160)
    emit('pow', hx(a), hx(e), hx(a ** e))
for a in (0, 1, -1, 2, -2, 3, -3, 1 << 31, -(1 << 31), (1 << 32) - 1, 1 << 32, 7):
    for e in (0, 1, 2, 3, 31, 32, 33, 100, 257):
        emit('pow', hx(a), hx(e), hx(a ** e))

# Shifts, both ways, across limb boundaries; negative values round toward -inf.
for _ in range(1200):
    a = signed(rng.randint(0, 10))
    s = rng.randint(-400, 400)
    r = a << s if s >= 0 else a >> -s
    emit('shl', hx(a), s, hx(r))
for a in edge_values():
    for s in (-1100, -97, -64, -33, -32, -31, -1, 0, 1, 31, 32, 33, 64, 200):
        r = a << s if s >= 0 else a >> -s
        emit('shl', hx(a), s, hx(r))

# asIntN and asUintN.
for _ in range(1200):
    a = signed(rng.randint(0, 10))
    n = rng.choice([0, 1, 2, 31, 32, 33, 63, 64, 65, rng.randint(0, 400)])
    emit('asuint', n, hx(a), hx(as_uint(n, a)))
    emit('asint', n, hx(a), hx(as_int(n, a)))
for a in edge_values():
    for n in (0, 1, 32, 33, 64, 65, 1025, 1100):
        emit('asuint', n, hx(a), hx(as_uint(n, a)))
        emit('asint', n, hx(a), hx(as_int(n, a)))

# To double: every width from 0 to past 1024 bits, ties and near-ties at
# every width above 53, the overflow threshold.
dbl_vals = edge_values()
for w in range(1, 1040):
    dbl_vals.append(rng.getrandbits(w) | (1 << (w - 1)))
for w in range(54, 1030, 7):
    m = rng.getrandbits(53) | (1 << 52)
    sh = w - 53
    tie = (2 * m + 1) << (sh - 1)          # exactly halfway
    dbl_vals += [tie, tie - 1, tie + 1, m << sh]
big = (1 << 1024) - (1 << 970)              # the first magnitude that overflows
dbl_vals += [big, big - 1, big + 1, (1 << 1024) - (1 << 971)]
for v in dbl_vals:
    for sgn in (1, -1):
        d, f = to_double(sgn * v)
        emit('todbl', hx(sgn * v), format(dbl_bits(d), 'x'), f)


# Compare with a double, and from a double.
def rand_double():
    r = rng.random()
    if r < 0.1:
        return rng.choice([0.0, -0.0, math.inf, -math.inf, math.nan, 0.5, -0.5, 1.5, 2.0 ** 1023,
                           5e-324, 2.0 ** 53, 2.0 ** 53 + 2, 2.0 ** 64, 2.0 ** 63])
    if r < 0.5:
        return float(rng.randint(-(1 << 70), 1 << 70))
    e = rng.randint(-60, 1023)
    return rng.choice([1, -1]) * rng.random() * 2.0 ** e


for _ in range(2500):
    d = rand_double()
    if rng.random() < 0.5 and not math.isnan(d) and not math.isinf(d):
        a = int(d) + rng.choice([-1, 0, 0, 1])
    else:
        a = signed(rng.randint(0, 34))
    if math.isnan(d):
        o = 2
    else:
        o = (a > d) - (a < d)
    emit('cmpd', hx(a), format(dbl_bits(d), 'x'), o)
for _ in range(800):
    d = rand_double()
    if math.isnan(d) or math.isinf(d) or d != int(d):
        continue
    emit('fromdbl', format(dbl_bits(d), 'x'), hx(int(d)))
for e in range(0, 1024):
    d = 2.0 ** e
    emit('fromdbl', format(dbl_bits(-d), 'x'), hx(-int(d)))

# Digits, both ways, in every radix.
for radix in range(2, 37):
    vals = [0, 1, -1, radix - 1, radix, radix + 1, -(radix ** 9), radix ** 20 - 1]
    vals += [signed(rng.randint(0, 6)) for _ in range(25)]
    vals += [signed(rng.randint(20, 120)) for _ in range(3)]
    for a in vals:
        emit('digits', radix, hx(a), digits_of(a, radix))
    for _ in range(25):
        n = rng.randint(1, 300)
        text = ''.join(rng.choice('0123456789abcdefghijklmnopqrstuvwxyz'[:radix]) for _ in range(n))
        text = '0' * rng.choice([0, 0, 1, 5, 40]) + text
        text = ''.join(ch.upper() if rng.random() < 0.3 else ch for ch in text)
        emit('parse', radix, text, hx(int(text, radix)))

with open(sys.argv[1], 'w', newline='\n') as f:
    f.write('# bigint.corpus: written by tools/oracle/gen_corpus_bigint.py; do not edit\n')
    for line in out_lines:
        f.write(line + '\n')
