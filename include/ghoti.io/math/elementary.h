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
 * @file elementary.h
 *
 * Elementary functions on `double` that give the same bits on every target.
 *
 * Each function uses IEEE 754 addition, subtraction, multiplication and
 * division in a fixed order and integer arithmetic.  It never calls the
 * C library's `<math.h>` (`make check-libm` refuses every libm symbol), never
 * contracts operations into a fused multiply-add, and never computes in
 * extended precision, so
 * the result does not depend on the libm, the CPU or the byte order of the host
 * (AD-17, AD-22). Explicit integer `gmath_fma`/`gmath_fmaf` APIs in basic.h
 * round an exact product-plus-sum once without changing these kernels.
 * The library must be built with `-ffp-contract=off` and, on
 * 32-bit x86, with SSE math;
 * `make check-fp-contract` and `make check-no-x87` enforce both.
 */

#ifndef GHOTI_IO_GMATH_ELEMENTARY_H
#define GHOTI_IO_GMATH_ELEMENTARY_H

#include <ghoti.io/math/macros.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief The sine of @p x, in radians.
 *
 * Correctly rounded: the double nearest to the exact value, ties to even, for every
 * finite @p x up to `DBL_MAX`.  The argument is reduced exactly, so a huge @p x next
 * to a multiple of pi/2 is as accurate as any other.  A computation in double with a
 * proven error bound decides almost every argument; the others are computed
 * again in 256 bits.  That those decide is known, by published exhaustive searches,
 * for |x| <= 2.57 and |x| >= 2^10; between them no published figure was found, and
 * there the error is proven to be at most 0.5 + 2^-186 ulp (documentation/design.md).
 *
 * Special values follow C99 Annex F.  `gmath_sin(+-0)` is `+-0`, without an
 * exception, and an @p x below 2^-27 in magnitude is returned unchanged, with
 * inexact, and underflow if it is subnormal.  An infinite @p x raises the invalid
 * exception and gives a NaN; a NaN gives a NaN.  Every NaN returned is the
 * same quiet NaN (all bits of the sign and payload fixed), so results hash
 * identically on every target.
 *
 * @param x The angle, in radians.
 * @return sin(@p x).
 */
GMATH_API double gmath_sin(double x);

/**
 * @brief The cosine of @p x, in radians.
 *
 * Correctly rounded in the way of ::gmath_sin, for every finite @p x; the range
 * without a published figure is 1.57 < |x| < 2^10.
 *
 * `gmath_cos(+-0)` is 1, without an exception, and the cosine of any other @p x below
 * 2^-27 in magnitude is 1 with inexact.
 * An infinite or NaN @p x gives the NaN described at ::gmath_sin.
 *
 * @param x The angle, in radians.
 * @return cos(@p x).
 */
GMATH_API double gmath_cos(double x);

/**
 * @brief The tangent of @p x, in radians.
 *
 * Correctly rounded in the way of ::gmath_sin, for every finite @p x; the range
 * without a published figure is 1.107 < |x| < 16.
 *
 * Zeros and an @p x below 2^-27 in magnitude are handled as by ::gmath_sin.  The
 * result is always finite: no double is close enough to an odd multiple of
 * pi/2 for the tangent to overflow.  An infinite or NaN @p x gives the NaN
 * described at ::gmath_sin.
 *
 * @param x The angle, in radians.
 * @return tan(@p x).
 */
GMATH_API double gmath_tan(double x);

/**
 * @brief Binary32 sine in radians, within 1 ulp under round-to-nearest.
 *
 * Signed zeros return unchanged without exceptions. Infinity gives canonical
 * float NaN with invalid; NaNs canonicalize, with invalid only for signaling
 * NaNs. Nonzero subnormal inputs return x with underflow and inexact. Other
 * inexact tiny results raise underflow/inexact; other finite calls may raise
 * inexact. errno, incoming flags and rounding mode are preserved. Accuracy
 * assumes the default IEEE round-to-nearest environment.
 *
 * @param x The binary32 angle, in radians.
 * @return sin(@p x), in binary32.
 */
GMATH_API float gmath_sinf(float x);

/**
 * @brief Binary32 cosine in radians, within 1 ulp under round-to-nearest.
 *
 * Both zeros give 1 without exceptions; subnormal arguments give 1 without
 * underflow. The NaN, infinity and state policy is that of ::gmath_sinf.
 * Inexact tiny results raise underflow/inexact; other finite calls may raise
 * inexact. Accuracy assumes round-to-nearest.
 *
 * @param x The binary32 angle, in radians.
 * @return cos(@p x), in binary32.
 */
GMATH_API float gmath_cosf(float x);

/**
 * @brief Binary32 tangent in radians, within 1 ulp under round-to-nearest.
 *
 * Signed zeros, NaNs, infinities, tiny inputs/results and state preservation
 * follow ::gmath_sinf. A final float overflow raises overflow and inexact.
 * Accuracy assumes round-to-nearest; larger finite arguments use the full
 * argument reduction of ::gmath_tan before a single float narrowing.
 *
 * @param x The binary32 angle, in radians.
 * @return tan(@p x), in binary32.
 */
