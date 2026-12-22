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
 * gmath_sin, gmath_cos and gmath_tan, correctly rounded: the double nearest to
 * the exact value, ties to even, for every finite argument up to 2^1024, with the
 * same bits on every target.
 *
 * Written from the published algorithms, not from any library's source.  Each
 * function has two paths (cr_driver.h):
 *
 *   fast   the reduction x = n pi/2 + r, |r| <= pi/4, as a pair of doubles:
 *          Cody and Waite's (1980; Muller, Elementary Functions, chapter 11)
 *          below 2^30, with pi/2 split into parts short enough that every product
 *          is exact, and Payne and Hanek's (1983, "Radian reduction for
 *          trigonometric functions") above and wherever the first declines.  Then
 *          a table of sin and cos at the multiples of 1/256 (Tang, "Table-driven
 *          implementation of the sine and cosine functions", 1991) and Taylor
 *          series, whose truncation error is the Lagrange remainder
 *   slow   for the arguments the fast test cannot decide, about one in 30,000 for
 *          sin and cos and one in 17,000 for tan: the same Payne-Hanek product with
 *          a longer window of 2/pi, and the Taylor series, in the 256-bit format of
 *          remaining_mp.h
 *
 * Why the result is right.  For a double x != 0, sin x, cos x and tan x are
 * transcendental (Lindemann), so never a double or a midpoint of two: x = 0 is the
 * only exact case, and a precise enough approximation decides every other.  How
 * precise is enough, as a relative accuracy (the slow path has 2^-240):
 *
 *   sin    2^-127 for 2^-24 <= |x| <= 2.57 [1], 2^-123 for |x| >= 2^10 [2]
 *   cos    2^-143 for 2^-25 <= |x| <= 1.57 [1], 2^-121 for |x| >= 2^10 [2]
 *   tan    2^-133 for 2^-25 <= |x| <= 1.107 [1], 2^-116 for |x| >= 2^4 [2]
 *   below  2^-108, by tools/oracle/check_tiny_breakpoints.py, down to 2^-27,
 *          under which no evaluation is needed (gmath_trig_edge)
 *
 *   [1] the exhaustive search of Lefevre and Muller, "Worst cases for correct
 *       rounding of the elementary functions in double precision" (2001), tables
 *       8, 10 and 12
 *   [2] that of Lefevre, Ly and Zimmermann, "Computing hard-to-round cases of sin,
 *       cos, tan in double precision" (ARITH 2026), tables V, VI and VIII
 *
 * Between the two, 2.57 < |x| < 2^10 for sin, 1.57 < |x| < 2^10 for cos and
 * 1.107 < |x| < 2^4 for tan, the second article says that the search has been done as
 * well, but it prints no figure for that part, and none was found elsewhere.  So
 * it is not shown here that 2^-240 is enough there; gmath_trig_slow_result says what
 * follows.
 *
 * Error bounds are relative to the value, u = 2^-53, and assume round to nearest,
 * no contraction and no extended precision (both gated in the build).  Nothing
 * here calls libm.
 */

#include <ghoti.io/math/macros.h>

#include <ghoti.io/math/elementary.h>

#include "cr_constants.h"
#include "cr_driver.h"
#include "elem_common.h"
#include "fused_choice.h"
#include "trig_kernel_table.h"
#include "trig_tables.h"

GMATH_FUSED_CHOOSER

/* pi/4 rounded to a double (0x1.921fb54442d18p-1): up to it no reduction is
 * needed. */
#define GMATH_PIO4 0x1.921fb54442d18p-1

/* ------------------------------------------------------------------------- */
/* Reduction                                                                  */
/* ------------------------------------------------------------------------- */

/* The words of 2/pi that the two exact reductions take. */
#define GMATH_TRIG_WINDOW 7
#define GMATH_TRIG_WINDOW_MP 13

/*
 * ax / (2 pi) for a finite ax > pi/4, less its whole part: a fraction of a turn, in
 * `words` words of 32 bits, least significant first.  The top two bits are the
 * quadrant.
 *
 * ax = m * 2^q with m a 53-bit integer.  ax * (2/pi) = m * 2^q * F, F the
 * binary fraction 0.b1 b2 b3 ...  A bit b_i of F contributes m * 2^(q-i) * b_i,
 * a multiple of 4 once i <= q - 2, so the product starts at bit q - 1, whose
 * weight is 2.  With G the integer of the 32 words bits from there, m * G * 2^(2 -
 * 32 words) is ax * 2/pi mod 4, less what the later bits add: below
 * 2^(55 - 32 words), for 2^53 times the weight 2^(2 - 32 words) of G's last bit.
 * Dropping the multiples of 2^(32 words) is dropping multiples of 4.
 *
 * How near ax * 2/pi can be to a whole number: over all the doubles the nearest to
 * a nonzero multiple of pi/2 is 6381956970095103 * 2^797, at a distance of
 * 2^-60.89, and its fraction is 2^-61.54.  tools/oracle/check_closest_multiple.py
 * proves it, by the convergents of 2^q * 2/pi for every q (the method of Kahan).
 *
 * Integers only: the same arithmetic on every target (no 128-bit type, and no
 * integer to double conversion, which an i686 build would do on the x87 stack).
 */
static inline void gmath_trig_turns(double ax, int words, uint32_t * turns) {
  uint64_t b = gmath_bits(ax);
  uint64_t m0 = (uint32_t)b;
  uint64_t m1 = ((b >> 32) & 0xfffffu) | 0x100000u; /* 21 bits */
  /* Bit q - 1 in the table, which has 64 zero bits before b1: q >= -53, so at
   * least 9, and at most 1033 for the largest double. */
  int start = (int)(b >> 52) - 1075 + 62;
  const uint32_t * word = gmath_two_over_pi + (start >> 5) + words;
  int sh = start & 31;
  uint64_t before = 0, carry = 0; /* the word of G below this one */
  for (int i = 0; i < words; i++) {
    word--;
    uint64_t g = (uint32_t)((((uint64_t)word[0] << 32) | word[1]) >> (32 - sh));
    uint64_t low = m0 * g;
    /* Below 2^53 + 2^34: no carry is lost. */
    uint64_t sum = m1 * before + (uint32_t)low + carry;
    turns[i] = (uint32_t)sum;
    carry = (low >> 32) + (sum >> 32);
    before = g;
  }
}

/*
 * For a finite ax > pi/4, the integer N nearest ax * 2/pi and the magnitude of
 * ax * 2/pi - N, a fraction in [0, 1/2], in GMATH_TRIG_WINDOW_MP words of 32 bits,
 * least significant first.  Returns N mod 4; *negative says whether N was rounded
 * up.
 */
static inline int gmath_trig_window(double ax, uint32_t * f, int * negative) {
  uint32_t turns[GMATH_TRIG_WINDOW_MP];
  gmath_trig_turns(ax, GMATH_TRIG_WINDOW_MP, turns);
  int n = (int)(turns[GMATH_TRIG_WINDOW_MP - 1] >> 30);
  *negative = (int)((turns[GMATH_TRIG_WINDOW_MP - 1] >> 29) & 1u);
  /* A fraction of 1/2 or more: round up to the next integer, and use 1 - fraction. */
  uint32_t flip = *negative ? 0xffffffffu : 0u;
  uint64_t carry = flip & 1u;
  uint32_t below = 0;
  for (int i = 0; i < GMATH_TRIG_WINDOW_MP; i++) {
    uint64_t v = (uint64_t)(((turns[i] << 2) | (below >> 30)) ^ flip) + carry;
    f[i] = (uint32_t)v;
    carry = v >> 32;
    below = turns[i];
  }
  return (n + *negative) & 3;
}

/* The leading 256 bits of a nonzero fraction of `words` >= 8 words, truncated:
 * g[7] has its top bit set, and the fraction is g * 2^(-256 - *shift). */
static inline void gmath_trig_leading(const uint32_t * f, int words, uint32_t * g, int * shift) {
  int top = words - 1;
  while (top > 0 && f[top] == 0) {
    top--;
  }
  unsigned bs = 31 - rm_top(f[top]);
  for (int i = 0; i < 8; i++) {
    int k = top - 7 + i;
    uint64_t v = k >= 0 ? (uint64_t)f[k] << bs : 0;
    if (k > 0) {
      v |= (uint64_t)f[k - 1] >> (32 - bs); /* 32 - bs == 32 gives 0 */
    }
    g[i] = (uint32_t)v;
  }
  *shift = 32 * (words - 1 - top) + (int)bs;
}

/*
 * The exact reduction: for a finite ax > pi/4, r = ax - N * pi/2 as rh + rl, for the
 * nearest integer N.  Returns N mod 4.
 *
 * Adding 1/2 to ax * 2/pi makes N its whole part, and the fraction less 1/2 is what
 * is left, with its sign.  That fraction is cut into three pieces of 52 bits, each
 * the significand of a double whose leading 1 is subtracted again, so all three are
 * exact, with no leading zeros to look for.  The first, less 1/2, is a multiple of
 * 2^-52, so it is 0 or no smaller than the second, and the pair of them is exact.
 *
 * The error, relative to r, whose fraction is at least 2^-61.6 in magnitude.  The
 * window leaves out 2^-169 and the pieces 2^-156: 2^-94.4.  hi, the sum of the first
 * two, loses at most 2^-53 of itself, to lo, and the third piece rounds into lo.  When
 * the first two cancel, to 2^-52 or less, their sum is exact and lo is the third
 * piece alone, below 2^-104 and so below 2^-42.4 |hi|.  The product by pi/2 as a
 * pair: hi * PIO2_HI is exact, lo * PIO2_LO is dropped and the sums and products of
 * the low parts round, each below 2^-53 of a low part: below 2^-93 in the worst
 * case.  In all below 2^-92.
 */
static int reduce(double ax, double * rh, double * rl) {
  uint32_t t[GMATH_TRIG_WINDOW];
  gmath_trig_turns(ax, GMATH_TRIG_WINDOW, t);
  /* Half a quadrant is an eighth of a turn. */
  uint32_t top = t[6] + 0x20000000u;
  uint64_t f2 = ((uint64_t)(top & 0x3fffffffu) << 22) | (t[5] >> 10);
  uint64_t f1 = ((uint64_t)(t[5] & 0x3ffu) << 42) | ((uint64_t)t[4] << 10) | (t[3] >> 22);
  uint64_t f0 = ((uint64_t)(t[3] & 0x3fffffu) << 30) | (t[2] >> 2);
  double d2 = gmath_double(0x3ff0000000000000ull | f2) - 1.5;
  double d1 = gmath_double(0x3cb0000000000000ull | f1) - 0x1p-52;
  double d0 = gmath_double(0x3970000000000000ull | f0) - 0x1p-104;
  gmath_pair d = gmath_fast_two_sum(d2, d1);
  double lo = d.lo + d0;

  /* r = fraction * pi/2. */
  gmath_pair p = gmath_two_prod(d.hi, GMATH_PIO2_HI);
  double low = p.lo + (d.hi * GMATH_PIO2_LO + lo * GMATH_PIO2_HI);
  gmath_pair r = gmath_fast_two_sum(p.hi, low);
  *rh = r.hi;
  *rl = r.lo;
  return (int)(top >> 30);
}

/* The fast reduction takes arguments strictly below this, which bounds the
 * quotient n below 2^20 (x * 2/pi < 667,545) and so lets n * P1, n * P2 and
 * n * P3 (n of 20 bits, Pk of 33) be exact products. */
#define GMATH_CW_LIMIT 0x1p20

/* The remainder is declined when it is smaller than this: its error is a
 * fixed absolute amount (below), so the relative error grows as it shrinks.
 * Below 2^20 no double is closer than 2^-60 to a multiple of pi/2, so this
 * hands over only a small part of the doubles near one; it is a margin of the
 * proof, not a boundary a result can tell. */
#define GMATH_CW_MIN_R 0x1p-55

/* Added to 2/pi * x, it leaves round-to-nearest-even(2/pi * x) in the low
 * bits of the sum: 1.5 * 2^52, so the sum's ulp is 1 and its value is
 * 2^52 + 2^51 + n for any integer n below 2^31. */
#define GMATH_CW_MAGIC 0x1.8p52

/*
 * Fast reduction for pi/4 < ax < 2^20.  Gives the same n mod 4 as reduce() and
 * the remainder r as rh + rl to within 2^-79 |r|, or declines (returns -1) and
 * leaves the work to reduce().
 *
 * n is the nearest integer to ax * 2/pi, taken by the 2^52 + 2^51 trick: no
 * integer to double conversion, no x87.  The product and the sum are each
 * rounded, so n can be one off when ax * 2/pi is within about 2^-33 of a
 * half-integer; that case has |r| > pi/4 (or within 2^-33 of it) and is
 * declined by the range test at the end.  Where the test passes, |r| is below
 * the double pi/4, which is below the true pi/4, and so n is the nearest
 * integer exactly as reduce() takes it.
 *
 * With P1 + P2 + P3 + P4 = pi/2 (three parts of 33 bits and a double):
 *
 *   d  = ax - n*P1   exact.  n*P1 is exact (20 + 33 bits).  ax and n*P1 are
 *                    both multiples of ulp(ax) (ulp(ax) <= 2^-33 below 2^20 and
 *                    P1 is a multiple of 2^-32), and |d| is below 2^53 ulp(ax)
 *                    (|d| < pi/4 + n * 2^-33), so d needs at most 53 bits.
 *   t2 = n*P2, t3 = n*P3   exact (20 + 33 bits).
 *   (s, e1) = TwoSum(d, -t2); (s, e2) = TwoSum(s, -t3)   exact.
 *   |e1| <= u (|r| + 2^-49), |e2| <= u (|r| + 2^-83), with u = 2^-53: n < 2^19.4,
 *                    and what is left of pi/2 after P1 + P2 is below 2^-68.7, and
 *                    after P3 below 2^-103.2.
 *   t4 = n*P4        rounded: |t4| < 2^-83.8, so by at most 2^-137.
 *   lo = (e1 + e2) - t4   rounded twice: by at most 2^-105 |r| + 2^-154 and
 *                    2^-105 |r| + 2^-136.8.
 *
 * and P4 is within 2^-157 of what is left of pi/2, which counts n times: 2^-137.6.
 * The error of s + lo as the remainder is therefore below 2^-104 |r| + 2^-135, and
 * for |r| >= 2^-55 that is below 2^-79 |r|.  Below that floor the fast path
 * declines.
 */
static int reduce_fast(double ax, double * rh, double * rl) {
  double t = ax * GMATH_CW_INV_PIO2;
  t = t + GMATH_CW_MAGIC;
  int n = (int)(gmath_bits(t) & 0xffffffffu);
  double nd = t - GMATH_CW_MAGIC;
  double d = ax - nd * GMATH_CW_P1;
  gmath_pair a = gmath_two_sum(d, -(nd * GMATH_CW_P2));
  gmath_pair b = gmath_two_sum(a.hi, -(nd * GMATH_CW_P3));
  double lo = (a.lo + b.lo) - nd * GMATH_CW_P4;
  gmath_pair r = gmath_fast_two_sum(b.hi, lo);
  double mag = gmath_double(gmath_bits(r.hi) & GMATH_ABS_MASK);
  if (!(mag >= GMATH_CW_MIN_R && mag <= GMATH_PIO4)) {
    return -1;
  }
  *rh = r.hi;
  *rl = r.lo;
  return n & 3;
}

/* The wide fast reduction takes 2^20 <= ax < this, which bounds n below
 * 2^29.35 (ax * 2/pi < 684,000,000) and so lets n * Qk (n of 30 bits, Qk of 23)
 * be an exact product. */
#define GMATH_CW2_LIMIT 0x1p30

/*
 * Fast reduction for 2^20 <= ax < 2^30: the same method as reduce_fast with
 * narrower parts, because n now has up to 30 bits.  Gives the same n mod 4 as
 * reduce() and the remainder to within 2^-79 |r| (2^-87 in fact), or declines
 * (returns -1) and leaves the work to reduce().
 *
 * n comes from the same 2^52 + 2^51 trick.  The product ax * (2/pi) is off by
 * up to about 2^-22 now (2^-53 relative of a number below 2^30, twice, and the
 * rounding of the double 2/pi), so n can be one off when ax * 2/pi is within
 * 2^-22 of a half-integer.  The remainder is then pi/2 - |r_true| with
 * |r_true| <= pi/4, so |r| >= the true pi/4, above the double pi/4, and the
 * range test at the end declines it, exactly as in reduce_fast.  A remainder
 * that passes the test is below the double pi/4, which is below the true pi/4,
 * so n is the nearest integer, as reduce() takes it.
 *
 * With Q1 + ... + Q6 = pi/2 (Q1..Q5 of 23 bits, Q6 a double; Qk is a multiple
 * of 2^-22, 2^-46, 2^-70, 2^-94, 2^-119 for k = 1..5, and what is left of pi/2
 * after Q1..Qk is below 2^-23, 2^-47, 2^-71, 2^-95, 2^-119, the last being
 * half the unit of Q5):
 *
 *   d  = ax - n*Q1   exact.  n*Q1 is exact (30 + 23 bits).  ax >= 2^20 and
 *                    n*Q1 are both multiples of 2^-32 (ulp(ax) >= 2^-32 and Q1
 *                    is a multiple of 2^-22), and |d| < pi/4 + n * 2^-23 < 2^7
 *                    (n < 2^29.35 and pi/2 - Q1 < 2^-23, plus the n that is
 *                    one too large), so d is below 2^39 units of 2^-32.
 *   t2 = n*Q2, t3 = n*Q3, t4 = n*Q4, t5 = n*Q5   exact (30 + 23 bits).
 *   s2 = d - t2      exact, with no error term: the true result is
 *                    r + n * (pi/2 - Q1 - Q2) of magnitude below 2, a multiple
 *                    of 2^-46 (d is a multiple of 2^-32, t2 of 2^-46), so it
 *                    has at most 48 significant bits and is a double; a
 *                    subtraction whose exact result is a double is exact.
 *   (s3, e3) = TwoSum(s2, -t3); (s4, e4) = TwoSum(s3, -t4);
 *   (s5, e5) = TwoSum(s4, -t5)   exact.  |sk| < |r| (1 + 2^-52) + n * 2^-(24k - 1)
 *                    (the remainder of pi/2 after Q1..Qk, times n), so
 *                    |e3| <= 2^-53 |r| + 2^-94, |e4| <= 2^-53 |r| + 2^-118
 *                    and |e5| <= 2^-53 |r| + 2^-142, up to a factor 1 + 2^-52.
 *   t6 = n*Q6        rounded: |t6| < 2^-92, by at most 2^-145.
 *   lo = (e3 + e4) + (e5 - t6)   three roundings, by at most 2^-105 |r| + 2^-147,
 *                    2^-106 |r| + 2^-145 and 2^-104 |r| + 2^-144.8.
 *
 * and Q6 is within 2^-175 of the rest of pi/2, which counts n times: 2^-145.6.
 * The error of s5 + lo as the remainder is therefore below 2^-103 |r| + 2^-142, and
 * for |r| >= 2^-55 that is below 2^-86 |r|.  The remainder is declined below the
 * floor 2^-55 as in reduce_fast.
 */
static int reduce_fast_wide(double ax, double * rh, double * rl) {
  double t = ax * GMATH_CW_INV_PIO2;
  t = t + GMATH_CW_MAGIC;
  int n = (int)(gmath_bits(t) & 0xffffffffu);
  double nd = t - GMATH_CW_MAGIC;
  double d = ax - nd * GMATH_CW2_Q1;
  double s2 = d - nd * GMATH_CW2_Q2;
  gmath_pair a = gmath_two_sum(s2, -(nd * GMATH_CW2_Q3));
  gmath_pair b = gmath_two_sum(a.hi, -(nd * GMATH_CW2_Q4));
  gmath_pair c = gmath_two_sum(b.hi, -(nd * GMATH_CW2_Q5));
  double lo = (a.lo + b.lo) + (c.lo - nd * GMATH_CW2_Q6);
  gmath_pair r = gmath_fast_two_sum(c.hi, lo);
  double mag = gmath_double(gmath_bits(r.hi) & GMATH_ABS_MASK);
  if (!(mag >= GMATH_CW_MIN_R && mag <= GMATH_PIO4)) {
    return -1;
  }
  *rh = r.hi;
  *rl = r.lo;
  return n & 3;
}

/* The reduction of the fast path: n mod 4, with rh + rl = ax - n*pi/2 to within
 * 2^-79 |rh| for the nearest integer n, normalized.  ax > pi/4. */
static int reduce_any(double ax, double * rh, double * rl) {
  if (ax < GMATH_CW_LIMIT) {
    int n = reduce_fast(ax, rh, rl);
    if (n >= 0) {
      return n;
    }
  } else if (ax < GMATH_CW2_LIMIT) {
    int n = reduce_fast_wide(ax, rh, rl);
    if (n >= 0) {
      return n;
    }
  }
  return reduce(ax, rh, rl);
}

/* ------------------------------------------------------------------------- */
/* The fast path                                                              */
/* ------------------------------------------------------------------------- */

/* Added to an h below 2^20, it leaves the multiple of 1/256 nearest h in the low
 * bits: 1.5 * 2^44, whose ulp is 2^-8. */
#define GMATH_TRIG_GRID_MAGIC 0x1.8p44

GMATH_STATIC_ASSERT(GMATH_TRIG_GRID_BITS == 8, "GMATH_TRIG_GRID_MAGIC and the series are for a grid of 1/256");
GMATH_STATIC_ASSERT((GMATH_TRIG_ROWS & (GMATH_TRIG_ROWS - 1)) == 0, "the row index is masked with ROWS - 1");

/* The table's row for h, 0 <= h <= pi/4: a = k/256 is the multiple nearest h, and
 * *b = h - a, exactly (h if k = 0, and Sterbenz's lemma otherwise), |*b| <= 2^-9.
 * k is at most 201; the index is masked as well, so that no h can read outside
 * the table. */
static inline const double * gmath_trig_front(double h, double * b) {
  double t = h + GMATH_TRIG_GRID_MAGIC;
  *b = h - (t - GMATH_TRIG_GRID_MAGIC);
  return gmath_trig_rows[gmath_bits(t) & (GMATH_TRIG_ROWS - 1)];
}

/*
 * One of the sums sin(a + b + l) and cos(a + b + l) as a pair: the first for
 * (ph, pl, qh, ql) = (sin a, cos a), the second for (cos a, -sin a), pairs from
 * the table.  z is b * b, rounded, and |l| <= u (a + b).
 *
 *   p + q b + p (cos b - 1) + q (sin b - b) + l (q - p b)
 *
 * The error, relative to the value v, in units of u z.  For the sine,
 * |ph| <= 2 |v| and |qh b| <= |v| (both worst in row 1, at b = -2^-9; in row 0
 * ph is 0), so |c| <= z and |d| <= z/6:
 *
 *   c        z, the last sum of its series, and two products round:      4
 *   d        1/6, the last sum, z and four products, on z/6:             1.2
 *   c + d    1.2, and the sum that takes it in, 1.2                      2.4
 *   l        l (cos b - 1) is dropped, |l| <= u v:                       0.5
 *   series   the first terms dropped are p z^4/8! and q b z^4/9!, z <= 2^-18:
 *            below 0.001
 *
 * That is 8.1 u z.  For the cosine |ph| <= 1.003 |v|, |qh b| <= 2^-9 |v|: 3.6 u z.
 * What does not shrink with z: q b is an exact pair, p + q b an exact sum, the
 * table is within 2^-106, and the products and sums of the low parts, each
 * below 4u |v|, round below 2^-101 in all.
 */
static inline gmath_pair gmath_trig_sum(double ph, double pl, double qh, double ql, double b, double z, double l) {
  gmath_pair t = gmath_two_prod(qh, b);
  gmath_pair s = gmath_fast_two_sum(ph, t.hi);
  double c = ph * (z * (-0.5 + z * (1.0 / 24.0 + z * (-1.0 / 720.0))));
  double d = (qh * (b * z)) * (-1.0 / 6.0 + z * (1.0 / 120.0 + z * (-1.0 / 5040.0)));
  double lo = ((s.lo + t.lo) + ((pl + ql * b) + l * (qh - ph * b))) + (c + d);
  return gmath_fast_two_sum(s.hi, lo);
}

/* n mod 4 and r = h + l (with *rs the sign of r taken off, h >= 0) for ax >= 0. */
static inline int gmath_trig_reduced(double ax, double * h, double * l, uint64_t * rs) {
  double rh = ax, rl = 0.0;
  int n = 0;
  if (ax > GMATH_PIO4) {
    n = reduce_any(ax, &rh, &rl);
  }
  *rs = gmath_bits(rh) & GMATH_SIGN_BIT;
  *h = gmath_double(gmath_bits(rh) ^ *rs);
  *l = gmath_double(gmath_bits(rl) ^ *rs);
  return n;
}

/*
 * sin(ax + shift * pi/2) for ax >= 2^-27, shift 0 or 1: its magnitude v.hi + v.lo
 * to within *err, and its sign bit in *sign.
 *
 * With n + shift = 0, 1, 2, 3 mod 4 it is sin r, cos r, -sin r and -cos r.  The
 * columns are chosen by arithmetic, not by a branch that random arguments make
 * unpredictable.
 *
 * The error of r, below 2^-79 |r|, is at most that much of the value (r cot r <= 1
 * and r tan r <= pi/4).  With gmath_trig_sum's it is below 8.1 u z + 2^-79 +
 * 2^-101; the bound used is 16 u z + 2^-78, which covers the 2^-100 of
 * gmath_cr_test too.
 */
static inline gmath_pair gmath_trig_sin_fast(double ax, int shift, uint64_t * sign, double * err) {
  double h, l, b;
  uint64_t rs;
  int n = gmath_trig_reduced(ax, &h, &l, &rs) + shift;
  const double * row = gmath_trig_front(h, &b);
  double z = b * b;
  uint64_t odd = (uint64_t)n & 1;
  uint64_t flip = odd << 63;
  const double * p = row + GMATH_TRIG_SIN + 2 * odd;
  const double * q = row + GMATH_TRIG_COS - 2 * odd;
  gmath_pair v = gmath_trig_sum(
      p[0], p[1], gmath_double(gmath_bits(q[0]) ^ flip), gmath_double(gmath_bits(q[1]) ^ flip), b, z, l);
  *sign = (rs & (odd - 1)) ^ (((uint64_t)n & 2) << 62);
  *err = v.hi * (z * 0x1p-49 + 0x1p-78);
  return v;
}

/*
 * tan ax for ax >= 2^-27: its magnitude v.hi + v.lo to within *err, and its sign
 * bit in *sign.  It is tan r for an even n and -cot r for an odd one: the quotient of
 * the two sums, one way or the other.
 *
 * q = num.hi / den.hi, and num.hi - q den.hi is exact (its two subtractions are).
 * The rest of the remainder and its quotient round, and den.lo is left out of the
 * second quotient: below 12 u^2 = 2^-102.4.  The error of r grows by at most
 * 2r / sin 2r <= pi/2.  With 8.1 u z + 3.6 u z for the two sums the error is below
 * 11.7 u z + 2^-78.3; the bound used is 32 u z + 2^-77.
 */
static inline gmath_pair gmath_trig_tan_fast(double ax, uint64_t * sign, double * err) {
  double h, l, b;
  uint64_t rs;
  int n = gmath_trig_reduced(ax, &h, &l, &rs);
  const double * row = gmath_trig_front(h, &b);
  double z = b * b;
  double sh = row[GMATH_TRIG_SIN], sl = row[GMATH_TRIG_SIN + 1];
  double ch = row[GMATH_TRIG_COS], cl = row[GMATH_TRIG_COS + 1];
  gmath_pair value[2];
  value[0] = gmath_trig_sum(sh, sl, ch, cl, b, z, l);
  value[1] = gmath_trig_sum(ch, cl, -sh, -sl, b, z, l);
  int odd = n & 1;
  gmath_pair num = value[odd];
  gmath_pair den = value[1 - odd];
  double q = num.hi / den.hi;
  gmath_pair p = gmath_two_prod(q, den.hi);
  double rest = ((num.hi - p.hi) - p.lo) + (num.lo - q * den.lo);
  gmath_pair v = gmath_fast_two_sum(q, rest / den.hi);
  *sign = rs ^ ((uint64_t)odd << 63);
  *err = v.hi * (z * 0x1p-48 + 0x1p-77);
  return v;
}

/* ------------------------------------------------------------------------- */
/* The slow path                                                              */
/* ------------------------------------------------------------------------- */

/*
 * x = n pi/2 + *r for a finite x and the nearest integer n, |*r| <= pi/4.  Returns
 * n mod 4.
 *
 * Up to pi/4 *r is x.  Beyond, the window leaves out 2^-362 of a fraction of at
 * least 2^-61.6, and the 256 bits taken of it, the constant pi/2 and the product
 * truncate below 2^-255 each: the error is below 2^-253.4 |*r|.
 */
static int gmath_trig_reduce_mp(double x, rmp * r) {
  uint64_t xb = gmath_bits(x);
  double ax = gmath_double(xb & GMATH_ABS_MASK);
  if (ax <= GMATH_PIO4) {
    *r = rm_raw(xb, 52, 1023);
    return 0;
  }
  uint32_t f[GMATH_TRIG_WINDOW_MP];
  int negative, shift;
  int n = gmath_trig_window(ax, f, &negative);
  rmp fraction = rm_zero();
  gmath_trig_leading(f, GMATH_TRIG_WINDOW_MP, fraction.w, &shift);
  fraction.e = -1 - shift;
  fraction.s = negative;
  *r = rm_mul(fraction, gmath_cr_pi_half);
  if (xb & GMATH_SIGN_BIT) {
    *r = rm_neg(*r);
    n = -n & 3;
  }
  return n;
}

/*
 * sin r (first = 1) or cos r (first = 0) for |r| <= pi/4, by Horner on the Taylor
 * series 1 - r^2/((f+1)(f+2)) (1 - r^2/((f+3)(f+4)) (...)), times r for the sine, 28
 * terms after the 1: the next would be below 2^-280 of the value.
 *
 * A step truncates r^2, a product, a quotient and a sum, and passes on at most
 * r^2/2 < 0.31 of the error before it, with the error of r^2, 2^-252.3 at most:
 * below 2^-251.5 for the cosine, and with the error of r and the last product
 * below 2^-251 for the sine.
 */
static rmp gmath_trig_series_mp(rmp r, unsigned first) {
  rmp one = rm_uint(1);
  rmp r2 = rm_mul(r, r);
  rmp sum = one;
  for (unsigned i = 28; i > 0; --i) {
    unsigned k = 2 * i + first;
    sum = rm_sub(one, rm_over(rm_mul(r2, sum), k * (k - 1)));
  }
  return first ? rm_mul(r, sum) : sum;
}

/* sin(x + shift * pi/2) for a finite x != 0, to within 2^-GMATH_CR_MP_ERROR
 * (2^-251 in fact). */
static rmp gmath_trig_sin_mp(double x, int shift) {
  rmp r;
  int n = gmath_trig_reduce_mp(x, &r) + shift;
  rmp v = gmath_trig_series_mp(r, (n & 1) ? 0 : 1);
  return (n & 2) ? rm_neg(v) : v;
}

/* tan x for a finite x != 0, to within 2^-GMATH_CR_MP_ERROR (2^-249.7 in fact: the
 * two series and the quotient). */
static rmp gmath_trig_tan_mp(double x) {
  rmp r;
  int n = gmath_trig_reduce_mp(x, &r);
  rmp s = gmath_trig_series_mp(r, 1);
  rmp c = gmath_trig_series_mp(r, 0);
  return (n & 1) ? rm_neg(rm_div(c, s)) : rm_div(s, c);
}

/*
 * The result of the slow path: the double nearest to v.  The searches named at the
 * top of the file show, where they print a figure, that the slow test decides.
 * Elsewhere a call has no way to report that it did not, and the rounding of v is
 * returned all the same: one of the two doubles around the exact value, with an error
 * of at most 0.5 + 2^-186 ulp.  If the bits of the values behave as random ones, the
 * chance that any argument there at all is such a one is about 2^-130 for sin
 * and cos and 2^-132 for tan.
 */
static double gmath_trig_slow_result(rmp v) {
  return gmath_cr_slow_result(v, GMATH_CR_MP_ERROR);
}

/* ------------------------------------------------------------------------- */
/* The functions                                                              */
/* ------------------------------------------------------------------------- */

/*
 * Below this magnitude sin x and tan x round to x and cos x to 1.
 *
 * |x - sin x| < |x|^3/6 and |tan x - x| < 0.34 |x|^3, below 2^-55.5 |x|; the
 * midpoints next to x are at least 2^-54 |x| away (that close only below a power
 * of two).  1 - cos x < x^2/2 < 2^-55, and the midpoint below 1 is 2^-54 away.
 */
#define GMATH_TRIG_TINY 0x1p-27

/* Whether x is not finite or is below GMATH_TRIG_TINY, given the bits of |x|. */
static inline int gmath_trig_is_edge(uint64_t ab) {
  return ab - gmath_bits(GMATH_TRIG_TINY) >= GMATH_INF_BITS - gmath_bits(GMATH_TRIG_TINY);
}

/* sin x (and tan x) or, for cosine != 0, cos x for such an x.  An infinity and a
 * signaling NaN raise invalid.  A zero is exact; anything else is inexact, and
 * a subnormal sine or tangent underflows. */
static double gmath_trig_edge(double x, int cosine) {
  uint64_t ab = gmath_bits(x) & GMATH_ABS_MASK;
  if (ab >= GMATH_INF_BITS) {
    return gmath_nan_of(x);
  }
  if (!cosine) {
    return gmath_cr_tiny(x);
  }
  if (ab != 0) {
    (void)gmath_cr_tiny(1.0); /* inexact */
  }
  return 1.0;
}

double gmath_sin(double x) {
  uint64_t xb = gmath_bits(x);
  uint64_t ab = xb & GMATH_ABS_MASK;
  if (gmath_trig_is_edge(ab)) {
    return gmath_trig_edge(x, 0);
  }
  uint64_t sign;
  double err, y;
  gmath_pair v = gmath_trig_sin_fast(gmath_double(ab), 0, &sign, &err);
  if (!gmath_cr_test(v.hi, v.lo, err, &y)) {
    return gmath_trig_slow_result(gmath_trig_sin_mp(x, 0));
  }
  return gmath_double(gmath_bits(y) ^ sign ^ (xb ^ ab));
}

double gmath_cos(double x) {
  uint64_t ab = gmath_bits(x) & GMATH_ABS_MASK;
  if (gmath_trig_is_edge(ab)) {
    return gmath_trig_edge(x, 1);
  }
  uint64_t sign;
  double err, y;
  gmath_pair v = gmath_trig_sin_fast(gmath_double(ab), 1, &sign, &err);
  if (!gmath_cr_test(v.hi, v.lo, err, &y)) {
    return gmath_trig_slow_result(gmath_trig_sin_mp(x, 1));
  }
  return gmath_double(gmath_bits(y) ^ sign);
}

double gmath_tan(double x) {
  GMATH_FUSED_CALL(gmath_fused_tan(x))
  uint64_t xb = gmath_bits(x);
  uint64_t ab = xb & GMATH_ABS_MASK;
  if (gmath_trig_is_edge(ab)) {
    return gmath_trig_edge(x, 0);
  }
  uint64_t sign;
  double err, y;
  gmath_pair v = gmath_trig_tan_fast(gmath_double(ab), &sign, &err);
  if (!gmath_cr_test(v.hi, v.lo, err, &y)) {
    return gmath_trig_slow_result(gmath_trig_tan_mp(x));
  }
  return gmath_double(gmath_bits(y) ^ sign ^ (xb ^ ab));
}
