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
 * @file bigint.h
 *
 * Arbitrary-precision integers in limb arrays the caller owns: the arithmetic,
 * bitwise, comparison and conversion operations ECMAScript's BigInt needs
 * (ECMA-262, 2026 edition, 6.1.6.2 and 21.2), for a caller that keeps each
 * integer in storage of its own, which may move between calls.
 *
 * - An integer is sign and magnitude: 32-bit limbs, least significant first,
 *   canonical (no zero top limb; zero has no limbs and is not negative).  A
 *   non-canonical operand is refused with ::GMATH_ERR_INVALID.
 * - Nothing allocates.  Each operation has a `_size` call that returns the
 *   limbs its result (and, where it needs one, its scratch) must have; the
 *   caller allocates them and calls the operation.  A buffer below its measure
 *   is refused.  Buffers must not overlap an operand or each other.
 * - A result whose magnitude would have more than `max_bits` bits is refused
 *   with ::GMATH_ERR_LIMIT.  ::GMATH_ERR_OOM is never returned: the caller's
 *   allocation failure is the caller's to report.
 * - Multiply, divide, power and the digit conversions also come as jobs
 *   (::GMATH_IntJob) the caller steps with a work budget in bits; a step
 *   overruns its budget by less than ::GMATH_INT_QUANTUM_BITS.
 * - An output parameter is written only on success.  On failure a result
 *   buffer's limbs are unspecified and its count and sign are unchanged.
 *
 * The design, and why each choice was made, is in documentation/design.md,
 * "Arbitrary-precision integers".
 */

#ifndef GHOTI_IO_GMATH_BIGINT_H
#define GHOTI_IO_GMATH_BIGINT_H

#include <ghoti.io/math/macros.h>

#include <ghoti.io/math/core.h>
#include <ghoti.io/math/decimal.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** One limb: 32 bits on every target. */
typedef uint32_t GMATH_Limb;

/** The bits in one ::GMATH_Limb. */
#define GMATH_LIMB_BITS 32

/** The largest `max_bits` any call accepts: 2^32. */
#define GMATH_INT_BITS_MAX (UINT64_C(1) << 32)

/**
 * The most work, in bits, one quantum of a job costs; a step overruns its
 * budget by less than this.  See ::gmath_int_mul_step.
 */
#define GMATH_INT_QUANTUM_BITS 36864u

/** ::gmath_int_compare_double's answer when the `double` is a NaN. */
#define GMATH_INT_UNORDERED 2

/**
 * An integer the call reads: sign and magnitude.
 *
 * Canonical: `limbs[count - 1] != 0` when `count > 0`, and a zero
 * (`count == 0`) is not negative.  @p limbs may be NULL only when @p count is
 * 0.  The call reads the limbs and keeps no pointer to them.
 */
typedef struct GMATH_Int {
  const GMATH_Limb * limbs; ///< The magnitude, least significant limb first.
  size_t count;             ///< The number of limbs.
  bool negative;            ///< Whether the value is below zero.
} GMATH_Int;

/**
 * Where a call writes an integer: the caller's limbs and their capacity, and
 * on success the count and sign of the canonical result.
 */
typedef struct GMATH_IntBuf {
  GMATH_Limb * limbs; ///< The caller's storage; may be NULL when capacity is 0.
  size_t capacity;    ///< The limbs available at @p limbs.
  size_t count;       ///< Written on success: the limbs the result uses.
  bool negative;      ///< Written on success: the result's sign.
} GMATH_IntBuf;

/** The words in a ::GMATH_IntJob. */
#define GMATH_INT_JOB_WORDS 512

/**
 * The whole state of one resumable operation, owned by the caller.
 *
 * It holds no pointer, so it may be copied or moved between steps.  Its words
 * are private; a job is made only by a `_begin` call and used only by the
 * matching `_step` call.
 */
typedef struct GMATH_IntJob {
  uint64_t words[GMATH_INT_JOB_WORDS]; ///< Private.
} GMATH_IntJob;

