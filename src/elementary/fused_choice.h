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
 * The choice of the fused multiply-add when the library is loaded, on x86-64.
 *
 * gmath_two_prod (elem_common.h) is one fused multiply-add where the compiler's
 * target has one.  A default x86-64 build cannot assume it, though nearly every
 * processor has it.  There exp, log, pow and tan are compiled a second time with the
 * instruction (exp_log_fused.c and trig_fused.c, which include exp_log.c and trig.c),
 * and each of them begins by handing its arguments to that copy if the processor has
 * the instruction.  The exact product is unique, so both give the same bits.
 *
 * The processor is asked once, by a function that runs when the library is loaded.  A
 * call before that takes the copy without the instruction.  The answer is a flag
 * and not a pointer to the function: they cost the same, below 0.3 ns, and a
 * writable pointer to a function is something an attacker can use.
 *
 * sin and cos are not chosen: they gain when calls overlap and lose when each call
 * waits for the one before.
 *
 * GMATH_NO_FUSED_CHOICE leaves all of this out, for a build of one of the files alone:
 * a test that includes it, or a planted defect, which the other copy would hide.
 */

#ifndef GHOTI_IO_GMATH_FUSED_CHOICE_H
#define GHOTI_IO_GMATH_FUSED_CHOICE_H

#include <ghoti.io/math/macros.h>

#if defined(__x86_64__) && (defined(__GNUC__) || defined(__clang__)) && !defined(__FP_FAST_FMA) &&                      \
    !defined(GMATH_DEKKER_PRODUCT) && !defined(GMATH_NO_FUSED_CHOICE)
#define GMATH_FUSED_CHOICE 1
#endif

#ifdef GMATH_FUSED_CHOICE

#define gmath_fused_exp GHOTIIO_MATH(gmath_fused_exp)
#define gmath_fused_log GHOTIIO_MATH(gmath_fused_log)
#define gmath_fused_pow GHOTIIO_MATH(gmath_fused_pow)
#define gmath_fused_tan GHOTIIO_MATH(gmath_fused_tan)

GMATH_INTERNAL_API double gmath_fused_exp(double x);
GMATH_INTERNAL_API double gmath_fused_log(double x);
GMATH_INTERNAL_API double gmath_fused_pow(double x, double y);
GMATH_INTERNAL_API double gmath_fused_tan(double x);

#endif

/* In a file with functions that choose: GMATH_FUSED_CHOOSER once, and first in each
 * function GMATH_FUSED_CALL(the same call of the copy). */
#if defined(GMATH_FUSED_CHOICE) && !defined(GMATH_FUSED_COPY)
#define GMATH_FUSED_CHOOSER                                                                                           \
  static int gmath_fused_chosen; /* written once, before the library's caller runs */                                 \
  GMATH_INIT_FUNCTION(gmath_fused_choose) {                                                                           \
    __builtin_cpu_init();                                                                                             \
    gmath_fused_chosen = __builtin_cpu_supports("fma") != 0; /* and the system saves its registers */                \
  }
#define GMATH_FUSED_CALL(call)                                                                                        \
  if (__builtin_expect(gmath_fused_chosen, 1)) {                                                                      \
    return call;                                                                                                      \
  }
#else
#define GMATH_FUSED_CHOOSER
#define GMATH_FUSED_CALL(call)
#endif

#endif