GMATH_API float gmath_tanf(float x);

/**
 * @brief e raised to the power @p x, correctly rounded.
 *
 * The result is the double nearest to the exact value, ties to even, for every
 * @p x, the subnormal results included (rounded once): the same bits on every
 * target.  It is computed in double with a proven error bound and, for the few
 * arguments that bound cannot decide (about one in 4096), again to 240 bits;
 * those take some thousands of times longer.  Assumes the default IEEE
 * round-to-nearest environment.
 *
 * Special values are those of C99 Annex F and of ECMAScript's `Math.exp`.
 * `gmath_exp(+-0)` is 1, `gmath_exp(+inf)` is `+inf`, `gmath_exp(-inf)` is
 * `+0`.  A @p x above about 709.78 overflows to `+inf` (raising overflow and
 * inexact) and one below about -745.13 underflows to `+0` (raising underflow
 * and inexact); between -745.13 and -708.40 the result is subnormal.  A NaN
 * gives the quiet NaN described at ::gmath_sin.
 *
 * @param x The exponent.
 * @return e^@p x.
 */
GMATH_API double gmath_exp(double x);

/** @brief Native long double; certified one-local-ULP enclosure, fixed nearest/ties-even.
 * Requires 2 MiB of usable thread stack.
 * Exact results add no flags; nonexact tiny results add underflow/inexact.
 * Canonical NaNs; errno, controls and incoming flags are preserved.
 * See documentation/long-double.md for the format and exceptional-value contract. */
GMATH_API long double gmath_expl(long double x);

/**
 * @brief Binary32 e raised to @p x, within 1 float ulp under nearest rounding.
 *
 * Both zeros return 1, +infinity returns infinity and -infinity returns +0,
 * without exceptions. NaNs canonicalize, raising invalid only for signaling
 * NaNs. Every other finite nonzero input raises inexact, with overflow for
 * overflowing results and underflow for tiny results. The first overflowing
 * float input is 0x1.62e430p+6; inputs <=-0x1.9fe36ap+6 round to zero. Those
 * classified tails return infinity/zero in every mode. errno, mode and incoming
 * flags are preserved. Numerical accuracy assumes the default nearest
 * environment; full libm errno/directed-rounding compatibility is not promised.
 *
 * @param x The exponent.
 * @return e^@p x as a float.
 */
GMATH_API float gmath_expf(float x);

/**
 * @brief Two raised to @p x, within 1 ulp under round-to-nearest.
 *
 * Every integer exponent from -1074 through 1023 returns its exact binary
 * power without exceptions. Both zeros return 1; +infinity returns infinity,
 * and -infinity returns +0, without exceptions. NaNs are canonicalized, with
 * invalid raised for signaling NaNs. Finite x>=1024 overflows with overflow
 * and inexact; x<=-1075 rounds to +0 with underflow and inexact. Other inexact
 * subnormal results raise underflow and inexact. errno, the rounding mode and
 * incoming exceptions are preserved. Like the other elementary kernels, the
 * numerical contract assumes the default IEEE round-to-nearest environment.
 *
 * @param x The exponent.
 * @return 2^@p x.
 */
GMATH_API double gmath_exp2(double x);

/** @brief Native long double; certified one-local-ULP enclosure, fixed nearest/ties-even.
 * Requires 2 MiB of usable thread stack.
 * Exact results add no flags; nonexact tiny results add underflow/inexact.
 * Canonical NaNs; errno, controls and incoming flags are preserved.
 * See documentation/long-double.md for the format and exceptional-value contract. */
GMATH_API long double gmath_exp2l(long double x);

/**
 * @brief Binary32 two raised to @p x, within 1 float ulp under nearest rounding.
 *
 * Integer exponents -149 through 127 return exact binary powers without
 * exceptions in every rounding mode. Both zeros return 1; +infinity returns
 * infinity and -infinity returns +0 without exceptions. NaNs canonicalize,
 * raising invalid only for signaling NaNs. Finite x>=128 returns infinity
 * with overflow/inexact; x<=-150 returns +0 with underflow/inexact. Other
 * inexact subnormal results raise underflow/inexact; noninteger normal results
 * raise inexact without underflow. errno, rounding mode and incoming flags
 * are preserved. Numerical accuracy assumes the default nearest environment;
 * full libm errno and directed-rounding compatibility are not promised.
 *
 * @param x The exponent.
 * @return 2^@p x as a float.
 */
GMATH_API float gmath_exp2f(float x);