/* ------------------------------------------------------------------------ */
/* Linear operations                                                         */
/* ------------------------------------------------------------------------ */

/**
 * @brief The limbs ::gmath_int_add or ::gmath_int_sub needs for its result.
 *
 * @param a, b      The operands.
 * @param out_limbs Receives the measure, only on success.
 * @return ::GMATH_OK; ::GMATH_ERR_INVALID for a non-canonical operand or a
 *         NULL @p out_limbs.
 */
GMATH_API GMATH_Result gmath_int_add_size(GMATH_Int a, GMATH_Int b, size_t * out_limbs);

/**
 * @brief `a + b`.
 *
 * @param a, b     The operands.
 * @param max_bits The most bits the result's magnitude may have, at most
 *                 ::GMATH_INT_BITS_MAX.
 * @param out      The result, with at least ::gmath_int_add_size limbs.
 * @return ::GMATH_OK; ::GMATH_ERR_LIMIT when the result is wider than
 *         @p max_bits; ::GMATH_ERR_INVALID for a non-canonical operand, a
 *         NULL or short or overlapping @p out, or @p max_bits too large.
 */
GMATH_API GMATH_Result gmath_int_add(GMATH_Int a, GMATH_Int b, uint64_t max_bits,
                                     GMATH_IntBuf * out);

/** @brief `a - b`; as ::gmath_int_add, measured by ::gmath_int_add_size. */
GMATH_API GMATH_Result gmath_int_sub(GMATH_Int a, GMATH_Int b, uint64_t max_bits,
                                     GMATH_IntBuf * out);

/**
 * @brief `-a` into @p out, which needs `a.count` limbs.  -0 is 0.
 *
 * @return ::GMATH_OK; ::GMATH_ERR_INVALID for a non-canonical @p a or a NULL,
 *         short or overlapping @p out.
 */
GMATH_API GMATH_Result gmath_int_neg(GMATH_Int a, GMATH_IntBuf * out);

/**
 * @brief The limbs ::gmath_int_shift_left needs.
 *
 * @param a         The value shifted.
 * @param shift     The shift: positive is left, negative is right.
 * @param max_bits  As for ::gmath_int_add.
 * @param out_limbs Receives the measure, only on success.
 * @return ::GMATH_OK; ::GMATH_ERR_LIMIT when the result is certainly wider
 *         than @p max_bits; ::GMATH_ERR_INVALID as for ::gmath_int_add_size.
 */
GMATH_API GMATH_Result gmath_int_shift_left_size(GMATH_Int a, GMATH_Int shift,
                                                 uint64_t max_bits, size_t * out_limbs);

/**
 * @brief `floor(a * 2^shift)`: ECMAScript's BigInt::leftShift, and with the
 * shift negated its signedRightShift (a right shift rounds toward minus
 * infinity, so -1 shifted right is -1).
 *
 * @return ::GMATH_OK; ::GMATH_ERR_LIMIT; ::GMATH_ERR_INVALID, as for
 *         ::gmath_int_add.
 */
GMATH_API GMATH_Result gmath_int_shift_left(GMATH_Int a, GMATH_Int shift, uint64_t max_bits,
                                            GMATH_IntBuf * out);

/**
 * @brief The limbs ::gmath_int_and, ::gmath_int_or, ::gmath_int_xor and
 * ::gmath_int_not need: `max(a.count, b.count) + 1` (pass a zero @p b for
 * not).
 *
 * @return ::GMATH_OK; ::GMATH_ERR_INVALID as for ::gmath_int_add_size.
 */
GMATH_API GMATH_Result gmath_int_bitwise_size(GMATH_Int a, GMATH_Int b, size_t * out_limbs);

/**
 * @brief `a & b`, with each operand read as an infinite two's-complement
 * string of bits (BigInt::bitwiseAND).
 *
 * @return As for ::gmath_int_add.
 */
