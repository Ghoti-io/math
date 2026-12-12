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
 * The arbitrary-precision operations that are linear in their operands: add,
 * subtract, negate, shift, the two's-complement bitwise operations, compare,
 * asIntN and asUintN, and conversion to and from `double` (bigint.h).  The
 * reference is ECMA-262 (2026 edition) 6.1.6.2 and 21.2; the methods are the
 * schoolbook ones, on 32-bit limbs.
 */

#include <ghoti.io/math/macros.h>

#include <ghoti.io/math/bigint.h>

#include "bigint_internal.h"

#include <string.h>

/* ------------------------------------------------------------------------ */
/* Magnitudes                                                                */
/* ------------------------------------------------------------------------ */

static int mag_cmp(const GMATH_Limb * x, size_t xn, const GMATH_Limb * y, size_t yn) {
  if (xn != yn) {
    return xn < yn ? -1 : 1;
  }
  for (size_t i = xn; i-- > 0;) {
    if (x[i] != y[i]) {
      return x[i] < y[i] ? -1 : 1;
    }
  }
  return 0;
}

/* r = x + y with xn >= yn; writes xn + 1 limbs. */
static void mag_add(GMATH_Limb * r, const GMATH_Limb * x, size_t xn, const GMATH_Limb * y,
                    size_t yn) {
  uint64_t c = 0;
  for (size_t i = 0; i < xn; ++i) {
    c += (uint64_t) x[i] + (i < yn ? y[i] : 0u);
    r[i] = (GMATH_Limb) c;
    c >>= 32;
  }
  r[xn] = (GMATH_Limb) c;
}

/* r = x - y with x >= y; writes xn limbs. */
static void mag_sub(GMATH_Limb * r, const GMATH_Limb * x, size_t xn, const GMATH_Limb * y,
                    size_t yn) {
  uint32_t b = 0;
  for (size_t i = 0; i < xn; ++i) {
    uint64_t s = (uint64_t) (i < yn ? y[i] : 0u) + b;
    r[i] = (GMATH_Limb) ((uint64_t) x[i] - s);
    b = (uint64_t) x[i] < s;
  }
}

/*
 * Make out the canonical result of its first `count` limbs, unless it is wider
 * than max_bits, in which case nothing is written to its count or sign.
 */
static GMATH_Result commit(GMATH_IntBuf * out, size_t count, bool negative, uint64_t max_bits) {
  while (count > 0 && out->limbs[count - 1] == 0) {
    count--;
  }
  if (gmi_bits(out->limbs, count) > max_bits) {
    return GMATH_ERR_LIMIT;
  }
  out->count = count;
  out->negative = count > 0 && negative;
  return GMATH_OK;
}

static const GMATH_Int zero_int = {NULL, 0, false};

/* ------------------------------------------------------------------------ */
/* Add, subtract, negate                                                     */
/* ------------------------------------------------------------------------ */

GMATH_Result gmath_int_add_size(GMATH_Int a, GMATH_Int b, size_t * out_limbs) {
  if (!gmi_canonical(a) || !gmi_canonical(b) || out_limbs == NULL) {
    return GMATH_ERR_INVALID;
  }
  size_t n = a.count > b.count ? a.count : b.count;
  if (n >= SIZE_MAX / sizeof(GMATH_Limb)) {
    return GMATH_ERR_INVALID;
  }
  *out_limbs = n + 1;
  return GMATH_OK;
}

static GMATH_Result add_signed(GMATH_Int a, GMATH_Int b, bool flip, uint64_t max_bits,
                               GMATH_IntBuf * out) {
  size_t need;
  GMATH_Result r = gmath_int_add_size(a, b, &need);
  if (r != GMATH_OK) {
    return r;
  }
  if (max_bits > GMATH_INT_BITS_MAX || !gmi_buf_ok(out, need, a, b, NULL, 0)) {
    return GMATH_ERR_INVALID;
  }
  bool bneg = b.count > 0 && (b.negative != flip);
  if (a.negative == bneg) {
    if (a.count >= b.count) {
      mag_add(out->limbs, a.limbs, a.count, b.limbs, b.count);
    } else {
      mag_add(out->limbs, b.limbs, b.count, a.limbs, a.count);
    }
    return commit(out, need, a.negative, max_bits);
  }
  int c = mag_cmp(a.limbs, a.count, b.limbs, b.count);
  if (c == 0) {
    return commit(out, 0, false, max_bits);
  }
  if (c > 0) {
    mag_sub(out->limbs, a.limbs, a.count, b.limbs, b.count);
    return commit(out, a.count, a.negative, max_bits);
  }
  mag_sub(out->limbs, b.limbs, b.count, a.limbs, a.count);
  return commit(out, b.count, bneg, max_bits);
}

