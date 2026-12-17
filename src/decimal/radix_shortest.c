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
 * gmath_radix_shortest: the shortest digits in radix 2 to 36 that round back to
 * a double, in integer arithmetic only.
 *
 * The free-format method of Steele and White, as Burger and Dybvig state it:
 * with r / s the value, mm / s and mp / s the distances to the midpoints below
 * and above it, and r / s scaled into [0, 1) by a power of the radix, digits
 * are taken one at a time from r * radix / s until the digits so far, or those
 * with the last raised by one, lie inside the midpoints.  Written from that
 * description and the oracle's results; no implementation's source was read.
 * The midpoints are inside when the significand is even (a tie rounds to it).
 * Of two candidates equally near, the one that forms an even integer is taken:
 * in an odd radix its parity is that of the digit sum, not of the last digit
 * (documentation/design.md, "Shortest digits in any radix").
 */

#include <ghoti.io/math/macros.h>

#include <ghoti.io/math/decimal.h>

#include "bignum.h"

#include <string.h>

/* floor(65536 / log2(radix)), from radix 2; only an estimate, corrected below,
 * so it decides the time and not the result. */
static const uint32_t gmath_log_radix[35] = {
    65536, 41348, 32768, 28224, 25352, 23344, 21845, 20674, 19728,
    18944, 18280, 17710, 17212, 16774, 16384, 16033, 15716, 15427,
    15163, 14920, 14696, 14487, 14293, 14112, 13942, 13782, 13632,
    13490, 13355, 13228, 13107, 12991, 12881, 12776, 12676};

static bool gmath_big_scale_radix(gmath_big * a, unsigned radix, int power) {
  for (; power > 0; --power) {
    if (!gmath_big_mul_add_u32(a, radix, 0)) {
      return false;
    }
  }
  return true;
}

/* -1, 0 or 1 as a + b <, ==, > c. */
static bool gmath_big_sum_cmp(const gmath_big * a, const gmath_big * b,
                              const gmath_big * c, int * result) {
  gmath_big t = *a;
  if (!gmath_big_add(&t, b)) {
    return false;
  }
  *result = gmath_big_cmp(&t, c);
  return true;
}

