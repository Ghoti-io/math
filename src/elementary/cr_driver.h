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
 * The driver of the correctly rounded functions: the two rounding tests of
 * Ziv's strategy (Ziv, "Fast evaluation of elementary mathematical functions
 * with correctly rounded last bit", 1991).
 *
 * A function first computes its value v as an unevaluated sum h + l of doubles
 * with a proven bound on |v - (h + l)|, and gmath_cr_test says whether that
 * decides the double nearest to v.  When it does not, the function computes v
 * again in the 256-bit format of remaining_mp.h, and gmath_cr_mp_test rounds
 * that.  Exact results and exact midpoints are never left to either test: a
 * function whose value can be one decides those cases itself, exactly.
 *
 * Round to nearest, ties to even, in the default floating-point environment.
 */

#ifndef GHOTI_IO_GMATH_CR_DRIVER_H
#define GHOTI_IO_GMATH_CR_DRIVER_H

#include <ghoti.io/math/macros.h>

#include <stdint.h>

#include "elem_common.h"
#include "remaining_mp.h"

/*
 * The fast test.  h + l is normalized (h = fl(h + l), so |l| <= ulp(h) / 2) and
 * |v - (h + l)| + 2^-100 |h| <= e.  If both ends of [h + l - e, h + l + e]
 * round to one double, that is the rounding of v: rounding is monotone, and the
 * 2^-100 |h| of slack covers the rounding of l - e and of l + e, which is at
 * most 2^-53 (|l| + e).  Returns 1 and stores the double; or returns 0 and stores the
 * rounding of the lower end, from which gmath_cbrt decides.
 *
 * It raises inexact whatever it returns, for e > 0: the four operations cannot
 * all be exact, since low and high would then differ by 2 e, which is neither 0
 * nor a multiple of the spacing at h.
 */
static inline int gmath_cr_test(double h, double l, double e, double * out) {
  double low = h + (l - e);
  double high = h + (l + e);
  *out = low;
  return low == high;
}

/* The relative error bound, 2^-GMATH_CR_MP_ERROR, that the multiprecision
 * evaluations must meet (and are shown to, where each is written).  gmath_pow's
 * has a bound of its own. */
#define GMATH_CR_MP_ERROR 240

/*
 * The multiprecision test.  |v - u| <= 2^-error |u|.  *bits gets the
 * binary64 rounding of u (with overflow to infinity and gradual underflow);
 * returns 1 if both ends of the error interval round to it, so that it is the
 * rounding of v.
 */
static inline int gmath_cr_mp_test(rmp u, int error, uint64_t * bits) {
  rmp e = rm_scale(u, -error);
  *bits = rm_pack(u, 52, 1023);
  return rm_pack(rm_sub(u, e), 52, 1023) == *bits && rm_pack(rm_add(u, e), 52, 1023) == *bits;
}

/* The result of a slow path: the double nearest to u, which is within 2^-error of the
 * exact value v, relatively.  When both ends of that interval round alike this is the
 * rounding of v.  The functions say what is known about the other case. */
static inline double gmath_cr_slow_result(rmp u, int error) {
  uint64_t bits;
  (void)gmath_cr_mp_test(u, error, &bits);
  return gmath_double(bits);
}

/* The result of a function that is x + d, for an x next to 0 with d too small to
 * matter: x itself.  Zero is exact; any other result is inexact, and a subnormal one
 * underflows. */
static inline double gmath_cr_tiny(double x) {
  uint64_t ab = gmath_bits(x) & GMATH_ABS_MASK;
  if (ab == 0) {
    return x;
  }
  if (ab < 0x0010000000000000ull) {
    (void)gmath_underflow(0);
  }
  else {
    volatile double one = 1.0;
    volatile double t = one + 0x1p-54;
    (void)t;
  }
  return x;
}

/* The odd m and the e with |x| = 2^e m, for a finite nonzero x. */
static inline uint64_t gmath_cr_odd_part(double x, int * e) {
  uint64_t ab = gmath_bits(x) & GMATH_ABS_MASK;
  uint64_t m = ab & 0x000fffffffffffffull;
  int f = (int)(ab >> 52);
  if (f != 0) {
    m |= 0x0010000000000000ull;
  }
  else {
    f = 1;
  }
  *e = f - 1075;
  while ((m & 1) == 0) {
    m >>= 1;
    ++*e;
  }
  return m;
}

#endif /* GHOTI_IO_GMATH_CR_DRIVER_H */
