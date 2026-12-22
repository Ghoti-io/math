/*
 * SPDX-License-Identifier: LGPL-3.0-only
 *
 * Copyright (C) 2026 Corey Pennycuff
 *
 * This file is part of Ghoti.io Math.
 *
 * Ghoti.io Math is free software: you can redistribute it and/or modify it
 * under the terms of the GNU Lesser General Public License version 3 as
 * published by the Free Software Foundation.
 *
 * Ghoti.io Math is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
 * or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU Lesser General Public
 * License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

/**
 * @file
 * The real cube root, correctly rounded: to nearest, ties to even, for every double.
 * Written from the binomial series, Newton's method and integer arithmetic; no
 * other math implementation's source was used.  documentation/design.md has the
 * derivation of the error bound.
 *
 * |x| = m 2^e, 1 <= m < 2; e = 3q + r, 0 <= r < 3.  The cube root of a = m 2^r lies
 * in [1, 2), and its scaling by 2^q is exact and normal.
 *
 * Three steps, the last for about one argument in 2^27:
 *
 *   exact   an x whose cube root is a double is recognized in integers, and gives
 *           it without an exception;
 *   fast    a cubic Taylor seed at one of 64 midpoints, and one correction from a
 *           compensated cube residual, give the root as a sum of two doubles
 *           within 2^-82.3 of itself, and gmath_cr_test says whether that decides;
 *   exact   if not, a is compared with the cube of the one midpoint in doubt, in
 *           256 bits, exactly.  They are never equal, so that decides every argument.
 */
#include <ghoti.io/math/elementary.h>
#include <float.h>
#include "cbrt_table.h"
#include "cr_driver.h"
#include "elem_common.h"

GMATH_STATIC_ASSERT(sizeof(double) == sizeof(uint64_t) && FLT_RADIX == 2 &&
                    DBL_MANT_DIG == 53 && DBL_MAX_EXP == 1024,
                    "cbrt requires IEEE binary64");
GMATH_STATIC_ASSERT(GMATH_CBRT_TABLE_BITS == 6,
                    "cbrt midpoint grid requires 64 rows");

/* The bound of the fast path's error, relative to the root: more than twice what the
 * analysis at cbrt_fast gives with the rounding of d -+ e in the test. */
#define GMATH_CBRT_ERROR 0x1p-80

/* Normalize subnormal significands without floating arithmetic or flags. */
static inline unsigned cbrt_shift(uint64_t m) {
#if (defined(__GNUC__) || defined(__clang__)) && !defined(GMATH_CBRT_PORTABLE_BITS)
  return (unsigned)__builtin_clzll((unsigned long long)m) - 11u;
#else
  unsigned shift = 0;
  while (m < (1ull << 52)) {
    m <<= 1;
    ++shift;
  }
  return shift;
#endif
}

/* The number of zero bits below the lowest one of n != 0. */
static inline unsigned cbrt_trailing(uint64_t n) {
#if (defined(__GNUC__) || defined(__clang__)) && !defined(GMATH_CBRT_PORTABLE_BITS)
  return (unsigned)__builtin_ctzll((unsigned long long)n);
#else
  unsigned zeros = 0;
  while ((n & 1u) == 0) {
    n >>= 1;
    ++zeros;
  }
  return zeros;
#endif
}

/*
 * Whether n, 0 < n < 2^57, is c^3 for an integer c; *c gets it.
 *
 * n = 2^z o with o odd needs 3 | z and o = c'^3 with c' odd.  o has at most 53 bits, so
 * c' < 2^17.7, and cubing permutes the odd residues modulo a power of two, so o has one
 * candidate below 2^18: o^(1/3) modulo 2^24.  w = o^(-1/3) starts as o^5, which is right
 * modulo 2^6 (o^16 = 1 modulo 64), and w (4 - o w^3) / 3 doubles its bits: 12, then 24;
 * then c' = o w^2.
 */
static inline int cbrt_is_cube(uint64_t n, uint64_t * c) {
  unsigned zeros = cbrt_trailing(n);
  if (((0x9249249249249249ull >> zeros) & 1u) == 0) {
    return 0; /* 3 does not divide zeros (bit k of the mask is set for k = 0, 3, 6, ...) */
  }
  uint64_t odd = n >> zeros;
  uint32_t o = (uint32_t)odd;
  uint32_t w = o * o;
  w = w * w * o;
  w = w * (4u - o * w * w * w) * 0xaaaaaaabu;
  w = w * (4u - o * w * w * w) * 0xaaaaaaabu;
  uint64_t root = (o * w * w) & 0x3ffffu;
  *c = root;
  return root * root * root == odd;
}

