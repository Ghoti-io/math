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
 *
 * gmath_asin, gmath_acos, gmath_atan and gmath_atan2, correctly rounded: the double
 * nearest to the exact value, ties to even, subnormal results included, with the same
 * bits on every target.  The binary32 arctangents, which read the same table, are at
 * the end.
 *
 * Written from the published algorithms, not from any library's source.  Each of the
 * four is the angle of a point (x, y), y >= 0, times the sign of the argument:
 *
 *   atan x   the point (1, |x|)
 *   asin x   the point (sqrt(1 - x^2), |x|)
 *   acos x   the point (x, sqrt(1 - x^2))
 *
 * and has two paths (cr_driver.h):
 *
 *   fast   the quotient of the smaller coordinate by the larger is reduced by a table
 *          of arctangents at the multiples of 1/64 (Tang, 1991; Muller, Elementary
 *          Functions, chapter 11) and the addition theorem, in pairs of doubles
 *          (Dekker, 1971); then the Taylor series, and the reflections of C99 Annex F
 *   slow   for the arguments the fast test cannot decide: six halvings of the angle
 *          and the Taylor series, in the 256-bit format of remaining_mp.h
 *
 * A coordinate that is a square root is carried as a pair, and 1 - x^2 is formed from
 * the exact square, so nothing is lost where the angle is small: acos next to 1.
 *
 * Exact cases.  A nonzero angle whose tangent, sine or cosine is algebraic is
 * transcendental (Lindemann), so asin 0, acos 1, atan 0 and the zeros of atan2 are the
 * only results that are doubles or midpoints of two, and a precise enough
 * approximation decides every other.  How precise is enough, as a relative accuracy
 * (the slow path has 2^-240):
 *
 *   asin    2^-126 for 2^-24 <= |x| <= 1 [1]; 2^-108 below, down to 2^-30 [2]
 *   atan    2^-126 for 2^-25 <= |x| <= 2 [1]; 2^-108 below, down to 2^-30 [2];
 *           2^-101 for |x| > 2.25 * 10^12 [1]
 *   acos    2^-116 for 0.0001176 <= x < 1 [1]
 *   atan2   none is needed for y/x below 2^-55 (gmath_atan2_tiny)
 *
 *   [1] the exhaustive search of Lefevre and Muller, "Worst cases for correct
 *       rounding of the elementary functions in double precision" (2001), tables 9,
 *       11 and 13 and section 6
 *   [2] tools/oracle/check_tiny_breakpoints.py; under 2^-30 the result is x
 *
 * So asin is proven.  For the others it is not shown that 2^-240 is enough for atan
 * with 2 < |x| < 2.25 * 10^12, for acos with x < 0.0001176, the negative arguments
 * included, and for atan2 in general, a function of two arguments that no search
 * covers; gmath_arc_slow_result says what follows.
 *
 * Error bounds are relative to the value unless they say otherwise, u = 2^-53, and
 * assume round to nearest, no contraction and no extended precision (both gated in the
 * build).  In the other rounding modes every step stays in range and the flags are
 * the same.  Nothing here calls libm.
 *
 * Special values follow C99 Annex F.9.1.  Every NaN returned is the quiet NaN
 * 0x7ff8000000000000.
 */

#include <ghoti.io/math/macros.h>

#include <ghoti.io/math/elementary.h>
#include <float.h>

#include "atan2_table.h"
#include "cr_constants.h"
#include "cr_driver.h"
#include "elem_common.h"
#include "sqrt_impl.h"

GMATH_STATIC_ASSERT(sizeof(double) == sizeof(uint64_t) && FLT_RADIX == 2 && DBL_MANT_DIG == 53 &&
                    DBL_MIN_EXP == -1021 && DBL_MAX_EXP == 1024, "the arctangents require IEEE binary64");

/* Added to q * 64, it leaves the nearest integer in the low bits of the sum. */
#define GMATH_ATAN2_MAGIC 0x1.8p52

GMATH_STATIC_ASSERT((GMATH_ATAN2_ROWS & (GMATH_ATAN2_ROWS - 1)) == 0, "the row index is masked with ROWS - 1");

/* ------------------------------------------------------------------------- */
/* The fast path                                                              */
/* ------------------------------------------------------------------------- */

/* The octant: 2 if x is negative, plus 1 if y > |x|.  The angle is B + s atan(u/v), u
 * being the smaller and v the larger magnitude: B as a pair, and the sign bit of s. */
static const double reflect_hi[4] = {0.0, GMATH_PIO2_HI, GMATH_PI_HI, GMATH_PIO2_HI};
static const double reflect_lo[4] = {0.0, GMATH_PIO2_LO, GMATH_PI_LO, GMATH_PIO2_LO};
static const uint64_t reflect_sign[4] = {0, GMATH_SIGN_BIT, GMATH_SIGN_BIT, 0};

