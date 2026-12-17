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
 * sum.h: an exact fixed-point accumulator.
 *
 * Bit 0 of word 0 weighs 2^-1074, and word i weighs 2^(32 i) times that.  A
 * finite double is its significand shifted to its place, at most 84 bits, so it
 * touches three words, each by less than 2^32, and no carry is propagated: the
 * words are signed 64-bit integers, so 2^30 additions fit before it has to be
 * (documentation/design.md, "Exact summation").
 */

#include <ghoti.io/math/macros.h>

#include <ghoti.io/math/sum.h>

#include <stdbool.h>
#include <string.h>

/* Additions between carry propagations: after one, a word below the top is
 * under 2^32, and 2^30 more additions keep it under 2^63. */
#define GMATH_SUM_PENDING_LIMIT (1u << 30)

#define GMATH_SUM_NAN 1u
#define GMATH_SUM_PLUS_INFINITY 2u
#define GMATH_SUM_MINUS_INFINITY 4u
#define GMATH_SUM_NOT_MINUS_ZERO 8u /* a value other than -0 has been added */

/* Leave every word below the top in [0, 2^32); the top holds the sign. */
static void gmath_sum_propagate(int64_t * word) {
  int64_t carry = 0;
  for (int i = 0; i < GMATH_SUM_WORDS - 1; ++i) {
    int64_t v = word[i] + carry;
    uint32_t low = (uint32_t) v;
    carry = (v - (int64_t) low) / INT64_C(4294967296);
    word[i] = (int64_t) low;
  }
  word[GMATH_SUM_WORDS - 1] += carry;
}

GMATH_Result gmath_sum_init(GMATH_Sum * sum) {
  if (sum == NULL) {
    return GMATH_ERR_INVALID;
  }
  memset(sum, 0, sizeof *sum);
  return GMATH_OK;
}

GMATH_Result gmath_sum_add(GMATH_Sum * sum, double x) {
  if (sum == NULL) {
    return GMATH_ERR_INVALID;
  }
  uint64_t bits;
  memcpy(&bits, &x, sizeof bits);
  unsigned biased = (unsigned) (bits >> 52) & 0x7ffu;
  uint64_t frac = bits & 0x000fffffffffffffull;
  bool negative = (bits >> 63) != 0;
  if (biased == 0x7ffu) {
    sum->seen |= GMATH_SUM_NOT_MINUS_ZERO |
                 (frac != 0 ? GMATH_SUM_NAN
                  : negative ? GMATH_SUM_MINUS_INFINITY
                             : GMATH_SUM_PLUS_INFINITY);
    return GMATH_OK;
  }
  if (bits != 0x8000000000000000ull) {
    sum->seen |= GMATH_SUM_NOT_MINUS_ZERO;
  }
  uint64_t m = biased == 0 ? frac : (frac | ((uint64_t) 1 << 52));
  unsigned position = biased == 0 ? 0u : biased - 1u;
  unsigned i = position / 32u;
  unsigned shift = position % 32u;
  uint64_t low = m << shift;
  uint64_t high = shift == 0 ? 0u : m >> (64u - shift);
  int64_t part0 = (int64_t) (low & 0xffffffffu);
  int64_t part1 = (int64_t) (low >> 32);
  int64_t part2 = (int64_t) high;
  if (negative) {
    part0 = -part0;
    part1 = -part1;
    part2 = -part2;
  }
  sum->word[i] += part0;
  sum->word[i + 1] += part1;
  sum->word[i + 2] += part2;
  if (++sum->pending >= GMATH_SUM_PENDING_LIMIT) {
    gmath_sum_propagate(sum->word);
    sum->pending = 0;
  }
  return GMATH_OK;
}

/* The 64 bits of the propagated words from bit `from` up. */
static uint64_t gmath_sum_bits(const int64_t * word, unsigned from) {
  unsigned i = from / 32u;
  unsigned shift = from % 32u;
  uint64_t w0 = i < GMATH_SUM_WORDS ? (uint64_t) word[i] : 0u;
  uint64_t w1 = i + 1 < GMATH_SUM_WORDS ? (uint64_t) word[i + 1] : 0u;
  uint64_t w2 = i + 2 < GMATH_SUM_WORDS ? (uint64_t) word[i + 2] : 0u;
  uint64_t low = w0 | (w1 << 32);
  return shift == 0 ? low : (low >> shift) | (w2 << (64u - shift));
}

GMATH_Result gmath_sum_result(const GMATH_Sum * sum, double * out) {
  if (sum == NULL || out == NULL) {
    return GMATH_ERR_INVALID;
  }
  uint64_t bits;
  uint32_t infinities =
      sum->seen & (GMATH_SUM_PLUS_INFINITY | GMATH_SUM_MINUS_INFINITY);
  if ((sum->seen & GMATH_SUM_NAN) != 0 ||
      infinities == (GMATH_SUM_PLUS_INFINITY | GMATH_SUM_MINUS_INFINITY)) {
    bits = 0x7ff8000000000000ull;
  } else if (infinities != 0) {
    bits = infinities == GMATH_SUM_PLUS_INFINITY ? 0x7ff0000000000000ull
                                                 : 0xfff0000000000000ull;
  } else {
    int64_t word[GMATH_SUM_WORDS];
    memcpy(word, sum->word, sizeof word);
    gmath_sum_propagate(word);
    uint64_t sign = 0;
    if (word[GMATH_SUM_WORDS - 1] < 0) {
      sign = 0x8000000000000000ull;
      for (int i = 0; i < GMATH_SUM_WORDS; ++i) {
        word[i] = -word[i];
      }
      gmath_sum_propagate(word);
    }
    int top = GMATH_SUM_WORDS - 1;
    while (top >= 0 && word[top] == 0) {
      top--;
    }
    if (top < 0) {
      bits = (sum->seen & GMATH_SUM_NOT_MINUS_ZERO) != 0 ? 0u
                                                        : 0x8000000000000000ull;
    } else {
      unsigned h = 32u * (unsigned) top; /* the leading bit's place */
      for (uint64_t t = (uint64_t) word[top] >> 1; t != 0; t >>= 1) {
        h++;
      }
      if (h <= 52) {
        /* Exact: a subnormal or a number of the lowest binade, which is its
         * own encoding. */
        bits = gmath_sum_bits(word, 0);
      } else {
        unsigned drop = h - 52;
        uint64_t mantissa = gmath_sum_bits(word, drop) & 0x001fffffffffffffull;
        bool guard = (gmath_sum_bits(word, drop - 1) & 1u) != 0;
        bool sticky = false;
        unsigned below = drop - 1; /* bits under the guard */
        for (unsigned i = 0; i < below / 32u; ++i) {
          sticky = sticky || word[i] != 0;
        }
        if (below % 32u != 0) {
          sticky = sticky || ((uint64_t) word[below / 32u] &
                              (((uint64_t) 1 << (below % 32u)) - 1u)) != 0;
        }
        if (guard && (sticky || (mantissa & 1u) != 0)) {
          mantissa++;
        }
        /* The leading bit adds one to the exponent field, and so does a carry
         * out of the significand. */
        uint64_t field = drop;
        if (mantissa == (uint64_t) 1 << 53) {
          mantissa >>= 1;
          field++;
        }
        bits = field >= 0x7feu ? 0x7ff0000000000000ull
                               : (field << 52) + mantissa;
      }
      bits |= sign;
    }
  }
  memcpy(out, &bits, sizeof bits);
  return GMATH_OK;
}