/**
 * @brief Real cube root of @p x, correctly rounded.
 *
 * The result is the double nearest to the exact cube root, ties to even, for
 * every @p x: the same bits on every target.  It is computed in double with a
 * proven error bound and, for the arguments that bound cannot decide (about one
 * in 2^27), decided exactly in integer arithmetic; no cube root of a double lies
 * exactly between two doubles, so every argument is decided.  Assumes the
 * default IEEE round-to-nearest environment.
 *
 * The function is odd. Signed zeros and infinities preserve their bits without
 * exceptions. NaNs are canonicalized; signaling NaNs raise invalid. Every
 * finite nonzero input gives a normal finite result without invalid,
 * divide-by-zero, overflow or underflow. Exact cubes (27, 0.125, 2^-1071)
 * return exactly without exceptions; every other finite nonzero argument
 * raises inexact. errno, incoming exceptions and the rounding mode are preserved.
 *
 * @param x The argument, of either sign.
 * @return The real cube root.
 */
GMATH_API double gmath_cbrt(double x);

/** @brief Correctly rounded native long-double root, fixed nearest/ties-even.
 * Requires 2 MiB of usable thread stack.
 * Exact results add no flags; nonexact tiny results add underflow/inexact.
 * Canonical NaNs; errno, controls and incoming flags are preserved.
 * See documentation/long-double.md for the format and exceptional-value contract. */
GMATH_API long double gmath_cbrtl(long double x);

/**
 * @brief Real Float cube root, within one Float ULP under nearest rounding.
 *
 * Signed zeros and infinities preserve their bits without new exceptions.
 * NaNs canonicalize; signaling NaNs require invalid only. Every finite nonzero
 * result is normal and finite. Binary powers whose input exponent is divisible
 * by three return exactly without new flags. All other finite nonzero inputs
 * require inexact only, including other exact cubes such as 27 and 125.
 * errno, rounding mode and incoming flags are preserved. General correct
 * rounding, directed numerical accuracy and libm errno semantics are not
 * promised. Its Double kernel is its own: the Double cube root ::gmath_cbrt had
 * before it was correctly rounded, so the Float results did not change with it.
 * @param x The Float argument, of either sign.
 * @return The real cube root as a Float.
 */
GMATH_API float gmath_cbrtf(float x);

/**
 * @brief The natural logarithm of @p x, correctly rounded.
 *
 * The result is the double nearest to the exact value, ties to even, for every
 * positive finite @p x, subnormals included: the same bits on every target, by
 * the method of ::gmath_exp (the slow path is rarer).  Assumes the default
 * IEEE round-to-nearest environment.
 *
 * Special values are those of C99 Annex F and of ECMAScript's `Math.log`.
 * `gmath_log(1)` is `+0`, `gmath_log(+-0)` is `-inf` (raising divide-by-zero),
 * a negative @p x (and `-inf`) gives the NaN described at ::gmath_sin and
 * raises invalid, `gmath_log(+inf)` is `+inf`, a NaN gives that NaN.
 *
 * @param x The argument.
 * @return ln(@p x).
 */
GMATH_API double gmath_log(double x);

/** @brief Native long double; certified one-local-ULP enclosure, fixed nearest/ties-even.
 * Requires 2 MiB of usable thread stack.
 * Exact results add no flags; nonexact tiny results add underflow/inexact.
 * Canonical NaNs; errno, controls and incoming flags are preserved.
 * See documentation/long-double.md for the format and exceptional-value contract. */
GMATH_API long double gmath_logl(long double x);

/**
 * @brief Binary32 natural logarithm, within 1 float ulp under nearest rounding.
 *
 * Both zeros return negative infinity with divide-by-zero. Negative finite
 * inputs and negative infinity return canonical NaN with invalid. Quiet NaNs
 * canonicalize without invalid; signaling NaNs raise invalid. Positive infinity
 * passes through, and input 1 returns explicit positive zero without flags in
 * every mode. Other positive finite inputs give nonzero normal results and
 * raise only inexact. errno, mode and incoming flags are preserved. Numerical
 * accuracy assumes the default nearest environment; full libm errno and
 * directed-rounding compatibility are not promised.
 *
 * @param x The argument.
 * @return ln(x) as a float.
 */
GMATH_API float gmath_logf(float x);

/**
 * @brief The base-two logarithm of @p x, correctly rounded: the double nearest
 * to the true value, ties to even.
 *
 * Round to nearest is assumed, as for the other elementary kernels. Positive
 * binary powers, including subnormals, return their exact integer exponent
 * without inexact. Both zeros give -infinity and raise divide-by-zero;
 * negative values give the canonical NaN and raise invalid; +infinity is
 * returned unchanged. NaNs are canonicalized, with invalid for signaling NaNs.
 * errno and incoming exceptions are preserved.
 *
 * @param x The argument.
 * @return log2(@p x).
 */
GMATH_API double gmath_log2(double x);

/** @brief Native long double; certified one-local-ULP enclosure, fixed nearest/ties-even.
 * Requires 2 MiB of usable thread stack.
 * Exact results add no flags; nonexact tiny results add underflow/inexact.
 * Canonical NaNs; errno, controls and incoming flags are preserved.
 * See documentation/long-double.md for the format and exceptional-value contract. */
