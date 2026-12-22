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
 * A 64-bit integer times a power of ten, from a 128-bit table: the fast tier of
 * both decimal conversions for any exponent.
 *
 * With n of exactly 64 bits and T the table's entry for t, 10^t = (T + d) 2^b
 * with 0 <= d < 1, so n 10^t / 2^b is P + n d with P = n T a 192-bit integer and
 * 0 <= n d < 2^64.  The caller wants floor(n 10^t / 2^(b + j)) for a j of 129 to
 * 191, and how what is below compares with nothing and with one half.  Adding
 * less than 2^64 to P changes none of that unless a carry passes bit 64 and runs
 * through every bit up to j - 1, which needs all of those to be ones.  Then, and
 * only then, the table cannot decide.  So an answer given is exact; there is no
 * error to allow for later.
 *
 * That happens within 2^-62 or so of a boundary from below: about one input in
 * 2^62, and every input that meets a boundary exactly.  For 0 <= t <= 55 the
 * entry is exact and nothing is undecided.  For t < 0 the product can be a whole
 * number of halves only if 5^-t divides n, so -t <= 27; then
 * n 10^t / 2^b = (n / 5^-t) 2^(t - b) with t - b >= 129 is a multiple of 2^128, the
 * next one above P, which settles it (0.5 and 12.25 come this way).  Anything
 * else is "undecided" and the caller divides big integers.
 */

#ifndef GHOTI_IO_GMATH_SRC_DECIMAL_SCALED_H
#define GHOTI_IO_GMATH_SRC_DECIMAL_SCALED_H

#include <ghoti.io/math/macros.h>

#include "pow10_table.h"

#include <stdbool.h>
#include <stdint.h>

/* The powers whose entry is exact: 5^55 < 2^128 < 5^56. */
#define GMATH_POW10_EXACT 55

/* The largest k with 5^k < 2^64. */
#define GMATH_POW5_MAX 27

/** 5^@p k for k <= GMATH_POW5_MAX. */
static inline uint64_t gmath_pow5_64(int k) {
  uint64_t p = 1;
  for (uint64_t base = 5; k != 0; k >>= 1, base *= base) {
    if ((k & 1) != 0) {
      p *= base;
    }
  }
  return p;
}

/** b, where 10^t = (T + d) 2^b: floor(t log2 10) - 127.  The generator checks it for every t. */
static inline int gmath_pow10_exponent(int t) {
  /* 1200 * 2^16 keeps the shifted number positive. */
  return (int) (((int32_t) t * 217706 + ((int32_t) 1200 << 16)) >> 16) - 1200 - 127;
}

/** a * b, by 32-bit halves: no 128-bit type, which 32-bit targets lack. */
static inline uint64_t gmath_mul_64(uint64_t a, uint64_t b, uint64_t * low) {
  uint64_t a0 = (uint32_t) a, a1 = a >> 32, b0 = (uint32_t) b, b1 = b >> 32;
  uint64_t p00 = a0 * b0, p01 = a0 * b1, p10 = a1 * b0;
  uint64_t mid = (p00 >> 32) + (uint32_t) p01 + (uint32_t) p10;
  *low = (mid << 32) | (uint32_t) p00;
  return a1 * b1 + (p01 >> 32) + (p10 >> 32) + (mid >> 32);
}

/** The zero bits above the leading one of @p v, which is not zero. */
static inline int gmath_leading_zeros_64(uint64_t v) {
  int n = 0;
  for (int step = 32; step != 0; step >>= 1) {
    if ((v >> (64 - step)) == 0) {
      v <<= step;
      n += step;
    }
  }
  return n;
}

/**
 * floor(@p n * 10^@p t / 2^(b + @p j)) for n of 64 bits and 129 <= j <= 191.
 *
 * @param rest Whether anything is left below it.
 * @param half What is left against one half: -1, 0 or 1.
 * @return false when the table cannot decide; nothing is written.
 */
static inline bool gmath_pow10_floor(uint64_t n, int t, int j, uint64_t * q, bool * rest,
                                     int * half) {
  if (t < GMATH_POW10_LOW || t > GMATH_POW10_HIGH || j < 129 || j > 191) {
    return false;
  }
  const uint64_t * power = gmath_pow10_128[t - GMATH_POW10_LOW];
  uint64_t p0;
  uint64_t p1;
  uint64_t p2 = gmath_mul_64(n, power[0], &p1);
  uint64_t carry = gmath_mul_64(n, power[1], &p0);
  p1 += carry;
  p2 += p1 < carry ? 1u : 0u;
  bool exact = t >= 0 && t <= GMATH_POW10_EXACT;
  int shift = j - 128;
  uint64_t below_half = ((uint64_t) 1 << (shift - 1)) - 1u; /* the bits of p2 under the half bit */
  if (!exact && p1 == UINT64_MAX && (p2 & below_half) == below_half) {
    if (t >= 0 || t < -GMATH_POW5_MAX || n % gmath_pow5_64(-t) != 0) {
      return false;
    }
    p2++; /* below 2^64: the product is below 2^192 */
    p1 = 0;
    p0 = 0;
    exact = true;
  }
  bool half_bit = ((p2 >> (shift - 1)) & 1u) != 0;
  bool below = !exact || (p2 & below_half) != 0 || p1 != 0 || p0 != 0;
  *q = p2 >> shift;
  *rest = half_bit || below;
  *half = half_bit ? (below ? 1 : 0) : -1;
  return true;
}

#endif /* GHOTI_IO_GMATH_SRC_DECIMAL_SCALED_H */