GMATH_Result gmath_int_add(GMATH_Int a, GMATH_Int b, uint64_t max_bits, GMATH_IntBuf * out) {
  return add_signed(a, b, false, max_bits, out);
}

GMATH_Result gmath_int_sub(GMATH_Int a, GMATH_Int b, uint64_t max_bits, GMATH_IntBuf * out) {
  return add_signed(a, b, true, max_bits, out);
}

GMATH_Result gmath_int_neg(GMATH_Int a, GMATH_IntBuf * out) {
  if (!gmi_canonical(a) || !gmi_buf_ok(out, a.count, a, zero_int, NULL, 0)) {
    return GMATH_ERR_INVALID;
  }
  if (a.count > 0) {
    memcpy(out->limbs, a.limbs, a.count * sizeof(GMATH_Limb));
  }
  out->count = a.count;
  out->negative = a.count > 0 && !a.negative;
  return GMATH_OK;
}

/* ------------------------------------------------------------------------ */
/* Shift                                                                     */
/* ------------------------------------------------------------------------ */

/* The magnitude of a canonical integer as a uint64_t, when it has at most two limbs. */
static uint64_t small_value(GMATH_Int s) {
  uint64_t v = 0;
  if (s.count > 0) {
    v = s.limbs[0];
  }
  if (s.count > 1) {
    v |= (uint64_t) s.limbs[1] << 32;
  }
  return v;
}

GMATH_Result gmath_int_shift_left_size(GMATH_Int a, GMATH_Int shift, uint64_t max_bits,
                                       size_t * out_limbs) {
  if (!gmi_canonical(a) || !gmi_canonical(shift) || out_limbs == NULL ||
      max_bits > GMATH_INT_BITS_MAX) {
    return GMATH_ERR_INVALID;
  }
  uint64_t ab = gmi_bits(a.limbs, a.count);
  if (a.count == 0 || shift.count == 0) {
    *out_limbs = a.count;
    return GMATH_OK;
  }
  if (!shift.negative) {
    if (shift.count > 2) {
      return GMATH_ERR_LIMIT;
    }
    uint64_t k = small_value(shift);
    if (k > max_bits || ab > max_bits || ab + k > max_bits) {
      return GMATH_ERR_LIMIT;
    }
    *out_limbs = (size_t) gmi_limbs_for(ab + k);
    return GMATH_OK;
  }
  uint64_t k = shift.count > 2 ? UINT64_MAX : small_value(shift);
  if (k >= ab) {
    *out_limbs = 1; /* 0, or -1 */
    return GMATH_OK;
  }
  *out_limbs = (size_t) gmi_limbs_for(ab - k) + 1; /* the +1 of rounding toward -inf */
  return GMATH_OK;
}

