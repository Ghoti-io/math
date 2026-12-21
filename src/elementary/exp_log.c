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
 * gmath_exp and gmath_log, correctly rounded: the double nearest to the exact
 * value, ties to even, for every argument, with the same bits on every target.
 *
 * Each has two paths (cr_driver.h).  The fast one is in double arithmetic with
 * a proven error bound; it shares the tables of explog_tables.h with the
 * kernels of explog.c (Tang, 1989 and 1990) and evaluates Taylor polynomials,
 * whose truncation error is the Lagrange remainder.  The slow one, for the few
 * arguments the fast test cannot decide (about one in 4096 for exp, fewer for
 * log), is in the 256-bit format of remaining_mp.h.
 *
 * Why the result is right.  exp x for x != 0, and log x for x != 1, is
 * transcendental (Lindemann), so it is never a double or a midpoint of two, and
 * a precise enough approximation decides it.  How precise is enough is known
 * from the exhaustive search of Lefevre and Muller, "Worst cases for correct
 * rounding of the elementary functions in double precision" (2001): 2^-158 for
 * exp (2^-113 for |x| >= 2^-30) and 2^-118 for log.  The slow path is accurate
 * to 2^-240.
 *
 * Error bounds are relative to the value, u = 2^-53, and assume round to
 * nearest, no contraction and no extended precision (both gated in the build).
 */

#include <ghoti.io/math/macros.h>

#include <ghoti.io/math/elementary.h>

#include "cr_constants.h"
#include "cr_driver.h"
#include "elem_common.h"
#include "explog_tables.h"

/* ------------------------------------------------------------------------- */
/* exp                                                                        */
/* ------------------------------------------------------------------------- */

/* Added to a value below 2^31, it leaves the nearest integer in the low bits. */
#define GMATH_CR_MAGIC 0x1.8p52

/* Below this magnitude exp x rounds to 1: it lies in (1 - 2^-54, 1 + 2^-53). */
#define GMATH_CR_EXP_TINY 0x1p-54

/* Beyond these the result is infinity or zero. */
#define GMATH_CR_EXP_OVER 710.0
#define GMATH_CR_EXP_UNDER -746.0

/* The fast path's error bound, relative to the value. */
#define GMATH_CR_EXP_ERROR 0x1p-66

/*
 * exp x for 2^-54 <= |x| <= 746, to within 2^-GMATH_CR_MP_ERROR.
 *
 * x = k ln2 + 8 s with k the integer nearest x / ln2, |s| < 0.0434, and
 * exp x = 2^k (exp s)^8.  |k| <= 1076.
 *
 *   s       the truncations of ln2 and of k ln2 are below 2^-254 |k ln2| <
 *           2^-244 in all, which is the relative error they give exp x
 *   exp s   Horner on the Taylor series to degree 32: the remainder is below
 *           2^-270, the truncations of the steps below 2^-253 in all
 *   ^8      three squarings: eight times that error, and three truncations
 *
 * The total is below 2^-243.
 */
static rmp gmath_cr_exp_mp(double x) {
  double t = x * 0x1.71547652b82fep+0 + GMATH_CR_MAGIC;
  int k = (int32_t)(uint32_t)(gmath_bits(t) & 0xffffffffu);
  rmp s = rm_scale(rm_sub(rm_raw(gmath_bits(x), 52, 1023), rm_mul(rm_int(k), gmath_cr_ln2)), -3);
  rmp one = rm_uint(1);
  rmp sum = one;
  for (unsigned i = 32; i > 0; --i) {
    sum = rm_add(one, rm_over(rm_mul(s, sum), i));
  }
  for (int i = 0; i < 3; ++i) {
    sum = rm_mul(sum, sum);
  }
  return rm_scale(sum, k);
}

static double gmath_cr_exp_slow(double x) {
  uint64_t bits;
  /* Undecided cannot happen (see the file comment); the rounding of the
   * approximation is the result either way. */
  (void)gmath_cr_mp_test(gmath_cr_exp_mp(x), &bits);
  if (bits == GMATH_INF_BITS) {
    return gmath_overflow(0);
  }
  if (bits < 0x0010000000000000ull) {
    (void)gmath_underflow(0);
  }
  return gmath_double(bits);
}