static inline double gmath_flip(double x, uint64_t sign) {
  return gmath_double(gmath_bits(x) ^ sign);
}

/*
 * The angle B + s atan(u/v) as a pair, to within *err, for pairs u and v with
 * 2^-60 <= u/v, u.hi <= v.hi, u and v between 2^-500 and 2^500, and low parts within
 * 1.5u of the high ones.  At most one of the low parts is not zero.
 *
 * F is the multiple of 1/64 nearest q = u/v, and
 *
 *   atan q = atan F + atan T,  T = (u - F v)/(v + F u),  |T| < 2^-7 (1 + 2^-44).
 *
 * Errors, a = atan q being at most the value R (they are equal, or R >= pi/4):
 *
 *   num    u.hi - F v.hi is exact: F has 7 bits, the halves of v.hi 26, and the sums
 *          are TwoSum.  The low parts, below 3u u.hi, round by 6u^2 u.hi:  8u^2 a
 *   den    likewise, its low parts below 6u v:                            13u^2 |T|
 *   T      t is within 2u of num.hi/den.hi and what that leaves is exact but for one
 *          rounding.  With the other products and sums of the correction, and den.hi
 *          for den as its divisor:                            96u^2 |T| + 38u^2 a
 *   input  the square root of gmath_arc_side is within 6.2u^2
 *   sums   the table, pi/2 and pi are within 2^-107; the low parts round five times:
 *          40u^2 R
 *   series T^3 (-1/3 + T^2/5 - T^4/7 + T^6/9): two products for T^3, 1/3 and the last
 *          sum of the bracket and the product by it, 4.25u of T^3/3; the five sums
 *          that this passes, 5u of T^3/3; what is left out, 2^-59.4 of T^3:
 *          3.1u |T|^3 in all.  The low part of T enters T^3/3 to first order
 *
 * In all 3.1u |T|^3 + 202u^2 R < 3.1u |T|^3 + 2^-98.3 R.  The bound used is
 * 8u |T|^3 + 2^-97 R, more than twice that, which covers the 2^-100 R of
 * gmath_cr_test too.
 */
static inline gmath_pair gmath_arc_fast(gmath_pair u, gmath_pair v, unsigned octant, double * err) {
  double k = u.hi / v.hi * 64.0 + GMATH_ATAN2_MAGIC;
  double f = (k - GMATH_ATAN2_MAGIC) * 0x1p-6;
  const double * row = gmath_atan2_rows[gmath_bits(k) & (GMATH_ATAN2_ROWS - 1)];

  double uh, ul, vh, vl;
  gmath_split(u.hi, &uh, &ul);
  gmath_split(v.hi, &vh, &vl);
  gmath_pair n1 = gmath_two_sum(u.hi, -(f * vh));
  gmath_pair num = gmath_two_sum(n1.hi, -(f * vl));
  num.lo += n1.lo + (u.lo - f * v.lo);
  gmath_pair d1 = gmath_two_sum(v.hi, f * uh); /* uh can be above v.hi */
  gmath_pair den = gmath_fast_two_sum(d1.hi, f * ul);
  den.lo = (d1.lo + den.lo) + (v.lo + f * u.lo);

  double r = 1.0 / den.hi;
  double t = num.hi * r;
  gmath_pair p = gmath_two_prod(t, den.hi);
  double tl = (((num.hi - p.hi) - p.lo) + (num.lo - t * den.lo)) * r;

  double z = t * t;
  double cube = t * z;
  double c = cube * (-1.0 / 3.0 + z * (1.0 / 5.0 + z * (-1.0 / 7.0 + z * (1.0 / 9.0))));
  gmath_pair a = gmath_fast_two_sum(row[0], t);
  a.lo += row[1] + ((tl - tl * z) + c);

  uint64_t s = reflect_sign[octant];
  gmath_pair b = gmath_fast_two_sum(reflect_hi[octant], gmath_flip(a.hi, s));
  b.lo += reflect_lo[octant] + gmath_flip(a.lo, s);
  gmath_pair w = gmath_fast_two_sum(b.hi, b.lo);
  *err = gmath_double(gmath_bits(cube) & GMATH_ABS_MASK) * 0x1p-50 + w.hi * 0x1p-97;
  return w;
}