GMATH_Result gmath_int_shift_left(GMATH_Int a, GMATH_Int shift, uint64_t max_bits,
                                  GMATH_IntBuf * out) {
  size_t need;
  GMATH_Result r = gmath_int_shift_left_size(a, shift, max_bits, &need);
  if (r != GMATH_OK) {
    return r;
  }
  if (!gmi_buf_ok(out, need, a, shift, NULL, 0)) {
    return GMATH_ERR_INVALID;
  }
  if (a.count == 0 || shift.count == 0) {
    if (a.count > 0) {
      memcpy(out->limbs, a.limbs, a.count * sizeof(GMATH_Limb));
    }
    return commit(out, a.count, a.negative, max_bits);
  }
  uint64_t ab = gmi_bits(a.limbs, a.count);
  GMATH_Limb * o = out->limbs;
  if (!shift.negative) {
    uint64_t k = small_value(shift);
    size_t q = (size_t) (k / 32u);
    unsigned s = (unsigned) (k % 32u);
    memset(o, 0, need * sizeof(GMATH_Limb));
    if (s == 0) {
      memcpy(o + q, a.limbs, a.count * sizeof(GMATH_Limb));
    } else {
      GMATH_Limb carry = 0;
      for (size_t i = 0; i < a.count; ++i) {
        o[q + i] = (GMATH_Limb) (a.limbs[i] << s) | carry;
        carry = a.limbs[i] >> (32u - s);
      }
      if (q + a.count < need) {
        o[q + a.count] = carry;
      }
    }
    return commit(out, need, a.negative, max_bits);
  }
  uint64_t k = shift.count > 2 ? UINT64_MAX : small_value(shift);
  if (k >= ab) {
    /* Every bit is shifted out: 0, or -1 for a negative value (floor). */
    o[0] = a.negative ? 1u : 0u;
    return commit(out, 1, a.negative, max_bits);
  }
  size_t q = (size_t) (k / 32u);
  unsigned s = (unsigned) (k % 32u);
  size_t n = a.count - q;
  bool sticky = false;
  for (size_t i = 0; i < q && !sticky; ++i) {
    sticky = a.limbs[i] != 0;
  }
  if (s != 0 && (a.limbs[q] & ((UINT32_C(1) << s) - 1u)) != 0) {
    sticky = true;
  }
  for (size_t i = 0; i < n; ++i) {
    GMATH_Limb v = a.limbs[q + i];
    if (s != 0) {
      v >>= s;
      if (i + 1 < n) {
        v |= (GMATH_Limb) (a.limbs[q + i + 1] << (32u - s));
      }
    }
    o[i] = v;
  }
  size_t count = n;
  if (a.negative && sticky) {
    /* floor of a negative quotient: one more in magnitude. */
    uint64_t c = 1;
    for (size_t i = 0; i < n && c != 0; ++i) {
      c += o[i];
      o[i] = (GMATH_Limb) c;
      c >>= 32;
    }
    if (c != 0) {
      o[n] = (GMATH_Limb) c;
      count = n + 1;
    }
  }
  return commit(out, count, a.negative, max_bits);
}

/* ------------------------------------------------------------------------ */
/* Bitwise, in two's complement                                              */
/* ------------------------------------------------------------------------ */

/*
 * The limbs of an integer's infinite two's-complement form, produced in order
 * from limb 0: the magnitude for a non-negative value, ~(|x| - 1) for a
 * negative one, the borrow of |x| - 1 carried from limb to limb.
 */
typedef struct {
  const GMATH_Limb * limbs;
  size_t count;
  bool negative;
  uint32_t borrow;
} tc_stream;

static tc_stream tc_open(GMATH_Int x) {
  tc_stream s = {x.limbs, x.count, x.negative, 1u};
  return s;
}

static uint32_t tc_next(tc_stream * s, size_t i) {
  uint32_t m = i < s->count ? s->limbs[i] : 0u;
  if (!s->negative) {
    return m;
  }
  uint32_t d = m - s->borrow;
  s->borrow = m < s->borrow;
  return ~d;
}

enum { OP_AND, OP_OR, OP_XOR };

static uint32_t apply_op(int op, uint32_t x, uint32_t y) {
  switch (op) {
  case OP_AND: return x & y;
  case OP_OR: return x | y;
  default: return x ^ y;
  }
}

GMATH_Result gmath_int_bitwise_size(GMATH_Int a, GMATH_Int b, size_t * out_limbs) {
  return gmath_int_add_size(a, b, out_limbs);
}

static GMATH_Result bitop(int op, GMATH_Int a, GMATH_Int b, uint64_t max_bits,
                          GMATH_IntBuf * out) {
  size_t need;
  GMATH_Result r = gmath_int_bitwise_size(a, b, &need);
  if (r != GMATH_OK) {
    return r;
  }
  if (max_bits > GMATH_INT_BITS_MAX || !gmi_buf_ok(out, need, a, b, NULL, 0)) {
    return GMATH_ERR_INVALID;
  }
  bool rneg = apply_op(op, a.negative ? 1u : 0u, b.negative ? 1u : 0u) != 0;
  size_t n = need - 1;
  tc_stream sa = tc_open(a);
  tc_stream sb = tc_open(b);
  uint64_t c = 1;
  for (size_t i = 0; i < n; ++i) {
    uint32_t v = apply_op(op, tc_next(&sa, i), tc_next(&sb, i));
    if (rneg) {
      /* The magnitude of a negative result is ~v + 1, carried upward. */
      c += (uint32_t) ~v;
      out->limbs[i] = (GMATH_Limb) c;
      c >>= 32;
    } else {
      out->limbs[i] = v;
    }
  }
  /* Past n limbs both forms are their sign extension, so the result's is its
     sign: zeros, whose inverse is all ones, absorbs no carry but the last. */
  out->limbs[n] = rneg ? (GMATH_Limb) c : 0u;
  return commit(out, need, rneg, max_bits);
}

