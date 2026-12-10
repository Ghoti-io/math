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
"""Print the number-theoretic transform's constants for src/bigint/job.c.

Usage: gen_ntt_constants.py [--check FILE]

The primes are the three largest p = c 2^k + 1 below 2^32 with k >= 27, so
that each multiplicative group holds a root of unity of order 2^27.  For each:
p, p^-1 mod 2^32, R mod p and R^2 mod p (R = 2^32), then w_s = g^((p-1)/2^s)
for s = 0 .. 27 and their inverses, in Montgomery form (x R mod p), where g is
the least generator of the group.  Every root's order is checked here.  Then
the constants of Garner's reconstruction.

With --check FILE, the printed text must appear in FILE verbatim (the gate that
keeps the committed tables equal to what this derives).
"""

import sys

R = 1 << 32
LOG_MAX = 27


def is_prime(n):
    if n < 2:
        return False
    d, s = n - 1, 0
    while d % 2 == 0:
        d //= 2
        s += 1
    for a in (2, 3, 5, 7, 11, 13, 17, 19, 23, 29, 31, 37):
        x = pow(a, d, n)
        if x in (1, n - 1):
            continue
        for _ in range(s - 1):
            x = x * x % n
            if x == n - 1:
                break
        else:
            return False
    return True


def factors(n):
    out, d = set(), 2
    while d * d <= n:
        while n % d == 0:
            out.add(d)
            n //= d
        d += 1
    if n > 1:
        out.add(n)
    return out


cands = [c * (1 << LOG_MAX) + 1 for c in range(1, 1 << (32 - LOG_MAX))]
primes = sorted(p for p in cands if p < R and is_prime(p))[-3:]
assert len(primes) == 3
p0, p1, p2 = primes
assert p0 * p1 * p2 > (1 << 95)

lines = []
for p in primes:
    fs = factors(p - 1)
    g = next(g for g in range(2, 1000) if all(pow(g, (p - 1) // q, p) != 1 for q in fs))
    roots = [pow(g, (p - 1) >> s, p) for s in range(LOG_MAX + 1)]
    for s in range(1, LOG_MAX + 1):
        assert pow(roots[s], 1 << s, p) == 1 and pow(roots[s], 1 << (s - 1), p) == p - 1
    iroots = [pow(r, p - 2, p) for r in roots]
    mont = [r * R % p for r in roots]
    imont = [r * R % p for r in iroots]
    lines.append('    /* p = %d 2^%d + 1, g = %d */' % ((p - 1) >> LOG_MAX, LOG_MAX, g))
    lines.append('    {UINT32_C(%d), UINT32_C(%d), UINT32_C(%d), UINT32_C(%d),'
                 % (p, pow(p, -1, R), R % p, R * R % p))
    for arr in (mont, imont):
        vals = ['UINT32_C(%d)' % v for v in arr]
        rows = [', '.join(vals[i:i + 4]) for i in range(0, len(vals), 4)]
        lines.append('     {' + rows[0] + ',')
        lines.extend('      ' + r + ',' for r in rows[1:-1])
        lines.append('      ' + rows[-1] + '},')
    lines.append('    },')
lines.append('#define NTT_C1 UINT32_C(%d)' % (pow(p0, -1, p1) * R % p1))
lines.append('#define NTT_C2A UINT32_C(%d)' % (p0 * R % p2))
lines.append('#define NTT_C2 UINT32_C(%d)' % (pow(p0 * p1, -1, p2) * R % p2))
lines.append('#define NTT_P01 UINT64_C(%d)' % (p0 * p1))
text = '\n'.join(lines) + '\n'

if len(sys.argv) == 3 and sys.argv[1] == '--check':
    with open(sys.argv[2]) as f:
        src = f.read()
    for line in lines:
        if line not in src:
            sys.exit('gen_ntt_constants: %s lacks: %s' % (sys.argv[2], line[:80]))
    print('gen_ntt_constants: the tables in %s are derived' % sys.argv[2])
else:
    sys.stdout.write(text)
