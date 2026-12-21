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
 * @file sum.h
 *
 * The exactly rounded sum of a sequence of `double` values, fed one at a time.
 *
 * The accumulator holds the exact sum of the finite values added, as a
 * fixed-point number covering every bit a `double` can have, so nothing is
 * rounded until the result is asked for: the order of the values does not
 * matter, cancellation loses nothing, and an intermediate total beyond the
 * largest `double` is not an overflow.  It is a plain value of fixed size that
 * holds no pointer: it may live on the stack, be copied or be moved, and
 * nothing is allocated.  All of it is integer arithmetic, so the result is the
 * same on every target and in every rounding mode, and no floating-point
 * exception is raised.  See documentation/design.md, "Exact summation".
 *
 * ::GMATH_Hypot is the same idea for the square root of a sum of squares:
 * `hypot` of any number of values, correctly rounded.
 */

#ifndef GHOTI_IO_GMATH_SUM_H
#define GHOTI_IO_GMATH_SUM_H

#include <ghoti.io/math/macros.h>

#include <ghoti.io/math/core.h>

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** The words of a ::GMATH_Sum: 2,176 bits, from 2^-1074 up. */
#define GMATH_SUM_WORDS 68

/**
 * @brief An exact running sum.  The members are the library's own.
 *
 * A structure of all zero bytes is the empty sum.  It takes up to 2^64 values.
 */
typedef struct GMATH_Sum {
  int64_t word[GMATH_SUM_WORDS]; ///< Signed, 32 bits of weight apart.
  uint32_t pending;              ///< Additions since the carries were propagated.
  uint32_t seen;                 ///< Which special values have been added.
} GMATH_Sum;

/**
 * @brief Make @p sum the empty sum.
 *
 * @param sum The accumulator.
 * @return ::GMATH_OK; ::GMATH_ERR_INVALID for a NULL @p sum.
 */
GMATH_API GMATH_Result gmath_sum_init(GMATH_Sum * sum);

/**
 * @brief Add @p x to @p sum, exactly.
 *
 * @param sum An initialised accumulator.
 * @param x   Any `double`, infinities and NaN included.
 * @return ::GMATH_OK; ::GMATH_ERR_INVALID for a NULL @p sum.
 */
GMATH_API GMATH_Result gmath_sum_add(GMATH_Sum * sum, double x);

/**
 * @brief The sum so far, rounded once to the nearest `double`, ties to even.
 *
 * The accumulator is not changed, and more values may be added.  The special
 * cases are ECMAScript's `Math.sumPrecise`:
 *
 * * a NaN, or infinities of both signs, give a quiet NaN;
 * * otherwise an infinity gives that infinity;
 * * the empty sum, and a sum of negative zeros alone, is -0;
 * * any other exact total of zero is +0;
 * * a total of 2^1024 - 2^970 or more in magnitude rounds to infinity.
 *
 * @param sum An initialised accumulator.
 * @param out Receives the sum, only on success.
 * @return ::GMATH_OK; ::GMATH_ERR_INVALID for a NULL @p sum or @p out.
 */
GMATH_API GMATH_Result gmath_sum_result(const GMATH_Sum * sum, double * out);

/** The words of a ::GMATH_Hypot: 4,288 bits, from 2^-2148 up. */
#define GMATH_HYPOT_WORDS 134

/**
 * @brief An exact running sum of squares.  The members are the library's own.
 *
 * A structure of all zero bytes is the empty sum.  It takes up to 2^64 values.
 */
typedef struct GMATH_Hypot {
  uint32_t word[GMATH_HYPOT_WORDS]; ///< Unsigned, least significant first.
  uint32_t seen;                    ///< Which special values have been added.
} GMATH_Hypot;

/**
 * @brief Make @p hypot the empty sum.
 *
 * @param hypot The accumulator.
 * @return ::GMATH_OK; ::GMATH_ERR_INVALID for a NULL @p hypot.
 */
GMATH_API GMATH_Result gmath_hypot_init(GMATH_Hypot * hypot);

/**
 * @brief Add the square of @p x to @p hypot, exactly.
 *
 * @param hypot An initialised accumulator.
 * @param x     Any `double`, infinities and NaN included.
 * @return ::GMATH_OK; ::GMATH_ERR_INVALID for a NULL @p hypot.
 */
GMATH_API GMATH_Result gmath_hypot_add(GMATH_Hypot * hypot, double x);

/**
 * @brief The square root of the sum so far, rounded once to the nearest
 * `double`, ties to even.
 *
 * There is no spurious overflow or underflow: only the true result overflows,
 * at 2^1024 - 2^970 or more.  The accumulator is not changed.  The special
 * cases are ECMAScript's `Math.hypot`:
 *
 * * an infinity of either sign gives +infinity, even with a NaN;
 * * otherwise a NaN gives a quiet NaN;
 * * no values, or only zeros, give +0.
 *
 * @param hypot An initialised accumulator.
 * @param out   Receives the result, only on success.
 * @return ::GMATH_OK; ::GMATH_ERR_INVALID for a NULL @p hypot or @p out.
 */
GMATH_API GMATH_Result gmath_hypot_result(const GMATH_Hypot * hypot, double * out);

#ifdef __cplusplus
}
#endif

#endif /* GHOTI_IO_GMATH_SUM_H */