GMATH_Result gmath_int_and(GMATH_Int a, GMATH_Int b, uint64_t max_bits, GMATH_IntBuf * out) {
  return bitop(OP_AND, a, b, max_bits, out);
}

GMATH_Result gmath_int_or(GMATH_Int a, GMATH_Int b, uint64_t max_bits, GMATH_IntBuf * out) {
  return bitop(OP_OR, a, b, max_bits, out);
}

GMATH_Result gmath_int_xor(GMATH_Int a, GMATH_Int b, uint64_t max_bits, GMATH_IntBuf * out) {
  return bitop(OP_XOR, a, b, max_bits, out);
}

GMATH_Result gmath_int_not(GMATH_Int a, uint64_t max_bits, GMATH_IntBuf * out) {
  size_t need;
  GMATH_Result r = gmath_int_bitwise_size(a, zero_int, &need);
  if (r != GMATH_OK) {
    return r;
  }
  if (max_bits > GMATH_INT_BITS_MAX || !gmi_buf_ok(out, need, a, zero_int, NULL, 0)) {
    return GMATH_ERR_INVALID;
  }
  if (!a.negative) {
    /* ~a = -(a + 1) */
    uint64_t c = 1;
    for (size_t i = 0; i < a.count; ++i) {
      c += a.limbs[i];
      out->limbs[i] = (GMATH_Limb) c;
      c >>= 32;
    }
    out->limbs[a.count] = (GMATH_Limb) c;
    return commit(out, a.count + 1, true, max_bits);
  }
  /* ~a = |a| - 1 */
  uint32_t b = 1;
  for (size_t i = 0; i < a.count; ++i) {
    out->limbs[i] = a.limbs[i] - b;
    b = a.limbs[i] < b;
  }
  return commit(out, a.count, false, max_bits);
}

/* ------------------------------------------------------------------------ */
/* Compare                                                                   */
/* ------------------------------------------------------------------------ */

GMATH_Result gmath_int_compare(GMATH_Int a, GMATH_Int b, int * out_order) {
  if (!gmi_canonical(a) || !gmi_canonical(b) || out_order == NULL) {
    return GMATH_ERR_INVALID;
  }
  if (a.negative != b.negative) {
    *out_order = a.negative ? -1 : 1;
    return GMATH_OK;
  }
  int c = mag_cmp(a.limbs, a.count, b.limbs, b.count);
  *out_order = a.negative ? -c : c;
  return GMATH_OK;
}

/* A finite nonzero double's magnitude as m * 2^e, m below 2^53. */
static void double_parts(uint64_t bits, uint64_t * m, int * e) {
  unsigned ex = (unsigned) ((bits >> 52) & 0x7FFu);
  uint64_t frac = bits & ((UINT64_C(1) << 52) - 1u);
  if (ex == 0) {
    *m = frac;
    *e = -1074;
  } else {
    *m = frac | (UINT64_C(1) << 52);
    *e = (int) ex - 1075;
  }
}

static unsigned bits64(uint64_t v) {
  unsigned n = 0;
  while (v != 0) {
    n++;
    v >>= 1;
  }
  return n;
}

/* Compare |a| with m * 2^e for e >= 0; m nonzero. */
static int mag_cmp_scaled(GMATH_Int a, uint64_t m, unsigned e) {
  uint64_t ab = gmi_bits(a.limbs, a.count);
  uint64_t db = (uint64_t) bits64(m) + e;
  if (ab != db) {
    return ab < db ? -1 : 1;
  }
  /* Equal widths, so equal limb counts: at most 33 limbs. */
  GMATH_Limb d[34] = {0};
  size_t q = e / 32u;
  unsigned s = e % 32u;
  d[q] = (GMATH_Limb) (m << s);
  d[q + 1] = (GMATH_Limb) ((m << s) >> 32);
  if (s != 0) {
    d[q + 2] = (GMATH_Limb) (m >> (64u - s));
  }
  return mag_cmp(a.limbs, a.count, d, a.count);
}

