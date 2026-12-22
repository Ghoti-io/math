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
 * gmath_hypot, correctly rounded: to nearest, ties to even, for every pair of
 * doubles, subnormal results included.
 *
 * Written from the published algorithms, not from any library's source:
 * error-free squares by splitting the operands (Dekker, 1971; Muller,
 * Elementary Functions, chapter 4), the square root of a sum by one correction
 * from the residual (Markstein's idea, Muller chapter 5, without a fused
 * multiply-add), and Ziv's rounding test (cr_driver.h).  The square root it starts
 * from is gmath_sqrt's (sqrt_impl.h: the instruction where the target's rounds
 * correctly, the portable method elsewhere; the same bits either way), not libm's.
 *
 * The fast path (hypot_fast) gives sqrt(x^2 + y^2) as c + d within 2^-75.2 of itself,
 * and the rounding test says whether that decides.  It does not for about one pair in
 * 2^20, and for every pair whose value is the midpoint of two doubles, as Pythagorean
 * triples can make it.  Those take the exact sum of the squares of sum.h and its
 * square root, rounded once in integers (gmath_hypot_result), which decides every
 * pair; so gmath_hypot is always gmath_hypot_result of the same two values.
 *
 * Two subnormal arguments are integers in units of 2^-1074, and so is the result to
 * be rounded to: they are taken as such, without a floating-point operation on a
 * subnormal number.
 *
 * C99 Annex F.9.4.3: hypot(+-inf, y) is +inf even for a NaN y; any other NaN gives
 * the quiet NaN 0x7ff8000000000000; hypot(+-0, +-0) is +0.
 */

#include <ghoti.io/math/macros.h>

#include <ghoti.io/math/elementary.h>
#include <ghoti.io/math/sum.h>
#include <float.h>

#include "cr_driver.h"
#include "elem_common.h"
#include "sqrt_impl.h"

/* An a above 2^300 or below 2^-300 is scaled by 2^-600 or 2^600 so that its square and the
 * squares' error terms are normal, and the result is scaled back (the one place an overflow
 * can happen is that last multiplication, which is where one belongs).  The limit
 * is a margin, not a boundary a result can tell. */
#define GMATH_HYPOT_LIMIT 0x1p300

/* The low 27 stored bits cleared leave 26 significant bits. */
#define GMATH_HYPOT_LOW27 0x7ffffffull

/* The bound of the fast path's error, relative to the value: more than twice what the
 * analysis at hypot_fast gives with the rounding of d -+ e in the test. */
#define GMATH_HYPOT_ERROR 0x1p-73

/* The same in units of 2^-1074, for a value below 2^52.5 of them: more than twice the
 * 2^-22.7 that gives (hypot_units). */
#define GMATH_HYPOT_UNIT_ERROR 0x1p-21

/*
 * sqrt(a^2 + b^2) = c + d to within 2^-75.2 of itself, |d| < 2^-25 c, for a >= b > 0 in
 * the range where the squares and their low parts are normal.
 *
 * With u = 2^-53 and a^2 + b^2 = S:
 *
 *   a = ah + al              ah of 26 bits, al of at most 27, al < 2^-25 a: ah^2, ah al,
 *                            bh^2 and bh bl are exact
 *   s1 + lead.lo             ah^2 + bh^2 exactly
 *   lower                    the rest of S: three sums round, of terms below 2^-24 S, by
 *                            2^-77 S each; al^2 + bl^2 rounds below 2^-101 S
 *   s0 = sqrt(s1 + lower)    within 1.6u of sqrt(S)
 *   c  = s0 with 26 bits     0 <= s0 - c < 2^-25 s0, and c^2 is exact
 *   R  = (s1 - c^2) + lower  S - c^2, below 2^-24 S: the difference is exact (Sterbenz),
 *                            the sum rounds by 2^-77 S; R is within 2^-75 S of it
 *   d  = R / (c + s0)        sqrt(S) = c + R / (c + sqrt(S)) exactly; the error of R gives
 *                            2^-76 sqrt(S), and the denominator (1.8u) and the division
 *                            (u), on a d below 2^-25 sqrt(S), 2^-76.5 sqrt(S)
 *
 * In all below 2^-75.2 sqrt(S).  The pair is not normalized: the rounding test's sums
 * d -+ e then round by up to 2^-78 c, which the bound adds.
 */