/*
 * The root z of a = m 2^r, m = 1 + fraction 2^-52, as y + d within 2^-82.3 z, |d| < 2^-31.
 *
 * With u = 2^-53, the seed y is within 2^-32 z of z.  y^2 and square.hi y are exact
 * pairs, and a - cube.hi is exact (Sterbenz), so the residual rho = a - y^3 is
 * computed within 3u^2 y^3 (cube_low) and u |rho|.  With D = z - y,
 *
 *   rho / (3 y^2) = D + D^2/y + D^3/(3 y^2),
 *
 * and t, that quotient, has four more roundings: within u^2 y + 5u |D|.  Then
 * D = t - t^2/y + (5/3) D^3/y^2 + ..., and the last subtraction rounds by u |D|: in all
 * u^2 z + 6u |D| + 2^-95 z, below 2^-82.3 z.  The pair is not normalized: the rounding
 * test's sums d -+ e then round by up to 2^-84 z, which the bound adds (2^-81.9 z).
 */
static inline gmath_pair cbrt_fast(double a, uint64_t fraction, int r) {
  unsigned j = (unsigned)(fraction >> (52 - GMATH_CBRT_TABLE_BITS));
  double m = gmath_double(0x3ff0000000000000ull | fraction);
  double midpoint = 1.0 + (double)(2 * j + 1) * 0x1p-7;
  double s = (m - midpoint) * gmath_cbrt_seed[j][0];
  double polynomial = 1.0 + s * (1.0 / 3.0 + s * (-1.0 / 9.0 + s * (5.0 / 81.0)));
  double y = (gmath_cbrt_seed[j][1] * polynomial) * gmath_cbrt_factor[r];
  gmath_pair square = gmath_two_sqr(y);
  double inverse = 1.0 / (3.0 * square.hi);
  gmath_pair cube = gmath_two_prod(square.hi, y);
  double cube_low = cube.lo + square.lo * y;
  double residual = (a - cube.hi) - cube_low;
  double t = residual * inverse;
  gmath_pair v;
  v.hi = y;
  v.lo = t - (t * t) * (3.0 * (y * inverse));
  return v;
}

/*
 * Whether the cube root of a, 1 < a < 8, is above the midpoint of z and the double
 * after it, 1 <= z < 2: whether a > (T 2^-53)^3, T = 2k + 1 with z = k 2^-52.
 *
 * T is odd and has 54 bits, so T^3 is odd and has 160 bits or more, while a has 53:
 * the two are never equal, for this midpoint or any other.  Both sides are exact in
 * 256 bits.
 */
static inline int cbrt_above_midpoint(double a, double z) {
  uint64_t k = (gmath_bits(z) & 0x000fffffffffffffull) | 0x0010000000000000ull;
  rmp t = rm_scale(rm_uint(2 * k + 1), -53);
  return rm_cmp(rm_raw(gmath_bits(a), 52, 1023), rm_mul(rm_mul(t, t), t)) > 0;
}

double gmath_cbrt(double x) {
  uint64_t xb = gmath_bits(x);
  uint64_t ax = xb & GMATH_ABS_MASK;
  if (ax >= GMATH_INF_BITS) {
    return ax == GMATH_INF_BITS ? x : gmath_nan_of(x);
  }
  if (ax == 0) {
    return x;
  }
  int e = (int)(ax >> 52) - 1023;
  uint64_t fraction = ax & 0x000fffffffffffffull;
  if (ax < (1ull << 52)) {
    unsigned shift = cbrt_shift(ax);
    fraction = (ax << shift) & 0x000fffffffffffffull;
    e = -1022 - (int)shift;
  }
  int q = e / 3;
  int r = e - 3 * q;
  if (r < 0) {
    r += 3;
    --q;
  }
  uint64_t sign = xb & GMATH_SIGN_BIT;
  if (fraction == 0 && r == 0) {
    return gmath_double(((uint64_t)(q + 1023) << 52) | sign); /* 2^(3q), the commonest cube */
  }
  /* |x| = n 2^(3 (q - 18)). */
  uint64_t n = (fraction | (1ull << 52)) << (r + 2);
  uint64_t c;
  if (cbrt_is_cube(n, &c)) {
    /* c^3 = 2^-zeros n, so the root is 2^(q - 18 + zeros/3) c: exact, and normal */
    c <<= cbrt_trailing(n) / 3u;
    return gmath_double((gmath_bits(gmath_small_int((int64_t)c)) + ((uint64_t)(int64_t)(q - 18) << 52)) | sign);
  }
  double a = gmath_double(((uint64_t)(1023 + r) << 52) | fraction);
  gmath_pair v = cbrt_fast(a, fraction, r);
  double root;
  if (!gmath_cr_test(v.hi, v.lo, GMATH_CBRT_ERROR * v.hi, &root) && cbrt_above_midpoint(a, root)) {
    /* root is the lower of the two doubles in doubt, below 2: the root of a is, and an
     * error bound of 2^-80 cannot leave 2 and the double after it in doubt.  The upper
     * one can be 2 (for an a next to 8), which the carry into the exponent gives. */
    root = gmath_double(gmath_bits(root) + 1);
  }
  return gmath_double((gmath_bits(root) + ((uint64_t)(int64_t)q << 52)) | sign);
}