GMATH_Result gmath_int_compare_double(GMATH_Int a, double d, int * out_order) {
  if (!gmi_canonical(a) || out_order == NULL) {
    return GMATH_ERR_INVALID;
  }
  uint64_t bits;
  memcpy(&bits, &d, sizeof bits);
  bool dneg = (bits >> 63) != 0;
  unsigned ex = (unsigned) ((bits >> 52) & 0x7FFu);
  uint64_t frac = bits & ((UINT64_C(1) << 52) - 1u);
  if (ex == 0x7FFu) {
    if (frac != 0) {
      *out_order = GMATH_INT_UNORDERED;
    } else {
      *out_order = dneg ? 1 : -1;
    }
    return GMATH_OK;
  }
  if (ex == 0 && frac == 0) { /* +-0 */
    *out_order = a.count == 0 ? 0 : (a.negative ? -1 : 1);
    return GMATH_OK;
  }
  if (a.count == 0) {
    *out_order = dneg ? 1 : -1;
    return GMATH_OK;
  }
  if (a.negative != dneg) {
    *out_order = a.negative ? -1 : 1;
    return GMATH_OK;
  }
  uint64_t m;
  int e;
  double_parts(bits, &m, &e);
  int c;
  if (e >= 0) {
    c = mag_cmp_scaled(a, m, (unsigned) e);
  } else {
    unsigned k = (unsigned) -e;
    uint64_t whole = k >= 64 ? 0 : m >> k;
    bool frac_part = k >= 64 ? true : (m & ((UINT64_C(1) << k) - 1u)) != 0;
    if (a.count > 2) {
      c = 1;
    } else {
      uint64_t av = small_value(a);
      if (av != whole) {
        c = av < whole ? -1 : 1;
      } else {
        c = frac_part ? -1 : 0;
      }
    }
  }
  *out_order = a.negative ? -c : c;
  return GMATH_OK;
}

/* ------------------------------------------------------------------------ */
/* asIntN, asUintN                                                           */
/* ------------------------------------------------------------------------ */

static uint64_t min_u64(uint64_t x, uint64_t y) {
  return x < y ? x : y;
}

GMATH_Result gmath_int_as_uint_n_size(GMATH_Int a, uint64_t bits, uint64_t max_bits,
                                      size_t * out_limbs) {
  if (!gmi_canonical(a) || out_limbs == NULL || max_bits > GMATH_INT_BITS_MAX) {
    return GMATH_ERR_INVALID;
  }
  uint64_t ab = gmi_bits(a.limbs, a.count);
  if (bits == 0 || a.count == 0) {
    *out_limbs = 0;
    return GMATH_OK;
  }
  if (!a.negative || bits <= ab) {
    *out_limbs = (size_t) gmi_limbs_for(min_u64(bits, ab));
    return GMATH_OK;
  }
  /* 2^bits - |a| with |a| below 2^(bits-1): exactly `bits` bits. */
  if (bits > max_bits) {
    return GMATH_ERR_LIMIT;
  }
  *out_limbs = (size_t) gmi_limbs_for(bits);
  return GMATH_OK;
}

GMATH_Result gmath_int_as_int_n_size(GMATH_Int a, uint64_t bits, size_t * out_limbs) {
  if (!gmi_canonical(a) || out_limbs == NULL) {
    return GMATH_ERR_INVALID;
  }
  if (bits == 0 || a.count == 0) {
    *out_limbs = 0;
    return GMATH_OK;
  }
  *out_limbs = (size_t) gmi_limbs_for(min_u64(bits, gmi_bits(a.limbs, a.count)));
  return GMATH_OK;
}

/*
 * The low `bits` bits of a's two's complement, as an unsigned magnitude, in
 * L = limbs_for(bits) limbs of o; bits <= what o holds.
 */