GMATH_API long double gmath_log2l(long double x);

/**
 * @brief The base-ten logarithm of @p x, correctly rounded: the double nearest
 * to the true value, ties to even.
 *
 * The special values and default rounding-mode assumption follow ::gmath_log2.
 * The powers of ten that are doubles, 1 to 1e22, return their exact exponent
 * without exceptions. Other positive finite inputs raise inexact, including
 * when their rounded result is an integer. errno and incoming exceptions are
 * preserved.
 *
 * That the internal precision (2^-240 relative) decides every argument rests on
 * a search with no published figure; an undecided argument would be within
 * 0.5 + 2^-186 ulp. See "correctly rounded" in documentation/design.md.
 *
 * @param x The argument.
 * @return log10(@p x).
 */
GMATH_API double gmath_log10(double x);

/** @brief Native long double; certified one-local-ULP enclosure, fixed nearest/ties-even.
 * Requires 2 MiB of usable thread stack.
 * Exact results add no flags; nonexact tiny results add underflow/inexact.
 * Canonical NaNs; errno, controls and incoming flags are preserved.
 * See documentation/long-double.md for the format and exceptional-value contract. */
GMATH_API long double gmath_log10l(long double x);

/**
 * @brief Binary32 base-ten logarithm, within 1 float ulp under nearest rounding.
 *
 * Raw NaNs, signed zeros, negative arguments and positive infinity follow
 * ::gmath_logf. Exactly representable decimal powers 10^n, n=0..10, return
 * the exact integer n without new exceptions in every mode; n=0 gives +0.
 * All other positive finite arguments give nonzero normal results with
 * inexact only. errno, mode and incoming flags are preserved. Numerical
 * accuracy assumes nearest rounding; full libm errno and directed-rounding
 * compatibility are not promised.
 *
 * @param x The argument.
 * @return log10(x) as a float.
 */
GMATH_API float gmath_log10f(float x);

/**
 * @brief The binary32 base-two logarithm, within 1 binary32 ulp.
 *
 * The special values and default rounding-mode assumption follow ::gmath_log2.
 * Every positive binary32 power of two returns its exact exponent without
 * inexact. Any returned NaN has bits 0x7fc00000. Positive finite inputs widen
 * exactly to a short polynomial evaluated in binary64, using the logarithm
 * table's exact multiplier product; the final narrowing has a one-ulp float
 * error budget. Correct rounding of every float input is not promised.
 *
 * @param x The argument.
 * @return The binary32 logarithm of @p x.
 */
GMATH_API float gmath_log2f(float x);

/**
 * @brief @p x raised to the power @p y.
 *
 * Correctly rounded: the double nearest to the true value, ties to even,
 * subnormal results included.  Round to nearest is assumed, as for the other
 * elementary kernels.  Exact results and ties are recognized by integer
 * arithmetic; an exact result may still raise inexact, but an exact subnormal
 * one does not raise underflow.
 *
 * That the internal precision (2^-238 relative) decides every other pair of
 * arguments is not proven: no exhaustive search covers a function of two
 * arguments.  The result of an undecided pair would be within 0.5 + 2^-184 ulp.
 * See "correctly rounded" in documentation/design.md, which also estimates the
 * chance that such a pair exists.
 *
 * The special cases are C99 Annex F.9.4.4 (IEEE 754),
 * including `pow(x, +-0) == 1` and `pow(1, y) == 1` for every @p x and @p y,
 * NaNs among them; `pow(-1, +-inf) == 1`; a finite negative @p x with a finite
 * non-integer @p y is invalid and gives the NaN described at ::gmath_sin;
 * `pow(+-0, y)` is `+-inf` (divide-by-zero) for a negative @p y and `+-0` for a
 * positive one, signed when @p y is an odd integer.  Overflow and underflow
 * raise the exceptions IEEE 754 names.
 *
 * ECMA-262 defines its `**` and `Math.pow` differently in two places: for it
 * `pow(1, NaN)` and `pow(+-1, +-inf)` are NaN.  A caller that needs those
 * results must answer these arguments before it calls.
 *
 * @param x The base.
 * @param y The exponent.
 * @return @p x raised to @p y.
 */
GMATH_API double gmath_pow(double x, double y);

/** @brief Native long double; certified one-local-ULP enclosure, fixed nearest/ties-even.
 * Requires 2 MiB of usable thread stack.
 * Exact results add no flags; nonexact tiny results add underflow/inexact.
 * Canonical NaNs; errno, controls and incoming flags are preserved.
 * See documentation/long-double.md for the format and exceptional-value contract. */
GMATH_API long double gmath_powl(long double x, long double y);

/* Native real long-double functions; fixed nearest/ties-even with an
 * actual-population one-local-ULP envelope. Preserve caller controls, errno
 * and incoming flags. Nonidentity ordinary results add IX; rounded tiny
 * results add UF/IX; range overflow adds OF/IX. No signgam side effect.
 * Requires 2 MiB of usable thread stack. See
 * documentation/long-double-seventeen.md for the numerical and ABI contract. */
