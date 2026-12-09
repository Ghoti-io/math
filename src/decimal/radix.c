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
 * gmath_radix_to_double and gmath_radix_parse: an integer written in radix 2
 * to 36, rounded to the nearest double, ties to even (documentation/design.md,
 * "Non-decimal integer text").
 *
 * The digits are read by Horner's rule, k at a time where radix^k is the
 * largest power below 2^32, into an integer of 34 32-bit limbs.  Before each
 * step the value is below 2^1024, so after it the value is below 2^1056 plus
 * one chunk, which fits.  Once the value is 2^1024 or more it is infinity
 * whatever follows (a digit only multiplies by the radix and adds), so the
 * remaining digits are only checked.  Below that, the top 53 bits are rounded
 * once with the next bit and a flag for any lower nonzero bit.
 */

#include <ghoti.io/math/macros.h>

#include <ghoti.io/math/decimal.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define RADIX_LIMBS 34u

static double positive_infinity(void) {
  uint64_t word = UINT64_C(0x7FF0000000000000);
  double d;
  memcpy(&d, &word, sizeof d);
  return d;
}

/* The value of an ASCII digit, or 36 for a character that is not one. */
static unsigned digit_value(unsigned char c) {
  if (c >= '0' && c <= '9') {
    return (unsigned)(c - '0');
  }
  if (c >= 'a' && c <= 'z') {
    return (unsigned)(c - 'a') + 10u;
  }
  if (c >= 'A' && c <= 'Z') {
    return (unsigned)(c - 'A') + 10u;
  }
  return 36u;
}

typedef struct {
  uint32_t limb[RADIX_LIMBS];
  size_t count;     /* limbs in use; no zero top limb */
  bool infinite;    /* the value has reached 2^1024 */
} RadixValue;

/* value = value * mul + add, for mul <= 2^32 - 1 and the value below 2^1024. */
static void mul_add(RadixValue * v, uint32_t mul, uint32_t add) {
  uint64_t carry = add;
  for (size_t i = 0; i < v->count; i++) {
    uint64_t t = (uint64_t)v->limb[i] * mul + carry;
    v->limb[i] = (uint32_t)t;
    carry = t >> 32;
  }
  if (carry != 0) {
    v->limb[v->count++] = (uint32_t)carry;
  }
  /* 2^1024 or more: limb 32 (bit 1024) or above is nonzero. */
  if (v->count > 32u) {
    v->infinite = true;
  }
}

/* Round the value to a double; it is below 2^1024 and not infinite. */
static double round_value(const RadixValue * v, unsigned * flags) {
  if (v->count == 0) {
    *flags = 0;
    return 0.0;
  }
  uint32_t top = v->limb[v->count - 1];
  unsigned lead = 0;
  while ((top & 0x80000000u) == 0) {
    top <<= 1;
    lead++;
  }
  uint64_t bits = (uint64_t)v->count * 32u - lead; /* 1 to 1024 */
  /* The bit at position p, counting from 0 at the bottom. */
#define BIT_AT(p) ((v->limb[(p) / 32u] >> ((p) % 32u)) & 1u)
  uint64_t mant = 0;
  bool guard = false;
  bool sticky = false;
  uint64_t shift = 0; /* the value is mant * 2^shift before rounding */
  if (bits <= 53u) {
    for (size_t i = v->count; i-- > 0;) {
      mant = (mant << 32) | v->limb[i];
    }
  } else {
    shift = bits - 53u;
    for (uint64_t p = bits; p-- > shift;) {
      mant = (mant << 1) | BIT_AT(p);
    }
    guard = BIT_AT(shift - 1u) != 0;
    uint64_t below = shift - 1u; /* bits 0 .. below-1 */
    for (uint64_t i = 0; i < below / 32u && !sticky; i++) {
      sticky = v->limb[i] != 0;
    }
    if (!sticky && below % 32u != 0) {
      sticky = (v->limb[below / 32u] & ((UINT32_C(1) << (below % 32u)) - 1u)) != 0;
    }
  }
#undef BIT_AT
  unsigned fl = (guard || sticky) ? GMATH_DECIMAL_INEXACT : 0u;
  if (guard && (sticky || (mant & 1u) != 0)) {
    mant++;
    if (mant == (UINT64_C(1) << 53)) {
      mant >>= 1;
      shift++;
    }
  }
  /* mant * 2^shift with mant below 2^53: the exponent of the leading bit. */
  unsigned mlead = 0;
  for (uint64_t m = mant; m > 1u; m >>= 1) {
    mlead++;
  }
  uint64_t e = mlead + shift; /* the value is in [2^e, 2^(e+1)) */
  if (e >= 1024u) {
    *flags = GMATH_DECIMAL_OVERFLOW | GMATH_DECIMAL_INEXACT;
    return positive_infinity();
  }
  uint64_t word = ((e + 1023u) << 52) | ((mant << (52u - mlead)) & ((UINT64_C(1) << 52) - 1u));
  double d;
  memcpy(&d, &word, sizeof d);
  *flags = fl;
  return d;
}