static size_t low_bits(GMATH_Int a, uint64_t bits, GMATH_Limb * o) {
  size_t L = (size_t) gmi_limbs_for(bits);
  if (!a.negative) {
    for (size_t i = 0; i < L; ++i) {
      o[i] = i < a.count ? a.limbs[i] : 0u;
    }
  } else {
    uint64_t c = 1;
    for (size_t i = 0; i < L; ++i) {
      c += (uint32_t) ~(i < a.count ? a.limbs[i] : 0u);
      o[i] = (GMATH_Limb) c;
      c >>= 32;
    }
  }
  if (bits % 32u != 0) {
    o[L - 1] &= (UINT32_C(1) << (bits % 32u)) - 1u;
  }
  return L;
}

GMATH_Result gmath_int_as_uint_n(GMATH_Int a, uint64_t bits, uint64_t max_bits,
                                 GMATH_IntBuf * out) {
  size_t need;
  GMATH_Result r = gmath_int_as_uint_n_size(a, bits, max_bits, &need);
  if (r != GMATH_OK) {
    return r;
  }
  if (!gmi_buf_ok(out, need, a, zero_int, NULL, 0)) {
    return GMATH_ERR_INVALID;
  }
  if (need == 0) {
    return commit(out, 0, false, max_bits);
  }
  uint64_t ab = gmi_bits(a.limbs, a.count);
  /* A non-negative value narrower than `bits` is itself. */
  uint64_t width = a.negative ? bits : min_u64(bits, ab);
  size_t L = low_bits(a, width, out->limbs);
  return commit(out, L, false, max_bits);
}

GMATH_Result gmath_int_as_int_n(GMATH_Int a, uint64_t bits, uint64_t max_bits,
                                GMATH_IntBuf * out) {
  size_t need;
  GMATH_Result r = gmath_int_as_int_n_size(a, bits, &need);
  if (r != GMATH_OK) {
    return r;
  }
  if (max_bits > GMATH_INT_BITS_MAX || !gmi_buf_ok(out, need, a, zero_int, NULL, 0)) {
    return GMATH_ERR_INVALID;
  }
  if (need == 0) {
    return commit(out, 0, false, max_bits);
  }
  uint64_t ab = gmi_bits(a.limbs, a.count);
  if (ab < bits) {
    /* |a| below 2^(bits-1): a is in range and is its own answer. */
    memcpy(out->limbs, a.limbs, a.count * sizeof(GMATH_Limb));
    return commit(out, a.count, a.negative, max_bits);
  }
  size_t L = low_bits(a, bits, out->limbs);
  uint64_t top = bits - 1;
  bool high = (out->limbs[top / 32u] >> (top % 32u)) & 1u;
  if (!high) {
    return commit(out, L, false, max_bits);
  }
  /* u - 2^bits: the magnitude is 2^bits - u, u's two's complement in `bits`. */
  uint64_t c = 1;
  for (size_t i = 0; i < L; ++i) {
    c += (uint32_t) ~out->limbs[i];
    out->limbs[i] = (GMATH_Limb) c;
    c >>= 32;
  }
  if (bits % 32u != 0) {
    out->limbs[L - 1] &= (UINT32_C(1) << (bits % 32u)) - 1u;
  }
  return commit(out, L, true, max_bits);
}

/* ------------------------------------------------------------------------ */
/* double                                                                    */
/* ------------------------------------------------------------------------ */

/* Bit `i` of a magnitude, 0 past its end. */
static uint32_t bit_at(const GMATH_Limb * l, size_t n, uint64_t i) {
  uint64_t q = i / 32u;
  return q < n ? (l[q] >> (i % 32u)) & 1u : 0u;
}

