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
 * @file decimal.h
 *
 * Exact conversion between decimal numbers and `double`: a decimal is rounded
 * to the nearest `double`, ties to even, and a `double` is written as the
 * shortest decimal that rounds back to it.  The two are inverses: for every
 * finite `x`, ::gmath_decimal_to_double of ::gmath_decimal_shortest's digits is
 * `x` again, bit for bit.
 *
 * Both are integer arithmetic throughout, so the result is the same on every
 * target, in every rounding mode, and for every input length: a decimal of any
 * number of digits is rounded correctly, not only one of 17 or 20.  Nothing
 * reads the locale, nothing allocates, and nothing raises a floating-point
 * exception; what IEEE 754 would signal (inexact, overflow, underflow) is
 * returned as flags instead.  The algorithms are in documentation/design.md,
 * "Decimal conversion".
 *
 * The same rounding is given for an integer written in any radix from 2 to 36
 * (::gmath_radix_to_double, ::gmath_radix_parse; "Non-decimal integer text").
 *
 * In the other direction a `double` is also written to a given number of
 * fraction or significant digits (::gmath_decimal_round_fraction,
 * ::gmath_decimal_round_significant; "Fixed-count decimal digits") and as the
 * shortest digits in any radix from 2 to 36 (::gmath_radix_shortest;
 * "Shortest digits in any radix").
 */

#ifndef GHOTI_IO_GMATH_DECIMAL_H
#define GHOTI_IO_GMATH_DECIMAL_H

#include <ghoti.io/math/macros.h>

#include <ghoti.io/math/core.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** The result differs from the decimal's exact value. */
#define GMATH_DECIMAL_INEXACT 1u
/** The decimal's magnitude rounded to infinity. */
#define GMATH_DECIMAL_OVERFLOW 2u
/**
 * The decimal's exact magnitude is nonzero and below 2^-1022, the smallest
 * normal `double` (tininess before rounding), and the result is inexact.
 */
#define GMATH_DECIMAL_UNDERFLOW 4u

/**
 * @brief Round `(-1)^negative * digits * 10^exponent` to the nearest `double`,
 * ties to even.
 *
 * @p digits is @p length ASCII decimal digits, most significant first, with no
 * sign, point or exponent; leading and trailing zeros are allowed, and so is any
 * length.  A magnitude beyond the largest `double` by half a unit in the last
 * place or more is infinity; one at most half the smallest subnormal is zero
 * (half exactly is the tie, which rounds to the even zero).  A zero, of any
 * spelling, keeps the sign @p negative gives it.
 *
 * @param negative Whether the value is negative.
 * @param digits   The digits; not NUL-terminated.  May be NULL only when
 *                 @p length is 0, which is refused.
 * @param length   The number of digits, at least 1.
 * @param exponent The power of ten the digits are multiplied by.
 * @param out      Receives the result, only on success.
 * @param flags    If not NULL, receives a set of `GMATH_DECIMAL_` flags, only
 *                 on success.
 * @return ::GMATH_OK; ::GMATH_ERR_INVALID for a NULL @p out, a zero @p length,
 *         a NULL @p digits or a character that is not a digit (nothing is
 *         written).
 */
GMATH_API GMATH_Result gmath_decimal_to_double(bool negative, const char * digits,
                                               size_t length, int64_t exponent,
                                               double * out, unsigned * flags);