static inline gmath_pair hypot_fast(double a, double b) {
  double ah = gmath_double(gmath_bits(a) & ~GMATH_HYPOT_LOW27);
  double bh = gmath_double(gmath_bits(b) & ~GMATH_HYPOT_LOW27);
  double al = a - ah;
  double bl = b - bh;
  gmath_pair lead = gmath_fast_two_sum(ah * ah, bh * bh); /* ah >= bh */
  double lower = (2.0 * (ah * al + bh * bl) + (al * al + bl * bl)) + lead.lo;
  double s1 = lead.hi;
  double s0 = gmath_sqrt_impl(s1 + lower);
  gmath_pair v;
  v.hi = gmath_double(gmath_bits(s0) & ~GMATH_HYPOT_LOW27);
  double resid = (s1 - v.hi * v.hi) + lower;
  v.lo = resid / (v.hi + s0);
  return v;
}

/* The exact path: the exact sum of the two squares, and its square root rounded once.
 * It raises nothing itself. */
static double hypot_exact(double a, double b) {
  GMATH_Hypot sum;
  double result = 0;
  (void)gmath_hypot_init(&sum);
  (void)gmath_hypot_add(&sum, a);
  (void)gmath_hypot_add(&sum, b);
  (void)gmath_hypot_result(&sum, &result);
  return result;
}

/*
 * Two subnormal numbers, A >= B > 0 in units of 2^-1074.  The result is sqrt(A^2 + B^2)
 * rounded to an integer R below 2^52.5, and R is also its bits: a subnormal number's, or
 * from 2^52 up those of a normal one in the lowest binade, whose spacing is 1 too.  There
 * are no ties: (k + 1/2)^2 is not an integer.
 *
 * A and B are doubles exactly (2^52 + A as bits, less 2^52), and hypot_fast gives the value
 * within 2^-75.2 2^52.5 = 2^-22.7 units; normalized and added to 2^52 (below 2^52; nothing
 * above), it is rounded at 1, and the sums of the test round by 2^-52 at most, so the
 * bound 2^-21 decides as in gmath_cr_test.  hypot_units returns 0 when it does not.
 *
 * The result is exact when R^2 = A^2 + B^2, and since |R^2 - A^2 - B^2| <= (R +
 * sqrt(A^2 + B^2)) / 2 < 2^53, that is the same modulo 2^64.  An exact result raises
 * nothing, and the fast path always raises inexact, so a sum of squares that may be a
 * square (hypot_maybe_square: it is a square modulo 64, 63 and 11, as about one sum of
 * two squares in 20 that is not a square also is) takes the exact path, which raises
 * nothing, and the exceptions are raised afterwards from R.
 */
static inline int hypot_units(uint64_t abits, uint64_t bbits, uint64_t * bits) {
  double a = gmath_double(0x4330000000000000ull | abits) - 0x1p52;
  double b = gmath_double(0x4330000000000000ull | bbits) - 0x1p52;
  gmath_pair v = hypot_fast(a, b);
  gmath_pair n = gmath_fast_two_sum(v.hi, v.lo);
  gmath_pair t = gmath_fast_two_sum(n.hi < 0x1p52 ? 0x1p52 : 0.0, n.hi);
  double r;
  if (!gmath_cr_test(t.hi, t.lo + n.lo, GMATH_HYPOT_UNIT_ERROR, &r)) {
    return 0;
  }
  /* r is 2^52 + R for R below 2^52, or R itself, normal, from 2^52 up */
  *bits = n.hi < 0x1p52 ? gmath_bits(r) - gmath_bits(0x1p52) : gmath_bits(r) - (1074ull << 52);
  return 1;
}

/* Bit k is set for the squares k modulo 64, 63 and 11. */
#define GMATH_HYPOT_SQUARES64 0x0202021202030213ull
#define GMATH_HYPOT_SQUARES63 0x0402483012450293ull
#define GMATH_HYPOT_SQUARES11 0x023bu

