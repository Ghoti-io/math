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
 * What the arbitrary-precision integer sources share: operand and buffer
 * checks, bit lengths, and the digit tables.  All of it is integer arithmetic
 * on 32-bit limbs.
 */

#ifndef GHOTI_IO_GMATH_SRC_BIGINT_INTERNAL_H
#define GHOTI_IO_GMATH_SRC_BIGINT_INTERNAL_H

#include <ghoti.io/math/macros.h>

#include <ghoti.io/math/bigint.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** The number of leading zero bits of a nonzero limb. */
static inline unsigned gmi_clz(uint32_t x) {
  unsigned n = 0;
  if (x <= 0x0000FFFFu) { n += 16; x <<= 16; }
  if (x <= 0x00FFFFFFu) { n += 8; x <<= 8; }
  if (x <= 0x0FFFFFFFu) { n += 4; x <<= 4; }
  if (x <= 0x3FFFFFFFu) { n += 2; x <<= 2; }
  if (x <= 0x7FFFFFFFu) { n += 1; }
  return n;
}

/** The bits of a canonical magnitude: 0 for zero. */
static inline uint64_t gmi_bits(const GMATH_Limb * limbs, size_t count) {
  if (count == 0) {
    return 0;
  }
  return (uint64_t) (count - 1) * 32u + (32u - gmi_clz(limbs[count - 1]));
}

/** Whether @p a is canonical (constant time). */
static inline bool gmi_canonical(GMATH_Int a) {
  if (a.count == 0) {
    return !a.negative;
  }
  if (a.limbs == NULL || a.count > SIZE_MAX / sizeof(GMATH_Limb)) {
    return false;
  }
  return a.limbs[a.count - 1] != 0;
}

/** Whether two byte ranges share a byte; an empty range shares none. */
static inline bool gmi_overlap(const void * p, size_t pn, const void * q, size_t qn) {
  if (p == NULL || q == NULL || pn == 0 || qn == 0) {
    return false;
  }
  uintptr_t a = (uintptr_t) p;
  uintptr_t b = (uintptr_t) q;
  return a < b + qn && b < a + pn;
}

/** The limbs needed for @p bits bits, saturating; bits may be 0. */
static inline uint64_t gmi_limbs_for(uint64_t bits) {
  return bits / 32u + (bits % 32u != 0);
}

/**
 * Check a result buffer: not NULL, at least @p need limbs, limbs present when
 * it has capacity, and sharing no byte with @p a, @p b or the scratch.
 */
static inline bool gmi_buf_ok(const GMATH_IntBuf * out, size_t need, GMATH_Int a, GMATH_Int b,
                              const GMATH_Limb * scratch, size_t scratch_n) {
  if (out == NULL || out->capacity < need || (out->capacity > 0 && out->limbs == NULL)) {
    return false;
  }
  if (out->capacity > SIZE_MAX / sizeof(GMATH_Limb)) {
    return false;
  }
  size_t ob = out->capacity * sizeof(GMATH_Limb);
  return !gmi_overlap(out->limbs, ob, a.limbs, a.count * sizeof(GMATH_Limb)) &&
         !gmi_overlap(out->limbs, ob, b.limbs, b.count * sizeof(GMATH_Limb)) &&
         !gmi_overlap(out->limbs, ob, scratch, scratch_n * sizeof(GMATH_Limb));
}

/** Write a canonical result: trims high zero limbs, and zero is not negative. */
static inline void gmi_finish(GMATH_IntBuf * out, size_t count, bool negative) {
  while (count > 0 && out->limbs[count - 1] == 0) {
    count--;
  }
  out->count = count;
  out->negative = count > 0 && negative;
}

/** The value of a digit character in radix 36, or 36 when it is not one. */
static inline unsigned gmi_digit(unsigned char c) {
  if (c >= '0' && c <= '9') {
    return (unsigned) (c - '0');
  }
  if (c >= 'a' && c <= 'z') {
    return (unsigned) (c - 'a') + 10u;
  }
  if (c >= 'A' && c <= 'Z') {
    return (unsigned) (c - 'A') + 10u;
  }
  return 36u;
}

/** log2(radix) when the radix is a power of two, else 0. */
static inline unsigned gmi_pow2_shift(unsigned radix) {
  switch (radix) {
  case 2: return 1;
  case 4: return 2;
  case 8: return 3;
  case 16: return 4;
  case 32: return 5;
  default: return 0;
  }
}

/**
 * The most digits of @p radix whose value always fits a limb below 2^32
 * (radix^k <= 2^32 - 1), and radix^k itself.
 */
static inline unsigned gmi_chunk_digits(unsigned radix, uint32_t * power) {
  uint64_t p = radix;
  unsigned k = 1;
  while (p * radix <= UINT32_MAX) {
    p *= radix;
    k++;
  }
  *power = (uint32_t) p;
  return k;
}

#endif /* GHOTI_IO_GMATH_SRC_BIGINT_INTERNAL_H */