/*
 * sqrt(1 - ax^2) as a pair, for 2^-60 <= ax < 1.
 *
 * ax^2 is an exact pair.  1 - its high part is exact as a pair (and as a double from
 * ax^2 = 1/2 on, by Sterbenz's lemma), so only the low parts round, by 4u^2.  With g
 * the rounded root of that, s, the remainder s.hi - g^2 is a double and exact, the sum
 * with s.lo rounds by 3u^2 s, the quotient by 1.5u^2, and the next term of the square
 * root's series is below 1.2u^2: 6.2u^2 of the root in all.
 */
static inline gmath_pair gmath_arc_side(double ax) {
  gmath_pair sq = gmath_two_sqr(ax);
  gmath_pair s = gmath_fast_two_sum(1.0, -sq.hi);
  s = gmath_fast_two_sum(s.hi, s.lo - sq.lo);
  gmath_pair g;
  g.hi = gmath_sqrt_impl(s.hi);
  gmath_pair gg = gmath_two_sqr(g.hi);
  g.lo = (((s.hi - gg.hi) - gg.lo) + s.lo) / (2.0 * g.hi);
  return g;
}

/* asin ax, for 2^-30 <= ax < 1, or acos of ax or of -ax, for 2^-60 <= ax < 1. */
static inline gmath_pair gmath_arc_unit_fast(double ax, int cosine, int negative, double * err) {
  gmath_pair arg = {ax, 0.0};
  gmath_pair side = gmath_arc_side(ax);
  int steep = ax > side.hi;
  gmath_pair u = steep ? side : arg;
  gmath_pair v = steep ? arg : side;
  unsigned octant = cosine ? 2u * (unsigned)negative + (unsigned)!steep : (unsigned)steep;
  return gmath_arc_fast(u, v, octant, err);
}

/* atan ax, for 2^-30 <= ax < 2^54. */
static inline gmath_pair gmath_arc_tan_fast(double ax, double * err) {
  gmath_pair one = {1.0, 0.0};
  gmath_pair arg = {ax, 0.0};
  int steep = ax > 1.0;
  return gmath_arc_fast(steep ? one : arg, steep ? arg : one, (unsigned)steep, err);
}

/* ------------------------------------------------------------------------- */
/* The slow path                                                              */
/* ------------------------------------------------------------------------- */

/*
 * The square root of a positive a, to within 2^-253.
 *
 * a = m 4^k, 1 <= m < 4.  y starts as the reciprocal root of m in double, within
 * 2.5u, and Newton's step y + y (1 - m y^2)/2 takes a relative error e to
 * -3e^2/2 - e^3/2: 2^-102, 2^-204 and 2^-408.  In the last step y^2 and its product by
 * m truncate below 2^-254, which half counts, and the sum below 2^-255; m y adds
 * 2^-255: below 2^-253.4.  (A start from another rounding mode is within 5u, and the
 * last error of the iteration still below 2^-390.)
 */
static rmp gmath_arc_sqrt_mp(rmp a) {
  int odd = a.e & 1;
  int k = (a.e - odd) / 2;
  rmp one = rm_uint(1);
  rmp m = rm_scale(a, -2 * k);
  rmp y = rm_raw(gmath_bits(1.0 / gmath_sqrt_impl(gmath_double(rm_pack(m, 52, 1023)))), 52, 1023);
  for (int i = 0; i < 3; ++i) {
    rmp rest = rm_sub(one, rm_mul(m, rm_mul(y, y)));
    y = rm_add(y, rm_scale(rm_mul(y, rest), -1));
  }
  return rm_scale(rm_mul(m, y), k);
}

/*
 * The angle in (0, pi) of the point (x, y), y > 0 and x != 0, to within
 * 2^-GMATH_CR_MP_ERROR (2^-249 in fact) if x and y are within 2^-252.
 *
 * For x > 0 the tangent of half the angle is y/(x + sqrt(x^2 + y^2)).  So each of six
 * steps adds the distance from the origin to x, and leaves the point at half the angle:
 * only positive numbers are added, and an error of x stays what it was, relatively,
 * and gains 2^-252.4 (the squares and their sum, the root and the last sum).  After six,
 * below 2^-249.8, with t = y/x <= tan(pi/128) < 2^-5.34.
 *
 * Then t (1 - t^2 (1/3 - t^2 (1/5 - ...))), 24 terms: the next is below 2^-262 of it.
 * Horner's steps pass on less than 2^-10 of the error before them, and the last, with
 * the products and the quotient, adds less than 2^-252.  For x < 0 the angle is pi less
 * that of (-x, y), which is at most pi/2, so the subtraction does not enlarge the
 * error.
 */