GMATH_API GMATH_Result gmath_int_and(GMATH_Int a, GMATH_Int b, uint64_t max_bits,
                                     GMATH_IntBuf * out);

/** @brief `a | b` in two's complement; as ::gmath_int_and. */
GMATH_API GMATH_Result gmath_int_or(GMATH_Int a, GMATH_Int b, uint64_t max_bits,
                                    GMATH_IntBuf * out);

/** @brief `a ^ b` in two's complement; as ::gmath_int_and. */
GMATH_API GMATH_Result gmath_int_xor(GMATH_Int a, GMATH_Int b, uint64_t max_bits,
                                     GMATH_IntBuf * out);

/** @brief `~a`, which is `-a - 1`; as ::gmath_int_and. */
GMATH_API GMATH_Result gmath_int_not(GMATH_Int a, uint64_t max_bits, GMATH_IntBuf * out);

/**
 * @brief Compare two integers.
 *
 * @param out_order Receives -1, 0 or 1 as `a` is below, equal to or above
 *                  `b`, only on success.
 * @return ::GMATH_OK; ::GMATH_ERR_INVALID for a non-canonical operand or a
 *         NULL @p out_order.
 */
GMATH_API GMATH_Result gmath_int_compare(GMATH_Int a, GMATH_Int b, int * out_order);

/**
 * @brief Compare an integer with a `double` by their exact values.
 *
 * -0 equals 0, an infinity is beyond every integer, and a fraction counts
 * (2 is below 2.5).  This is what ECMAScript's IsLessThan and IsLooselyEqual
 * need when one side is a BigInt.
 *
 * @param out_order Receives -1, 0 or 1 as `a` is below, equal to or above
 *                  `d`, or ::GMATH_INT_UNORDERED when `d` is a NaN, only on
 *                  success.
 * @return As for ::gmath_int_compare.
 */
GMATH_API GMATH_Result gmath_int_compare_double(GMATH_Int a, double d, int * out_order);

/**
 * @brief The limbs ::gmath_int_as_uint_n needs.
 *
 * @param a         The value.
 * @param bits      The width, any value (ECMAScript's index is at most
 *                  2^53 - 1).
 * @param max_bits  As for ::gmath_int_add.
 * @param out_limbs Receives the measure, only on success.
 * @return ::GMATH_OK; ::GMATH_ERR_LIMIT when the result is certainly wider
 *         than @p max_bits (asUintN of a negative value narrower than
 *         @p bits is exactly @p bits wide); ::GMATH_ERR_INVALID as for
 *         ::gmath_int_add_size.
 */
GMATH_API GMATH_Result gmath_int_as_uint_n_size(GMATH_Int a, uint64_t bits, uint64_t max_bits,
                                                size_t * out_limbs);

/**
 * @brief The limbs ::gmath_int_as_int_n needs: never more than @p a has, nor
 * more than @p bits need.
 *
 * @return ::GMATH_OK; ::GMATH_ERR_INVALID as for ::gmath_int_add_size.
 */
GMATH_API GMATH_Result gmath_int_as_int_n_size(GMATH_Int a, uint64_t bits, size_t * out_limbs);

/**
 * @brief `a` modulo 2^bits, from 0 to 2^bits - 1 (BigInt.asUintN).
 * @return As for ::gmath_int_add.
 */
GMATH_API GMATH_Result gmath_int_as_uint_n(GMATH_Int a, uint64_t bits, uint64_t max_bits,
                                           GMATH_IntBuf * out);

/**
 * @brief `a` modulo 2^bits, from -2^(bits-1) to 2^(bits-1) - 1
 * (BigInt.asIntN); 0 when @p bits is 0.
 * @return As for ::gmath_int_add.
 */
GMATH_API GMATH_Result gmath_int_as_int_n(GMATH_Int a, uint64_t bits, uint64_t max_bits,
                                          GMATH_IntBuf * out);

