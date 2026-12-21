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
 * @file hypot_n.c
 *
 * The exact sum of squares of sum.h and its correctly rounded square root.
 */

#include <ghoti.io/math/sum.h>

#include <stdbool.h>
#include <stddef.h>

#include <string.h>

enum { SEEN_NAN = 1u, SEEN_INFINITY = 2u };

GMATH_Result gmath_hypot_init(GMATH_Hypot * hypot) {
  if (hypot == NULL) {
    return GMATH_ERR_INVALID;
  }
  memset(hypot, 0, sizeof *hypot);
  return GMATH_OK;
}

/* Add v * 2^(32 * at) and carry. */
static void add_at(GMATH_Hypot * h, size_t at, uint64_t v) {
  while (v != 0 && at < GMATH_HYPOT_WORDS) {
    v += h->word[at];
    h->word[at] = (uint32_t) v;
    v >>= 32;
    at++;
  }
}

GMATH_Result gmath_hypot_add(GMATH_Hypot * hypot, double x) {
  if (hypot == NULL) {
    return GMATH_ERR_INVALID;
  }
  uint64_t bits;
  memcpy(&bits, &x, sizeof bits);
  unsigned exponent = (unsigned) (bits >> 52) & 0x7FFu;
  uint64_t m = bits & ((UINT64_C(1) << 52) - 1u);
  if (exponent == 0x7FFu) {
    hypot->seen |= m != 0 ? SEEN_NAN : SEEN_INFINITY;
    return GMATH_OK;
  }
  if (exponent != 0) {
    m |= UINT64_C(1) << 52;
    exponent--;
  }
  if (m == 0) {
    return GMATH_OK;
  }
  /* |x| = m * 2^exponent units of 2^-1074, so x^2 is m^2 * 2^(2 exponent). */
  uint64_t lo = m & 0xFFFFFFFFu;
  uint64_t hi = m >> 32; /* below 2^21 */
  uint32_t square[4];
  uint64_t t = lo * lo;
  square[0] = (uint32_t) t;
  t = (t >> 32) + 2u * (lo * hi); /* 2 lo hi is below 2^54 */
  square[1] = (uint32_t) t;
  t = (t >> 32) + hi * hi;
  square[2] = (uint32_t) t;
  square[3] = (uint32_t) (t >> 32);
  unsigned at = 2u * exponent;
  unsigned shift = at % 32u;
  for (unsigned i = 0; i < 4; i++) {
    add_at(hypot, at / 32u + i, (uint64_t) square[i] << shift);
  }
  return GMATH_OK;
}

/* The 64 bits of the number from bit `at` up. */
static uint64_t bits_from(const GMATH_Hypot * h, size_t at) {
  size_t word = at / 32u;
  unsigned shift = (unsigned) (at % 32u);
  uint32_t part[3];
  for (size_t i = 0; i < 3; i++) {
    part[i] = word + i < GMATH_HYPOT_WORDS ? h->word[word + i] : 0;
  }
  uint64_t v = ((uint64_t) part[1] << 32 | part[0]) >> shift;
  if (shift != 0) {
    v |= (uint64_t) part[2] << (64u - shift);
  }
  return v;
}

/* a * a as two words. */
static void square_of(uint64_t a, uint64_t * high, uint64_t * low) {
  uint64_t l = a & 0xFFFFFFFFu;
  uint64_t h = a >> 32;
  uint64_t cross = l * h;
  uint64_t ll = l * l;
  uint64_t middle = (ll >> 32) + 2u * (cross & 0xFFFFFFFFu);
  *low = (middle << 32) | (ll & 0xFFFFFFFFu);
  *high = h * h + 2u * (cross >> 32) + (middle >> 32);
}

/* floor(sqrt(m)) for m = high:low below 2^108, and whether it is inexact. */
static uint64_t root_of(uint64_t high, uint64_t low, bool * inexact, bool * above_half) {
  uint64_t q = 0;
  for (int bit = 53; bit >= 0; bit--) {
    uint64_t try = q | (UINT64_C(1) << bit);
    uint64_t h, l;
    square_of(try, &h, &l);
    if (h < high || (h == high && l <= low)) {
      q = try;
    }
  }
  uint64_t h, l;
  square_of(q, &h, &l);
  uint64_t rest_low = low - l;
  uint64_t rest_high = high - h - (low < l ? 1u : 0u);
  *inexact = rest_high != 0 || rest_low != 0;
  /* sqrt(m) > q + 1/2 exactly when the remainder is above q. */
  *above_half = rest_high != 0 || rest_low > q;
  return q;
}

GMATH_Result gmath_hypot_result(const GMATH_Hypot * hypot, double * out) {
  if (hypot == NULL || out == NULL) {
    return GMATH_ERR_INVALID;
  }
  uint64_t result = 0;
  if ((hypot->seen & SEEN_INFINITY) != 0) {
    result = UINT64_C(0x7FF) << 52;
  } else if ((hypot->seen & SEEN_NAN) != 0) {
    result = UINT64_C(0x7FF8) << 48;
  } else {
    size_t top = GMATH_HYPOT_WORDS;
    while (top > 0 && hypot->word[top - 1] == 0) {
      top--;
    }
    size_t length = 0;
    if (top > 0) {
      uint32_t w = hypot->word[top - 1];
      length = (top - 1) * 32u;
      while (w != 0) {
        w >>= 1;
        length++;
      }
    }
    bool inexact, above_half;
    if (length <= 106) {
      /* Below 2^53 units: the nearest integer root is the bit pattern. */
      uint64_t q = root_of(bits_from(hypot, 64), bits_from(hypot, 0), &inexact, &above_half);
      result = q + (above_half ? 1u : 0u);
    } else {
      /* An even shift leaving 107 or 108 bits, so that the root has 54. */
      size_t shift = (length - 107u) & ~(size_t) 1u;
      bool sticky = false;
      for (size_t i = 0; i < shift / 32u; i++) {
        sticky = sticky || hypot->word[i] != 0;
      }
      if (shift % 32u != 0) {
        sticky = sticky || (hypot->word[shift / 32u] & ((UINT32_C(1) << (shift % 32u)) - 1u)) != 0;
      }
      uint64_t q = root_of(bits_from(hypot, shift + 64u), bits_from(hypot, shift), &inexact, &above_half);
      uint64_t k = q >> 1;
      if ((q & 1u) != 0 && (sticky || inexact || (k & 1u) != 0)) {
        k++;
      }
      /* k * 2^(shift/2 + 1) units, k in [2^52, 2^53]: a carry out of the
       * significand moves the exponent up by itself. */
      uint64_t scale = shift / 2u + 1u;
      result = (scale << 52) + k; /* scale is below 2^12 */
      if (result > UINT64_C(0x7FF) << 52) {
        result = UINT64_C(0x7FF) << 52;
      }
    }
  }
  memcpy(out, &result, sizeof result);
  return GMATH_OK;
}
