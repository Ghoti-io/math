#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-3.0-only
"""Write tests/corpus/hypot-n.corpus: hypot of any number of doubles, with
Python's exact integers as the reference.  Each line is the expected bits and
then the arguments' bits, in hex."""
import math
import random
import struct
import sys

INF = 0x7FF0000000000000


def bits(x):
    return struct.unpack('<Q', struct.pack('<d', x))[0]


def units(b):
    """|x| in units of 2^-1074."""
    e, m = (b >> 52) & 0x7FF, b & ((1 << 52) - 1)
    return m if e == 0 else (m | 1 << 52) << (e - 1)


def round_units(n):
    """The bits of the double nearest sqrt(n) units, ties to even."""
    if n < 1 << 106:
        q = math.isqrt(n)
        return q + (n - q * q > q)
    s = 0
    while (n >> s).bit_length() > 108:
        s += 2
    q = math.isqrt(n >> s)
    assert q.bit_length() == 54
    exact = q * q == n >> s and n & ((1 << s) - 1) == 0
    k = q >> 1
    if q & 1 and (not exact or k & 1):
        k += 1
    return min(((s // 2 + 1) << 52) + k, INF)


def certify(n, b):
    """sqrt(n) lies between the midpoints around the double b, a tie going to
    the even one: a check that does not share round_units' arithmetic."""
    def value(x):
        return units(x) if x < INF else 1 << 2098  # 2^1024
    if b > 0:
        twice = value(b - 1) + value(b)
        assert twice * twice < 4 * n or (twice * twice == 4 * n and b & 1 == 0)
    if b < INF:
        twice = value(b) + value(b + 1)
        assert 4 * n < twice * twice or (4 * n == twice * twice and b & 1 == 0)


def main():
    r = random.Random(20261221)
    cases = []

    def any_double():
        return r.getrandbits(64) & ~(1 << 63) if r.random() < 0.5 else r.getrandbits(64)

    def finite():
        b = any_double()
        return b if (b >> 52) & 0x7FF != 0x7FF else b & ~(1 << 62)

    for _ in range(300):
        cases.append([finite() for _ in range(r.randint(1, 6))])
    for _ in range(500):
        # Close exponents, so that several arguments matter.
        base = r.randint(0, 2040)
        cases.append([((base + r.randint(0, 6)) << 52) | r.getrandbits(52)
                      for _ in range(r.randint(2, 12))])
    for _ in range(100):
        cases.append([r.getrandbits(52) >> r.randint(0, 51) for _ in range(r.randint(2, 5))])
    # Exact halfway results: Pythagorean triples whose hypotenuse has 54 bits.
    ties = 0
    while ties < 100:
        m = r.randint(1 << 26, int((1 << 26) * 1.41))
        n = r.randint(1, m - 1)
        a, b, c = m * m - n * n, 2 * m * n, m * m + n * n
        if c.bit_length() == 54 and c & 1 and a < 1 << 53 and b < 1 << 53:
            scale = 2.0 ** r.randint(-500, 500)
            cases.append([bits(float(a) * scale), bits(float(b) * scale)])
            # and the same tie broken by a value far below every kept bit
            cases.append(cases[-1] + [1])
            ties += 1
    big = bits(sys.float_info.max)
    for edge in ([], [0], [1], [1, 1], [1, 1, 1, 1], [big], [big, 1], [big, big],
                 [big, bits(2.0 ** 996)], [big, bits(2.0 ** 997)], [1 << 52] * 4,
                 [(1 << 52) - 1, 1], [bits(3.0), bits(4.0), bits(12.0)]):
        cases.append(edge)
    cases.append([bits(1.0)] * 1000)
    for c in cases:
        want = round_units(sum(units(x) ** 2 for x in c))
        certify(sum(units(x) ** 2 for x in c), want)
        print(' '.join('%016x' % v for v in [want] + c))


if __name__ == '__main__':
    main()