GMATH_Result gmath_radix_shortest(double x, unsigned radix,
                                  GMATH_RadixDigits * out) {
  uint64_t bits;
  memcpy(&bits, &x, sizeof bits);
  unsigned biased = (unsigned) ((bits >> 52) & 0x7ffu);
  uint64_t frac = bits & 0x000fffffffffffffull;
  if (out == NULL || biased == 0x7ffu || radix < 2 || radix > 36) {
    return GMATH_ERR_INVALID;
  }
  GMATH_RadixDigits d;
  memset(&d, 0, sizeof d);
  d.negative = (bits >> 63) != 0;
  if (biased == 0 && frac == 0) {
    d.digits[0] = '0';
    d.length = 1;
    *out = d;
    return GMATH_OK;
  }
  uint64_t m = biased == 0 ? frac : (frac | ((uint64_t) 1 << 52));
  int e = biased == 0 ? -1074 : (int) biased - 1075;
  bool inclusive = (m & 1u) == 0;
  bool closer_below = frac == 0 && biased > 1;

  /* The value and the midpoint distances in units of 2^(e - 2). */
  int f = e - 2;
  gmath_big r;
  gmath_big s;
  gmath_big mp;
  gmath_big mm;
  gmath_big_set_u64(&r, 4u * m);
  gmath_big_set_u64(&s, 1u);
  gmath_big_set_u64(&mp, 2u);
  gmath_big_set_u64(&mm, closer_below ? 1u : 2u);
  if (f >= 0) {
    if (!gmath_big_shl(&r, (size_t) f) || !gmath_big_shl(&mp, (size_t) f) ||
        !gmath_big_shl(&mm, (size_t) f)) {
      return GMATH_ERR_INTERNAL;
    }
  } else if (!gmath_big_shl(&s, (size_t) -f)) {
    return GMATH_ERR_INTERNAL;
  }

  /* k with the upper midpoint just below radix^k (or at it, when it is
   * excluded): estimate from the binary exponent, then correct. */
  int bitlen = 0;
  for (uint64_t t = m; t != 0; t >>= 1) {
    bitlen++;
  }
  int64_t prod = (int64_t) (bitlen - 1 + e) * gmath_log_radix[radix - 2];
  int k = (int) (prod >= 0 ? prod / 65536 : -((-prod + 65535) / 65536));
  if (k >= 0) {
    if (!gmath_big_scale_radix(&s, radix, k)) {
      return GMATH_ERR_INTERNAL;
    }
  } else if (!gmath_big_scale_radix(&r, radix, -k) ||
             !gmath_big_scale_radix(&mp, radix, -k) ||
             !gmath_big_scale_radix(&mm, radix, -k)) {
    return GMATH_ERR_INTERNAL;
  }
  int c = 0;
  for (;;) { /* too small */
    if (!gmath_big_sum_cmp(&r, &mp, &s, &c)) {
      return GMATH_ERR_INTERNAL;
    }
    if (!(inclusive ? c >= 0 : c > 0)) {
      break;
    }
    if (!gmath_big_mul_add_u32(&s, radix, 0)) {
      return GMATH_ERR_INTERNAL;
    }
    k++;
  }
  for (;;) { /* too big */
    gmath_big high = r;
    if (!gmath_big_add(&high, &mp) || !gmath_big_mul_add_u32(&high, radix, 0)) {
      return GMATH_ERR_INTERNAL;
    }
    c = gmath_big_cmp(&high, &s);
    if (!(inclusive ? c < 0 : c <= 0)) {
      break;
    }
    if (!gmath_big_mul_add_u32(&r, radix, 0) ||
        !gmath_big_mul_add_u32(&mp, radix, 0) ||
        !gmath_big_mul_add_u32(&mm, radix, 0)) {
      return GMATH_ERR_INTERNAL;
    }
    k--;
  }

  static const char alphabet[37] = "0123456789abcdefghijklmnopqrstuvwxyz";
  unsigned parity = 0; /* of the integer the digits so far form */
  size_t n = 0;
  gmath_big scratch;
  for (;;) {
    if (n == GMATH_RADIX_SHORTEST_MAX_DIGITS ||
        !gmath_big_mul_add_u32(&r, radix, 0) ||
        !gmath_big_mul_add_u32(&mp, radix, 0) ||
        !gmath_big_mul_add_u32(&mm, radix, 0)) {
      return GMATH_ERR_INTERNAL;
    }
    uint64_t q = 0;
    if (!gmath_big_divmod_small_quotient(&r, &s, &scratch, &q) || q >= radix) {
      return GMATH_ERR_INTERNAL;
    }
    unsigned digit = (unsigned) q;
    c = gmath_big_cmp(&r, &mm);
    bool low = inclusive ? c <= 0 : c < 0; /* the digits so far will do */
    if (!gmath_big_sum_cmp(&r, &mp, &s, &c)) {
      return GMATH_ERR_INTERNAL;
    }
    bool high = inclusive ? c >= 0 : c > 0; /* with the last one raised */
    unsigned with_digit = (radix & 1u) != 0 ? (parity ^ digit) & 1u : digit & 1u;
    if (low || high) {
      bool up = high;
      if (low && high) {
        if (!gmath_big_sum_cmp(&r, &r, &s, &c)) {
          return GMATH_ERR_INTERNAL;
        }
        up = c > 0 || (c == 0 && with_digit != 0);
      }
      if (up && ++digit >= radix) {
        return GMATH_ERR_INTERNAL; /* a shorter candidate would have ended it */
      }
      d.digits[n++] = alphabet[digit];
      break;
    }
    d.digits[n++] = alphabet[digit];
    parity = with_digit;
  }
  d.length = n;
  d.exponent = k - (int) n;
  *out = d;
  return GMATH_OK;
}