/**
 * @brief Read the longest decimal number at the start of @p text and round it
 * to the nearest `double`, ties to even.
 *
 * The grammar is the one CSS, SVG and C's `strtod` share for decimal numbers:
 *
 *     [+-]? ( digit+ ( "." digit* )? | "." digit+ ) ( [eE] [+-]? digit+ )?
 *
 * The exponent part is taken only when it is complete, so "1e", "1e+" and "1ex"
 * read as 1 and stop before the "e".  Nothing else is accepted: no leading
 * space, no hexadecimal, no `inf` or `nan`, no digit separators.  A format
 * stricter than this one (JSON forbids "+1", ".5" and "01") checks its own
 * rules before or after calling.  The exponent may have any number of digits;
 * an exponent too large to matter gives infinity or zero, as the value says.
 * The value is rounded exactly as ::gmath_decimal_to_double rounds it.
 *
 * @param text     The text; not NUL-terminated.  May be NULL only when
 *                 @p length is 0.
 * @param length   The bytes available, at most 2^62.
 * @param out      Receives the result, only on success.
 * @param consumed If not NULL, receives the number of bytes read, only on
 *                 success.
 * @param flags    If not NULL, receives a set of `GMATH_DECIMAL_` flags, only
 *                 on success.
 * @return ::GMATH_OK; ::GMATH_ERR_FORMAT when the text does not start with a
 *         number; ::GMATH_ERR_INVALID for a NULL @p out or a NULL @p text with
 *         a nonzero @p length.  Nothing is written on failure.
 */
GMATH_API GMATH_Result gmath_decimal_parse(const char * text, size_t length,
                                           double * out, size_t * consumed,
                                           unsigned * flags);

/** The most significant digits a shortest spelling of a `double` can need. */
#define GMATH_DECIMAL_MAX_DIGITS 17

/**
 * A finite `double` as a decimal: `(-1)^negative * digits * 10^exponent`.
 */
typedef struct GMATH_Decimal {
  bool negative; ///< The sign bit of the `double`, so -0 is negative.
  /**
   * @brief The digits, most significant first, NUL-terminated.
   *
   * No leading zero and no trailing zero, except that zero is the one digit
   * "0" with an exponent of 0.
   */
  char digits[GMATH_DECIMAL_MAX_DIGITS + 1];
  size_t length;   ///< The number of digits, from 1 to ::GMATH_DECIMAL_MAX_DIGITS.
  int exponent;    ///< The power of ten the digits are multiplied by.
} GMATH_Decimal;

/**
 * @brief The shortest decimal that rounds to @p x.
 *
 * Of all decimals that ::gmath_decimal_to_double rounds to @p x, this is one
 * with the fewest significant digits; of those, the one closest to @p x; and of
 * two equally close, the one whose last digit is even.  The interval of
 * decimals that round to @p x includes its ends when @p x's significand is even
 * (ties go to it) and excludes them when it is odd, and the interval below a
 * power of two is half the width of the one above it.
 *
 * How the decimal is spelled (`1e23`, `1.0E+23`, `100000000000000000000000`)
 * is the caller's; this gives the digits and the exponent.
 *
 * @param x   A finite `double`.
 * @param out Receives the decimal, only on success.
 * @return ::GMATH_OK; ::GMATH_ERR_INVALID for a NULL @p out, an infinity or a
 *         NaN (how a format spells those is its own).
 */
GMATH_API GMATH_Result gmath_decimal_shortest(double x, GMATH_Decimal * out);

/**
 * @brief Round the non-negative integer whose digits in radix @p radix are
 * @p digits to the nearest `double`, ties to even.
 *
 * A digit is `0` to `9`, then `a` to `z` or `A` to `Z` for 10 to 35, and must
 * be less than @p radix.  @p digits is @p length of them, most significant
 * first, with no sign, prefix or separator; leading zeros are allowed, and so
 * is any length.  This is the value of a binary, octal or hexadecimal literal,
 * and of `parseInt` once the sign, the prefix and the radix are read: rounded
 * correctly in every radix, not only those whose digits are whole bits.
 *
 * A value of 2^1024 - 2^970 or more is infinity (the tie at that value rounds
 * to the even significand, which is 2^1024), with ::GMATH_DECIMAL_OVERFLOW and
 * ::GMATH_DECIMAL_INEXACT; underflow cannot happen.  The cost is one pass over
 * the digits, with arithmetic on at most 1,088 bits for any length: once the
 * value is 2^1024 or more it can only grow, and the rest is only checked.
 *
 * @param digits The digits; not NUL-terminated.  May be NULL only when
 *               @p length is 0, which is refused.
 * @param length The number of digits, at least 1.
 * @param radix  From 2 to 36.
 * @param out    Receives the result, only on success.
 * @param flags  If not NULL, receives a set of `GMATH_DECIMAL_` flags, only
 *               on success.
 * @return ::GMATH_OK; ::GMATH_ERR_INVALID for a NULL @p out, a zero @p length,
 *         a NULL @p digits, a radix out of range or a character that is not a
 *         digit of the radix (nothing is written).
 */