static rmp gmath_arc_mp(rmp x, rmp y) {
  int obtuse = x.s;
  x.s = 0;
  rmp y2 = rm_mul(y, y);
  for (int i = 0; i < 6; ++i) {
    x = rm_add(x, gmath_arc_sqrt_mp(rm_add(rm_mul(x, x), y2)));
  }
  rmp t = rm_div(y, x);
  rmp t2 = rm_mul(t, t);
  rmp one = rm_uint(1);
  rmp sum = rm_zero();
  for (int i = 23; i >= 0; --i) {
    sum = rm_sub(rm_over(one, 2 * (unsigned)i + 1), rm_mul(t2, sum));
  }
  rmp angle = rm_scale(rm_mul(t, sum), 6);
  return obtuse ? rm_sub(rm_scale(gmath_cr_pi_half, 1), angle) : angle;
}

/* atan2(y, x) for finite nonzero y and x. */
static rmp gmath_arc_atan2_mp(double y, double x) {
  rmp ry = rm_raw(gmath_bits(y), 52, 1023);
  rmp magnitude = ry;
  magnitude.s = 0;
  rmp angle = gmath_arc_mp(rm_raw(gmath_bits(x), 52, 1023), magnitude);
  return ry.s ? rm_neg(angle) : angle;
}

/* asin x for 2^-30 <= |x| < 1, or acos x for 2^-60 <= |x| < 1.  1 - x^2 is exact: its
 * last bit is not below 2^-224. */
static rmp gmath_arc_unit_mp(double x, int cosine) {
  rmp rx = rm_raw(gmath_bits(x), 52, 1023);
  rmp side = gmath_arc_sqrt_mp(rm_sub(rm_uint(1), rm_mul(rx, rx)));
  if (cosine) {
    return gmath_arc_mp(rx, side);
  }
  rmp magnitude = rx;
  magnitude.s = 0;
  rmp angle = gmath_arc_mp(side, magnitude);
  return rx.s ? rm_neg(angle) : angle;
}

/*
 * The result of the slow path: the double nearest to v.  Where the searches named at the
 * top of the file apply, the slow test decides.  Elsewhere a call has no way to report
 * that it did not, and the rounding of v is returned all the same: one of the two doubles
 * around the exact value, with an error of at most 0.5 + 2^-186 ulp.  If the bits of the
 * values behave as random ones, a value is that close to a midpoint with a chance of
 * 2^-186.  That makes about 2^-129 for any argument at all of atan in its open range,
 * 2^-127 for acos, and 2^-74 for atan2, whose results depend on two significands,
 * the 111 differences of exponents that reach the two paths, and the sign of x.
 */
static double gmath_arc_slow_result(rmp v) {
  return gmath_cr_slow_result(v, GMATH_CR_MP_ERROR);
}

/* ------------------------------------------------------------------------- */
/* asin, acos and atan                                                        */
/* ------------------------------------------------------------------------- */

/* Below this magnitude asin x and atan x round to x: x^2/3 < 2^-61.5, and the midpoints
 * next to x are at least 2^-54 |x| away. */
#define GMATH_ARC_TINY 0x1p-30

/* Below this magnitude acos x rounds to pi/2, whose distance to the nearest midpoint is
 * above 2^-54.2. */
#define GMATH_ARC_COS_TINY 0x1p-60

/* From this magnitude on atan x rounds to +-pi/2: pi/2 is 0.55 * 2^-53 above its double,
 * and 1/x is not above 2^-54. */
#define GMATH_ARC_LARGE 0x1p54

/* A constant with a sign bit, inexact in every rounding mode. */
static double gmath_arc_constant(double c, uint64_t sign) {
  (void)gmath_cr_tiny(1.0); /* inexact */
  return gmath_double(gmath_bits(c) | sign);
}

/* asin x or acos x for |x| >= 1, a NaN, and an x too small for the two paths. */
static double gmath_arc_unit_edge(double x, int cosine) {
  uint64_t xb = gmath_bits(x);
  uint64_t ab = xb & GMATH_ABS_MASK;
  uint64_t sign = xb & GMATH_SIGN_BIT;
  if (ab > GMATH_INF_BITS) {
    return gmath_nan_of(x);
  }
  if (ab > gmath_bits(1.0)) {
    return gmath_invalid();
  }
  if (ab < gmath_bits(1.0)) {
    return cosine ? gmath_arc_constant(GMATH_PIO2_HI, 0) : gmath_cr_tiny(x);
  }
  if (!cosine) {
    return gmath_arc_constant(GMATH_PIO2_HI, sign);
  }
  return sign ? gmath_arc_constant(GMATH_PI_HI, 0) : 0.0;
}

