/* SPDX-License-Identifier: LGPL-3.0-only
 * Copyright (C) 2026 Corey Pennycuff
 *
 * The rounding-mode reader of src/elementary/nearby_mode.h against two things
 * it does not use: the mode fesetround was asked for, and which way a division
 * then rounds. Prints one line, or says what differs and returns 1.
 */
#include "../src/elementary/nearby_mode.h"
#include <errno.h>
#include <fenv.h>
#include <stdio.h>

#define FLAGS (FE_INVALID | FE_DIVBYZERO | FE_OVERFLOW | FE_UNDERFLOW | FE_INEXACT)

/* The mode a processor is seen to round in: 1/3 lies nearer the double below
 * it and 1/5 nearer the one above, so with -1/5 they tell all four apart. */
static int observed(void) {
  volatile double one = 1.0, three = 3.0, five = 5.0;
  volatile double third = one / three, fifth = one / five, minus = -one / five;
  int third_up = third != 0x1.5555555555555p-2, fifth_up = fifth != 0x1.9999999999999p-3;
  int minus_away = minus != -0x1.9999999999999p-3;
  if (!third_up && fifth_up && minus_away) {
    return 0;
  }
  if (!third_up && !fifth_up && minus_away) {
    return 1;
  }
  if (third_up && fifth_up && !minus_away) {
    return 2;
  }
  return !third_up && !fifth_up && !minus_away ? 3 : -2;
}

int main(void) {
  /* In the reader's codes: to nearest, down, up, toward zero. */
  static const int modes[] = {FE_TONEAREST, FE_DOWNWARD, FE_UPWARD, FE_TOWARDZERO};
  int settable = 0, bad = 0;
  for (int code = 0; code < 4; code++) {
    int refused = fesetround(modes[code]);
    settable += !refused;
    int rounds = observed();
    for (int seed = 0; seed < 2; seed++) {
      feclearexcept(FLAGS);
      if (seed) {
        feraiseexcept(FE_INVALID | FE_INEXACT);
      }
      int before = fetestexcept(FLAGS);
      errno = 733;
      int read = nearby_mode();
      if (errno != 733 || fetestexcept(FLAGS) != before) {
        printf("mode %d: the reader changed errno or the flags\n", code);
        bad = 1;
      }
      if (read != rounds) {
        printf("mode %d: read %d, the arithmetic rounds as %d\n", code, read, rounds);
        bad = 1;
      }
#if !defined(GMATH_NEARBY_ALWAYS_NEAREST)
      if (refused || read != code) {
        printf("mode %d: read %d, fesetround returned %d\n", code, read, refused);
        bad = 1;
      }
#endif
    }
  }
  fesetround(FE_TONEAREST);
#if defined(GMATH_NEARBY_RISCV_NATIVE) && !defined(GMATH_NEARBY_FENV_QUERY)
  /* To nearest with ties away has no C name and is not one of the four. */
  __asm__ volatile("fsrm %0" : : "r"(4ul));
  int away = nearby_mode();
  __asm__ volatile("fsrm %0" : : "r"(0ul));
  if (away != -1) {
    printf("ties away: read %d, not -1\n", away);
    bad = 1;
  }
#endif
#if defined(GMATH_NEARBY_ALWAYS_NEAREST)
  const char * kind = "constant";
#else
  const char * kind = GMATH_NEARBY_QUERY_NATIVE ? "register" : "fegetround";
#endif
  if (!bad) {
    printf("rounding mode: %s, %d modes settable, ok\n", kind, settable);
  }
  return bad;
}