GMATH_API long double gmath_sinl(long double x);
GMATH_API long double gmath_cosl(long double x);
GMATH_API long double gmath_tanl(long double x);
GMATH_API long double gmath_asinl(long double x);
GMATH_API long double gmath_acosl(long double x);
GMATH_API long double gmath_atanl(long double x);
GMATH_API long double gmath_atan2l(long double y, long double x);
GMATH_API long double gmath_sinhl(long double x);
GMATH_API long double gmath_coshl(long double x);
GMATH_API long double gmath_tanhl(long double x);
GMATH_API long double gmath_asinhl(long double x);
GMATH_API long double gmath_acoshl(long double x);
GMATH_API long double gmath_atanhl(long double x);
GMATH_API long double gmath_erfl(long double x);
GMATH_API long double gmath_erfcl(long double x);
GMATH_API long double gmath_tgammal(long double x);
GMATH_API long double gmath_lgammal(long double x);

/**
 * @brief Cancellation-safe log(1+x) and exp(x)-1 in Double and Float.
 *
 * Under nearest rounding, Double results are correctly rounded (the double
 * nearest to the true value, ties to even; for expm1 with the reservation made
 * for ::gmath_log10) and Float results are within one ulp. Directed rounding and
 * full libm errno semantics are not promised. Signed zeros are exact. Raw NaNs canonicalize; signaling NaNs add invalid only. log1p(-1)
 * returns negative infinity with divide-by-zero only, and values below -1
 * return canonical NaN with invalid only. log1p(+Inf) is exact. expm1(+Inf)
 * returns +Inf and expm1(-Inf) returns -1, without new flags.
 * Other valid finite nonzero inputs add inexact, underflow only for subnormal
 * rounded outputs, and overflow/inexact at expm1's nearest overflow boundary.
 * Inputs below 2^-54 magnitude (Double), 2^-26 (Float) return input bits in
 * every mode. Finite expm1 inputs <=-40 (Double) / <=-20 (Float) return -1;
 * finite overflow returns +Inf in every mode. Other numerical accuracy assumes
 * nearest rounding. Preserve errno, mode, incoming standard flags and coherent
 * nontrapping controls; no rounding-control writes.
 * @param x The argument.
 * @return log(1+x) or exp(x)-1.
 * @{
 */
GMATH_API double gmath_log1p(double x);

/** @brief Native long double; certified one-local-ULP enclosure, fixed nearest/ties-even.
 * Requires 2 MiB of usable thread stack.
 * Exact results add no flags; nonexact tiny results add underflow/inexact.
 * Canonical NaNs; errno, controls and incoming flags are preserved.
 * See documentation/long-double.md for the format and exceptional-value contract. */
GMATH_API long double gmath_log1pl(long double x);
GMATH_API double gmath_expm1(double x);

/** @brief Native long double; certified one-local-ULP enclosure, fixed nearest/ties-even.
 * Requires 2 MiB of usable thread stack.
 * Exact results add no flags; nonexact tiny results add underflow/inexact.
 * Canonical NaNs; errno, controls and incoming flags are preserved.
 * See documentation/long-double.md for the format and exceptional-value contract. */
GMATH_API long double gmath_expm1l(long double x);
GMATH_API float gmath_log1pf(float x);
GMATH_API float gmath_expm1f(float x);
/** @} */

/**
 * @brief Inverse hyperbolic sine, cosine and tangent: Double correctly rounded,
 * Float within one ulp.
 *
 * Under nearest rounding a Double result is the double nearest to the exact value,
 * ties to even, with the same bits on every target, subnormal results included.
 * That is proven for gmath_asinh; for gmath_acosh it is proven from 1.000122 to
 * 3.9e13 and from 2^56 to 2^1023, and for gmath_atanh below 2^-21.  Elsewhere an
 * argument whose value lies within 2^-240 of itself from the middle between two
 * doubles would give one of those two, with an error of at most 0.5 + 2^-186
 * ulp; none is known (documentation/design.md).  Float results are within one
 * ulp.  Directed rounding, long double and complete libm errno semantics are
 * outside the contract.
 *
 * Preserve errno, mode, incoming standard flags and coherent nontrapping
 * controls; production never writes controls. All NaNs canonicalize positive
 * quiet, adding invalid only for signaling inputs. Asinh/atanh preserve signed
 * zero exactly. Asinh signed infinities and acosh positive infinity are exact.
 * Acosh(1) is exact +0; x<1 (including either zero/negative infinity) is invalid
 * only. Atanh signed1 is signed infinity/divide-by-zero only; abs(x)>1 including
 * infinities is invalid only. Other finite valid nonzero calls add inexact,
 * with underflow only for subnormal asinh/atanh outputs; no valid finite overflow.
 * Asinh/atanh magnitudes below 2^-27 (Double) and 2^-26 (Float) return input
 * bits in every mode. Ordinary numerical accuracy assumes nearest rounding.
 * @param x Asinh real input, acosh x>=1, or atanh x in [-1,1].
 * @return Inverse hyperbolic value, or the specified domain/pole result.
 * @{
 */