static inline int hypot_maybe_square(uint64_t a, uint64_t b) {
  uint64_t a63 = a % 63u, b63 = b % 63u, a11 = a % 11u, b11 = b % 11u;
  return (int)((GMATH_HYPOT_SQUARES64 >> ((a * a + b * b) & 63u)) &
               (GMATH_HYPOT_SQUARES63 >> ((a63 * a63 + b63 * b63) % 63u)) &
               (GMATH_HYPOT_SQUARES11 >> ((a11 * a11 + b11 * b11) % 11u)) & 1u);
}

static double hypot_subnormal(uint64_t abits, uint64_t bbits) {
  uint64_t bits;
  if (hypot_maybe_square(abits, bbits) || !hypot_units(abits, bbits, &bits)) {
    bits = gmath_bits(hypot_exact(gmath_double(abits), gmath_double(bbits)));
    if (bits * bits == abits * abits + bbits * bbits) {
      return gmath_double(bits);
    }
    if (bits >= 0x0010000000000000ull) {
      return gmath_cr_tiny(gmath_double(bits)); /* normal: inexact */
    }
  }
  if (bits < 0x0010000000000000ull) {
    (void)gmath_underflow(0);
  }
  return gmath_double(bits);
}

double gmath_hypot(double x, double y) {
  uint64_t xb = gmath_bits(x) & GMATH_ABS_MASK;
  uint64_t yb = gmath_bits(y) & GMATH_ABS_MASK;
  if (xb >= GMATH_INF_BITS || yb >= GMATH_INF_BITS) {
    if (xb == GMATH_INF_BITS || yb == GMATH_INF_BITS) {
      return gmath_double(GMATH_INF_BITS);
    }
    return gmath_nan_of(xb > GMATH_INF_BITS ? x : y);
  }
  uint64_t abits = xb > yb ? xb : yb;
  uint64_t bbits = xb > yb ? yb : xb;
  double a = gmath_double(abits);
  if (bbits == 0) {
    return a;
  }
  /* An exponent difference of 28 or more: b < 2^-27 a, so the value is above a by less
   * than b^2 / (2 a) < 2^-55 a, a quarter of the spacing at a: it rounds to a. */
  if (abits - bbits >= ((uint64_t)28 << 52)) {
    return gmath_cr_tiny(a);
  }
  if (abits < 0x0010000000000000ull) {
    return hypot_subnormal(abits, bbits);
  }
  double b = gmath_double(bbits);
  double unscale = 1.0;
  double sa = a;
  double sb = b;
  if (abits - gmath_bits(1 / GMATH_HYPOT_LIMIT) > gmath_bits(GMATH_HYPOT_LIMIT) - gmath_bits(1 / GMATH_HYPOT_LIMIT)) {
    /* a above 2^300 or below 2^-300 */
    double scale = abits > gmath_bits(GMATH_HYPOT_LIMIT) ? 0x1p-600 : 0x1p600;
    unscale = 1 / scale;
    sa *= scale;
    sb *= scale;
  }
  gmath_pair v = hypot_fast(sa, sb);
  double result = v.hi;
  /* d = 0: R came out 0, so the value is within 2^-76 of c, which is its rounding, and the
   * test, which would raise inexact for an exact result such as hypot(3, 4), is skipped.
   * The operations of hypot_fast then raise the right exceptions themselves.  If none of
   * them rounded, R is S - c^2 exactly, so 0 means an exact result.  If the result is exact,
   * none rounded: a^2 + b^2 = c^2 with c of 26 bits needs both legs to be, at their common
   * scale, integers below c (the odd parts of two squares of one scale add to an even
   * number, which is not an odd square times a power of 4), and those have 26 bits, are
   * their own high parts, and their squares, the sums and c^2 are exact. */
  if (v.lo != 0 && !gmath_cr_test(v.hi, v.lo, GMATH_HYPOT_ERROR * v.hi, &result)) {
    result = hypot_exact(a, b);
    return gmath_bits(result) == GMATH_INF_BITS ? gmath_overflow(0) : result;
  }
  return unscale == 1.0 ? result : result * unscale;
}

