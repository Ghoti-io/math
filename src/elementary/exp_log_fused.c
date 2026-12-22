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
 * exp, log and pow of exp_log.c compiled with the fused multiply-add of x86-64, for a processor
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

#undef gmath_exp
#define gmath_exp fused_copy_of_gmath_exp
#undef gmath_expm1
#define gmath_expm1 fused_copy_of_gmath_expm1
#undef gmath_log
#define gmath_log fused_copy_of_gmath_log
#undef gmath_log1p
#define gmath_log1p fused_copy_of_gmath_log1p
#undef gmath_log2
#define gmath_log2 fused_copy_of_gmath_log2
#undef gmath_log10
#define gmath_log10 fused_copy_of_gmath_log10
#undef gmath_pow
#define gmath_pow fused_copy_of_gmath_pow
#undef gmath_sinh
#define gmath_sinh fused_copy_of_gmath_sinh
#undef gmath_cosh
#define gmath_cosh fused_copy_of_gmath_cosh
#undef gmath_tanh
#define gmath_tanh fused_copy_of_gmath_tanh
#undef gmath_asinh
#define gmath_asinh fused_copy_of_gmath_asinh
#undef gmath_acosh
#define gmath_acosh fused_copy_of_gmath_acosh
#undef gmath_atanh
#define gmath_atanh fused_copy_of_gmath_atanh

__attribute__((unused)) static double gmath_exp(double x);
__attribute__((unused)) static double gmath_expm1(double x);
__attribute__((unused)) static double gmath_log(double x);
__attribute__((unused)) static double gmath_log1p(double x);
__attribute__((unused)) static double gmath_log2(double x);
__attribute__((unused)) static double gmath_log10(double x);
__attribute__((unused)) static double gmath_pow(double x, double y);
__attribute__((unused)) static double gmath_sinh(double x);
__attribute__((unused)) static double gmath_cosh(double x);
__attribute__((unused)) static double gmath_tanh(double x);
__attribute__((unused)) static double gmath_asinh(double x);
__attribute__((unused)) static double gmath_acosh(double x);
__attribute__((unused)) static double gmath_atanh(double x);

#include "exp_log.c"

double gmath_fused_exp(double x) {
  return gmath_exp(x);
}

double gmath_fused_log(double x) {
  return gmath_log(x);
}

double gmath_fused_pow(double x, double y) {
  return gmath_pow(x, y);
}

#ifdef __clang__
#pragma clang attribute pop
#else
#pragma GCC pop_options
#endif

#endif /* GMATH_FUSED_CHOICE */
