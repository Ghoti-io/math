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
 * gmath_exp, gmath_expm1, gmath_log, gmath_log1p, gmath_log2, gmath_log10,
 * gmath_pow, and the hyperbolic functions gmath_sinh, gmath_cosh, gmath_tanh,
 * gmath_asinh, gmath_acosh and gmath_atanh, correctly rounded: the double nearest
 * to the exact value, ties to even, for every argument, with the same bits on
 * every target.  (For expm1, log10 and pow, and for parts of the ranges of cosh,
 * tanh, acosh and atanh, one step of that is not proven; see below and the
 * section on the hyperbolic functions.)
 *
 * Each has two paths (cr_driver.h).  The fast one is in double arithmetic with
 * a proven error bound; it shares the tables of explog_tables.h with the
 * kernels of explog.c (Tang, 1989 and 1990) and evaluates Taylor polynomials,
 * whose truncation error is the Lagrange remainder.  The slow one, for the few
 * arguments the fast test cannot decide (about one in 4096 for exp, fewer for
 * the logarithms), is in the 256-bit format of remaining_mp.h.
 *
 * The polynomials of the fast paths are summed in pairs (Estrin's scheme) and not
 * from the last term up (Horner's), so that a processor can work on the pairs at
 * once; a call is longer than a processor looks ahead, and its time is that of its
 * longest chain of operations.  The first coefficient is added last and dominates, by
 * a factor of 100 or more, so the inner sums' roundings are a small part of one u.
 *
 * Why the result is right.  The value is never a double or a midpoint of two,
 * outside the cases decided before any rounding test, so a precise enough
 * approximation decides it:
 *
 *   - exp x and expm1 x for x != 0, log x for x != 1 and log1p x for x != 0 are
 *     transcendental (Lindemann)
 *   - log2 x = p/q means x^q = 2^p.  A double is an odd integer times a power of
 *     two, and the odd part must be 1: x is a power of two
 *   - log10 x = p/q in lowest terms means x^q = 2^p 5^p.  For p < 0 the right
 *     side has a factor 5 in its denominator, and x^q has not.  For p >= 0 the
 *     odd part of x is 5^(p/q) and its power of two 2^(p/q), so q = 1 and
 *     x = 10^p; 5^p fits in 53 bits up to p = 22
 *   - x^y can be a double or a midpoint.  gmath_cr_pow_exact finds every such
 *     case, and says why there are no others
 *
 * How precise is enough, as a relative accuracy (the slow path has 2^-240):
 *
 *   exp    2^-158 (2^-113 for |x| >= 2^-30), log 2^-118, log2 2^-109: the
 *          exhaustive search of Lefevre and Muller, "Worst cases for correct
 *          rounding of the elementary functions in double precision" (2001)
 *   log1p  2^-156 for |x| > 2^-51: Brisebarre, Hanrot, Muller and Zimmermann,
 *          "Correctly-rounded evaluation of a function: why, how, and at what
 *          cost?" (2025), table 4.  Below, 2^-109, by
 *          tools/oracle/check_tiny_breakpoints.py
 *   expm1  2^-109 for |x| <= 2^-51, by the same script
 *
 * For expm1 elsewhere, and for log10, that article says that the worst cases are
 * known and gives no figure, and no published figure was found.  For pow no
 * search over its 2^122 argument pairs exists.  So it is not proven here that the
 * slow path's precision is enough for these three; gmath_cr_slow_result says what
 * follows.  The hyperbolic functions say the same in their own section.
 *
 * Error bounds are relative to the value, u = 2^-53, and assume round to
 * nearest, no contraction and no extended precision (both gated in the build).
 */

#include <ghoti.io/math/macros.h>

#include <ghoti.io/math/elementary.h>

#include "cr_constants.h"
#include "cr_driver.h"
#include "cr_sqrt.h"
#include "elem_common.h"
#include "explog_tables.h"
#include "fused_choice.h"
#include "logbase_constants.h"

GMATH_FUSED_CHOOSER

/*
 * What gmath_cr_slow_result returns when the slow test decides nothing.  The searches
 * named above exclude that for exp, log, log1p and log2.  For expm1, log10 and pow
 * nothing published that we know of does, and a call has no way to report it: the
 * rounding of the approximation is returned all the same.  It is then one of the two
 * doubles around v, with v within 2^-error of their midpoint, so the error is at most
 * 0.5 + 2^(54 - error) ulp: 0.5 + 2^-186, and 0.5 + 2^-184 for pow.  If the bits of the
 * values behave as random ones, the chance that any argument at all is such a one is
 * about 2^-120 for expm1 and for log10, and about 2^-62 for pow, which has 2^122 pairs
 * of arguments with a result to decide.
 *
 * gmath_cr_tiny is the result for expm1 x and log1p x next to 0, |x| < 2^-54.  Both are
 * x + d with |d| < x^2 (1/2 + |x|) < 2^-54.9 |x|, and the nearest midpoint is at
 * least 2^-54 |x| away (that close only below a power of two).
 */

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
 * exp x for 2^-55 <= |x| <= 746, to within 2^-GMATH_CR_MP_ERROR.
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
static rmp gmath_cr_exp_mp(rmp x) {
  double t = gmath_double(rm_pack(x, 52, 1023)) * 0x1.71547652b82fep+0 + GMATH_CR_MAGIC;
  int k = (int32_t)(uint32_t)(gmath_bits(t) & 0xffffffffu);
  rmp s = rm_scale(rm_sub(x, rm_mul(rm_int(k), gmath_cr_ln2)), -3);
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

/* gmath_cr_slow_result for a value that can leave the range of the doubles. */
static double gmath_cr_exp_slow_result(rmp u, int error) {
  double y = gmath_cr_slow_result(u, error);
  if (gmath_bits(y) == GMATH_INF_BITS) {
    return gmath_overflow(0);
  }
  if (gmath_bits(y) < 0x0010000000000000ull) {
    (void)gmath_underflow(0);
  }
  return y;
}

/*
 * The fast path, for 2^-55 <= |x| <= 746 and |xl| <= 2^-52 |x|: exp (x + xl) =
 * 2^k (v.hi + v.lo), v.hi in (0.997, 1.995), to within GMATH_CR_EXP_ERROR.  A
 * caller with no low part passes -0.0, which a compiler can leave out.
 *
 * n is the integer nearest x 128/ln2 (|n| < 2^17.1), r + rl the reduced argument
 * x + xl - n ln2/128, |r| < 2^-8.5, j = n mod 128, k = (n - j)/128, and T = th + tl
 * the table's 2^(j/128), within 2^-106 T.
 *
 *   exp (x + xl) = 2^k T exp(r + rl + d)
 *
 *   d     x - n L1 is exact and r + rl is the exact sum of it and of
 *         fl(xl - fl(n L2)), so d is the two roundings there, 2^-73 each, and the
 *         error of L1 + L2 as ln2/128, below 2^-73.9: below 2^-71.6
 *   q     exp r - 1 - r, by the Taylor series to degree 6: the remainder is
 *         below 2^-71.8, the roundings (4u q, q < 2^-18) below 2^-69
 *   rl    enters as rl (1 + r), short of rl (exp r) by less than 2^-78
 *   sum   th r and th + th r are exact (Dekker, FastTwoSum); the low parts add
 *         up to less than 2^-17, so each of their roundings is below 2^-70
 *
 * The total is below 2^-67, and the bound used is twice that.
 */
static inline gmath_pair gmath_cr_exp_fast(double x, double xl, int * k) {
  double t = x * GMATH_EXP_INV_LN2_N + GMATH_CR_MAGIC;
  int32_t n = (int32_t)(uint32_t)(gmath_bits(t) & 0xffffffffu);
  double nd = t - GMATH_CR_MAGIC;
  gmath_pair red = gmath_two_sum(x - nd * GMATH_EXP_L1, xl - nd * GMATH_EXP_L2);
  double r = red.hi;
  double rl = red.lo;
  unsigned j = (unsigned)n & ((1u << GMATH_EXP_TABLE_BITS) - 1u);
  *k = n >> GMATH_EXP_TABLE_BITS;
  double th = gmath_exp_tab[2 * j];
  double tl = gmath_exp_tab[2 * j + 1];
  double r2 = r * r;
  double q = 0.5 * r2 + (r2 * r) * ((1.0 / 6.0 + r * (1.0 / 24.0)) + r2 * (1.0 / 120.0 + r * (1.0 / 720.0)));
  gmath_pair s = gmath_two_prod(th, r);
  gmath_pair h = gmath_fast_two_sum(th, s.hi);
  double l = ((h.lo + s.lo) + tl) + (th * (q + (rl + rl * r)) + tl * (r + q));
  return gmath_fast_two_sum(h.hi, l);
}

/* y 2^k for y in (0.99, 2) and k >= -1022. */
static inline double gmath_cr_exp_scale(double y, int k) {
  if (k >= 1023) {
    /* 2^k may not be a double; the last multiplication overflows if it must. */
    return (y * gmath_double((uint64_t)(k - 1 + 1023) << 52)) * 2.0;
  }
  return y * gmath_double((uint64_t)(k + 1023) << 52);
}

/* The double nearest to a value within 2^k e of 2^k (v.hi + v.lo), for v from
 * gmath_cr_exp_fast.  Returns 0 if e does not decide it.  A subnormal result
 * raises underflow: the value must not be exact there. */
static inline int gmath_cr_exp_round(gmath_pair v, double e, int k, double * out) {
  double y;
  if (k <= -1022 && (k < -1022 || v.hi < 1.0 || (v.hi == 1.0 && v.lo < 0.0))) {
    /* A subnormal result.  Added to S = 2^(-1022-k), the value is rounded at
     * the spacing 2^-52 S, which scaled by 2^k is the subnormal spacing: one
     * rounding.  y - S and the scalings are then exact. */
    double S = gmath_double((uint64_t)(1023 - 1022 - k) << 52);
    gmath_pair s = gmath_two_sum(S, v.hi);
    if (!gmath_cr_test(s.hi, s.lo + v.lo, e + S * 0x1p-100, &y)) {
      return 0;
    }
    (void)gmath_underflow(0);
    *out = ((y - S) * gmath_double((uint64_t)(k + 1000 + 1023) << 52)) * 0x1p-1000;
    return 1;
  }
  if (!gmath_cr_test(v.hi, v.lo, e, &y)) {
    return 0;
  }
  *out = gmath_cr_exp_scale(y, k);
  return 1;
}

/* exp x for 2^-54 <= |x| <= 746. */
static inline double gmath_cr_exp_finite(double x) {
  int k;
  gmath_pair v = gmath_cr_exp_fast(x, -0.0, &k);
  double y;
  if (!gmath_cr_exp_round(v, v.hi * GMATH_CR_EXP_ERROR, k, &y)) {
    return gmath_cr_exp_slow_result(gmath_cr_exp_mp(rm_raw(gmath_bits(x), 52, 1023)), GMATH_CR_MP_ERROR);
  }
  return y;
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
  GMATH_FUSED_CALL(gmath_fused_exp(x))
  uint64_t ab = gmath_bits(x) & GMATH_ABS_MASK;
  if (ab - gmath_bits(GMATH_CR_EXP_TINY) >= gmath_bits(708.0) - gmath_bits(GMATH_CR_EXP_TINY)) {
    return gmath_cr_exp_edge(x);
  }
  return gmath_cr_exp_finite(x);
}

/* ------------------------------------------------------------------------- */
/* expm1                                                                      */
/* ------------------------------------------------------------------------- */

/* Below this magnitude expm1 x and log1p x round to x (gmath_cr_tiny). */
#define GMATH_CR_TINY 0x1p-54

/* Below this magnitude expm1 x is its Taylor series, above it exp x - 1. */
#define GMATH_CR_EXPM1_SERIES 0x1p-5

/* The least double whose expm1 rounds to infinity. */
#define GMATH_CR_EXPM1_OVER 0x1.62e42fefa39fp9

/* From this magnitude on, a negative x has exp x < 2^-57 and rounds to -1. */
#define GMATH_CR_EXPM1_LARGE 40.0

/*
 * expm1 x for 2^-54 <= |x| <= 710, to within 2^-GMATH_CR_MP_ERROR.
 *
 *   |x| < 1/2   x (1 + x/2 (1 + x/3 (1 + ...))), 50 terms: the remainder is
 *               below 2^-50/51! < 2^-269 of the value.  Nothing cancels, and a
 *               step passes on at most 1/4 of the error before it: below 2^-252
 *   otherwise   exp x - 1: the error of exp x, below 2^-243, grows by
 *               exp x / |exp x - 1| <= 2.55: below 2^-241
 */
static rmp gmath_cr_expm1_mp(double x) {
  rmp one = rm_uint(1);
  rmp xx = rm_raw(gmath_bits(x), 52, 1023);
  if (x >= 0.5 || x <= -0.5) {
    return rm_sub(gmath_cr_exp_mp(xx), one);
  }
  rmp sum = one;
  for (unsigned i = 50; i > 1; --i) {
    sum = rm_add(one, rm_over(rm_mul(xx, sum), i));
  }
  return rm_mul(xx, sum);
}

/*
 * The fast path for 2^-54 <= |x| < 2^-5: expm1 x = v.hi + v.lo to within *err.
 *
 *   expm1 x = x + x^2/2 + c3,  c3 = x^3 (1/6 + x/24 + ... + x^7/10!)
 *
 *   c3    the remainder is below 2^-62 |c3|; the coefficient 1/6, the last sum,
 *         x^2 and two products round, each within u, and the inner steps add
 *         less than 0.1u: below 5.1u |c3|
 *   sum   x^2 is an exact pair and x + x^2/2 an exact sum, so what is left is
 *         the roundings of the two sums of low parts: u |c3| + 2^-104 |x|
 *
 * So the error is below 6.2u |c3| + 2^-103 |v|.  The bound used is
 * 16u |c3| + 2^-99 |v|, which covers the 2^-100 |v| of gmath_cr_test too.
 */
static inline gmath_pair gmath_cr_expm1_series(double x, double * err) {
  gmath_pair sq = gmath_two_sqr(x);
  double x2 = sq.hi;
  double p = (1.0 / 5040.0 + x * (1.0 / 40320.0)) + x2 * (1.0 / 362880.0 + x * (1.0 / 3628800.0));
  p = 1.0 / 6.0 + ((x * (1.0 / 24.0) + x2 * (1.0 / 120.0 + x * (1.0 / 720.0))) + (x2 * x2) * p);
  double c3 = (x * sq.hi) * p;
  gmath_pair s = gmath_fast_two_sum(x, 0.5 * sq.hi);
  gmath_pair v = gmath_fast_two_sum(s.hi, (s.lo + 0.5 * sq.lo) + c3);
  *err = gmath_double(gmath_bits(c3) & GMATH_ABS_MASK) * 0x1p-49 +
         gmath_double(gmath_bits(v.hi) & GMATH_ABS_MASK) * 0x1p-99;
  return v;
}

/*
 * The fast path for 2^-5 <= |x| and -40 < x < 710: expm1 x = 2^k (v.hi + v.lo)
 * to within 2^k *err.
 *
 * With exp x = 2^n (w.hi + w.lo) from gmath_cr_exp_fast, to within
 * 2^-67 exp x:
 *
 *   n >= 100   the 1 is dropped, less than 2^-99 of the value: k = n
 *   otherwise  2^n w - 1 with k = 0.  2^n w.hi - 1 is an exact sum, and the
 *              low parts add up with one rounding, below
 *              2^-106 (|v| + exp x) < 2^-100 |v|, as exp x <= 32.6 |expm1 x|
 *
 * The bound used is 2^-66 exp x + 2^-99 |v|: twice the error of exp x, and the
 * 2^-100 |v| of gmath_cr_test.
 */
static inline gmath_pair gmath_cr_expm1_fast(double x, int * k, double * err) {
  int n;
  gmath_pair w = gmath_cr_exp_fast(x, -0.0, &n);
  if (n >= 100) {
    *k = n;
    *err = w.hi * GMATH_CR_EXP_ERROR + w.hi * 0x1p-99;
    return w;
  }
  double scale = gmath_double((uint64_t)(n + 1023) << 52);
  double ex = w.hi * scale;
  gmath_pair h = gmath_two_sum(ex, -1.0);
  gmath_pair v = gmath_fast_two_sum(h.hi, h.lo + w.lo * scale);
  *k = 0;
  *err = ex * GMATH_CR_EXP_ERROR + gmath_double(gmath_bits(v.hi) & GMATH_ABS_MASK) * 0x1p-99;
  return v;
}

/* expm1 x for 2^-54 <= |x|, -40 < x < 709.79. */
static inline double gmath_cr_expm1_finite(double x) {
  int k = 0;
  double err;
  gmath_pair v = (gmath_bits(x) & GMATH_ABS_MASK) < gmath_bits(GMATH_CR_EXPM1_SERIES)
      ? gmath_cr_expm1_series(x, &err)
      : gmath_cr_expm1_fast(x, &k, &err);
  double y;
  if (!gmath_cr_test(v.hi, v.lo, err, &y)) {
    return gmath_cr_slow_result(gmath_cr_expm1_mp(x), GMATH_CR_MP_ERROR);
  }
  return k == 0 ? y : gmath_cr_exp_scale(y, k);
}

/* The arguments outside [2^-54, 40). */
static double gmath_cr_expm1_edge(double x) {
  uint64_t ab = gmath_bits(x) & GMATH_ABS_MASK;
  if (ab < gmath_bits(GMATH_CR_TINY)) {
    return gmath_cr_tiny(x);
  }
  if (ab > GMATH_INF_BITS) {
    return gmath_nan_of(x);
  }
  if (ab == GMATH_INF_BITS) {
    return x > 0 ? x : -1.0;
  }
  if (x >= GMATH_CR_EXPM1_OVER) {
    return gmath_overflow(0);
  }
  if (x < 0) {
    (void)gmath_cr_tiny(1.0); /* inexact */
    return -1.0;
  }
  return gmath_cr_expm1_finite(x);
}

double gmath_expm1(double x) {
  uint64_t ab = gmath_bits(x) & GMATH_ABS_MASK;
  if (ab - gmath_bits(GMATH_CR_TINY) >= gmath_bits(GMATH_CR_EXPM1_LARGE) - gmath_bits(GMATH_CR_TINY)) {
    return gmath_cr_expm1_edge(x);
  }
  return gmath_cr_expm1_finite(x);
}

/* ------------------------------------------------------------------------- */
/* log                                                                        */
/* ------------------------------------------------------------------------- */

GMATH_STATIC_ASSERT(GMATH_LOG_ROW_BITS == 7, "the row index is the top seven bits of the offset pattern");

/* The low 26 stored bits of m are cleared to make its high part: 27 significant
 * bits, which times a 26-bit multiplier is an exact product. */
#define GMATH_CR_LOG_LOW_MASK 0x3ffffffull

/*
 * 2 atanh s = 2 (s + s^3/3 + ... + s^101/101) for |s| < 0.172: the terms left out
 * are below 2^-259 of the value, and the truncations of Horner's steps, each passing
 * on less than 0.03 of the error before it, below 2^-253.
 */
static rmp gmath_cr_atanh2_mp(rmp s) {
  rmp one = rm_uint(1);
  rmp s2 = rm_mul(s, s);
  rmp sum = rm_over(one, 101);
  for (int i = 49; i >= 0; --i) {
    sum = rm_add(rm_over(one, (unsigned)(2 * i + 1)), rm_mul(s2, sum));
  }
  return rm_scale(rm_mul(s, sum), 1);
}

/*
 * log y for a positive y != 1, to within 2^-GMATH_CR_MP_ERROR (2^-249 in fact).
 *
 * y = 2^e m with m in [0.707, 1.4143), and log m = 2 atanh s with
 * s = (m - 1)/(m + 1), |s| < 0.172: m - 1 is exact, m + 1 and the quotient
 * truncate below 2^-254 each, and the series to s^101 leaves less than 2^-259.
 * With e != 0 the sum is at least 0.34 in magnitude, so the truncations of ln2
 * and of e ln2 stay below 2^-252 of it.
 */
static rmp gmath_cr_log_mp(rmp y) {
  int e = y.e + (y.w[7] > 0xb504f333u); /* the leading 32 bits of sqrt 2 */
  rmp m = rm_scale(y, -e);
  rmp one = rm_uint(1);
  rmp s = rm_div(rm_sub(m, one), rm_add(m, one));
  return rm_add(rm_mul(rm_int(e), gmath_cr_ln2), gmath_cr_atanh2_mp(s));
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
 * e ln2 + t + log1p (zh + zl) = v.hi + v.lo to within *err, for a row's
 * t = t_hi + t_lo, |zh| < 2^-7 and |zl| <= ulp(zh)/2.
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
static inline gmath_pair gmath_cr_log_sum(int e, const double * row, gmath_pair z, double * err) {
  double zh = z.hi;
  double zl = z.lo;
  gmath_pair sq = gmath_two_sqr(zh);
  double z2 = sq.hi;
  double p = (1.0 / 7.0 + zh * (-1.0 / 8.0)) + z2 * (1.0 / 9.0 + zh * (-1.0 / 10.0));
  p = 1.0 / 3.0 + ((zh * (-1.0 / 4.0) + z2 * (1.0 / 5.0 + zh * (-1.0 / 6.0))) + (z2 * z2) * p);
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

/* z = c m - 1 = zh + zl exactly, for the m and the multiplier c of a row: the two
 * partial products are exact, the subtraction is Sterbenz's, and the sum is Knuth's
 * TwoSum. */
static inline gmath_pair gmath_cr_log_reduce(double m, double c) {
  double mh = gmath_double(gmath_bits(m) & ~GMATH_CR_LOG_LOW_MASK);
  double ml = m - mh;
  return gmath_two_sum(mh * c - 1.0, ml * c);
}

/*
 * The fast path: log x = v.hi + v.lo to within *err, for a positive finite x
 * split as above.  With the row's c and t = -log c, log x = e ln2 + t + log1p z.
 */
static inline gmath_pair gmath_cr_log_fast(int e, double m, const double * row, double * err) {
  return gmath_cr_log_sum(e, row, gmath_cr_log_reduce(m, row[0]), err);
}

/* log x, log2 x and log10 x for an x that is not a positive finite number. */
static double gmath_cr_log_special(double x) {
  uint64_t xb = gmath_bits(x);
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

double gmath_log(double x) {
  GMATH_FUSED_CALL(gmath_fused_log(x))
  uint64_t xb = gmath_bits(x);
  if (xb - 1 >= GMATH_INF_BITS - 1) {
    return gmath_cr_log_special(x);
  }
  int e;
  double m;
  const double * row = gmath_cr_log_split(xb, &e, &m);
  double err;
  gmath_pair v = gmath_cr_log_fast(e, m, row, &err);
  double y;
  if (!gmath_cr_test(v.hi, v.lo, err, &y)) {
    return gmath_cr_slow_result(gmath_cr_log_mp(rm_raw(xb, 52, 1023)), GMATH_CR_MP_ERROR);
  }
  return y;
}

/* ------------------------------------------------------------------------- */
/* log1p                                                                      */
/* ------------------------------------------------------------------------- */

/* The table's row for m = 1, whose c is 1 and t is 0. */
#define GMATH_CR_LOG_ROW_ONE ((0x3ff0000000000000ull - GMATH_LOG_OFF) >> (52 - GMATH_LOG_ROW_BITS))

/*
 * log1p x for a finite x > -1 with |x| >= 2^-54, to within 2^-GMATH_CR_MP_ERROR.
 *
 * Up to 2^200 the sum 1 + x is exact (its bits span from 2^200 down to 2^-106),
 * so gmath_cr_log_mp's m - 1 is x itself for a small x and nothing cancels.
 * Beyond, 1 + x truncates below 2^-255, which is less in the logarithm.
 */
static rmp gmath_cr_log1p_mp(double x) {
  return gmath_cr_log_mp(rm_add(rm_uint(1), rm_raw(gmath_bits(x), 52, 1023)));
}

/* log s.hi + s.lo/s.hi: the logarithm of a pair whose low part is at most 2u of its
 * high part, to within the bound of gmath_cr_log_fast and what the callers add. */
static inline gmath_pair gmath_cr_log_of_pair(gmath_pair s, double * err) {
  int e;
  double m;
  const double * row = gmath_cr_log_split(gmath_bits(s.hi), &e, &m);
  gmath_pair v = gmath_cr_log_fast(e, m, row, err);
  return gmath_fast_two_sum(v.hi, v.lo + s.lo / s.hi);
}

/*
 * The fast path: log1p x = v.hi + v.lo to within *err, for the same x.
 *
 *   |x| < 2^-7   gmath_cr_log_sum with z = x, exactly, e = 0 and t = 0
 *   otherwise    1 + x = s + d exactly (TwoSum), |d| <= 2^-53 s, and
 *                log1p x = log s + log1p(d/s): d/s is short of the last term by
 *                less than 2^-107, and it and the sum that takes it in round
 *                below 2^-105.  |log s| > 2^-7.1, so this adds less than
 *                2^-97 |v| to the error of log s, whose bound has 2^-77 |v| to
 *                spare
 *   x >= 2^100   s = x: the 1 is dropped, less than 2^-106 of the value.  1 + x
 *                could overflow in a directed rounding mode
 */
static inline gmath_pair gmath_cr_log1p_fast(double x, double * err) {
  if ((gmath_bits(x) & GMATH_ABS_MASK) < gmath_bits(0x1p-7)) {
    gmath_pair z = {x, 0.0};
    return gmath_cr_log_sum(0, gmath_log_rows[GMATH_CR_LOG_ROW_ONE], z, err);
  }
  gmath_pair s = {x, 0.0};
  if (x < 0x1p100) {
    s = gmath_two_sum(1.0, x);
  }
  return gmath_cr_log_of_pair(s, err);
}

/* The arguments that are not finite, not above -1, or below 2^-54. */
static double gmath_cr_log1p_edge(double x) {
  uint64_t xb = gmath_bits(x);
  uint64_t ab = xb & GMATH_ABS_MASK;
  if (ab < gmath_bits(GMATH_CR_TINY)) {
    return gmath_cr_tiny(x);
  }
  if (ab > GMATH_INF_BITS) {
    return gmath_nan_of(x);
  }
  if (x == -1.0) {
    return gmath_div_by_zero(GMATH_SIGN_BIT);
  }
  if (xb & GMATH_SIGN_BIT) {
    return gmath_invalid();
  }
  return x; /* +infinity */
}

double gmath_log1p(double x) {
  uint64_t xb = gmath_bits(x);
  uint64_t ab = xb & GMATH_ABS_MASK;
  if (ab - gmath_bits(GMATH_CR_TINY) >= GMATH_INF_BITS - gmath_bits(GMATH_CR_TINY) || xb >= gmath_bits(-1.0)) {
    return gmath_cr_log1p_edge(x);
  }
  double err;
  gmath_pair v = gmath_cr_log1p_fast(x, &err);
  double y;
  if (!gmath_cr_test(v.hi, v.lo, err, &y)) {
    return gmath_cr_slow_result(gmath_cr_log1p_mp(x), GMATH_CR_MP_ERROR);
  }
  return y;
}

/* ------------------------------------------------------------------------- */
/* log2 and log10                                                             */
/* ------------------------------------------------------------------------- */

/*
 * v = log x to within *err becomes log x / log b, for 1/log b = ih + il.
 *
 * The constant is within 2^-105, v.hi ih is an exact pair, v.lo il is dropped
 * (2^-108 of the value), and the three products and sums of low parts, each
 * below 2^-52 of the value, round below 2^-104 in all: less than 2^-102 of the
 * value besides the scaled error of v, whose bound has 2^-77 to spare.
 */
static inline gmath_pair gmath_cr_log_rebase(gmath_pair v, double ih, double il, double * err) {
  gmath_pair p = gmath_two_prod(v.hi, ih);
  *err *= ih;
  return gmath_fast_two_sum(p.hi, p.lo + (v.hi * il + v.lo * ih));
}

/* log x times 1/log b in multiprecision: the constant and the product truncate
 * below 2^-254 in all, so the error stays below 2^-248. */
static rmp gmath_cr_log_rebase_mp(double x, rmp inverse) {
  return rm_mul(gmath_cr_log_mp(rm_raw(gmath_bits(x), 52, 1023)), inverse);
}

double gmath_log2(double x) {
  uint64_t xb = gmath_bits(x);
  if (xb - 1 >= GMATH_INF_BITS - 1) {
    return gmath_cr_log_special(x);
  }
  int e;
  double m;
  const double * row = gmath_cr_log_split(xb, &e, &m);
  if (m == 1.0) {
    return gmath_small_int(e); /* x = 2^e, the only rational values */
  }
  double err;
  gmath_pair v = gmath_cr_log_fast(e, m, row, &err);
  v = gmath_cr_log_rebase(v, GMATH_LOG2_INV_HI, GMATH_LOG2_INV_LO, &err);
  double y;
  if (!gmath_cr_test(v.hi, v.lo, err, &y)) {
    return gmath_cr_slow_result(gmath_cr_log_rebase_mp(x, gmath_cr_inv_ln2), GMATH_CR_MP_ERROR);
  }
  return y;
}

/* The powers of ten that are doubles. */
static const double gmath_cr_ten_powers[23] = {1e0, 1e1, 1e2, 1e3, 1e4, 1e5, 1e6, 1e7, 1e8, 1e9, 1e10, 1e11, 1e12,
  1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22};

/* The k with x = 10^k, or -1.  10^k lies in [2^E, 2^(E+1)) only for the k that is
 * E log10 2 rounded up, and 1233/4096 is close enough to log10 2 for E <= 73. */
static inline int gmath_cr_ten_exponent(double x) {
  uint64_t exponent = (gmath_bits(x) >> 52) - 1023;
  if (exponent > 73) {
    return -1;
  }
  int k = (int)((exponent * 1233 + 4095) >> 12);
  return x == gmath_cr_ten_powers[k] ? k : -1;
}

double gmath_log10(double x) {
  uint64_t xb = gmath_bits(x);
  if (xb - 1 >= GMATH_INF_BITS - 1) {
    return gmath_cr_log_special(x);
  }
  int k = gmath_cr_ten_exponent(x);
  if (k >= 0) {
    return gmath_small_int(k); /* the only rational values */
  }
  int e;
  double m;
  const double * row = gmath_cr_log_split(xb, &e, &m);
  double err;
  gmath_pair v = gmath_cr_log_fast(e, m, row, &err);
  v = gmath_cr_log_rebase(v, GMATH_LOG10_INV_HI, GMATH_LOG10_INV_LO, &err);
  double y;
  if (!gmath_cr_test(v.hi, v.lo, err, &y)) {
    return gmath_cr_slow_result(gmath_cr_log_rebase_mp(x, gmath_cr_inv_ln10), GMATH_CR_MP_ERROR);
  }
  return y;
}

/* ------------------------------------------------------------------------- */
/* pow                                                                        */
/* ------------------------------------------------------------------------- */

/* The relative error bound, 2^-GMATH_CR_POW_MP_ERROR, of gmath_cr_pow_mp. */
#define GMATH_CR_POW_MP_ERROR 238

/* The fast path's error bound on y log x, relative to it. */
#define GMATH_CR_POW_LOG_ERROR 0x1p-78

/* Below this magnitude of y log x the result rounds to 1. */
#define GMATH_CR_POW_TINY 0x1p-55

/* A y below this magnitude has |y log x| < 2^-55: |log x| <= 745.2 < 2^9.6. */
#define GMATH_CR_POW_Y_SMALL 0x1p-65

/* From this magnitude on, y overflows or underflows: |log x| >= 2^-53. */
#define GMATH_CR_POW_Y_LARGE 0x1p64

/* 1/3 - fl(1/3) = 2^-54/3. */
#define GMATH_CR_THIRD_LO 0x1.5555555555555p-56

/* The square root of an odd number below 2^53 if that is an integer, else 0. */
static uint64_t gmath_cr_exact_sqrt(uint64_t m) {
  uint64_t r = 0;
  for (uint64_t b = 1ull << 26; b != 0; b >>= 1) {
    if ((r | b) * (r | b) <= m) {
      r |= b;
    }
  }
  return r * r == m ? r : 0;
}

/*
 * The exact results and midpoints of pow.  For a positive finite x != 1 and a
 * nonzero y with |y log x| <= 750, returns 1 and stores x^y if that is a number
 * m 2^e with m an odd integer below 2^54, and returns 0 otherwise.
 *
 * Every double, every midpoint of two doubles (54 bits), every midpoint of two
 * subnormals (fewer bits, a multiple of 2^-1075) and the overflow threshold
 * 2^970 (2^54 - 1) is such a number, so a 0 means that x^y is none of them.
 *
 * Which x^y are such numbers.  Write x = 2^E m and |y| = 2^F n with m and n odd,
 * and let q = 2^-F if F < 0, else q = 1, and N = |y| q, an integer.  N is odd if
 * q > 1.  Let x^y be rational; then so is R = x^|y|, and R^q = x^N.  For each
 * prime p the exponents of p in the two sides are equal: q v_p(R) = N v_p(x).
 * q is a power of two, and N is odd unless q = 1, so q divides v_p(x) for every
 * p: q divides E and m = s^q for an odd integer s.  Conversely, if both hold,
 * R = 2^(N E/q) s^N.  Then:
 *
 *   s = 1   x^y = 2^(+-N E/q), always such a number
 *   s >= 3  for y < 0 the denominator of x^y has the odd factor s^N: not such a
 *           number.  For y > 0 the odd part is s^N, which must be below 2^54
 *
 * So q <= 32 (3^32 < 2^53 < 3^64) and N <= 34 (3^34 < 2^54 < 3^35) if s >= 3.
 *
 * The loop below halves E and takes a square root of m once for each factor 2 of
 * q.  It ends: an E != 0 becomes odd, and an m >= 3 stops being a square.
 */
static int gmath_cr_pow_exact(double x, double y, rmp * value) {
  int E, F;
  uint64_t s = gmath_cr_odd_part(x, &E);
  uint64_t N = gmath_cr_odd_part(y, &F);
  if (y < 0 && s != 1) {
    return 0;
  }
  for (; F < 0; ++F) {
    s = gmath_cr_exact_sqrt(s);
    if ((E & 1) != 0 || s == 0) {
      return 0;
    }
    E /= 2;
  }
  N <<= F; /* below 2^64, as |y| is */
  uint64_t power = 1;
  if (s != 1) {
    for (uint64_t i = 0; i < N; ++i) {
      if (power > 0x003fffffffffffffull / s) {
        return 0;
      }
      power *= s;
    }
  }
  /* |N E| <= 1082 if s = 1, and N <= 34 otherwise */
  *value = rm_scale(rm_uint(power), (y < 0 ? -E : E) * (int)N);
  return 1;
}

/* The double nearest to an x^y found by gmath_cr_pow_exact, ties to even.
 * Overflow is raised if it overflows, and underflow if it is subnormal or zero
 * and inexact. */
static double gmath_cr_pow_exact_result(rmp value) {
  uint64_t bits = rm_pack(value, 52, 1023);
  if (bits == GMATH_INF_BITS) {
    return gmath_overflow(0);
  }
  if (bits < 0x0010000000000000ull && rm_cmp(rm_raw(bits, 52, 1023), value) != 0) {
    (void)gmath_underflow(0);
  }
  return gmath_double(bits);
}

/*
 * x^y for a positive finite x and 2^-55 <= |y log x| <= 750, to within
 * 2^-GMATH_CR_POW_MP_ERROR.
 *
 * log x is within 2^-249 and the product truncates below 2^-255, relatively, so
 * y log x is within 750 (2^-249 + 2^-255) < 2^-239.4 of its value.  That is the
 * relative error it gives the exponential, which adds 2^-243: below 2^-239.
 */
static rmp gmath_cr_pow_mp(double x, double y) {
  return gmath_cr_exp_mp(rm_mul(rm_raw(gmath_bits(y), 52, 1023), gmath_cr_log_mp(rm_raw(gmath_bits(x), 52, 1023))));
}

/*
 * log x = v.hi + v.lo for x split by gmath_cr_log_split, to within
 * 2^-79.2 |log x|.  The caller multiplies the error by |y log x|, up to 746, so
 * this carries more than gmath_cr_log_fast: the terms zh^3/3 and zh^4/4 are pairs
 * as well.
 *
 * With z = zh + zl and A = e ln2_hi + t_hi as there, |zh| < 2^-7:
 *
 *   log x = A + zh - zh^2/2 + zh^2 (zh/3 - zh^2/4) + c5
 *           + zl/(1 + zh) + (e ln2_lo + t_lo)
 *
 *   sums   A + zh, less zh^2/2, plus the high part of the third term: exact
 *          (FastTwoSum, TwoSum twice), and zh^2 is an exact pair
 *   zh/3 - zh^2/4 and its product by zh^2: pairs, within 2^-103 of them
 *   c5     zh^5 (1/5 - zh/6 + ... + zh^6/11): the remainder is below
 *          2^-80.6 |zh|, and the roundings below 7.2u |c5| < 2^-80.4 |zh|
 *   zl     is 0 where c = 1.  Elsewhere the series of 1/(1 + zh) stops at zh^3, and
 *          that leaves less than u |zh|^5 < 2^-92, with |log x| > 2^-8.1
 *   ln2    ln2_lo and t_lo are within 2^-95 |e| and 2^-96
 *   lo     adding c5 to the rest and the rest of the sums to that: two roundings
 *          of about u |c5|, below 2^-82.3 |zh|, and others below 2^-94 (|e| + 1)
 *
 * |zh| is below 1.004 |log x| where it is largest, in the rows with c = 1 and
 * e = 0; there the sum is 2^-80.6 + 2^-80.4 + 2^-82.3 < 2^-79.2.  In the other
 * rows |zh| < 2^-8 and |zh| < 0.6 |log x|, which leaves c5 less than a twentieth
 * of that, and the terms that do not shrink with it are below 2^-83 |log x|.
 */
static inline gmath_pair gmath_cr_log_pair(int e, double m, const double * row) {
  gmath_pair z = gmath_cr_log_reduce(m, row[0]);
  double zh = z.hi;
  gmath_pair sq = gmath_two_sqr(zh);
  /* zh/3 - zh^2/4 */
  gmath_pair t = gmath_two_prod(zh, 1.0 / 3.0);
  gmath_pair g = gmath_fast_two_sum(t.hi, -0.25 * sq.hi);
  g.lo += t.lo + (zh * GMATH_CR_THIRD_LO - 0.25 * sq.lo);
  gmath_pair c3 = gmath_two_prod(sq.hi, g.hi);
  c3.lo += sq.hi * g.lo + sq.lo * g.hi;
  double z2 = sq.hi;
  double z4 = z2 * z2;
  double p = (1.0 / 9.0 + zh * (-1.0 / 10.0)) + z2 * (1.0 / 11.0);
  p = 1.0 / 5.0 + ((zh * (-1.0 / 6.0) + z2 * (1.0 / 7.0 + zh * (-1.0 / 8.0))) + z4 * p);
  double c5 = (z4 * zh) * p;
  double ed = gmath_small_int(e);
  gmath_pair s1 = gmath_fast_two_sum(ed * GMATH_LN2_HI + row[1], zh);
  gmath_pair s2 = gmath_two_sum(s1.hi, -0.5 * sq.hi);
  gmath_pair s3 = gmath_two_sum(s2.hi, c3.hi);
  double lo = (ed * GMATH_LN2_LO + row[2]) + z.lo * (1.0 - zh * (1.0 - zh * (1.0 - zh)));
  lo = (lo + c5) + ((s1.lo + s2.lo) + (s3.lo + (c3.lo - 0.5 * sq.lo)));
  return gmath_fast_two_sum(s3.hi, lo);
}

/* x^y where the fast path does not decide it. */
static double gmath_cr_pow_slow(double x, double y) {
  rmp value;
  if (gmath_cr_pow_exact(x, y, &value)) {
    return gmath_cr_pow_exact_result(value);
  }
  return gmath_cr_exp_slow_result(gmath_cr_pow_mp(x, y), GMATH_CR_POW_MP_ERROR);
}

/* The error bound of the fast path, for v from gmath_cr_exp_fast at w.  The proven
 * error is below 2^-67 of the value from the exponential and 2^-79.1 |w| of it from
 * w (gmath_cr_pow_exponent); the bound is at least twice that, 2^-66 for a small |w|
 * and 2^-65.7 for the largest. */
static inline double gmath_cr_pow_error(gmath_pair v, double w) {
  return v.hi * (GMATH_CR_EXP_ERROR + gmath_double(gmath_bits(w) & GMATH_ABS_MASK) * GMATH_CR_POW_LOG_ERROR);
}

/* x^y from w = y log x, for 2^-55 <= |w| <= 746.  A subnormal result must not be
 * exact. */
static inline double gmath_cr_pow_exp(double x, double y, gmath_pair w) {
  int k;
  gmath_pair v = gmath_cr_exp_fast(w.hi, w.lo, &k);
  double r;
  if (!gmath_cr_exp_round(v, gmath_cr_pow_error(v, w.hi), k, &r)) {
    return gmath_cr_pow_slow(x, y);
  }
  return r;
}

/* x^y from w = y log x outside 2^-55 <= |w| < 708. */
static double gmath_cr_pow_edge(double x, double y, gmath_pair w) {
  if ((gmath_bits(w.hi) & GMATH_ABS_MASK) < gmath_bits(GMATH_CR_POW_TINY)) {
    return 1.0 + w.hi;
  }
  if (w.hi > GMATH_CR_EXP_OVER) {
    return gmath_overflow(0);
  }
  if (w.hi < GMATH_CR_EXP_UNDER) {
    return gmath_underflow(0);
  }
  rmp value;
  if (w.hi < 0 && gmath_cr_pow_exact(x, y, &value)) {
    return gmath_cr_pow_exact_result(value); /* perhaps an exact subnormal */
  }
  return gmath_cr_pow_exp(x, y, w);
}

/*
 * y log x = w.hi + w.lo to within 2^-79.1 |w|, for a positive finite x and
 * 2^-65 <= |y| < 2^64, with |w.lo| < 2^-52 |w.hi|.
 *
 * With v the pair of log x, the product y v.hi is exact, and y v.lo and the sum
 * round below 2^-104 |w|.  The product cannot overflow (|w| < 2^74), and its low
 * part cannot underflow (|w| >= 2^-118, unless x = 1).
 */
static inline gmath_pair gmath_cr_pow_exponent(double x, double y) {
  int e;
  double m;
  const double * row = gmath_cr_log_split(gmath_bits(x), &e, &m);
  gmath_pair v = gmath_cr_log_pair(e, m, row);
  gmath_pair w = gmath_two_prod(y, v.hi);
  w.lo += y * v.lo;
  return w;
}

/* x^y for a positive finite x and 2^-65 <= |y| < 2^64. */
static inline double gmath_cr_pow_positive(double x, double y) {
  gmath_pair w = gmath_cr_pow_exponent(x, y);
  uint64_t aw = gmath_bits(w.hi) & GMATH_ABS_MASK;
  if (aw - gmath_bits(GMATH_CR_POW_TINY) >= gmath_bits(708.0) - gmath_bits(GMATH_CR_POW_TINY)) {
    return gmath_cr_pow_edge(x, y, w);
  }
  return gmath_cr_pow_exp(x, y, w);
}

/* 0 if y (finite, nonzero, given by the bits of |y|) is not an integer, 1 if it is
 * an odd integer, 2 if an even one. */
static int gmath_cr_integer_class(uint64_t ay) {
  int e = (int)(ay >> 52);
  if (e < 1023) {
    return 0;
  }
  if (e >= 1023 + 53) {
    return 2;
  }
  uint64_t m = (ay & 0xfffffffffffffull) | 0x10000000000000ull;
  int sh = 1023 + 52 - e;
  if (m & ((1ull << sh) - 1)) {
    return 0;
  }
  return ((m >> sh) & 1) ? 1 : 2;
}

/* A negative x with an integer y uses |x| and the parity of y.  The special values
 * are the ladder of C99 Annex F.9.4.4. */
double gmath_pow(double x, double y) {
  GMATH_FUSED_CALL(gmath_fused_pow(x, y))
  uint64_t xb = gmath_bits(x);
  uint64_t yb = gmath_bits(y);
  const uint64_t one = 0x3ff0000000000000ull;
  uint64_t ay = yb & GMATH_ABS_MASK;

  /* The common case: a positive normal x and a y of ordinary size (x = 1 is in it:
   * its logarithm is 0 and the result 1). */
  if (xb - 0x0010000000000000ull < GMATH_INF_BITS - 0x0010000000000000ull &&
      ay - gmath_bits(GMATH_CR_POW_Y_SMALL) < gmath_bits(GMATH_CR_POW_Y_LARGE) - gmath_bits(GMATH_CR_POW_Y_SMALL)) {
    return gmath_cr_pow_positive(x, y);
  }
  uint64_t ax = xb & GMATH_ABS_MASK;

  /* The values that do not depend on the other argument being a number. */
  if (ay == 0 || xb == one) {
    return 1.0;
  }
  if (ax > GMATH_INF_BITS || ay > GMATH_INF_BITS) {
    return gmath_nan_of(ax > GMATH_INF_BITS ? x : y);
  }
  uint64_t ysign = yb & GMATH_SIGN_BIT;
  uint64_t xsign = xb & GMATH_SIGN_BIT;
  if (ay == GMATH_INF_BITS) {
    if (ax == one) {
      return 1.0; /* pow(-1, +-inf) */
    }
    int below = ax < one;
    if (!ysign) {
      return below ? 0.0 : gmath_double(GMATH_INF_BITS);
    }
    if (below) {
      return ax == 0 ? gmath_div_by_zero(0) : gmath_double(GMATH_INF_BITS);
    }
    return 0.0;
  }
  int yc = gmath_cr_integer_class(ay);
  /* arithmetic, not a conditional: a compiler told -fno-signed-zeros may merge a choice between
   * the constants -0.0 and +0.0 into +0.0, and the sign of the zero results below is the contract */
  uint64_t rsign = xsign & (0 - (uint64_t)(yc == 1));
  if (ax == GMATH_INF_BITS) {
    if (!ysign) {
      return gmath_double(GMATH_INF_BITS | rsign);
    }
    return gmath_double(rsign);
  }
  if (ax == 0) {
    if (ysign) {
      return gmath_div_by_zero(rsign);
    }
    return gmath_double(rsign);
  }
  if (xsign && yc == 0) {
    return gmath_invalid();
  }
  if (ax == one) {
    return gmath_double(one | rsign); /* pow(-1, finite y) */
  }

  /* x is finite, nonzero and not +-1, y finite and nonzero. */
  if (ay >= gmath_bits(GMATH_CR_POW_Y_LARGE)) {
    return ((ax > one) == (ysign == 0)) ? gmath_overflow(rsign) : gmath_underflow(rsign);
  }
  if (ay < gmath_bits(GMATH_CR_POW_Y_SMALL)) {
    (void)gmath_cr_tiny(1.0); /* inexact */
    return 1.0;
  }
  return gmath_double(gmath_bits(gmath_cr_pow_positive(gmath_double(ax), y)) | rsign);
}

/* ------------------------------------------------------------------------- */
/* sinh, cosh and tanh                                                        */
/* ------------------------------------------------------------------------- */

/*
 * The six hyperbolic functions and their inverses are decided like the others: a
 * fast path in pairs of doubles with a proven bound, then the 256-bit slow path.
 *
 * Exact results.  sinh 0, cosh 0, tanh 0, asinh 0, acosh 1 and atanh 0 are the only
 * ones, and they are decided before any rounding test.  For any other algebraic x,
 * e^x is transcendental (Lindemann), and so are sinh x, cosh x and tanh x, which are
 * algebraic functions of e^x that are not constant; asinh x, acosh x and atanh x are
 * logarithms of algebraic numbers other than 1, transcendental too.  So no value is a
 * double or a midpoint of two, and a precise enough approximation decides it.
 *
 * Small arguments.  For 0 < |x| < 2^-27 the result is x (sinh, tanh, asinh, atanh)
 * or 1 (cosh), by gmath_cr_tiny.  sinh x and atanh x are x + d with
 * 0 < d/x < x^2/3 (1 + x^2) < 2^-54, and asinh x and tanh x are x - d with the same
 * bound.  The nearest midpoint is at least 2^-54 |x| away on either side (that close
 * only below a power of two), so x is the rounding.  cosh x is 1 + x^2/2 (1 + x^2/12 +
 * ...) < 1 + 2^-54.9, below the midpoint 1 + 2^-53.
 *
 * How precise is enough, as a relative accuracy (the slow path has 2^-240).  The
 * tables of Lefevre and Muller (2001) give, where they apply:
 *
 *   sinh   2^-126 for 2^-25 <= |x| <= asinh(2^1024)
 *   cosh   2^-111 for 1/64 <= |x| <= 32
 *   asinh  2^-126 for sinh(2^-25) <= |x| < 2^1024
 *   acosh  2^-117 for cosh(1/64) <= x <= cosh(32), about 1.000122 to 3.948e13
 *
 * tools/oracle/check_tiny_breakpoints.py closes 2^-27 <= |x| < 2^-25 for sinh and
 * asinh, at 2^-108, and 2^-27 <= |x| <= 2^-22 for cosh and 2^-27 <= |x| <= 2^-21 for
 * tanh and atanh, at 2^-109.  Two more ranges follow from the searches of exp and log:
 *
 *   cosh   |x| >= 40: cosh x = (e^|x|/2)(1 + e^-2|x|), and e^-80 < 2^-115.4.  The
 *          search of exp keeps e^x at least 2^-113 from every midpoint for
 *          |x| >= 2^-30, and halving moves the midpoints with the value, so cosh x
 *          is at least 2^-113 - 2^-115.4 > 2^-113.5 from one up to 709.78, where
 *          e^x is finite.  Beyond, cosh x and sinh x differ by e^-x < 2^-2000 of
 *          the value, and the table for sinh applies
 *   acosh  x >= 2^56, x < 2^1023: acosh x = log 2x - d with 0 < d < 1/(4x^2) <=
 *          2^-114, and log 2x >= 39.5, so d < 2^-119.3 of the value.  2x is a
 *          double, whose logarithm the search of log keeps 2^-118 from every
 *          midpoint
 *
 * Not proven: cosh for 2^-22 < |x| < 1/64 and 32 < |x| < 40, tanh for
 * 2^-21 < |x| < 19.1, acosh for 1 < x < 1.000122, 3.948e13 < x < 2^56 and
 * x >= 2^1023, and atanh for 2^-21 < |x| < 1.  If the slow test does not decide such
 * an argument, the rounding of the approximation is returned all the same, within
 * 0.5 + 2^-186 ulp (see gmath_cr_slow_result above).  If the bits of the values
 * behave as random ones, the chance that any argument at all of these ranges is such
 * a one is about 2^-129 for each function: some 2^57 arguments, each with a chance of
 * about 2^-186.
 */

/* Below this magnitude sinh x, tanh x, asinh x and atanh x round to x, and cosh x
 * to 1. */
#define GMATH_CR_HYP_TINY 0x1p-27

/* Below this magnitude sinh, cosh and tanh are their Taylor series; above, sums of
 * exponentials. */
#define GMATH_CR_HYP_SERIES 0.5

/* The least double whose sinh and cosh overflow: sinh x and cosh x are above
 * 2^1024 (1 - 2^-54) from it on, and below that threshold before it. */
#define GMATH_CR_HYP_OVER 0x1.633ce8fb9f87ep9

/* From this magnitude on, tanh x rounds to +-1: 1 - |tanh x| < 2 e^-2|x| <= 2^-54.1,
 * below half the spacing under 1. */
#define GMATH_CR_TANH_ONE 0x1.319999999999ap4

/* The pairs of 1/6, 1/24 and 1/120, within 2^-108 of them. */
#define GMATH_CR_SIXTH_HI 0x1.5555555555555p-3
#define GMATH_CR_SIXTH_LO 0x1.5555555555555p-57
#define GMATH_CR_24TH_HI 0x1.5555555555555p-5
#define GMATH_CR_24TH_LO 0x1.5555555555555p-59
#define GMATH_CR_120TH_HI 0x1.1111111111111p-7
#define GMATH_CR_120TH_LO 0x1.1111111111111p-63

/* (a.hi + a.lo)(bh + bl) for |a.lo| <= 2u |a.hi| and |bl| <= u |bh|, within 12u^2 of
 * the product: the two-term product is exact, and the three roundings of the low
 * products and sums and the product a.lo bl left out are below u^2 (1 + 2 + 3 + 4 +
 * 2) of it. */
static inline gmath_pair gmath_cr_mul_pair(gmath_pair a, double bh, double bl) {
  gmath_pair p = gmath_two_prod(a.hi, bh);
  p.lo += a.hi * bl + a.lo * bh;
  return p;
}

/*
 * a/b as a normalized pair, for |a.lo| <= 2u |a.hi| and |b.lo| <= 2u |b.hi|, within
 * 32u^2 < 2^-101 of the quotient (12u^2 if a.lo = 0 and |b.lo| <= u |b.hi|).
 *
 * a.hi - qh b.hi is exact: the product is an exact pair, and p.hi is within 2u of
 * a.hi (Sterbenz).  The remainder a - qh b, below 6u |a|, is that less p.lo, plus
 * a.lo, less qh b.lo: three sums and a product, which round below 14u^2 |a|.  Over
 * b.hi rather than b it is off by 2u of itself, and the division rounds.
 */
static inline gmath_pair gmath_cr_div_pair(gmath_pair a, gmath_pair b) {
  double qh = a.hi / b.hi;
  gmath_pair p = gmath_two_prod(qh, b.hi);
  double ql = ((((a.hi - p.hi) - p.lo) + a.lo) - qh * b.lo) / b.hi;
  return gmath_fast_two_sum(qh, ql);
}

/*
 * The fast path of sinh x for 2^-27 <= |x| < 1/2: v.hi + v.lo to within *err.
 *
 *   sinh x = x + x^3/6 + x^5/120 + c7,  c7 = x^7 (1/7! + x^2/9! + ... + x^12/19!)
 *
 *   c7    the remainder, below x^21/21! (1.01), is below 2^-67 |c7|.  x^7 from the
 *         high parts takes six roundings, and the polynomial, whose first term
 *         dominates (x^2 < 1/4), two and a little: 9u |c7|
 *   x^3   x sq.hi is an exact pair and x sq.lo rounds: within 3u^2 of x^3, and so
 *         are the terms x^3/6 and x^5/120 within 15u^2 (gmath_cr_mul_pair); they are
 *         below |x|/24
 *   sum   x + x^3/6 and that + x^5/120 are exact (FastTwoSum: each term is below a
 *         twentieth of the one before); the four sums of the low parts round below
 *         4u (|c7| + 4u |v|)
 *
 * So the error is below 13u |c7| + 2^-100 |v|.  The bound used is 2^-47 |c7| +
 * 2^-98 |v|: twice that, and the 2^-100 |v| of gmath_cr_test.
 */
static inline gmath_pair gmath_cr_sinh_series(double x, double * err) {
  gmath_pair sq = gmath_two_sqr(x);
  gmath_pair cube = gmath_two_prod(x, sq.hi);
  cube.lo += x * sq.lo;
  gmath_pair t3 = gmath_cr_mul_pair(cube, GMATH_CR_SIXTH_HI, GMATH_CR_SIXTH_LO);
  gmath_pair t5 = gmath_cr_mul_pair(gmath_cr_mul_pair(cube, sq.hi, sq.lo), GMATH_CR_120TH_HI, GMATH_CR_120TH_LO);
  double z = sq.hi;
  double z2 = z * z;
  double p = (1.0 / 6227020800.0 + z * (1.0 / 1307674368000.0)) + z2 * (1.0 / 355687428096000.0 + z * (1.0 / 121645100408832000.0));
  p = 1.0 / 5040.0 + ((z * (1.0 / 362880.0) + z2 * (1.0 / 39916800.0)) + (z2 * z) * p);
  double c7 = ((cube.hi * z) * z) * p;
  gmath_pair s1 = gmath_fast_two_sum(x, t3.hi);
  gmath_pair s2 = gmath_fast_two_sum(s1.hi, t5.hi);
  double lo = ((s1.lo + s2.lo) + (t3.lo + t5.lo)) + c7;
  gmath_pair v = gmath_fast_two_sum(s2.hi, lo);
  *err = gmath_double(gmath_bits(c7) & GMATH_ABS_MASK) * 0x1p-47 +
         gmath_double(gmath_bits(v.hi) & GMATH_ABS_MASK) * 0x1p-98;
  return v;
}

/*
 * The fast path of cosh x for |x| < 1/2: v.hi + v.lo to within *err, the same way.
 *
 *   cosh x = 1 + x^2/2 + x^4/24 + c6,  c6 = x^6 (1/6! + x^2/8! + ... + x^14/20!)
 *
 * The remainder is below 2^-76 |c6|, and the roundings of c6 below 8u |c6|; x^2/2 is
 * an exact pair and x^4/24 within 15u^2 of itself, below x^2/96; 1 + x^2/2 and the
 * next sum are exact, and the four sums of low parts round below 4u (|c6| + 4u |v|).
 * The error is below 12u |c6| + 2^-100 |v|, and the bound the same as for sinh.
 */
static inline gmath_pair gmath_cr_cosh_series(double x, double * err) {
  gmath_pair sq = gmath_two_sqr(x);
  gmath_pair t4 = gmath_cr_mul_pair(gmath_cr_mul_pair(sq, sq.hi, sq.lo), GMATH_CR_24TH_HI, GMATH_CR_24TH_LO);
  double z = sq.hi;
  double z2 = z * z;
  double p = (1.0 / 87178291200.0 + z * (1.0 / 20922789888000.0)) + z2 * (1.0 / 6402373705728000.0 + z * (1.0 / 2432902008176640000.0));
  p = 1.0 / 720.0 + ((z * (1.0 / 40320.0) + z2 * (1.0 / 3628800.0 + z * (1.0 / 479001600.0))) + (z2 * z2) * p);
  double c6 = ((z * z) * z) * p;
  gmath_pair s1 = gmath_fast_two_sum(1.0, 0.5 * sq.hi);
  gmath_pair s2 = gmath_fast_two_sum(s1.hi, t4.hi);
  double lo = ((s1.lo + s2.lo) + (0.5 * sq.lo + t4.lo)) + c6;
  gmath_pair v = gmath_fast_two_sum(s2.hi, lo);
  *err = c6 * 0x1p-47 + v.hi * 0x1p-98;
  return v;
}

/*
 * The fast path of sinh x (cosh = 0) or cosh x (cosh = 1) for
 * 1/2 <= x < GMATH_CR_HYP_OVER: 2^k (r.hi + r.lo) to within 2^k *err, k = *scale_k.
 *
 * e^x = 2^k v from gmath_cr_exp_fast, within 2^-67 of it, and the result is
 * 2^(k-1) (v -+ t) with t = 2^-2k / v.  1/v is the pair ih + il: 1 - ih v.hi is
 * exact (Sterbenz), and the rest rounds below 8u^2 of 1/v.  Below k = 60, t is
 * scaled exactly; from there on it is left out, below 2^-119 of the value.
 *
 *   exp   the error of v is the relative error of 1/v too, with the other sign:
 *         2^-67 (v + t) in all, below 2^-64.9 of sinh x (v - t >= v tanh(1/2)) and
 *         2^-67 of cosh x
 *   sum   v.hi -+ t.hi is exact; the sums of the low parts, below 4.6u of the
 *         result, round below 8.3u^2 of it, and t's own error adds less: 15u^2 of
 *         it in all, 2^-101
 *
 * The bound used is 2^-66 (v.hi + t.hi) + 2^-96 of the value: more than twice that,
 * and the 2^-100 of gmath_cr_test.  y 2^(k-1) is exact: the value is no subnormal,
 * and below the overflow threshold the rounded one is finite.
 */
static inline gmath_pair gmath_cr_sinh_cosh_fast(double x, int cosh, double * err, int * scale_k) {
  int k;
  gmath_pair v = gmath_cr_exp_fast(x, -0.0, &k);
  gmath_pair t = {0.0, 0.0};
  if (k < 60) {
    double scale = gmath_double((uint64_t)(1023 - 2 * k) << 52);
    double ih = 1.0 / v.hi;
    gmath_pair p = gmath_two_prod(ih, v.hi);
    double il = (((1.0 - p.hi) - p.lo) - ih * v.lo) / v.hi;
    t.hi = ih * scale;
    t.lo = il * scale;
  }
  double e = (v.hi + t.hi) * GMATH_CR_EXP_ERROR;
  if (!cosh) {
    t.hi = -t.hi;
    t.lo = -t.lo;
  }
  gmath_pair r = gmath_two_sum(v.hi, t.hi);
  r = gmath_fast_two_sum(r.hi, (r.lo + v.lo) + t.lo);
  *err = e + r.hi * 0x1p-96;
  *scale_k = k - 1;
  return r;
}

/*
 * sinh x (cosh = 0) and cosh x (cosh = 1) for 2^-27 <= x <= 711, to within
 * 2^-241.7 of the value at the 256-bit argument, which the functions pass as an exact
 * double and the tests' identities as a longer number.
 *
 *   x < 1/2   the Taylor series to x^53/53! (sinh) or x^52/52! (cosh): the next
 *             term is below 2^-290 of the value.  Nothing cancels, and each of
 *             Horner's steps passes on at most 1/2 of the error before it and adds
 *             three truncations: below 2^-252.4
 *   x >= 1/2  (e^x -+ e^-x)/2: e^x within 2^-243, e^-x as its reciprocal within
 *             2^-243 + 2^-255, and the difference makes that at most coth(1/2) <
 *             2.17 times as much of sinh x, below 2^-241.8
 */
static rmp gmath_cr_sinh_cosh_mp(rmp xx, int cosh) {
  rmp one = rm_uint(1);
  if (gmath_double(rm_pack(xx, 52, 1023)) < GMATH_CR_HYP_SERIES) {
    rmp x2 = rm_mul(xx, xx);
    rmp sum = one;
    for (unsigned i = 26; i > 0; --i) {
      sum = rm_add(one, rm_over(rm_mul(x2, sum), cosh ? (2 * i - 1) * (2 * i) : (2 * i) * (2 * i + 1)));
    }
    return cosh ? sum : rm_mul(xx, sum);
  }
  rmp e = gmath_cr_exp_mp(xx);
  rmp r = rm_div(one, e);
  return rm_scale(cosh ? rm_add(e, r) : rm_sub(e, r), -1);
}

/*
 * tanh x for 2^-27 <= x < GMATH_CR_TANH_ONE, to within 2^-241.6.
 *
 *   x < 1/2   sinh x / cosh x: the series, within 2^-252.4 each, and the quotient
 *   x >= 1/2  (e^2x - 1)/(e^2x + 1): an error of 2^-243 in e^2x is at most
 *             e/(e - 1) < 1.59 times as much of the numerator and less of the
 *             denominator, 2^-241.6 with the truncations
 */
static rmp gmath_cr_tanh_mp(rmp x) {
  if (gmath_double(rm_pack(x, 52, 1023)) < GMATH_CR_HYP_SERIES) {
    return rm_div(gmath_cr_sinh_cosh_mp(x, 0), gmath_cr_sinh_cosh_mp(x, 1));
  }
  rmp one = rm_uint(1);
  rmp e = gmath_cr_exp_mp(rm_scale(x, 1));
  return rm_div(rm_sub(e, one), rm_add(e, one));
}

/* The value of sinh (cosh = 0) or cosh (cosh = 1) at x, 2^-27 <= x < GMATH_CR_HYP_OVER. */
static inline double gmath_cr_sinh_cosh_finite(double x, int cosh) {
  double err, y;
  int k = 0;
  gmath_pair v = x < GMATH_CR_HYP_SERIES ? (cosh ? gmath_cr_cosh_series(x, &err) : gmath_cr_sinh_series(x, &err))
                                         : gmath_cr_sinh_cosh_fast(x, cosh, &err, &k);
  if (gmath_cr_test(v.hi, v.lo, err, &y)) {
    return k == 0 ? y : gmath_cr_exp_scale(y, k);
  }
  return gmath_cr_exp_slow_result(gmath_cr_sinh_cosh_mp(rm_raw(gmath_bits(x), 52, 1023), cosh), GMATH_CR_MP_ERROR);
}

/* sinh x outside 2^-27 <= |x| < GMATH_CR_HYP_OVER. */
static double gmath_cr_sinh_edge(double x) {
  uint64_t ab = gmath_bits(x) & GMATH_ABS_MASK;
  if (ab < gmath_bits(GMATH_CR_HYP_TINY)) {
    return gmath_cr_tiny(x);
  }
  if (ab > GMATH_INF_BITS) {
    return gmath_nan_of(x);
  }
  if (ab == GMATH_INF_BITS) {
    return x;
  }
  return gmath_overflow(gmath_bits(x) & GMATH_SIGN_BIT);
}

double gmath_sinh(double x) {
  uint64_t xb = gmath_bits(x);
  uint64_t ab = xb & GMATH_ABS_MASK;
  if (ab - gmath_bits(GMATH_CR_HYP_TINY) >= gmath_bits(GMATH_CR_HYP_OVER) - gmath_bits(GMATH_CR_HYP_TINY)) {
    return gmath_cr_sinh_edge(x);
  }
  return gmath_double(gmath_bits(gmath_cr_sinh_cosh_finite(gmath_double(ab), 0)) | (xb & GMATH_SIGN_BIT));
}

/* cosh x outside 2^-27 <= |x| < GMATH_CR_HYP_OVER. */
static double gmath_cr_cosh_edge(double x) {
  uint64_t ab = gmath_bits(x) & GMATH_ABS_MASK;
  if (ab < gmath_bits(GMATH_CR_HYP_TINY)) {
    if (ab != 0) {
      (void)gmath_cr_tiny(1.0); /* inexact */
    }
    return 1.0;
  }
  if (ab > GMATH_INF_BITS) {
    return gmath_nan_of(x);
  }
  if (ab == GMATH_INF_BITS) {
    return gmath_double(GMATH_INF_BITS);
  }
  return gmath_overflow(0);
}

double gmath_cosh(double x) {
  uint64_t ab = gmath_bits(x) & GMATH_ABS_MASK;
  if (ab - gmath_bits(GMATH_CR_HYP_TINY) >= gmath_bits(GMATH_CR_HYP_OVER) - gmath_bits(GMATH_CR_HYP_TINY)) {
    return gmath_cr_cosh_edge(x);
  }
  return gmath_cr_sinh_cosh_finite(gmath_double(ab), 1);
}

/*
 * The fast path of tanh x for 2^-27 <= x < GMATH_CR_TANH_ONE: v.hi + v.lo to within
 * *err.
 *
 *   x < 1/2   S/C from the two series, with their bounds eS and eC: the quotient's
 *             relative error is below eS/S + eC/C halved, and C >= 1, plus 2^-101
 *             of gmath_cr_div_pair
 *   x >= 1/2  e^2x - 1 = w from gmath_cr_expm1_fast (2x < 38.2: no scaling), within
 *             e/2 (e its bound, twice the error), and tanh x = w/(w + 2), which
 *             moves by 2/(w + 2)^2 times a change of w.  w + 2 is an exact sum and
 *             a rounded low part, within 2u^2 of itself, and the quotient within
 *             2^-101
 *
 * The bound adds 2^-99 |v|: twice 2^-101 and the 2^-100 |v| of gmath_cr_test.
 */
static inline gmath_pair gmath_cr_tanh_fast(double x, double * err) {
  if (x < GMATH_CR_HYP_SERIES) {
    double es, ec;
    gmath_pair s = gmath_cr_sinh_series(x, &es);
    gmath_pair c = gmath_cr_cosh_series(x, &ec);
    gmath_pair v = gmath_cr_div_pair(s, c);
    *err = v.hi * (es / s.hi + ec) + v.hi * 0x1p-99;
    return v;
  }
  int k;
  double ew;
  gmath_pair w = gmath_cr_expm1_fast(2.0 * x, &k, &ew);
  gmath_pair d = gmath_two_sum(2.0, w.hi);
  d.lo += w.lo;
  gmath_pair v = gmath_cr_div_pair(w, d);
  *err = 2.0 * ew / (d.hi * d.hi) + v.hi * 0x1p-99;
  return v;
}

/* tanh x outside 2^-27 <= |x| < GMATH_CR_TANH_ONE. */
static double gmath_cr_tanh_edge(double x) {
  uint64_t xb = gmath_bits(x);
  uint64_t ab = xb & GMATH_ABS_MASK;
  if (ab < gmath_bits(GMATH_CR_HYP_TINY)) {
    return gmath_cr_tiny(x);
  }
  if (ab > GMATH_INF_BITS) {
    return gmath_nan_of(x);
  }
  if (ab != GMATH_INF_BITS) {
    (void)gmath_cr_tiny(1.0); /* inexact */
  }
  return gmath_double((xb & GMATH_SIGN_BIT) | 0x3ff0000000000000ull);
}

double gmath_tanh(double x) {
  uint64_t xb = gmath_bits(x);
  uint64_t ab = xb & GMATH_ABS_MASK;
  if (ab - gmath_bits(GMATH_CR_HYP_TINY) >= gmath_bits(GMATH_CR_TANH_ONE) - gmath_bits(GMATH_CR_HYP_TINY)) {
    return gmath_cr_tanh_edge(x);
  }
  double ax = gmath_double(ab);
  double err;
  gmath_pair v = gmath_cr_tanh_fast(ax, &err);
  double y;
  if (!gmath_cr_test(v.hi, v.lo, err, &y)) {
    y = gmath_cr_slow_result(gmath_cr_tanh_mp(rm_raw(ab, 52, 1023)), GMATH_CR_MP_ERROR);
  }
  return gmath_double(gmath_bits(y) | (xb & GMATH_SIGN_BIT));
}

/* ------------------------------------------------------------------------- */
/* asinh, acosh and atanh                                                     */
/* ------------------------------------------------------------------------- */

/* Below this, log1p w is gmath_cr_log_sum's with z = w: |w| < 2^-7 with room for the
 * small terms that w adds to the argument. */
#define GMATH_CR_ARC_NEAR 0x1.fp-8

/* From this magnitude on, asinh x and acosh x are log 2x +- 1/(4x^2). */
#define GMATH_CR_ARC_LARGE 0x1p26

/*
 * log s = v.hi + v.lo to within *err, for s = s.hi + s.lo within 2^-101.5 of a
 * value S, s.hi >= 1 + GMATH_CR_ARC_NEAR finite and |s.lo| <= 2u s.hi.
 *
 * log S = log s.hi + log1p d + log(S/s) with d = s.lo/s.hi: d - d^2/2 is short of
 * log1p d by less than 2u^2, d rounds below 2u^2, and the sum that takes it in
 * below (|v| + 2) u^2; |log s.hi| >= 2^-7.05, so these are below 2^-96.3 |v|, and
 * log(S/s) below 2^-94.4 |v|.  The bound of gmath_cr_log_fast gains 2^-92 |v|: twice
 * that, and the 2^-100 |v| of gmath_cr_test.
 */
static inline gmath_pair gmath_cr_log_far(gmath_pair s, double * err) {
  gmath_pair v = gmath_cr_log_of_pair(s, err);
  *err += v.hi * 0x1p-92;
  return v;
}

/*
 * log1p w = v.hi + v.lo to within *err, for w = w.hi + w.lo a normalized pair
 * within 2^-102 of a value W, 0 < w.hi < GMATH_CR_ARC_NEAR: gmath_cr_log_sum with
 * z = w, e = 0 and t = 0.  log1p moves by less than W of itself for a change of W,
 * so the bound gains 2^-99 |v|: twice 2^-102, and the 2^-100 |v| of gmath_cr_test.
 */
static inline gmath_pair gmath_cr_log_near(gmath_pair w, double * err) {
  gmath_pair v = gmath_cr_log_sum(0, gmath_log_rows[GMATH_CR_LOG_ROW_ONE], w, err);
  *err += v.hi * 0x1p-99;
  return v;
}

/*
 * log 2x + c/(4x^2) for x >= 2^26 (c = 1 for asinh, -1 for acosh), to within *err.
 *
 * asinh x and acosh x are log 2x +- (1/(4x^2) - 3/(32x^4) +- ...): the terms left out
 * are below 2^-107.4, and log 2x > 18.7, so below 2^-111.6 of it.  log 2x is
 * gmath_cr_log_fast with e + 1.  From 2^500 on, 1/(4x^2) < 2^-1002 is left out too;
 * x^2 would overflow.  The bound gains 2^-99 |v|, which covers these, the rounding of
 * the term, and the 2^-100 |v| of gmath_cr_test.
 */
static inline gmath_pair gmath_cr_arc_large(double x, double c, double * err) {
  int e;
  double m;
  const double * row = gmath_cr_log_split(gmath_bits(x), &e, &m);
  gmath_pair v = gmath_cr_log_fast(e + 1, m, row, err);
  if (x < 0x1p500) {
    v = gmath_fast_two_sum(v.hi, v.lo + c * (0.25 / (x * x)));
  }
  *err += v.hi * 0x1p-99;
  return v;
}

/*
 * The fast path of asinh x for 2^-27 <= x < 2^1024: v.hi + v.lo to within *err.
 *
 * Below 2^26, with r = sqrt(1 + x^2): 1 + x^2 is an exact sum and a rounded low part,
 * within 2u^2 of itself, and r within 12u^2 (gmath_cr_sqrt_pair).
 *
 *   x < 2^-7.05  asinh x = log1p w, w = x + x^2/(1 + r): 1 + r within 8u^2, the
 *                quotient within 40u^2 (gmath_cr_div_pair) and below 2^-8 x, so w,
 *                with the rounding of its low part, within 1.2u^2 < 2^-105
 *   otherwise    asinh x = log s, s = x + r < 2^27: within 14u^2 < 2^-102
 */
static inline gmath_pair gmath_cr_asinh_fast(double x, double * err) {
  if (x >= GMATH_CR_ARC_LARGE) {
    return gmath_cr_arc_large(x, 1.0, err);
  }
  gmath_pair sq = gmath_two_sqr(x);
  gmath_pair q = gmath_two_sum(1.0, sq.hi);
  q.lo += sq.lo;
  gmath_pair r = gmath_cr_sqrt_pair(q);
  if (x < GMATH_CR_ARC_NEAR) {
    gmath_pair d = gmath_fast_two_sum(r.hi, 1.0);
    d.lo += r.lo;
    gmath_pair t = gmath_cr_div_pair(sq, d);
    gmath_pair w = gmath_fast_two_sum(x, t.hi);
    w = gmath_fast_two_sum(w.hi, w.lo + t.lo);
    return gmath_cr_log_near(w, err);
  }
  gmath_pair s = gmath_fast_two_sum(r.hi, x);
  s = gmath_fast_two_sum(s.hi, s.lo + r.lo);
  return gmath_cr_log_far(s, err);
}

/*
 * asinh x for 2^-27 <= x < 2^1024, to within 2^-248.3.
 *
 *   x < 1/8   atanh y with y = x/sqrt(1 + x^2) < 1/8: y within 2^-252.8 (two
 *             truncations, the root and the quotient), which atanh y keeps within
 *             1.02 times, and the series of gmath_cr_atanh2_mp
 *   otherwise log(x + sqrt(1 + x^2)), the argument within 2^-252.6 and its
 *             logarithm at least 0.124: 2^-249.6 of it, and log's own 2^-249
 */
static rmp gmath_cr_asinh_mp(rmp xx) {
  rmp root = gmath_cr_sqrt_mp(rm_add(rm_mul(xx, xx), rm_uint(1)));
  if (gmath_double(rm_pack(xx, 52, 1023)) < 0.125) {
    return rm_scale(gmath_cr_atanh2_mp(rm_div(xx, root)), -1);
  }
  return gmath_cr_log_mp(rm_add(xx, root));
}

/* asinh x outside 2^-27 <= |x| < infinity. */
static double gmath_cr_asinh_edge(double x) {
  uint64_t ab = gmath_bits(x) & GMATH_ABS_MASK;
  if (ab < gmath_bits(GMATH_CR_HYP_TINY)) {
    return gmath_cr_tiny(x);
  }
  if (ab > GMATH_INF_BITS) {
    return gmath_nan_of(x);
  }
  return x; /* +-infinity */
}

double gmath_asinh(double x) {
  uint64_t xb = gmath_bits(x);
  uint64_t ab = xb & GMATH_ABS_MASK;
  if (ab - gmath_bits(GMATH_CR_HYP_TINY) >= GMATH_INF_BITS - gmath_bits(GMATH_CR_HYP_TINY)) {
    return gmath_cr_asinh_edge(x);
  }
  double ax = gmath_double(ab);
  double err;
  gmath_pair v = gmath_cr_asinh_fast(ax, &err);
  double y;
  if (!gmath_cr_test(v.hi, v.lo, err, &y)) {
    y = gmath_cr_slow_result(gmath_cr_asinh_mp(rm_raw(ab, 52, 1023)), GMATH_CR_MP_ERROR);
  }
  return gmath_double(gmath_bits(y) | (xb & GMATH_SIGN_BIT));
}

/*
 * The fast path of acosh x for 1 < x < 2^1024: v.hi + v.lo to within *err.
 *
 * Below 2^26, t = x - 1 is exact, and acosh x = log1p w with w = t + r,
 * r = sqrt(2t + t^2): 2t + t^2 is an exact sum and a rounded low part, within 2u^2,
 * r within 12u^2, and w = r + t (r >= t) within 14u^2 < 2^-102 of itself.
 *
 *   w < 2^-7.05  log1p w
 *   otherwise    log s, s = x + r (x >= r), within 14u^2 too
 */
static inline gmath_pair gmath_cr_acosh_fast(double x, double * err) {
  if (x >= GMATH_CR_ARC_LARGE) {
    return gmath_cr_arc_large(x, -1.0, err);
  }
  double t = x - 1.0;
  gmath_pair sq = gmath_two_sqr(t);
  gmath_pair a = gmath_two_sum(2.0 * t, sq.hi);
  a.lo += sq.lo;
  gmath_pair r = gmath_cr_sqrt_pair(a);
  gmath_pair w = gmath_fast_two_sum(r.hi, t);
  w = gmath_fast_two_sum(w.hi, w.lo + r.lo);
  if (w.hi < GMATH_CR_ARC_NEAR) {
    return gmath_cr_log_near(w, err);
  }
  gmath_pair s = gmath_fast_two_sum(x, r.hi);
  s = gmath_fast_two_sum(s.hi, s.lo + r.lo);
  return gmath_cr_log_far(s, err);
}

/*
 * acosh x for 1 < x < 2^1024, to within 2^-248.7.  t = x - 1 is exact below 2^200
 * and truncates beyond, w = t + sqrt(t (t + 2)) is within 2^-252.6.
 *
 *   x < 1.05  log1p w = 2 atanh(w/(w + 2)), w < 0.371 and w/(w + 2) < 0.157: the
 *             quotient within 2^-252.3 (log1p and the quotient each move by less
 *             than the relative change of w), and the series
 *   otherwise log(x + sqrt(t (t + 2))), at least 0.314: 2^-250.9 of it, and log's
 *             own 2^-249
 */
static rmp gmath_cr_acosh_mp(rmp xx) {
  rmp t = rm_sub(xx, rm_uint(1));
  rmp root = gmath_cr_sqrt_mp(rm_mul(t, rm_add(t, rm_uint(2))));
  if (gmath_double(rm_pack(xx, 52, 1023)) < 1.05) {
    rmp w = rm_add(t, root);
    return gmath_cr_atanh2_mp(rm_div(w, rm_add(w, rm_uint(2))));
  }
  return gmath_cr_log_mp(rm_add(xx, root));
}

/* acosh x for an x that is not in (1, infinity). */
static double gmath_cr_acosh_edge(double x) {
  uint64_t xb = gmath_bits(x);
  if ((xb & GMATH_ABS_MASK) > GMATH_INF_BITS) {
    return gmath_nan_of(x);
  }
  if (xb == 0x3ff0000000000000ull) {
    return 0.0;
  }
  if (xb == GMATH_INF_BITS) {
    return x;
  }
  return gmath_invalid(); /* below 1, -infinity included */
}

double gmath_acosh(double x) {
  uint64_t xb = gmath_bits(x);
  if (xb - 0x3ff0000000000001ull >= GMATH_INF_BITS - 0x3ff0000000000001ull) {
    return gmath_cr_acosh_edge(x);
  }
  double err;
  gmath_pair v = gmath_cr_acosh_fast(x, &err);
  double y;
  if (!gmath_cr_test(v.hi, v.lo, err, &y)) {
    y = gmath_cr_slow_result(gmath_cr_acosh_mp(rm_raw(xb, 52, 1023)), GMATH_CR_MP_ERROR);
  }
  return y;
}

/*
 * The fast path of atanh x for 2^-27 <= x < 1: v.hi + v.lo to within *err.
 *
 * atanh x = log1p(q)/2 with q = 2x/(1 - x).  1 - x is an exact pair (TwoSum), and
 * q within 12u^2 (gmath_cr_div_pair).
 *
 *   q < 2^-7.05  log1p q
 *   otherwise    log s, s = 1 + q = (1 + x)/(1 - x), an exact sum and a rounded low
 *                part: within 14u^2
 *
 * Halving is exact, and halves the bound with the value.
 */
static inline gmath_pair gmath_cr_atanh_fast(double x, double * err) {
  gmath_pair d = gmath_two_sum(1.0, -x);
  gmath_pair n = {2.0 * x, 0.0};
  gmath_pair q = gmath_cr_div_pair(n, d);
  gmath_pair v;
  if (q.hi < GMATH_CR_ARC_NEAR) {
    v = gmath_cr_log_near(q, err);
  }
  else {
    gmath_pair s = gmath_two_sum(1.0, q.hi);
    s = gmath_fast_two_sum(s.hi, s.lo + q.lo);
    v = gmath_cr_log_far(s, err);
  }
  v.hi *= 0.5;
  v.lo *= 0.5;
  *err *= 0.5;
  return v;
}

/*
 * atanh x for 2^-27 <= x < 1, to within 2^-248.9.
 *
 *   x < 1/8   the series of gmath_cr_atanh2_mp, halved
 *   otherwise log((1 + x)/(1 - x))/2: 1 + x and 1 - x are exact, the quotient
 *             truncates below 2^-255 and its logarithm is at least 0.251
 */
static rmp gmath_cr_atanh_mp(rmp xx) {
  rmp one = rm_uint(1);
  if (gmath_double(rm_pack(xx, 52, 1023)) < 0.125) {
    return rm_scale(gmath_cr_atanh2_mp(xx), -1);
  }
  return rm_scale(gmath_cr_log_mp(rm_div(rm_add(one, xx), rm_sub(one, xx))), -1);
}

/* atanh x outside 2^-27 <= |x| < 1. */
static double gmath_cr_atanh_edge(double x) {
  uint64_t xb = gmath_bits(x);
  uint64_t ab = xb & GMATH_ABS_MASK;
  if (ab < gmath_bits(GMATH_CR_HYP_TINY)) {
    return gmath_cr_tiny(x);
  }
  if (ab > GMATH_INF_BITS) {
    return gmath_nan_of(x);
  }
  if (ab == 0x3ff0000000000000ull) {
    return gmath_div_by_zero(xb & GMATH_SIGN_BIT); /* the pole */
  }
  return gmath_invalid(); /* |x| > 1, infinities included */
}

double gmath_atanh(double x) {
  uint64_t xb = gmath_bits(x);
  uint64_t ab = xb & GMATH_ABS_MASK;
  if (ab - gmath_bits(GMATH_CR_HYP_TINY) >= 0x3ff0000000000000ull - gmath_bits(GMATH_CR_HYP_TINY)) {
    return gmath_cr_atanh_edge(x);
  }
  double ax = gmath_double(ab);
  double err;
  gmath_pair v = gmath_cr_atanh_fast(ax, &err);
  double y;
  if (!gmath_cr_test(v.hi, v.lo, err, &y)) {
    y = gmath_cr_slow_result(gmath_cr_atanh_mp(rm_raw(ab, 52, 1023)), GMATH_CR_MP_ERROR);
  }
  return gmath_double(gmath_bits(y) | (xb & GMATH_SIGN_BIT));
}