GMATH_API GMATH_Result gmath_radix_to_double(const char * digits, size_t length,
                                             unsigned radix, double * out,
                                             unsigned * flags);

/**
 * @brief Read the longest run of digits of radix @p radix at the start of
 * @p text and round it as ::gmath_radix_to_double does.
 *
 * Only digits are read: a sign, a prefix such as `0x` and leading space are
 * the caller's, as is any rule about what may follow.  For `parseInt` the
 * caller reads the sign, chooses the radix and drops the prefix, then calls
 * this on the rest and negates the result for a minus sign (which is exact).
 *
 * @param text     The text; not NUL-terminated.  May be NULL only when
 *                 @p length is 0.
 * @param length   The bytes available.
 * @param radix    From 2 to 36.
 * @param out      Receives the result, only on success.
 * @param consumed If not NULL, receives the number of digits read, only on
 *                 success.
 * @param flags    If not NULL, receives a set of `GMATH_DECIMAL_` flags, only
 *                 on success.
 * @return ::GMATH_OK; ::GMATH_ERR_FORMAT when @p text does not start with a
 *         digit of the radix; ::GMATH_ERR_INVALID for a NULL @p out, a NULL
 *         @p text with a nonzero @p length or a radix out of range.  Nothing
 *         is written on failure.
 */
GMATH_API GMATH_Result gmath_radix_parse(const char * text, size_t length,
                                         unsigned radix, double * out,
                                         size_t * consumed, unsigned * flags);

/** How a value exactly halfway between two candidates is rounded. */
typedef enum {
  /** To the candidate whose last digit is even (IEEE 754, C's `printf`). */
  GMATH_DECIMAL_TIE_EVEN = 0,
  /** To the candidate of larger magnitude (ECMAScript's `toFixed` family). */
  GMATH_DECIMAL_TIE_AWAY = 1
} GMATH_DecimalTie;

/** The most fraction digits ::gmath_decimal_round_fraction gives. */
#define GMATH_DECIMAL_MAX_FRACTION 100
/**
 * The most significant digits ::gmath_decimal_round_significant gives: one
 * before the point and 100 after it, in exponential notation.
 */
#define GMATH_DECIMAL_MAX_SIGNIFICANT 101
/** The most digits either gives: 309 integer digits and 100 fraction digits. */
#define GMATH_DECIMAL_FIXED_MAX_DIGITS 409

/**
 * A rounded decimal: `(-1)^negative * digits * 10^exponent`.
 */
typedef struct GMATH_DecimalDigits {
  bool negative; ///< The sign bit of the `double`, even when the digits are zero.
  int exponent;  ///< The power of ten the digits are multiplied by.
  size_t length; ///< The number of digits, from 1 to ::GMATH_DECIMAL_FIXED_MAX_DIGITS.
  /** The digits, most significant first, NUL-terminated. */
  char digits[GMATH_DECIMAL_FIXED_MAX_DIGITS + 1];
} GMATH_DecimalDigits;

