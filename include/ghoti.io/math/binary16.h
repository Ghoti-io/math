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
 * @file binary16.h
 *
 * Conversion between `double` and IEEE 754 binary16 ("half precision"), held
 * as its 16 bits in a `uint16_t`.  Both are integer arithmetic on the bits, so
 * the result is the same on every target and in every rounding mode, and no
 * floating-point exception is raised.  See documentation/design.md,
 * "binary16".
 */

#ifndef GHOTI_IO_GMATH_BINARY16_H
#define GHOTI_IO_GMATH_BINARY16_H

#include <ghoti.io/math/macros.h>

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Round @p x to binary16, ties to even, rounding once.
 *
 * Going through `float` first rounds twice and can give another value:
 * 1 + 2^-11 + 2^-40 is 1 + 2^-10 here, and 1 by way of `float`.  A magnitude of
 * 65520 or more is infinity; one of 2^-25 or less is zero; a zero keeps its
 * sign.  A NaN gives a quiet NaN with the sign and the leading ten bits of the
 * payload kept (the first of them set).
 *
 * @param x Any `double`.
 * @return The binary16 bits.
 */
GMATH_API uint16_t gmath_binary16_from_double(double x);

/**
 * @brief The `double` equal to the binary16 value whose bits are @p bits.
 *
 * Exact for every value.  A NaN keeps its sign and payload and is quiet, so
 * ::gmath_binary16_from_double gives back every pattern except a signalling
 * NaN, which comes back with its quiet bit set.
 *
 * @param bits The binary16 bits.
 * @return The value.
 */
GMATH_API double gmath_binary16_to_double(uint16_t bits);

#ifdef __cplusplus
}
#endif

#endif /* GHOTI_IO_GMATH_BINARY16_H */