GMATH_Result gmath_int_to_double(GMATH_Int a, double * out, unsigned * flags) {
  if (!gmi_canonical(a) || out == NULL) {
    return GMATH_ERR_INVALID;
  }
  unsigned f = 0;
  uint64_t rep = 0;
  uint64_t ab = gmi_bits(a.limbs, a.count);
  if (ab > 1024) {
    rep = UINT64_C(0x7FF) << 52;
    f = GMATH_DECIMAL_INEXACT | GMATH_DECIMAL_OVERFLOW;
  } else if (ab > 0) {
    /* The top 53 bits, the next (guard) bit, and whether any below is set. */
    uint64_t m = 0;
    for (uint64_t i = 0; i < 53 && i < ab; ++i) {
      m = (m << 1) | bit_at(a.limbs, a.count, ab - 1 - i);
    }
    uint64_t e2 = ab - 1; /* the exponent of the leading bit */
    if (ab < 53) {
      m <<= 53 - ab;
    } else if (ab > 53) {
      uint64_t g = ab - 54; /* the guard bit's position */
      uint32_t guard = bit_at(a.limbs, a.count, g);
      bool rest = false;
      for (uint64_t i = 0; i < g && !rest; ++i) {
        rest = bit_at(a.limbs, a.count, i) != 0;
      }
      if (guard || rest) {
        f |= GMATH_DECIMAL_INEXACT;
      }
      if (guard && (rest || (m & 1u))) {
        m++;
        if (m == (UINT64_C(1) << 53)) {
          m >>= 1;
          e2++;
        }
      }
    }
    if (e2 > 1023) {
      rep = UINT64_C(0x7FF) << 52;
      f |= GMATH_DECIMAL_OVERFLOW | GMATH_DECIMAL_INEXACT;
    } else {
      rep = ((e2 + 1023u) << 52) | (m & ((UINT64_C(1) << 52) - 1u));
    }
  }
  if (a.negative) {
    rep |= UINT64_C(1) << 63;
  }
  double d;
  memcpy(&d, &rep, sizeof d);
  *out = d;
  if (flags != NULL) {
    *flags = f;
  }
  return GMATH_OK;
}

/* The integer magnitude of a finite double as m * 2^e (e >= 0), or false. */
static bool double_integer(double d, uint64_t * m, unsigned * e, bool * negative) {
  uint64_t bits;
  memcpy(&bits, &d, sizeof bits);
  *negative = (bits >> 63) != 0;
  if (((bits >> 52) & 0x7FFu) == 0x7FFu) {
    return false;
  }
  if ((bits << 1) == 0) {
    *m = 0;
    *e = 0;
    return true;
  }
  int ex;
  double_parts(bits, m, &ex);
  if (ex < 0) {
    unsigned k = (unsigned) -ex;
    if (k >= 64 || (*m & ((UINT64_C(1) << k) - 1u)) != 0) {
      return false;
    }
    *m >>= k;
    ex = 0;
  }
  *e = (unsigned) ex;
  return true;
}

/* d decoded and measured: what both entry points below need, from one decode,
 * so the caller that writes the limbs holds the parts the size was taken from.
 * The parts are set only on GMATH_OK. */
static GMATH_Result double_measure(double d, uint64_t max_bits, uint64_t * m, unsigned * e, bool * negative, size_t * limbs) {
  if (max_bits > GMATH_INT_BITS_MAX || !double_integer(d, m, e, negative)) {
    return GMATH_ERR_INVALID;
  }
  uint64_t bits = *m == 0 ? 0 : (uint64_t) bits64(*m) + *e;
  if (bits > max_bits) {
    return GMATH_ERR_LIMIT;
  }
  *limbs = (size_t) gmi_limbs_for(bits);
  return GMATH_OK;
}

GMATH_Result gmath_int_from_double_size(double d, uint64_t max_bits, size_t * out_limbs) {
  uint64_t m;
  unsigned e;
  bool neg;
  if (out_limbs == NULL) {
    return GMATH_ERR_INVALID;
  }
  return double_measure(d, max_bits, &m, &e, &neg, out_limbs);
}

GMATH_Result gmath_int_from_double(double d, uint64_t max_bits, GMATH_IntBuf * out) {
  uint64_t m;
  unsigned e;
  bool neg;
  size_t need;
  GMATH_Result r = double_measure(d, max_bits, &m, &e, &neg, &need);
  if (r != GMATH_OK) {
    return r;
  }
  if (!gmi_buf_ok(out, need, zero_int, zero_int, NULL, 0)) {
    return GMATH_ERR_INVALID;
  }
  if (need > 0) {
    memset(out->limbs, 0, need * sizeof(GMATH_Limb));
    size_t q = e / 32u;
    unsigned s = e % 32u;
    uint64_t lo = m << s;
    out->limbs[q] = (GMATH_Limb) lo;
    if (q + 1 < need) {
      out->limbs[q + 1] = (GMATH_Limb) (lo >> 32);
    }
    if (s != 0 && q + 2 < need) {
      out->limbs[q + 2] = (GMATH_Limb) (m >> (64u - s));
    }
  }
  return commit(out, need, neg, max_bits);
}