/** @brief Inverse hyperbolic sine for any real input; signed zeros/infinities exact. */
GMATH_API double gmath_asinh(double x);
/** @brief Inverse hyperbolic cosine for x>=1; x<1 invalid, acosh(1)=+0 exact. */
GMATH_API double gmath_acosh(double x);
/** @brief Inverse hyperbolic tangent for abs(x)<1; signed1 poles, larger magnitudes invalid. */
GMATH_API double gmath_atanh(double x);
/** @brief Float asinh; any real input, tiny threshold 2^-26; see family contract. */
GMATH_API float gmath_asinhf(float x);
/** @brief Float acosh; x>=1, x<1 invalid, acoshf(1)=+0 exact. */
GMATH_API float gmath_acoshf(float x);
/** @brief Float atanh; abs(x)<1, signed1 poles; tiny threshold 2^-26. */
GMATH_API float gmath_atanhf(float x);
/** @} */

/**
 * @brief Hyperbolic sine, cosine and tangent: Double correctly rounded, Float
 * within one ulp.
 *
 * Under nearest rounding a Double result is the double nearest to the exact value,
 * ties to even, with the same bits on every target, subnormal results and the
 * overflow threshold included.  That is proven for gmath_sinh; for gmath_cosh it is
 * proven below 2^-22, from 1/64 to 32 and from 40 on, and for gmath_tanh below
 * 2^-21 and from 19.1 on.  Elsewhere an argument whose value lies within 2^-240 of
 * itself from the middle between two doubles would give one of those two, with an
 * error of at most 0.5 + 2^-186 ulp; none is known (documentation/design.md).
 * Float results are within one ulp.  Directed rounding, long double and complete
 * libm errno semantics are outside this contract. Preserve errno, mode, incoming standard flags and coherent
 * nontrapping controls; no production control writes. NaNs canonicalize positive
 * quiet, adding invalid only for signaling inputs. Signed zero sinh/tanh remains
 * exact, cosh zero is exact1. Infinite sinh is signed infinity, cosh positive
 * infinity, tanh signed1, with no new flags. Other finite nonzero calls add
 * inexact; underflow only for subnormal sinh/tanh outputs. Finite sinh/cosh
 * overflow adds overflow/inexact, returning signed infinity/positive infinity.
 * Magnitudes below 2^-27 (Double)/2^-26 (Float) return input bits for sinh/tanh
 * and 1 for cosh in every mode. Tanh magnitudes >= 19.1 (Double)/10 (Float) return
 * signed 1 in every mode. General ordinary numerical accuracy assumes nearest
 * rounding.
 * @param x Real input.
 * @return Hyperbolic sine, cosine or tangent.
 * @{
 */
GMATH_API double gmath_sinh(double x);
GMATH_API double gmath_cosh(double x);
GMATH_API double gmath_tanh(double x);
GMATH_API float gmath_sinhf(float x);
GMATH_API float gmath_coshf(float x);
GMATH_API float gmath_tanhf(float x);
/** @} */

/**
 * @brief The inverse sine and cosine of @p x in radians, correctly rounded.
 *
 * The result is the double nearest to the exact value, ties to even, and has the
 * same bits on every target; subnormal results of the inverse sine included.
 * That is proven for gmath_asin.  For gmath_acos with x below 0.0001176, the
 * negative arguments included, one step is not proven: an argument whose value lies
 * within 2^-240 of itself from the middle between two doubles would give one of those
 * two, with an error of at most 0.5 + 2^-186 ulp.  None is known, and none is
 * expected to exist (documentation/design.md).
 *
 * asin(+-0) is the same zero and acos(1) is +0, with no flags.  Every other argument
 * in [-1, 1] raises inexact, and underflow if the result is subnormal.  An argument
 * above 1 in magnitude, infinities included, gives the NaN described at ::gmath_sin
 * and raises invalid; a NaN gives that NaN, and raises invalid only if it was
 * signaling.
 *
 * Correct rounding assumes round to nearest.  In the other modes the results are
 * still accurate but not directed roundings; magnitudes below 2^-30 (asin) and 2^-60
 * (acos) and the endpoints give the same bits in every mode.  errno, the rounding mode
 * and flags already raised are preserved.
 *
 * @param x Input in [-1, 1].
 * @return asin in [-pi/2, pi/2], or acos in [0, pi].
 * @{
 */
GMATH_API double gmath_asin(double x);
GMATH_API double gmath_acos(double x);
/** @} */