double gmath_asin(double x) {
  uint64_t xb = gmath_bits(x);
  uint64_t ab = xb & GMATH_ABS_MASK;
  if (ab - gmath_bits(GMATH_ARC_TINY) >= gmath_bits(1.0) - gmath_bits(GMATH_ARC_TINY)) {
    return gmath_arc_unit_edge(x, 0);
  }
  double err, y;
  gmath_pair w = gmath_arc_unit_fast(gmath_double(ab), 0, 0, &err);
  if (!gmath_cr_test(w.hi, w.lo, err, &y)) {
    return gmath_arc_slow_result(gmath_arc_unit_mp(x, 0));
  }
  return gmath_flip(y, xb ^ ab);
}

double gmath_acos(double x) {
  uint64_t xb = gmath_bits(x);
  uint64_t ab = xb & GMATH_ABS_MASK;
  if (ab - gmath_bits(GMATH_ARC_COS_TINY) >= gmath_bits(1.0) - gmath_bits(GMATH_ARC_COS_TINY)) {
    return gmath_arc_unit_edge(x, 1);
  }
  double err, y;
  gmath_pair w = gmath_arc_unit_fast(gmath_double(ab), 1, xb != ab, &err);
  if (!gmath_cr_test(w.hi, w.lo, err, &y)) {
    return gmath_arc_slow_result(gmath_arc_unit_mp(x, 1));
  }
  return y;
}

/* atan x for a NaN, for |x| below GMATH_ARC_TINY and from GMATH_ARC_LARGE on. */
static double gmath_atan_edge(double x) {
  uint64_t xb = gmath_bits(x);
  uint64_t ab = xb & GMATH_ABS_MASK;
  if (ab > GMATH_INF_BITS) {
    return gmath_nan_of(x);
  }
  if (ab < gmath_bits(GMATH_ARC_TINY)) {
    return gmath_cr_tiny(x);
  }
  return gmath_arc_constant(GMATH_PIO2_HI, xb ^ ab);
}

double gmath_atan(double x) {
  uint64_t xb = gmath_bits(x);
  uint64_t ab = xb & GMATH_ABS_MASK;
  if (ab - gmath_bits(GMATH_ARC_TINY) >= gmath_bits(GMATH_ARC_LARGE) - gmath_bits(GMATH_ARC_TINY)) {
    return gmath_atan_edge(x);
  }
  double err, y;
  gmath_pair w = gmath_arc_tan_fast(gmath_double(ab), &err);
  if (!gmath_cr_test(w.hi, w.lo, err, &y)) {
    return gmath_arc_slow_result(gmath_arc_atan2_mp(x, 1.0));
  }
  return gmath_flip(y, xb ^ ab);
}

/* ------------------------------------------------------------------------- */
/* atan2                                                                      */
/* ------------------------------------------------------------------------- */

/* The special values: a NaN, a zero or an infinity in either argument. */
static double atan2_special(double y, double x, uint64_t yb, uint64_t xb) {
  uint64_t ay = yb & GMATH_ABS_MASK;
  uint64_t ax = xb & GMATH_ABS_MASK;
  uint64_t ys = yb & GMATH_SIGN_BIT;
  if (ax > GMATH_INF_BITS || ay > GMATH_INF_BITS) {
    return gmath_nan_of(ax > GMATH_INF_BITS ? x : y);
  }
  int xneg = (xb & GMATH_SIGN_BIT) != 0;
  if (ay == 0) {
    /* atan2(+-0, x): +-0 for x >= +0, +-pi for x <= -0 (a NaN x is above) */
    return gmath_double(xneg ? (gmath_bits(GMATH_PI_HI) | ys) : ys);
  }
  if (ax == 0) {
    return gmath_double(gmath_bits(GMATH_PIO2_HI) | ys);
  }
  if (ay == GMATH_INF_BITS) {
    if (ax == GMATH_INF_BITS) {
      return gmath_double(gmath_bits(xneg ? GMATH_3PIO4 : GMATH_PIO4) | ys);
    }
    return gmath_double(gmath_bits(GMATH_PIO2_HI) | ys);
  }
  /* ax is infinite, y finite and nonzero */
  return gmath_double(xneg ? (gmath_bits(GMATH_PI_HI) | ys) : ys);
}

/* The two paths take quotients u/v with exponents (of u and v) that differ by at most
 * this much.  Otherwise u/v < 2^-55. */
#define GMATH_ATAN2_GAP 55

/* The magnitude with the bits ab, finite and not 0, as m 2^*e with 1 <= m < 2.  The
 * product by 2^54 is exact. */
static double gmath_atan2_significand(uint64_t ab, int * e) {
  int shift = 0;
  if (ab < 0x0010000000000000ull) {
    ab = gmath_bits(gmath_double(ab) * 0x1p54);
    shift = 54;
  }
  *e = (int)(ab >> 52) - 1023 - shift;
  return gmath_double((ab & 0x000fffffffffffffull) | gmath_bits(1.0));
}