/*
 * The fast path, for 2^-54 <= |x| <= 746: exp x = 2^k (v.hi + v.lo), v.hi in
 * (0.997, 1.995), to within GMATH_CR_EXP_ERROR.
 *
 * n is the integer nearest x 128/ln2 (|n| < 2^18), r + rl the reduced argument
 * x - n ln2/128, |r| < 2^-8.5, j = n mod 128, k = (n - j)/128, and T = th + tl
 * the table's 2^(j/128), within 2^-106 T.
 *
 *   exp x = 2^k T exp(r + rl + d)
 *
 *   d     x - n L1 is exact and r + rl is the exact sum of it and fl(n L2), so
 *         d is the error of fl(n L2) and of L1 + L2 as ln2/128: below 2^-72
 *   q     exp r - 1 - r, by the Taylor series to degree 6: the remainder is
 *         below 2^-71.8, the roundings (4u q, q < 2^-18) below 2^-69
 *   rl    enters as rl (1 + r), short of rl (exp r) by less than 2^-78
 *   sum   th r and th + th r are exact (Dekker, FastTwoSum); the low parts add
 *         up to less than 2^-17, so each of their roundings is below 2^-70
 *
 * The total is below 2^-67, and the bound used is twice that.
 */
static inline gmath_pair gmath_cr_exp_fast(double x, int * k) {
  double t = x * GMATH_EXP_INV_LN2_N + GMATH_CR_MAGIC;
  int32_t n = (int32_t)(uint32_t)(gmath_bits(t) & 0xffffffffu);
  double nd = t - GMATH_CR_MAGIC;
  gmath_pair red = gmath_two_sum(x - nd * GMATH_EXP_L1, -(nd * GMATH_EXP_L2));
  double r = red.hi;
  double rl = red.lo;
  unsigned j = (unsigned)n & ((1u << GMATH_EXP_TABLE_BITS) - 1u);
  *k = n >> GMATH_EXP_TABLE_BITS;
  double th = gmath_exp_tab[2 * j];
  double tl = gmath_exp_tab[2 * j + 1];
  double r2 = r * r;
  double q = r2 * (0.5 + r * (1.0 / 6.0 + r * (1.0 / 24.0 + r * (1.0 / 120.0 + r * (1.0 / 720.0)))));
  gmath_pair s = gmath_two_prod(th, r);
  gmath_pair h = gmath_fast_two_sum(th, s.hi);
  double l = ((h.lo + s.lo) + tl) + (th * (q + (rl + rl * r)) + tl * (r + q));
  return gmath_fast_two_sum(h.hi, l);
}

/* exp x for 2^-54 <= |x| <= 746. */
static inline double gmath_cr_exp_finite(double x) {
  int k;
  gmath_pair v = gmath_cr_exp_fast(x, &k);
  double e = v.hi * GMATH_CR_EXP_ERROR;
  double y;
  if (k <= -1022 && (k < -1022 || v.hi < 1.0 || (v.hi == 1.0 && v.lo < 0.0))) {
    /* A subnormal result.  Added to S = 2^(-1022-k), the value is rounded at
     * the spacing 2^-52 S, which scaled by 2^k is the subnormal spacing: one
     * rounding.  y - S and the scalings are then exact. */
    double S = gmath_double((uint64_t)(1023 - 1022 - k) << 52);
    gmath_pair s = gmath_two_sum(S, v.hi);
    if (!gmath_cr_test(s.hi, s.lo + v.lo, e + S * 0x1p-100, &y)) {
      return gmath_cr_exp_slow(x);
    }
    (void)gmath_underflow(0);
    return ((y - S) * gmath_double((uint64_t)(k + 1000 + 1023) << 52)) * 0x1p-1000;
  }
  if (!gmath_cr_test(v.hi, v.lo, e, &y)) {
    return gmath_cr_exp_slow(x);
  }
  if (k >= 1023) {
    /* 2^k may not be a double; the last multiplication overflows if it must. */
    return (y * gmath_double((uint64_t)(k - 1 + 1023) << 52)) * 2.0;
  }
  return y * gmath_double((uint64_t)(k + 1023) << 52);
}