/* The largest k with radix^k <= 2^32 - 1, and radix^k. */
static unsigned chunk_digits(unsigned radix, uint32_t * power) {
  uint64_t p = radix;
  unsigned k = 1;
  while (p * radix <= UINT32_MAX) {
    p *= radix;
    k++;
  }
  *power = (uint32_t)p;
  return k;
}

/* Read @p length digits into @p v, checking each.  Returns false at the
   first character that is not a digit of the radix. */
static bool read_digits(const char * digits, size_t length, unsigned radix, RadixValue * v) {
  uint32_t full_power;
  unsigned k = chunk_digits(radix, &full_power);
  v->count = 0;
  v->infinite = false;
  size_t i = 0;
  while (i < length) {
    size_t n = length - i < k ? length - i : k;
    uint32_t chunk = 0;
    uint32_t power = 1;
    for (size_t j = 0; j < n; j++) {
      unsigned d = digit_value((unsigned char)digits[i + j]);
      if (d >= radix) {
        return false;
      }
      chunk = chunk * radix + d;
      power *= radix;
    }
    if (!v->infinite) {
      mul_add(v, n == k ? full_power : power, chunk);
    }
    i += n;
  }
  return true;
}

GMATH_API GMATH_Result gmath_radix_to_double(const char * digits, size_t length,
                                             unsigned radix, double * out,
                                             unsigned * flags) {
  if (out == NULL || length == 0 || digits == NULL || radix < 2u || radix > 36u) {
    return GMATH_ERR_INVALID;
  }
  RadixValue v;
  if (!read_digits(digits, length, radix, &v)) {
    return GMATH_ERR_INVALID;
  }
  unsigned fl;
  double d;
  if (v.infinite) {
    fl = GMATH_DECIMAL_OVERFLOW | GMATH_DECIMAL_INEXACT;
    d = positive_infinity();
  } else {
    d = round_value(&v, &fl);
  }
  *out = d;
  if (flags != NULL) {
    *flags = fl;
  }
  return GMATH_OK;
}

GMATH_API GMATH_Result gmath_radix_parse(const char * text, size_t length,
                                         unsigned radix, double * out,
                                         size_t * consumed, unsigned * flags) {
  if (out == NULL || (text == NULL && length != 0) || radix < 2u || radix > 36u) {
    return GMATH_ERR_INVALID;
  }
  size_t n = 0;
  while (n < length && digit_value((unsigned char)text[n]) < radix) {
    n++;
  }
  if (n == 0) {
    return GMATH_ERR_FORMAT;
  }
  GMATH_Result r = gmath_radix_to_double(text, n, radix, out, flags);
  if (r == GMATH_OK && consumed != NULL) {
    *consumed = n;
  }
  return r;
}