/* Binary32 uses an exact integer sum of squares. At most twelve normalized
 * exponent bits are aligned; larger gaps round to the larger input. */
GMATH_STATIC_ASSERT(sizeof(float) == sizeof(uint32_t) && FLT_RADIX == 2 &&
                    FLT_MANT_DIG == 24 && FLT_MIN_EXP == -125 &&
                    FLT_MAX_EXP == 128, "hypotf requires IEEE binary32");

typedef struct {
  uint64_t low;
  uint32_t high;
} hypotf_uint96;

static inline unsigned hf_bitlen(uint64_t hf_word) {
#if defined(__GNUC__) || defined(__clang__)
  return 64u - (unsigned)__builtin_clzll(hf_word); /* Nonzero by construction. */
#else
  unsigned hf_bits = 0;
  do { ++hf_bits; hf_word >>= 1; } while (hf_word != 0);
  return hf_bits;
#endif
}

/* The shifted value has at most 95 bits, and 0<=shift<=46. */
static inline hypotf_uint96 hf_shift(uint64_t hf_word, unsigned hf_shift_bits) {
  hypotf_uint96 hf_result;
  hf_result.low = hf_word << hf_shift_bits;
  hf_result.high = hf_shift_bits == 0 ? 0u :
      (uint32_t)(hf_word >> (64u - hf_shift_bits));
  return hf_result;
}

/* Callers retain at most 50 bits; when shift==0 high is necessarily zero. */
static inline uint64_t hf_right(hypotf_uint96 hf_value, unsigned hf_shift_bits) {
  if (hf_shift_bits == 0) return hf_value.low;
  return (hf_value.low >> hf_shift_bits) |
      ((uint64_t)hf_value.high << (64u - hf_shift_bits));
}

static inline float hf_value(uint32_t hf_word) {
  float hf_result;
  memcpy(&hf_result, &hf_word, sizeof hf_result);
  return hf_result;
}

static inline void hf_inexact(void) {
  volatile double hf_big = 0x1p100;
  volatile double hf_ignored = hf_big + 1.0;
  (void)hf_ignored;
}

static inline void hf_normalize(uint32_t hf_word, uint32_t * hf_mantissa,
                                int * hf_exponent) {
  unsigned hf_field = hf_word >> 23;
  uint32_t hf_m = hf_word & 0x007fffffu;
  if (hf_field != 0) {
    *hf_mantissa = hf_m | 0x00800000u;
    *hf_exponent = (int)hf_field - 150;
  }
  else {
    unsigned hf_shift_bits = 24u - hf_bitlen(hf_m);
    *hf_mantissa = hf_m << hf_shift_bits;
    *hf_exponent = -149 - (int)hf_shift_bits;
  }
}

/* floor(sqrt(T)), 1<=T<2^48. A noninteger root is at least 2^-25 from
 * an integer boundary, versus at most 2^-29 binary64 spacing below 2^24.
 * Thus raw-bit flooring of the instruction is identical in every mode. */
static inline uint32_t hf_isqrt48(uint64_t hf_t) {
#ifdef GMATH_HW_SQRT
  double hf_input = gmath_double(UINT64_C(0x4330000000000000) + hf_t) - 0x1p52;
  double hf_root = gmath_sqrt_instruction(hf_input);
  uint64_t hf_bits = gmath_bits(hf_root);
  unsigned hf_e = (unsigned)(hf_bits >> 52) - 1023u;
  return (uint32_t)(((hf_bits & UINT64_C(0x000fffffffffffff)) |
      (UINT64_C(1) << 52)) >> (52u - hf_e));
#else
  uint64_t hf_root = 0;
  uint64_t hf_remainder = 0;
  for (int hf_digit = 23; hf_digit >= 0; --hf_digit) {
    hf_remainder = (hf_remainder << 2) | ((hf_t >> (2 * hf_digit)) & 3u);
    uint64_t hf_trial = (hf_root << 2) | 1u;
    hf_root <<= 1;
    if (hf_remainder >= hf_trial) {
      hf_remainder -= hf_trial;
      hf_root |= 1u;
    }
  }
  return (uint32_t)hf_root;
#endif
}