/* m 2^e for a normal result, m in [1, 2). */
static double gmath_atan2_scaled(double m, int e) {
  return gmath_double(gmath_bits(m) + ((uint64_t)(int64_t)e << 52));
}

/*
 * Whether u/v, the magnitudes of two finite nonzero doubles, is exactly halfway between
 * two consecutive subnormals (0 and 2^-1022 included): an odd multiple of 2^-1075.  Call
 * it for u/v < 2^-1021 only.
 *
 * u = p 2^E and v = q 2^F with p and q odd.  u/v is a multiple of a power of two only if
 * q divides p, and then it is the odd number p/q times 2^(E - F).
 */
static int gmath_atan2_tie(double u, double v) {
  int eu, ev;
  uint64_t p = gmath_cr_odd_part(u, &eu);
  uint64_t q = gmath_cr_odd_part(v, &ev);
  return eu - ev == -1075 && p % q == 0;
}

/*
 * atan(u/v) for u/v = (mu/mv) 2^gap < 2^-55, rounded: the exact quotient decides it.
 *
 * Let Q = u/v and let a breakpoint be a double or a midpoint of two: M = c 2^k with an
 * integer c < 2^54, which holds for the subnormal ones as well.
 *
 *   - If Q is not a breakpoint, |Q - M| > 2^-107 M for every breakpoint M.  Write
 *     Q = (p/q) 2^a with integers p, q < 2^53.  Q - M is 1/q times a nonzero multiple of
 *     2^min(a, k), so it is at least 2^k/q = M/(c q) if k <= a, and at least
 *     2^a/q = Q/p otherwise.
 *   - 0 < Q - atan Q < Q^3/3 < 2^-111.5 Q.  The largest breakpoint M <= Q is above Q/2,
 *     or 0.  So none lies between atan Q and Q: they round alike.
 *   - If Q is a breakpoint, atan Q is just below it, and closer to it than to any
 *     other: a double Q is the result, and from a midpoint the result is the double
 *     below, where the quotient would go to the even one.
 *   - Q is no midpoint of two normal doubles: that has an odd c of 54 bits, and
 *     p 2^a = c q 2^k needs c to divide p < 2^53.
 *
 * Only a subnormal result can come from a tie, then, and gmath_atan2_tie finds it.
 * The quotient is taken with a dividend one step smaller in that case.  Q is
 * (p/q) 2^-1075, and a step of the 53-bit dividend lowers the odd p/q by at most 1/q (by
 * 1 at most, which is the double below): what is left rounds down.
 *
 * The division takes place between 2^-60 and 2^1021, so the result is rounded once.  A
 * gap below -1080, whose result is 0 as well, is taken as -1080.  The value is never the
 * quotient itself, so it is inexact always, and underflows if the result is subnormal
 * or zero.
 */
static double gmath_atan2_tiny(double u, double v, double mu, double mv, int gap) {
  if (gap < -1080) {
    gap = -1080;
  }
  if (gap <= -1022 && gmath_atan2_tie(u, v)) {
    mu = gmath_double(gmath_bits(mu) - 1);
  }
  return gmath_cr_tiny(gmath_atan2_scaled(mu, -60) / gmath_atan2_scaled(mv, -60 - gap));
}

double gmath_atan2(double y, double x) {
  uint64_t yb = gmath_bits(y);
  uint64_t xb = gmath_bits(x);
  uint64_t ay = yb & GMATH_ABS_MASK;
  uint64_t ax = xb & GMATH_ABS_MASK;
  if (ay - 1 >= GMATH_INF_BITS - 1 || ax - 1 >= GMATH_INF_BITS - 1) {
    /* a zero, an infinity or a NaN in either argument (zero wraps to the top) */
    return atan2_special(y, x, yb, xb);
  }
  uint64_t ys = yb & GMATH_SIGN_BIT;
  int steep = ay > ax;
  uint64_t ub = steep ? ax : ay;
  uint64_t vb = steep ? ay : ax;
  unsigned octant = (unsigned)((xb >> 62) & 2u) | (unsigned)steep;
  gmath_pair u = {gmath_double(ub), 0.0};
  gmath_pair v = {gmath_double(vb), 0.0};
  if (ub < gmath_bits(0x1p-500) || vb >= gmath_bits(0x1p500) || (vb >> 52) - (ub >> 52) > GMATH_ATAN2_GAP) {
    /* Bring v into [1, 2), so that no product leaves the range of the normal doubles. */
    int eu, ev;
    double mu = gmath_atan2_significand(ub, &eu);
    double mv = gmath_atan2_significand(vb, &ev);
    if (eu - ev < -GMATH_ATAN2_GAP) {
      if (octant != 0) {
        /* pi/2 and pi are 0.55 of half a step above their doubles, and u/v moves them by
         * less than a quarter of one. */
        return gmath_arc_constant(reflect_hi[octant], ys);
      }
      return gmath_flip(gmath_atan2_tiny(u.hi, v.hi, mu, mv, eu - ev), ys);
    }
    u.hi = gmath_atan2_scaled(mu, eu - ev);
    v.hi = mv;
  }
  double err, r;
  gmath_pair w = gmath_arc_fast(u, v, octant, &err);
  if (!gmath_cr_test(w.hi, w.lo, err, &r)) {
    return gmath_arc_slow_result(gmath_arc_atan2_mp(y, x));
  }
  return gmath_flip(r, ys);
}

