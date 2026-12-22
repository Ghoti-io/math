/* SPDX-License-Identifier: LGPL-3.0-only
 * Copyright (C) 2026 Corey Pennycuff
 *
 * fegetenv, fesetenv, feholdexcept and feupdateenv for the Windows test
 * programs. MinGW's own leave the SSE control and status register out: after
 * its fesetenv the rounding mode and the flush-to-zero bits are still the ones
 * the test set, and the next test runs under them. Linked ahead of the C
 * runtime, these take their place. The library does not use them.
 */
#include <fenv.h>
#include <stdint.h>
#include <string.h>

#if !defined(_WIN32) || !(defined(__x86_64__) || defined(__i386__))
#error "tests/windows_fenv.c is for x86 Windows"
#endif

/* What fnstenv stores; only the first two words matter here. */
typedef struct {
  uint32_t control, status, rest[5];
} x87_env;

/* What this file keeps in a fenv_t, whatever fields the header gives it. */
typedef struct {
  uint16_t control, status;
  uint32_t mxcsr;
} saved_env;
_Static_assert(sizeof(saved_env) <= sizeof(fenv_t), "fenv_t is too small");

static void load(saved_env s) {
  x87_env x;
  __asm__ volatile("fnstenv %0" : "=m"(x));
  x.control = (x.control & UINT32_C(0xffff0000)) | s.control;
  x.status = (x.status & UINT32_C(0xffff0000)) | s.status;
  __asm__ volatile("fldenv %0" : : "m"(x));
  __asm__ volatile("ldmxcsr %0" : : "m"(s.mxcsr));
}

int fegetenv(fenv_t * env) {
  x87_env x;
  saved_env s;
  /* fnstenv masks every exception, so the environment is loaded again. */
  __asm__ volatile("fnstenv %0\n\tfldenv %0" : "+m"(x));
  __asm__ volatile("stmxcsr %0" : "=m"(s.mxcsr));
  s.control = (uint16_t)x.control;
  s.status = (uint16_t)x.status;
  memset(env, 0, sizeof *env);
  memcpy(env, &s, sizeof s);
  return 0;
}

int fesetenv(const fenv_t * env) {
  saved_env s = {0x37f, 0, 0x1f80};
  if (env != FE_DFL_ENV) {
    memcpy(&s, env, sizeof s);
  }
  load(s);
  return 0;
}

int feholdexcept(fenv_t * env) {
  saved_env s;
  fegetenv(env);
  memcpy(&s, env, sizeof s);
  s.control |= 0x3f;
  s.status &= (uint16_t)~0xff;
  s.mxcsr = (s.mxcsr | 0x1f80) & ~UINT32_C(0x3f);
  load(s);
  return 0;
}

int feupdateenv(const fenv_t * env) {
  int raised = fetestexcept(FE_ALL_EXCEPT);
  fesetenv(env);
  return feraiseexcept(raised);
}