#ifdef GMATH_HW_SQRT
/* The exact integer path below decides hard cells. Here the only rounded
 * arithmetic is one positive binary64 sum and its native square root: the
 * relative error is <4*2^-53 in every mode. Reject a 32-double-ULP band
 * around every float midpoint, then round the estimate with integer bits. */
static inline int hf_fast(uint32_t hf_ma, uint32_t hf_mb, int hf_ka, int hf_kb,
                           uint32_t hf_a, uint32_t hf_b, uint32_t * hf_output) {
  double hf_da = gmath_double(((uint64_t)(hf_ka + 1046) << 52) |
      ((uint64_t)(hf_ma & 0x007fffffu) << 29));
  double hf_db = gmath_double(((uint64_t)(hf_kb + 1046) << 52) |
      ((uint64_t)(hf_mb & 0x007fffffu) << 29));
  double hf_sum = hf_da * hf_da + hf_db * hf_db;
  double hf_root = gmath_sqrt_instruction(hf_sum);
  uint64_t hf_bits = gmath_bits(hf_root);
  int hf_e = (int)(hf_bits >> 52) - 1023;
  if (hf_e >= 128) {
    (void)gmath_overflow(0);
    *hf_output = 0x7f800000u;
    return 1;
  }
  unsigned hf_cut = hf_e >= -126 ? 29u : (unsigned)(-97 - hf_e);
  uint64_t hf_sig = (hf_bits & UINT64_C(0x000fffffffffffff)) | (UINT64_C(1) << 52);
  uint64_t hf_mask = (UINT64_C(1) << hf_cut) - 1u;
  uint64_t hf_fraction = hf_sig & hf_mask;
  uint64_t hf_half = UINT64_C(1) << (hf_cut - 1u);
  uint64_t hf_distance = hf_fraction > hf_half ? hf_fraction - hf_half : hf_half - hf_fraction;
  if (hf_distance <= 32u) return 0;
  uint32_t hf_q = (uint32_t)(hf_sig >> hf_cut) + (uint32_t)(hf_fraction > hf_half);
  uint32_t hf_result = hf_e >= -126 ? ((uint32_t)(hf_e + 126) << 23) + hf_q : hf_q;
  if (hf_result >= 0x7f800000u) {
    (void)gmath_overflow(0);
  }
  else if (hf_result < 0x00800000u) {
    /* Both inputs are subnormal here, with the same 2^-149 unit. */
    uint64_t hf_exact_sum = (uint64_t)hf_a * hf_a + (uint64_t)hf_b * hf_b;
    if ((uint64_t)hf_result * hf_result != hf_exact_sum) (void)gmath_underflow(0);
  }
  else if (hf_bits >= gmath_bits(0x1p-126) && hf_bits <= gmath_bits(0x1.fffffep127)) {
    /* An exactly representable Float root makes every preceding operation
     * exact. This narrowing supplies IX for exact-Double/non-Float roots,
     * while its closed normal range excludes any incidental UF or OF. */
    volatile float hf_ignored = (float)hf_root;
    (void)hf_ignored;
  }
  else {
    /* Nearest min-normal/max-finite can straddle the mathematical boundary.
     * Do not narrow under the ambient mode and spuriously force UF/OF. */
    hf_inexact();
  }
  *hf_output = hf_result;
  return 1;
}
#endif