/**
 * @brief The nearest `double` to @p a, ties to even; infinity when the
 * magnitude is at least the largest `double` plus half a unit in its last
 * place.  Reads at most 33 limbs.
 *
 * @param out   Receives the result, only on success.
 * @param flags If not NULL, receives ::GMATH_DECIMAL_INEXACT and
 *              ::GMATH_DECIMAL_OVERFLOW as they apply, only on success.
 * @return ::GMATH_OK; ::GMATH_ERR_INVALID for a non-canonical @p a or a NULL
 *         @p out.
 */
GMATH_API GMATH_Result gmath_int_to_double(GMATH_Int a, double * out, unsigned * flags);

/**
 * @brief The limbs ::gmath_int_from_double needs for @p d.
 *
 * @return ::GMATH_OK; ::GMATH_ERR_LIMIT when @p d's magnitude is wider than
 *         @p max_bits; ::GMATH_ERR_INVALID when @p d is a NaN, an infinity or
 *         not an integer, or @p out_limbs is NULL.
 */
GMATH_API GMATH_Result gmath_int_from_double_size(double d, uint64_t max_bits,
                                                  size_t * out_limbs);

/**
 * @brief The integer equal to @p d, which must be finite and integral; -0
 * gives 0 (ECMAScript's NumberToBigInt, whose RangeError is the caller's).
 * @return As for ::gmath_int_from_double_size, and ::GMATH_ERR_INVALID for a
 *         NULL or short @p out.
 */
GMATH_API GMATH_Result gmath_int_from_double(double d, uint64_t max_bits, GMATH_IntBuf * out);

/* ------------------------------------------------------------------------ */
/* Multiply                                                                  */
/* ------------------------------------------------------------------------ */

/**
 * @brief Measure `a * b`.
 *
 * @param a, b          The operands.
 * @param max_bits      As for ::gmath_int_add.
 * @param out_limbs     Receives the limbs the result needs, only on success.
 * @param scratch_limbs Receives the limbs of scratch the multiply needs, only
 *                      on success.
 * @return ::GMATH_OK; ::GMATH_ERR_LIMIT when the product is certainly wider
 *         than @p max_bits; ::GMATH_ERR_INVALID for a non-canonical operand,
 *         a NULL output or @p max_bits too large.
 */
GMATH_API GMATH_Result gmath_int_mul_size(GMATH_Int a, GMATH_Int b, uint64_t max_bits,
                                          size_t * out_limbs, size_t * scratch_limbs);

/**
 * @brief `a * b`, all at once: ::gmath_int_mul_begin and one unlimited step.
 *
 * @param scratch          At least ::gmath_int_mul_size's scratch limbs; may
 *                         be NULL when that is 0.
 * @param scratch_capacity The limbs at @p scratch.
 * @return As for ::gmath_int_mul_step.
 */
GMATH_API GMATH_Result gmath_int_mul(GMATH_Int a, GMATH_Int b, uint64_t max_bits,
                                     GMATH_IntBuf * out, GMATH_Limb * scratch,
                                     size_t scratch_capacity);

/**
 * @brief Measure `a * b` as ::gmath_int_mul_size does, and make @p job the
 * resumable multiply.
 *
 * The work begin does is constant (it reads the operands' counts and top
 * limbs only).
 *
 * @return As for ::gmath_int_mul_size, and ::GMATH_ERR_INVALID for a NULL
 *         @p job.  On failure the job is not usable.
 */
GMATH_API GMATH_Result gmath_int_mul_begin(GMATH_IntJob * job, GMATH_Int a, GMATH_Int b,
                                           uint64_t max_bits, size_t * out_limbs,
                                           size_t * scratch_limbs);