/**
 * @brief Round the exact value of @p x to @p fraction_digits digits after the
 * decimal point.
 *
 * The digits are those of the integer `n` nearest `|x| * 10^fraction_digits`,
 * with no leading zero ("0" when `n` is zero) and with its trailing zeros; the
 * exponent is `-fraction_digits`.  The value rounded is the `double`'s exact
 * binary value, not a shorter decimal that reads back to it: 1.005 is slightly
 * below 1.005, so it rounds to 1.00 under either tie rule.
 *
 * ECMAScript's `toFixed` is this with ::GMATH_DECIMAL_TIE_AWAY, for `|x|`
 * below 10^21; its sign is written when `x < 0`, so not for a negative zero.
 *
 * @param x               A finite `double`.
 * @param fraction_digits From 0 to ::GMATH_DECIMAL_MAX_FRACTION.
 * @param tie             How an exact halfway case is rounded.
 * @param out             Receives the digits, only on success.
 * @return ::GMATH_OK; ::GMATH_ERR_INVALID for a NULL @p out, an infinity, a
 *         NaN, a count out of range or an unknown @p tie.
 */
GMATH_API GMATH_Result gmath_decimal_round_fraction(double x,
                                                    unsigned fraction_digits,
                                                    GMATH_DecimalTie tie,
                                                    GMATH_DecimalDigits * out);

/**
 * @brief Round the exact value of @p x to @p significant_digits significant
 * digits.
 *
 * There are exactly @p significant_digits digits, trailing zeros included, and
 * the first is not '0' unless @p x is zero, when all are and the exponent is
 * `1 - significant_digits`.  In every case the power of ten of the first digit
 * is `exponent + length - 1`, which is ECMAScript's `e`: `toPrecision(p)` is
 * this with @p significant_digits `p`, and `toExponential(f)` with `f + 1`,
 * both with ::GMATH_DECIMAL_TIE_AWAY.
 *
 * @param x                  A finite `double`.
 * @param significant_digits From 1 to ::GMATH_DECIMAL_MAX_SIGNIFICANT.
 * @param tie                How an exact halfway case is rounded.
 * @param out                Receives the digits, only on success.
 * @return As ::gmath_decimal_round_fraction.
 */
GMATH_API GMATH_Result gmath_decimal_round_significant(
    double x, unsigned significant_digits, GMATH_DecimalTie tie,
    GMATH_DecimalDigits * out);

/** The most digits a shortest spelling of a `double` needs in any radix. */
#define GMATH_RADIX_SHORTEST_MAX_DIGITS 55

/**
 * A finite `double` in radix `r`: `(-1)^negative * digits * r^exponent`, with
 * the digits read in radix `r`.
 */
typedef struct GMATH_RadixDigits {
  bool negative; ///< The sign bit of the `double`, so -0 is negative.
  int exponent;  ///< The power of the radix the digits are multiplied by.
  size_t length; ///< The number of digits, from 1 to ::GMATH_RADIX_SHORTEST_MAX_DIGITS.
  /**
   * @brief The digits `0` to `9` and `a` to `z`, most significant first,
   * NUL-terminated.
   *
   * No leading zero and no trailing zero, except that zero is the one digit
   * "0" with an exponent of 0.
   */
  char digits[GMATH_RADIX_SHORTEST_MAX_DIGITS + 1];
} GMATH_RadixDigits;

/**
 * @brief The shortest digits in radix @p radix that round to @p x.
 *
 * ::gmath_decimal_shortest in any radix: of all numbers written in that radix
 * that round to @p x (to nearest, ties to even), one with the fewest
 * significant digits; of those, the one closest to @p x; and of two equally
 * close, the one whose digits form an even integer (in an odd radix that is not
 * the same as an even last digit).  This is the form ECMA-262 recommends for
 * `Number.prototype.toString(radix)` (Number::toString); how it is spelled,
 * with a point, zeros or an exponent, is the caller's.  In radix 10 the result
 * is ::gmath_decimal_shortest's.
 *
 * @param x     A finite `double`.
 * @param radix From 2 to 36.
 * @param out   Receives the digits, only on success.
 * @return ::GMATH_OK; ::GMATH_ERR_INVALID for a NULL @p out, an infinity, a
 *         NaN or a radix out of range.
 */
GMATH_API GMATH_Result gmath_radix_shortest(double x, unsigned radix,
                                            GMATH_RadixDigits * out);

#ifdef __cplusplus
}
#endif

#endif /* GHOTI_IO_GMATH_DECIMAL_H */