float gmath_hypotf(float x, float y) {
  uint32_t hf_x, hf_y;
  memcpy(&hf_x, &x, sizeof hf_x);
  memcpy(&hf_y, &y, sizeof hf_y);
  hf_x &= 0x7fffffffu;
  hf_y &= 0x7fffffffu;
  /* Signaling NaNs take priority even over infinity. Quiet NaNs do not. */
  if ((hf_x > 0x7f800000u && (hf_x & 0x00400000u) == 0) ||
      (hf_y > 0x7f800000u && (hf_y & 0x00400000u) == 0)) {
    (void)gmath_invalid();
    return hf_value(0x7fc00000u);
  }
  if (hf_x == 0x7f800000u || hf_y == 0x7f800000u) return hf_value(0x7f800000u);
  if (hf_x > 0x7f800000u || hf_y > 0x7f800000u) return hf_value(0x7fc00000u);
  uint32_t hf_a = hf_x > hf_y ? hf_x : hf_y;
  uint32_t hf_b = hf_x > hf_y ? hf_y : hf_x;
  if (hf_b == 0) return hf_value(hf_a);
  uint32_t hf_ma, hf_mb;
  int hf_ka, hf_kb;
  hf_normalize(hf_a, &hf_ma, &hf_ka);
  hf_normalize(hf_b, &hf_mb, &hf_kb);
  unsigned hf_gap = (unsigned)(hf_ka - hf_kb);
  if (hf_gap >= 13u) {
    /* Increment < Mb^2/(2Ma)*2^-26 ULP(a) < 1/4, strictly. */
    if (hf_a < 0x00800000u) (void)gmath_underflow(0);
    else hf_inexact();
    return hf_value(hf_a);
  }
#ifdef GMATH_HW_SQRT
  uint32_t hf_fast_result;
  if (hf_fast(hf_ma, hf_mb, hf_ka, hf_kb, hf_a, hf_b, &hf_fast_result)) {
    return hf_value(hf_fast_result);
  }
#endif
  uint64_t hf_aa = (uint64_t)hf_ma * hf_ma;
  uint64_t hf_bb = (uint64_t)hf_mb * hf_mb;
  hypotf_uint96 hf_s = hf_shift(hf_aa, 2u * hf_gap);
  uint64_t hf_before = hf_s.low;
  hf_s.low += hf_bb;
  hf_s.high += (uint32_t)(hf_s.low < hf_before);
  unsigned hf_length = hf_s.high != 0 ? 64u + hf_bitlen(hf_s.high) : hf_bitlen(hf_s.low);
  int hf_t = (int)((hf_length - 1u) / 2u) - 23;
  int hf_subnormal_grid = -149 - hf_kb;
  if (hf_t < hf_subnormal_grid) hf_t = hf_subnormal_grid;
  unsigned hf_twot = 2u * (unsigned)hf_t;
  uint64_t hf_targ = hf_right(hf_s, hf_twot);
  uint32_t hf_q = hf_isqrt48(hf_targ);
  uint64_t hf_mid = (uint64_t)(2u * hf_q + 1u) * (2u * hf_q + 1u);
  uint64_t hf_upper;
  unsigned hf_sticky;
  if (hf_t == 0) {
    hf_upper = hf_s.low << 2;
    hf_sticky = 0;
  }
  else {
    unsigned hf_cut = hf_twot - 2u;
    hf_upper = hf_right(hf_s, hf_cut);
    hf_sticky = (hf_s.low & ((UINT64_C(1) << hf_cut) - 1u)) != 0;
  }
  if (hf_upper > hf_mid || (hf_upper == hf_mid && (hf_sticky || (hf_q & 1u)))) ++hf_q;
  unsigned hf_qbits = hf_bitlen(hf_q);
  int hf_e = hf_kb + hf_t + (int)hf_qbits - 1;
  if (hf_e >= 128) {
    (void)gmath_overflow(0);
    return hf_value(0x7f800000u);
  }
  uint32_t hf_result;
  if (hf_e >= -126) {
    uint32_t hf_m = hf_qbits > 24 ? hf_q >> (hf_qbits - 24u) : hf_q << (24u - hf_qbits);
    hf_result = ((uint32_t)(hf_e + 127) << 23) | (hf_m & 0x007fffffu);
  }
  else {
    hf_result = hf_q; /* Here kb+t=-149, the subnormal spacing. */
  }
  hypotf_uint96 hf_square = hf_shift((uint64_t)hf_q * hf_q, hf_twot);
  unsigned hf_exact = hf_square.low == hf_s.low && hf_square.high == hf_s.high;
  if (!hf_exact) {
    if (hf_result < 0x00800000u) (void)gmath_underflow(0);
    else hf_inexact();
  }
  return hf_value(hf_result);
}