/**
 * @brief Do up to @p budget_bits of the multiply @p job began.
 *
 * @p a and @p b are the job's operands, with the counts and signs it began
 * with and the same limbs, at whatever address they now have; @p out and
 * @p scratch are the buffers the measure asked for, also at any address, and
 * must hold what the previous step left in them.
 *
 * Work is counted in bits: each inner-loop iteration over a limb costs
 * ::GMATH_LIMB_BITS, and every ::GMATH_LIMB_BITS charged touches at most three
 * limbs or characters, so the figure measures the memory traffic.  The step does whole quanta of at most
 * ::GMATH_INT_QUANTUM_BITS and starts one only while it has spent less than
 * @p budget_bits, so `*spent_bits < budget_bits + GMATH_INT_QUANTUM_BITS`,
 * and unless the job finished, `*spent_bits >= budget_bits`.  Every step
 * makes progress.
 *
 * @param budget_bits At least 1.
 * @param spent_bits  If not NULL, receives the work done, also on failure.
 * @param done        Receives whether the job finished; when it did, @p out
 *                    holds the result.  Written only on success.
 * @return ::GMATH_OK (finished or not, as @p done says); ::GMATH_ERR_LIMIT
 *         when the product is wider than the job's `max_bits` (the job is
 *         finished); ::GMATH_ERR_INVALID for operands or buffers other than
 *         the job's, a job that is not a multiply or has finished, a zero
 *         budget or a NULL @p done.
 */
GMATH_API GMATH_Result gmath_int_mul_step(GMATH_IntJob * job, GMATH_Int a, GMATH_Int b,
                                          GMATH_IntBuf * out, GMATH_Limb * scratch,
                                          size_t scratch_capacity, uint64_t budget_bits,
                                          uint64_t * spent_bits, bool * done);

/* ------------------------------------------------------------------------ */
/* Divide                                                                    */
/* ------------------------------------------------------------------------ */

/**
 * @brief Measure the division of @p a by @p b.
 *
 * @param quotient_limbs  Receives the limbs the quotient needs.
 * @param remainder_limbs Receives the limbs the remainder needs.
 * @param scratch_limbs   Receives the limbs of scratch the division needs.
 * @return ::GMATH_OK; ::GMATH_ERR_INVALID for a non-canonical operand, a zero
 *         @p b (ECMAScript's RangeError is the caller's) or a NULL output.
 */
GMATH_API GMATH_Result gmath_int_divrem_size(GMATH_Int a, GMATH_Int b, size_t * quotient_limbs,
                                             size_t * remainder_limbs, size_t * scratch_limbs);

/**
 * @brief The quotient of @p a by @p b truncated toward zero, and the remainder
 * with the sign of @p a (BigInt::divide and BigInt::remainder), all at once.
 *
 * @param quotient  The quotient, or NULL when it is not wanted.
 * @param remainder The remainder, or NULL when it is not wanted; not both NULL.
 * @return As for ::gmath_int_divrem_step.
 */
GMATH_API GMATH_Result gmath_int_divrem(GMATH_Int a, GMATH_Int b, GMATH_IntBuf * quotient,
                                        GMATH_IntBuf * remainder, GMATH_Limb * scratch,
                                        size_t scratch_capacity);

/**
 * @brief Measure the division as ::gmath_int_divrem_size does, and make
 * @p job the resumable division, producing the quotient, the remainder or
 * both as @p want_quotient and @p want_remainder say (not neither).
 */
GMATH_API GMATH_Result gmath_int_divrem_begin(GMATH_IntJob * job, GMATH_Int a, GMATH_Int b,
                                              bool want_quotient, bool want_remainder,
                                              size_t * quotient_limbs, size_t * remainder_limbs,
                                              size_t * scratch_limbs);

/**
 * @brief Do up to @p budget_bits of the division @p job began; as
 * ::gmath_int_mul_step.  @p quotient and @p remainder are NULL exactly when
 * begin was told they are not wanted.
 */
GMATH_API GMATH_Result gmath_int_divrem_step(GMATH_IntJob * job, GMATH_Int a, GMATH_Int b,
                                             GMATH_IntBuf * quotient, GMATH_IntBuf * remainder,
                                             GMATH_Limb * scratch, size_t scratch_capacity,
                                             uint64_t budget_bits, uint64_t * spent_bits,
                                             bool * done);