/**
 * @brief Binary32 inverse sine/cosine, within one result ulp in nearest mode.
 *
 * Positive-series and compensated half-angle evaluation in binary64, narrowed once.
 * General correct or directed rounding and complete libm errno semantics are not
 * promised.  NaNs return canonical positive quiet NaNs, adding invalid only for
 * signaling inputs.  Magnitudes above one (including infinities) add invalid only.
 * asinf preserves signed zero; acosf(+1) is exact +0.  Every other valid call
 * adds inexact, with underflow only for subnormal asinf outputs.  Preserve errno,
 * rounding mode and incoming standard flags under coherent nontrapping controls.
 * asinf magnitudes below 2^-12 return input bits in every mode.  acosf magnitudes
 * below 2^-28 return nearest pi/2; endpoint angles also use nearest constants in
 * every mode.
 * @param x Input in [-1,1].
 * @return asinf in [-pi/2,pi/2], or acosf in [0,pi].
 * @{
 */
GMATH_API float gmath_asinf(float x);
GMATH_API float gmath_acosf(float x);
/** @} */

/**
 * @brief The arctangent of @p x in radians, correctly rounded.
 *
 * The result is the double nearest to the exact value, ties to even, and has the
 * same bits on every target.  For 2 < |x| < 2.25e12 one step is not proven: an
 * argument whose value lies within 2^-240 of itself from the middle between two
 * doubles would give one of those two, with an error of at most 0.5 + 2^-186 ulp.
 * None is known, and none is expected to exist (documentation/design.md).
 *
 * Signed zeros are returned, with no flags.  An infinity gives the double nearest
 * +-pi/2.  Every nonzero argument raises inexact, and a subnormal one underflow.  A
 * NaN gives the NaN described at ::gmath_sin, raising invalid only if it was
 * signaling.
 *
 * Correct rounding assumes round to nearest.  In the other modes the results are
 * still accurate but not directed roundings; magnitudes below 2^-30 and from 2^54 up
 * give the same bits in every mode.  errno, the rounding mode and flags already
 * raised are preserved.
 *
 * @param x The tangent of the angle.
 * @return The principal angle in [-pi/2, pi/2].
 */
GMATH_API double gmath_atan(double x);

/**
 * @brief The angle of the point (@p x, @p y), in radians, in (-pi, pi].
 *
 * Correctly rounded: the double nearest to the exact value, ties to even, with the
 * same bits on every target, subnormal results included.  One step is not proven,
 * because no search covers a function of two arguments: a pair whose angle lies within
 * 2^-240 of itself from the middle between two doubles would give one of those two, with
 * an error of at most 0.5 + 2^-186 ulp.  None is known, and none is expected to exist
 * (documentation/design.md).  A quotient y/x below 2^-55 is decided exactly.
 *
 * Follows C99 Annex F.9.1.4: the quadrant is
 * chosen by the signs of both arguments, including the signs of zeros
 * (`atan2(+-0, -0) == +-pi`, `atan2(+-0, +0) == +-0`), `atan2(+-inf, -inf)` is
 * `+-3pi/4`, `atan2(+-inf, +inf)` is `+-pi/4`, an infinite and a finite
 * argument give `0`, `+-pi/2` or `+-pi`.  The results for the multiples of
 * pi/4 are the correctly rounded constants.  A NaN gives the NaN described at
 * ::gmath_sin.
 *
 * Numerical accuracy assumes round-to-nearest. For finite nonzero inputs,
 * ratio classification uses integers; an extreme ratio reflected to a normal
 * pi/2- or pi-sized angle adds inexact without incidental underflow. A direct
 * positive-x tiny quotient retains its final-result range behavior, including
 * underflow/inexact when rounding that quotient is tiny and inexact. Preserve
 * errno, the rounding mode, coherent nontrapping controls and incoming flags.
 * General directed numerical accuracy and host-libm state equality are not
 * promised.
 *
 * @param y The ordinate.
 * @param x The abscissa.
 * @return atan2(@p y, @p x).
 */
GMATH_API double gmath_atan2(double y, double x);

/**
 * @brief Binary32 atan2(y,x), within 1 float ulp under nearest rounding.
 *
 * Any signaling NaN gives canonical NaN with invalid; other NaNs canonicalize
 * without invalid. Signed zeros and infinities follow atan2's quadrants.
 * Zero angles are exact; all nonzero mathematical angles require inexact,
 * including tiny angles rounded to signed zero. Positive-x ratios below
 * 2^-30 use true nearest tiny results in every mode, with underflow exactly
 * when the rounded magnitude is zero/subnormal (tininess after rounding).
 * Axis, infinite and equal-magnitude angles return nearest float constants
 * in every mode. Other valid results are normal; no overflow or divide-by-zero
 * is raised. errno, mode and incoming flags are preserved. General accuracy
 * assumes nearest; full directed libm numerical/errno semantics are not promised.
 *
 * @param y The ordinate.
 * @param x The abscissa.
 * @return The angle in [-pi,pi], with the sign of y.
 */
GMATH_API float gmath_atan2f(float y, float x);