/* The arguments outside [2^-54, 708). */
static double gmath_cr_exp_edge(double x) {
  uint64_t ab = gmath_bits(x) & GMATH_ABS_MASK;
  if (ab < gmath_bits(GMATH_CR_EXP_TINY)) {
    return 1.0 + x;
  }
  if (ab > GMATH_INF_BITS) {
    return gmath_nan_of(x);
  }
  if (ab == GMATH_INF_BITS) {
    return x > 0 ? x : 0.0;
  }
  if (x > GMATH_CR_EXP_OVER) {
    return gmath_overflow(0);
  }
  if (x < GMATH_CR_EXP_UNDER) {
    return gmath_underflow(0);
  }
  return gmath_cr_exp_finite(x);
}

double gmath_exp(double x) {
  uint64_t ab = gmath_bits(x) & GMATH_ABS_MASK;
  if (ab - gmath_bits(GMATH_CR_EXP_TINY) >= gmath_bits(708.0) - gmath_bits(GMATH_CR_EXP_TINY)) {
    return gmath_cr_exp_edge(x);
  }
  return gmath_cr_exp_finite(x);
}

/* ------------------------------------------------------------------------- */
/* log                                                                        */
/* ------------------------------------------------------------------------- */

GMATH_STATIC_ASSERT(GMATH_LOG_ROW_BITS == 7, "the row index is the top seven bits of the offset pattern");

/* The low 26 stored bits of m are cleared to make its high part: 27 significant
 * bits, which times a 26-bit multiplier is an exact product. */
#define GMATH_CR_LOG_LOW_MASK 0x3ffffffull

/*
 * log x = e ln2 + log m, x = 2^e m with m in [0.707, 1.414), to within
 * 2^-GMATH_CR_MP_ERROR, for x != 1.
 *
 * log m = 2 atanh s with s = (m - 1)/(m + 1), |s| < 0.172: m - 1 and m + 1 are
 * exact, the quotient truncates below 2^-254, and the series to s^101 leaves
 * less than 2^-259.  With e != 0 the sum is at least 0.34 in magnitude, so the
 * truncations of ln2 and of e ln2 stay below 2^-252 of it.  The total is below
 * 2^-249.
 */
static rmp gmath_cr_log_mp(int e, double m) {
  rmp one = rm_uint(1);
  rmp mm = rm_raw(gmath_bits(m), 52, 1023);
  rmp s = rm_div(rm_sub(mm, one), rm_add(mm, one));
  rmp s2 = rm_mul(s, s);
  rmp sum = rm_over(one, 101);
  for (int i = 49; i >= 0; --i) {
    sum = rm_add(rm_over(one, (unsigned)(2 * i + 1)), rm_mul(s2, sum));
  }
  return rm_add(rm_mul(rm_int(e), gmath_cr_ln2), rm_scale(rm_mul(s, sum), 1));
}

static double gmath_cr_log_slow(int e, double m) {
  uint64_t bits;
  (void)gmath_cr_mp_test(gmath_cr_log_mp(e, m), &bits);
  return gmath_double(bits);
}

/* x = 2^e m for a positive finite x given by its bits; *m in [0.707, 1.414).
 * Returns the table row of m. */
static inline const double * gmath_cr_log_split(uint64_t xb, int * e, double * m) {
  int adj = 0;
  if (xb < 0x0010000000000000ull) {
    /* A subnormal, normalized in integers: a compiler may speculate a floating
     * scaling on normal arguments and raise a spurious overflow. */
    unsigned shift = 0;
    while (xb < 0x0010000000000000ull) {
      xb <<= 1;
      ++shift;
    }
    xb = ((uint64_t)(53u - shift) << 52) | (xb & 0x000fffffffffffffull);
    adj = -52;
  }
  uint64_t tmp = xb - GMATH_LOG_OFF;
  int64_t ei = (int64_t)tmp >> 52;
  *e = (int)ei + adj;
  *m = gmath_double(xb - ((uint64_t)ei << 52));
  return gmath_log_rows[(tmp >> (52 - GMATH_LOG_ROW_BITS)) & ((1u << GMATH_LOG_ROW_BITS) - 1u)];
}