/* ------------------------------------------------------------------------ */
/* Power                                                                     */
/* ------------------------------------------------------------------------ */

/**
 * @brief Measure `a ** e`.
 *
 * @param e The exponent, not negative (ECMAScript's RangeError is the
 *          caller's).
 * @return ::GMATH_OK; ::GMATH_ERR_LIMIT when the power is certainly wider than
 *         @p max_bits (which the exponent alone shows for a base other than
 *         0, 1 and -1 when it is above @p max_bits); ::GMATH_ERR_INVALID for a
 *         non-canonical operand, a negative @p e or a NULL output.
 */
GMATH_API GMATH_Result gmath_int_pow_size(GMATH_Int a, GMATH_Int e, uint64_t max_bits,
                                          size_t * out_limbs, size_t * scratch_limbs);

/** @brief `a ** e`, with `0 ** 0` = 1, all at once; as ::gmath_int_mul. */
GMATH_API GMATH_Result gmath_int_pow(GMATH_Int a, GMATH_Int e, uint64_t max_bits,
                                     GMATH_IntBuf * out, GMATH_Limb * scratch,
                                     size_t scratch_capacity);

/** @brief Measure `a ** e` and make @p job the resumable power. */
GMATH_API GMATH_Result gmath_int_pow_begin(GMATH_IntJob * job, GMATH_Int a, GMATH_Int e,
                                           uint64_t max_bits, size_t * out_limbs,
                                           size_t * scratch_limbs);

/**
 * @brief Do up to @p budget_bits of the power @p job began; as
 * ::gmath_int_mul_step.  Only the base is passed again: the job keeps the
 * exponent.  ::GMATH_ERR_LIMIT may come from any step, as soon as an
 * intermediate power shows the result is too wide.
 */
GMATH_API GMATH_Result gmath_int_pow_step(GMATH_IntJob * job, GMATH_Int a, GMATH_IntBuf * out,
                                          GMATH_Limb * scratch, size_t scratch_capacity,
                                          uint64_t budget_bits, uint64_t * spent_bits,
                                          bool * done);

/* ------------------------------------------------------------------------ */
/* Digits                                                                    */
/* ------------------------------------------------------------------------ */

/**
 * @brief Measure the integer @p length digits in @p radix spell.
 *
 * The measure is constant work: it is taken from @p length and @p max_bits,
 * not from the digits, so leading zeros count toward it.  The result's measure
 * never exceeds what @p max_bits allows, plus one limb.  The scratch is zero
 * for a radix that is a power of two and for a text too short for the
 * divide-and-conquer reading (some thousands of digits); above, it is a small
 * multiple of the limbs the digits can need, counting no more digits than
 * @p max_bits allows.
 *
 * @param digits        The digits (checked by the conversion, not here).
 * @param length        The number of digits, at least 1.
 * @param radix         2 to 36.
 * @param max_bits      As for ::gmath_int_add.
 * @param out_limbs     Receives the result's measure, only on success.
 * @param scratch_limbs Receives the limbs of scratch the reading needs.
 * @return ::GMATH_OK; ::GMATH_ERR_INVALID for a radix out of range, a zero
 *         @p length, a NULL @p digits or a NULL output.
 */
GMATH_API GMATH_Result gmath_int_from_digits_size(const char * digits, size_t length,
                                                  unsigned radix, uint64_t max_bits,
                                                  size_t * out_limbs, size_t * scratch_limbs);