/**
 * @brief Binary32 arctangent, within 1 float ulp under nearest rounding.
 *
 * Signaling NaNs give canonical NaN with invalid; quiet NaNs canonicalize
 * without invalid. Signed zeros are exact. Infinities return nearest signed
 * pi/2 in every mode. Every nonzero valid angle requires inexact; subnormal
 * inputs also require underflow (tininess after rounding). For |x| < 2^-30,
 * the result is exactly the input bits in every mode. errno, rounding mode
 * and incoming flags are preserved. General accuracy assumes nearest;
 * full directed libm numerical/errno semantics are not promised.
 *
 * @param x The tangent of the angle.
 * @return The angle in [-pi/2,pi/2], with the sign of x.
 */
GMATH_API float gmath_atanf(float x);

/**
 * @brief sqrt(@p x * @p x + @p y * @p y), correctly rounded, without spurious
 * overflow or underflow.
 *
 * The result is the double nearest to the exact value, ties to even, for every
 * pair, the subnormal results included (rounded once): the same bits on every
 * target, and the bits of ::gmath_hypot_result for the two.  It is computed in double
 * with a proven error bound and, for the pairs that bound cannot decide (about
 * one in 2^20, and every pair whose result lies exactly between two doubles),
 * exactly in integer arithmetic.  Assumes the default IEEE round-to-nearest
 * environment.
 *
 * The result is infinite if either argument is infinite, even if the other is a
 * NaN; it is otherwise NaN if either is a NaN; and `gmath_hypot(+-0, +-0)` is
 * `+0`.  When one leg is zero the other's magnitude is returned with no flags.
 * Overflow (with inexact) is raised only when the result does not fit, and
 * underflow (with inexact) only when it is subnormal and inexact.  Every other
 * inexact result raises inexact; an exact result whose significand has at most
 * 26 bits, or that is subnormal, raises nothing, and another exact result may
 * raise inexact.
 *
 * @param x One leg.
 * @param y The other leg.
 * @return The length of the hypotenuse.
 */
GMATH_API double gmath_hypot(double x, double y);

/** @brief Correctly rounded native long-double root, fixed nearest/ties-even.
 * Requires 2 MiB of usable thread stack.
 * Exact results add no flags; nonexact tiny results add underflow/inexact.
 * Canonical NaNs; errno, controls and incoming flags are preserved.
 * See documentation/long-double.md for the format and exceptional-value contract. */
GMATH_API long double gmath_hypotl(long double x, long double y);

/**
 * @brief Binary32 hypotenuse, correctly rounded to nearest with ties to even.
 *
 * Finite-result bits use nearest rounding independently of the current mode.
 * A signaling NaN gives canonical NaN and invalid, even with infinity.
 * Otherwise infinity dominates quiet NaNs; remaining quiet NaNs canonicalize
 * without invalid. Signs are ignored; two zeros give +0. Exact finite results
 * raise no new exceptions. Inexact results raise inexact, plus underflow only
 * when the rounded result is subnormal (tininess after rounding). Rounded
 * overflow gives infinity with overflow/inexact in every mode. errno, mode
 * and incoming flags are preserved. Full directed libm numerical/errno
 * semantics are not promised.
 *
 * @param x One leg.
 * @param y The other leg.
 * @return The length of the hypotenuse as a float.
 */
GMATH_API float gmath_hypotf(float x, float y);

/** Float power, with raw Float special dispatch and integer final packing.
 * Nearest one-result-ULP target; ordinary directed accuracy unclaimed.
 * Preserve errno, controls and incoming flags. Signaling NaNs take priority
 * over unit-base/zero-exponent identities, returning canonical NaN with IV. */
GMATH_API float gmath_powf(float x, float y);
/** Error/complementary-error and gamma/log-absolute-gamma functions.
 * Nearest one-result-ULP measured target, not a global correct-rounding proof;
 * ordinary directed accuracy unclaimed. Preserve errno, controls, incoming
 * flags; lgamma has no signgam side effect. NaNs canonicalize positive quiet,
 * raising invalid only for signaling inputs. Erf signed zeros/infinities and
 * erfc zeros/infinities are exact. Tgamma signed-zero poles give signed Inf/DZ;
 * negative integers and negative Inf are invalid. Lgamma nonpositive integers
 * give positive Inf/DZ; either infinity gives positive Inf. Inputs 1 and 2
 * give exact positive zero.
 * Other finite results add inexact (including other exact factorials), range
 * flags only at result boundaries. */
GMATH_API double gmath_erf(double x);
GMATH_API float gmath_erff(float x);
GMATH_API double gmath_erfc(double x);
GMATH_API float gmath_erfcf(float x);
GMATH_API double gmath_tgamma(double x);
GMATH_API float gmath_tgammaf(float x);
GMATH_API double gmath_lgamma(double x);
GMATH_API float gmath_lgammaf(float x);

#ifdef __cplusplus
}
#endif

#endif /* GHOTI_IO_GMATH_ELEMENTARY_H */
