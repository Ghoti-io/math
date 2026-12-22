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
 * tan of trig.c compiled with the fused multiply-add of x86-64, for a processor
 * that has it (fused_choice.h).  The file is included whole, its public functions
 * renamed and static, and those not listed at the end are dropped by the compiler.
 * This file is empty where nothing is chosen.
 */

#include <ghoti.io/math/elementary.h>

#include "fused_choice.h"

#ifdef GMATH_FUSED_CHOICE

#define GMATH_FUSED_COPY 1

#include <stdint.h>
#include <string.h>

/* From here on, every function may use the instruction. */
#ifdef __clang__
#pragma clang attribute push(__attribute__((target("fma"))), apply_to = function)
#else
#pragma GCC push_options
#pragma GCC target("fma")
#endif

#undef gmath_sin
#define gmath_sin fused_copy_of_gmath_sin
#undef gmath_cos
#define gmath_cos fused_copy_of_gmath_cos
#undef gmath_tan
#define gmath_tan fused_copy_of_gmath_tan

__attribute__((unused)) static double gmath_sin(double x);
__attribute__((unused)) static double gmath_cos(double x);
__attribute__((unused)) static double gmath_tan(double x);

#include "trig.c"

double gmath_fused_tan(double x) {
  return gmath_tan(x);
}

#ifdef __clang__
#pragma clang attribute pop
#else
#pragma GCC pop_options
#endif

#endif /* GMATH_FUSED_CHOICE */