/* ------------------------------------------------------------------------- */
/* The binary32 functions                                                     */
/* ------------------------------------------------------------------------- */

/* From this quotient on the binary32 kernel uses the table. */
#define GMATH_ATAN2_DIRECT 0.125
/* Below this ratio u/v the quotient u/v is atan(u/v) to within 2^-61. */
#define GMATH_ATAN2_TINY 0x1p-30

/* Binary32 has a short kernel of its own over the rows of the same table. */
GMATH_STATIC_ASSERT(sizeof(float) == sizeof(uint32_t) && FLT_RADIX == 2 &&
                    FLT_MANT_DIG == 24 && FLT_MIN_EXP == -125 &&
                    FLT_MAX_EXP == 128, "atan2f requires IEEE binary32");

static inline float af_value(uint32_t af_word) {
  float af_result;
  memcpy(&af_result, &af_word, sizeof af_result);
  return af_result;
}

/* Integer widening also avoids denormal-operand conversion penalties. */
static inline double af_widen(uint32_t af_word) {
  unsigned af_field = af_word >> 23;
  uint32_t af_m = af_word & 0x007fffffu;
  if (af_field != 0) {
    return gmath_double(((uint64_t)(af_field + 896u) << 52) | ((uint64_t)af_m << 29));
  }
  unsigned af_shift;
#if defined(__GNUC__) || defined(__clang__)
  af_shift = (unsigned)__builtin_clz(af_m) - 8u; /* Nonzero finite input. */
#else
  af_shift = 0;
  while ((af_m << af_shift) < 0x00800000u) ++af_shift;
#endif
  af_m <<= af_shift;
  return gmath_double(((uint64_t)(897u - af_shift) << 52) |
      ((uint64_t)(af_m & 0x007fffffu) << 29));
}

static inline void af_inexact(void) {
  volatile double af_big = 0x1p100;
  volatile double af_ignored = af_big + 1.0;
  (void)af_ignored;
}

static inline float af_angle(uint32_t af_magnitude, uint32_t af_sign) {
  af_inexact();
  return af_value(af_magnitude | af_sign);
}

/* For q<2^-30, atan(q)<q by <2^-36 Float ULP. A non-midpoint
 * rational Float ratio is >2^-25 Float ULP from a midpoint, much farther
 * than quotient roundoff. At an exact midpoint choose the lower magnitude. */
static inline uint32_t af_tiny(double af_q) {
  uint64_t af_bits = gmath_bits(af_q);
  int af_e = (int)(af_bits >> 52) - 1023;
  if (af_e < -150) return 0;
  unsigned af_cut = af_e >= -126 ? 29u : (unsigned)(-97 - af_e);
  uint64_t af_sig = (af_bits & UINT64_C(0x000fffffffffffff)) | (UINT64_C(1) << 52);
  uint64_t af_fraction = af_sig & ((UINT64_C(1) << af_cut) - 1u);
  uint64_t af_half = UINT64_C(1) << (af_cut - 1u);
  uint32_t af_qword = (uint32_t)(af_sig >> af_cut) + (uint32_t)(af_fraction > af_half);
  return af_e >= -126 ? ((uint32_t)(af_e + 126) << 23) + af_qword : af_qword;
}

static inline double af_kernel(double af_q) {
  if (af_q < GMATH_ATAN2_TINY) return af_q; /* Reflected normal angles only. */
  if (af_q < GMATH_ATAN2_DIRECT) {
    double af_z = af_q * af_q;
    double af_p = -0x1.5555555555555p-2 + af_z *
        (0x1.999999999999ap-3 + af_z *
        (-0x1.2492492492492p-3 + af_z * 0x1.c71c71c71c71cp-4));
    return af_q + (af_q * af_z) * af_p;
  }
  double af_t = af_q * 64.0 + GMATH_ATAN2_MAGIC;
  unsigned af_j = (unsigned)(gmath_bits(af_t) & 0x7fu);
  double af_f = (af_t - GMATH_ATAN2_MAGIC) * 0x1p-6;
  double af_beta = af_q - af_f;
  const double * af_row = gmath_atan2_rows[af_j];
  double af_p = af_row[2] + af_beta *
      (af_row[3] + af_beta * (af_row[4] + af_beta * af_row[5]));
  return (af_row[0] + af_row[1]) + af_beta * af_p;
}

