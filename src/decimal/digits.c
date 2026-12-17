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
 * gmath_decimal_round_fraction and gmath_decimal_round_significant: a double's
 * exact value written to a given number of digits.
 *
 * Every finite double is a decimal of finitely many digits: m * 2^e is the
 * integer m << e when e >= 0, and m * 5^-e / 10^-e when e < 0.  The integer is
 * formed exactly (at most 2,547 bits), written out in decimal, and the digit
 * string is rounded at the place asked for.  A tie is then visible as it is: the
 * dropped digits are a 5 followed by zeros.  Nothing is approximated, so there
 * is one path and no fallback (documentation/design.md, "Fixed-count decimal
 * digits").
 */

#include <ghoti.io/math/macros.h>

#include <ghoti.io/math/decimal.h>

#include "bignum.h"

#include <string.h>

/* The exact value of the smallest subnormal has 751 significant digits, and no
 * double has more than 767. */
#define GMATH_EXACT_DIGITS 800
#define GMATH_EXACT_CHUNKS 90

typedef struct {
  char digits[GMATH_EXACT_DIGITS]; /* no leading zero */
  int length;                      /* 0 for the value zero */
  int point;                       /* digits after the decimal point */
} gmath_exact;

/* The exact decimal of the finite magnitude whose bits are given. */
static bool gmath_exact_of(uint64_t bits, gmath_exact * out) {
  unsigned biased = (unsigned) ((bits >> 52) & 0x7ffu);
  uint64_t frac = bits & 0x000fffffffffffffull;
  uint64_t m = biased == 0 ? frac : (frac | ((uint64_t) 1 << 52));
  int e = biased == 0 ? -1074 : (int) biased - 1075;
  out->length = 0;
  out->point = 0;
  if (m == 0) {
    return true;
  }
  gmath_big n;
  gmath_big_set_u64(&n, m);
  if (e >= 0) {
    if (!gmath_big_shl(&n, (size_t) e)) {
      return false;
    }
  } else {
    out->point = -e;
    int k = -e;
    for (; k >= 13; k -= 13) {
      if (!gmath_big_mul_add_u32(&n, 1220703125u, 0)) { /* 5^13 */
        return false;
      }
    }
    for (; k > 0; --k) {
      if (!gmath_big_mul_add_u32(&n, 5u, 0)) {
        return false;
      }
    }
  }
  uint32_t chunk[GMATH_EXACT_CHUNKS];
  int chunks = 0;
  while (!gmath_big_is_zero(&n)) {
    if (chunks == GMATH_EXACT_CHUNKS) {
      return false;
    }
    chunk[chunks++] = gmath_big_div_u32(&n, 1000000000u);
  }
  int length = 0;
  for (int i = chunks; i-- > 0;) {
    char nine[9];
    uint32_t v = chunk[i];
    for (int j = 9; j-- > 0;) {
      nine[j] = (char) ('0' + (int) (v % 10u));
      v /= 10u;
    }
    for (int j = 0; j < 9; ++j) {
      if (length == 0 && nine[j] == '0') {
        continue;
      }
      if (length == GMATH_EXACT_DIGITS) {
        return false;
      }
      out->digits[length++] = nine[j];
    }
  }
  out->length = length;
  return true;
}

/*
 * Whether the digits after the first `keep` of `x` (0 <= keep < x->length)
 * round the kept ones up.
 */
static bool gmath_round_up(const gmath_exact * x, int keep, GMATH_DecimalTie tie) {
  int first = x->digits[keep] - '0';
  if (first != 5) {
    return first > 5;
  }
  for (int i = keep + 1; i < x->length; ++i) {
    if (x->digits[i] != '0') {
      return true;
    }
  }
  bool odd = keep > 0 && ((x->digits[keep - 1] - '0') & 1) != 0;
  return tie == GMATH_DECIMAL_TIE_AWAY || odd;
}

/* Add one to the n digits at d; true when the carry runs out of the top. */
static bool gmath_increment(char * d, int n) {
  for (int i = n; i-- > 0;) {
    if (d[i] != '9') {
      d[i]++;
      return false;
    }
    d[i] = '0';
  }
  return true;
}

static bool gmath_digits_arguments(uint64_t bits, GMATH_DecimalTie tie,
                                   const GMATH_DecimalDigits * out) {
  return out != NULL && ((bits >> 52) & 0x7ffu) != 0x7ffu &&
         (tie == GMATH_DECIMAL_TIE_EVEN || tie == GMATH_DECIMAL_TIE_AWAY);
}

GMATH_Result gmath_decimal_round_fraction(double x, unsigned fraction_digits,
                                          GMATH_DecimalTie tie,
                                          GMATH_DecimalDigits * out) {
  uint64_t bits;
  memcpy(&bits, &x, sizeof bits);
  if (!gmath_digits_arguments(bits, tie, out) ||
      fraction_digits > GMATH_DECIMAL_MAX_FRACTION) {
    return GMATH_ERR_INVALID;
  }
  gmath_exact v;
  if (!gmath_exact_of(bits, &v)) {
    return GMATH_ERR_INTERNAL;
  }
  int f = (int) fraction_digits;
  GMATH_DecimalDigits r;
  memset(&r, 0, sizeof r);
  r.negative = (bits >> 63) != 0;
  r.exponent = -f;
  int n = 0; /* digits written */
  if (v.length != 0) {
    /* |x| * 10^f is the exact digits times 10^(f - point). */
    int keep = v.length - v.point + f;
    if (f >= v.point) {
      if (keep > GMATH_DECIMAL_FIXED_MAX_DIGITS) {
        return GMATH_ERR_INTERNAL;
      }
      memcpy(r.digits, v.digits, (size_t) v.length);
      memset(r.digits + v.length, '0', (size_t) (keep - v.length));
      n = keep;
    } else if (keep >= 0) {
      /* Below zero the value is under a tenth of a unit: it rounds to 0. */
      memcpy(r.digits, v.digits, (size_t) keep);
      n = keep;
      if (gmath_round_up(&v, keep, tie) && gmath_increment(r.digits, n)) {
        r.digits[0] = '1';
        memset(r.digits + 1, '0', (size_t) n);
        n++;
      }
    }
  }
  if (n == 0) {
    r.digits[0] = '0';
    n = 1;
  }
  r.length = (size_t) n;
  *out = r;
  return GMATH_OK;
}

GMATH_Result gmath_decimal_round_significant(double x,
                                             unsigned significant_digits,
                                             GMATH_DecimalTie tie,
                                             GMATH_DecimalDigits * out) {
  uint64_t bits;
  memcpy(&bits, &x, sizeof bits);
  if (!gmath_digits_arguments(bits, tie, out) || significant_digits < 1 ||
      significant_digits > GMATH_DECIMAL_MAX_SIGNIFICANT) {
    return GMATH_ERR_INVALID;
  }
  gmath_exact v;
  if (!gmath_exact_of(bits, &v)) {
    return GMATH_ERR_INTERNAL;
  }
  int p = (int) significant_digits;
  GMATH_DecimalDigits r;
  memset(&r, 0, sizeof r);
  r.negative = (bits >> 63) != 0;
  r.length = (size_t) p;
  int lead = v.length == 0 ? 0 : v.length - 1 - v.point;
  if (v.length <= p) {
    memcpy(r.digits, v.digits, (size_t) v.length);
    memset(r.digits + v.length, '0', (size_t) (p - v.length));
  } else {
    memcpy(r.digits, v.digits, (size_t) p);
    if (gmath_round_up(&v, p, tie) && gmath_increment(r.digits, p)) {
      r.digits[0] = '1'; /* the rest are already zeros */
      lead++;
    }
  }
  r.exponent = lead - (p - 1);
  *out = r;
  return GMATH_OK;
}