/*
 * The fast path: log x = v.hi + v.lo to within *err, for a positive finite x
 * split as above.
 *
 * With the row's c and t = -log c (t_hi + t_lo), z = c m - 1 = zh + zl exactly
 * (the two partial products are exact, the subtraction is Sterbenz's, and the
 * sum is Knuth's TwoSum), |zh| < 2^-7, and log x = e ln2 + t + log1p z.
 *
 *   A = e ln2_hi + t_hi  is exact, and |A| > |zh| unless A = 0
 *   c3 = zh^3 (1/3 - zh/4 + ... - zh^7/10), the Taylor series: the remainder is
 *        below 2^-57 |c3| and the roundings below 5u |c3|
 *   zl   enters as zl (1 - zh (1 - zh)), and zh^2 as an exact pair
 *   lo   the sum of the small terms: its roundings and those of ln2 and t_lo
 *        are below 5u |c3| + 2^-78 |log x|
 *
 * So the error is below 2^-49 |c3| + 2^-76 |log x|.
 */
static inline gmath_pair gmath_cr_log_fast(int e, double m, const double * row, double * err) {
  double mh = gmath_double(gmath_bits(m) & ~GMATH_CR_LOG_LOW_MASK);
  double ml = m - mh;
  double c = row[0];
  gmath_pair z = gmath_two_sum(mh * c - 1.0, ml * c);
  double zh = z.hi;
  double zl = z.lo;
  gmath_pair sq = gmath_two_sqr(zh);
  double p = 1.0 / 7.0 + zh * (-1.0 / 8.0 + zh * (1.0 / 9.0 + zh * (-1.0 / 10.0)));
  p = 1.0 / 3.0 + zh * (-1.0 / 4.0 + zh * (1.0 / 5.0 + zh * (-1.0 / 6.0 + zh * p)));
  double c3 = (zh * sq.hi) * p;
  double ed = gmath_small_int(e);
  gmath_pair s1 = gmath_fast_two_sum(ed * GMATH_LN2_HI + row[1], zh);
  gmath_pair s2 = gmath_two_sum(s1.hi, -0.5 * sq.hi);
  double lo = (ed * GMATH_LN2_LO + row[2]) + zl * (1.0 - zh * (1.0 - zh));
  lo = ((lo + (s1.lo + s2.lo)) - 0.5 * sq.lo) + c3;
  gmath_pair v = gmath_fast_two_sum(s2.hi, lo);
  *err = gmath_double(gmath_bits(c3) & GMATH_ABS_MASK) * 0x1p-49 +
         gmath_double(gmath_bits(v.hi) & GMATH_ABS_MASK) * 0x1p-76;
  return v;
}

double gmath_log(double x) {
  uint64_t xb = gmath_bits(x);
  if (xb - 1 >= GMATH_INF_BITS - 1) {
    /* not a positive finite number */
    if ((xb & GMATH_ABS_MASK) > GMATH_INF_BITS) {
      return gmath_nan_of(x);
    }
    if ((xb & GMATH_ABS_MASK) == 0) {
      return gmath_div_by_zero(GMATH_SIGN_BIT);
    }
    if (xb & GMATH_SIGN_BIT) {
      return gmath_invalid();
    }
    return x; /* +infinity */
  }
  int e;
  double m;
  const double * row = gmath_cr_log_split(xb, &e, &m);
  double err;
  gmath_pair v = gmath_cr_log_fast(e, m, row, &err);
  double y;
  if (!gmath_cr_test(v.hi, v.lo, err, &y)) {
    return gmath_cr_log_slow(e, m);
  }
  return y;
}