float gmath_atan2f(float y, float x) {
  uint32_t af_yw, af_xw;
  memcpy(&af_yw, &y, sizeof af_yw);
  memcpy(&af_xw, &x, sizeof af_xw);
  uint32_t af_ay = af_yw & 0x7fffffffu;
  uint32_t af_ax = af_xw & 0x7fffffffu;
  uint32_t af_ys = af_yw & 0x80000000u;
  unsigned af_xneg = (af_xw >> 31) != 0;
  if ((af_ay > 0x7f800000u && (af_ay & 0x00400000u) == 0) ||
      (af_ax > 0x7f800000u && (af_ax & 0x00400000u) == 0)) {
    (void)gmath_invalid();
    return af_value(0x7fc00000u);
  }
  if (af_ay > 0x7f800000u || af_ax > 0x7f800000u) return af_value(0x7fc00000u);
  if (af_ay == 0) {
    return af_xneg ? af_angle(0x40490fdbu, af_ys) : af_value(af_ys);
  }
  if (af_ax == 0) return af_angle(0x3fc90fdbu, af_ys);
  if (af_ay == 0x7f800000u) {
    if (af_ax == 0x7f800000u) return af_angle(af_xneg ? 0x4016cbe4u : 0x3f490fdbu, af_ys);
    return af_angle(0x3fc90fdbu, af_ys);
  }
  if (af_ax == 0x7f800000u) {
    return af_xneg ? af_angle(0x40490fdbu, af_ys) : af_value(af_ys);
  }
  if (af_ay == af_ax) return af_angle(af_xneg ? 0x4016cbe4u : 0x3f490fdbu, af_ys);
  double af_dy = af_widen(af_ay);
  double af_dx = af_widen(af_ax);
  if (!af_xneg && af_dy < af_dx * GMATH_ATAN2_TINY) {
    uint32_t af_magnitude = af_tiny(af_dy / af_dx);
    if (af_magnitude < 0x00800000u) (void)gmath_underflow(0);
    else af_inexact();
    return af_value(af_magnitude | af_ys);
  }
  unsigned af_swap = af_ay > af_ax;
  double af_q = af_swap ? af_dx / af_dy : af_dy / af_dx;
  double af_result = af_kernel(af_q);
  if (af_swap) af_result = GMATH_PIO2_HI - af_result;
  if (af_xneg) af_result = GMATH_PI_HI - af_result;
  af_result = gmath_double(gmath_bits(af_result) | ((uint64_t)af_ys << 32));
  float af_narrow = (float)af_result;
  af_inexact();
  return af_narrow;
}

/* Exact positive abscissa one removes general quadrant/operand handling.
 * Keep the shared kernel and sign-before-narrow evaluation unchanged. */
float gmath_atanf(float x) {
  uint32_t uf_word;
  memcpy(&uf_word, &x, sizeof uf_word);
  uint32_t uf_absolute = uf_word & 0x7fffffffu;
  uint32_t uf_sign = uf_word & 0x80000000u;
  if (uf_absolute >= 0x7f800000u) {
    if (uf_absolute > 0x7f800000u) {
      if ((uf_absolute & 0x00400000u) == 0) (void)gmath_invalid();
      return af_value(0x7fc00000u);
    }
    return af_angle(0x3fc90fdbu, uf_sign);
  }
  if (uf_absolute < 0x30800000u) {
    if (uf_absolute == 0) return af_value(uf_word);
    if (uf_absolute < 0x00800000u) (void)gmath_underflow(0);
    else af_inexact();
    return af_value(uf_word);
  }
  if (uf_absolute == 0x3f800000u) return af_angle(0x3f490fdbu, uf_sign);
  double uf_d = af_widen(uf_absolute);
  double uf_q = uf_absolute > 0x3f800000u ? 1.0 / uf_d : uf_d;
  double uf_result = af_kernel(uf_q);
  if (uf_absolute > 0x3f800000u) uf_result = GMATH_PIO2_HI - uf_result;
  uf_result = gmath_double(gmath_bits(uf_result) | ((uint64_t)uf_sign << 32));
  float uf_narrow = (float)uf_result;
  af_inexact();
  return uf_narrow;
}