/**
 * @brief The integer `(-1)^negative * digits` in @p radix, all at once.
 *
 * @p digits holds only digits: `0`-`9`, then letters of either case for 10 to
 * 35, each below @p radix.  No sign, prefix, separator or space: those belong
 * to each format's grammar and its caller.  Leading zeros are allowed.  A zero
 * is never negative.
 *
 * @param scratch          At least ::gmath_int_from_digits_size's scratch
 *                         limbs; may be NULL when that is 0.
 * @param scratch_capacity The limbs at @p scratch.
 * @return ::GMATH_OK; ::GMATH_ERR_LIMIT when the value is wider than
 *         @p max_bits; ::GMATH_ERR_INVALID for a character that is not a digit
 *         of the radix, and as for ::gmath_int_from_digits_size.
 */
GMATH_API GMATH_Result gmath_int_from_digits(const char * digits, size_t length, unsigned radix,
                                             bool negative, uint64_t max_bits,
                                             GMATH_IntBuf * out, GMATH_Limb * scratch,
                                             size_t scratch_capacity);

/** @brief Measure as ::gmath_int_from_digits_size and make @p job the reading. */
GMATH_API GMATH_Result gmath_int_from_digits_begin(GMATH_IntJob * job, const char * digits,
                                                   size_t length, unsigned radix, bool negative,
                                                   uint64_t max_bits, size_t * out_limbs,
                                                   size_t * scratch_limbs);

/**
 * @brief Do up to @p budget_bits of the reading @p job began; as
 * ::gmath_int_mul_step.  @p digits are the same digits, at any address.  A
 * digit or a leading zero read costs ::GMATH_LIMB_BITS of work, as a limb does.
 */
GMATH_API GMATH_Result gmath_int_from_digits_step(GMATH_IntJob * job, const char * digits,
                                                  size_t length, GMATH_IntBuf * out,
                                                  GMATH_Limb * scratch, size_t scratch_capacity,
                                                  uint64_t budget_bits, uint64_t * spent_bits,
                                                  bool * done);

/**
 * @brief Measure @p a written in @p radix.
 *
 * @param out_chars     Receives the characters the text needs (an upper
 *                      bound, the sign included), only on success.
 * @param scratch_limbs Receives the limbs of scratch the conversion needs.
 * @return ::GMATH_OK; ::GMATH_ERR_INVALID for a non-canonical @p a, a radix
 *         out of range or a NULL output.
 */
GMATH_API GMATH_Result gmath_int_to_digits_size(GMATH_Int a, unsigned radix, size_t * out_chars,
                                                size_t * scratch_limbs);

/**
 * @brief @p a in @p radix, all at once: lowercase digits after a `-` for a
 * negative value, no leading zero ("0" for zero), not NUL-terminated
 * (BigInt.prototype.toString).
 *
 * @param chars      At least ::gmath_int_to_digits_size's characters.
 * @param capacity   The characters at @p chars.
 * @param out_length Receives the characters written, from `chars[0]`, only
 *                   on success.
 * @return As for ::gmath_int_to_digits_step.
 */
GMATH_API GMATH_Result gmath_int_to_digits(GMATH_Int a, unsigned radix, char * chars,
                                           size_t capacity, size_t * out_length,
                                           GMATH_Limb * scratch, size_t scratch_capacity);

/** @brief Measure as ::gmath_int_to_digits_size and make @p job the writing. */
GMATH_API GMATH_Result gmath_int_to_digits_begin(GMATH_IntJob * job, GMATH_Int a,
                                                 unsigned radix, size_t * out_chars,
                                                 size_t * scratch_limbs);

/**
 * @brief Do up to @p budget_bits of the writing @p job began; as
 * ::gmath_int_mul_step.  A character written or moved costs
 * ::GMATH_LIMB_BITS of work.  @p out_length is written when the job finishes.
 */
GMATH_API GMATH_Result gmath_int_to_digits_step(GMATH_IntJob * job, GMATH_Int a, char * chars,
                                                size_t capacity, size_t * out_length,
                                                GMATH_Limb * scratch, size_t scratch_capacity,
                                                uint64_t budget_bits, uint64_t * spent_bits,
                                                bool * done);

#ifdef __cplusplus
}
#endif

#endif /* GHOTI_IO_GMATH_BIGINT_H */
