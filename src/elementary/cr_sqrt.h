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
 * The square roots of the correctly rounded functions: of a pair of doubles in
 * the fast paths, and of a 256-bit number in the slow ones.  atan2.c (asin, acos
 * and atan2) and exp_log.c (asinh and acosh) use them.
 */

#ifndef GHOTI_IO_GMATH_CR_SQRT_H
#define GHOTI_IO_GMATH_CR_SQRT_H

#include <ghoti.io/math/macros.h>

#include "cr_driver.h"
#include "elem_common.h"
#include "sqrt_impl.h"

/*
 * The square root of a positive a, to within 2^-253.
 *
 * a = m 4^k, 1 <= m < 4.  y starts as the reciprocal root of m in double, within
 * 2.5u, and Newton's step y + y (1 - m y^2)/2 takes a relative error e to
 * -3e^2/2 - e^3/2: 2^-102, 2^-204 and 2^-408.  In the last step y^2 and its product by
 * m truncate below 2^-254, which half counts, and the sum below 2^-255; m y adds
 * 2^-255: below 2^-253.4.  (A start from another rounding mode is within 5u, and the
 * last error of the iteration still below 2^-390.)
 */
static inline rmp gmath_cr_sqrt_mp(rmp a) {
  int odd = a.e & 1;
  int k = (a.e - odd) / 2;
  rmp one = rm_uint(1);
  rmp m = rm_scale(a, -2 * k);
  rmp y = rm_raw(gmath_bits(1.0 / gmath_sqrt_impl(gmath_double(rm_pack(m, 52, 1023)))), 52, 1023);
  for (int i = 0; i < 3; ++i) {
    rmp rest = rm_sub(one, rm_mul(m, rm_mul(y, y)));
    y = rm_add(y, rm_scale(rm_mul(y, rest), -1));
  }
  return rm_scale(rm_mul(m, y), k);
}

/*
 * The square root of a = a.hi + a.lo, a.hi a positive normal double and
 * |a.lo| <= 2u a.hi: r = r.hi + r.lo within 11u^2 r < 2^-102.5 r.
 *
 * r.hi is the rounded root of a.hi, within u of it, and r.hi^2 = gg is an exact
 * pair, gg.hi within 3.1u of a.hi: a.hi - gg.hi is exact (Sterbenz), and
 * |a - r.hi^2| < 5.1u a.  The root is r.hi + d with d = (a - r.hi^2)/(r.hi + sqrt a),
 * |d| < 2.6u r, and r.lo is (a - r.hi^2)/(2 r.hi): short of d by d^2/(2 r.hi) <
 * 3.4u^2 r.  The two other sums of the numerator, below 4.1u a and 6.1u a in
 * magnitude, round below 10.2u^2 a, which over 2 r.hi is 5.1u^2 r, and the division
 * adds u |r.lo| < 2.6u^2 r.
 */
static inline gmath_pair gmath_cr_sqrt_pair(gmath_pair a) {
  gmath_pair r;
  r.hi = gmath_sqrt_impl(a.hi);
  gmath_pair gg = gmath_two_sqr(r.hi);
  r.lo = (((a.hi - gg.hi) - gg.lo) + a.lo) / (2.0 * r.hi);
  return r;
}

#endif /* GHOTI_IO_GMATH_CR_SQRT_H */
