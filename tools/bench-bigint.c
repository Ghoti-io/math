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

/*
 * The instrument behind the big-integer thresholds and the large-size times in
 * documentation/design.md (a measurement, not a test).
 *
 *   bench-bigint thresholds   each subquadratic method against the method it
 *                             replaces, size by size, with src/bigint/job.c
 *                             built with GMATH_BIGINT_TUNABLE so that this
 *                             program sets the thresholds;
 *   bench-bigint large BITS   the time of to_digits and from_digits in radix
 *                             10 of a BITS-bit integer, and of dividing a
 *                             BITS-bit integer by a BITS/2-bit one, each a
 *                             direct call (one job stepped without a budget),
 *                             with the round trip and q b + r = a checked.
 *
 * Each threshold time is the least of five runs, each repeating the call until
 * it has taken 50 ms; the operands are fixed pseudo-random values, and each
 * call measures and allocates its result and scratch as a caller would, so a
 * method's larger scratch is part of its time.  A time is
 * of this host, under whatever else it is running: a ratio between two methods
 * timed together is what a threshold is chosen from.
 */

#define _POSIX_C_SOURCE 200809L

#include <ghoti.io/math/bigint.h>

#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <time.h>

extern uint64_t gmath_bigint_tune[8];
enum { T_NTT, T_DIV, T_RB, T_TO, T_TOLEAF, T_FROM, T_FROMLEAF, T_DIVQ };

static double now(void) {
  struct timespec t;
  if (clock_gettime(CLOCK_MONOTONIC, &t) != 0) {
    perror("clock_gettime");
    exit(2);
  }
  return (double) t.tv_sec + (double) t.tv_nsec * 1e-9;
}

static uint64_t rng_state = UINT64_C(0x9E3779B97F4A7C15);

static uint32_t rnd(void) {
  rng_state ^= rng_state << 13;
  rng_state ^= rng_state >> 7;
  rng_state ^= rng_state << 17;
  return (uint32_t) (rng_state >> 16);
}

static void * xmalloc(size_t n) {
  void * p = malloc(n == 0 ? 1 : n);
  if (p == NULL) {
    fprintf(stderr, "bench-bigint: out of memory (%zu bytes)\n", n);
    exit(2);
  }
  return p;
}

static void check(GMATH_Result r, const char * what) {
  if (r != GMATH_OK) {
    fprintf(stderr, "bench-bigint: %s failed (%d)\n", what, (int) r);
    exit(2);
  }
}

/* A random magnitude of exactly n limbs. */
static GMATH_Limb * random_limbs(size_t n) {
  GMATH_Limb * p = xmalloc(n * sizeof *p);
  for (size_t i = 0; i < n; ++i) {
    p[i] = rnd();
  }
  if (n > 0 && p[n - 1] == 0) {
    p[n - 1] = 1;
  }
  return p;
}

static char * random_digits(size_t n, unsigned radix) {
  char * s = xmalloc(n);
  for (size_t i = 0; i < n; ++i) {
    s[i] = "0123456789abcdefghijklmnopqrstuvwxyz"[rnd() % radix];
  }
  if (s[0] == '0') {
    s[0] = '1';
  }
  return s;
}

/* The operation under measurement, its operands prepared once. */
typedef struct {
  int kind; /* 0 mul, 1 divrem, 2 to_digits, 3 from_digits */
  GMATH_Int a, b;
  const char * text;
  size_t text_len;
} op_t;

static void run_op(const op_t * op) {
  size_t on = 0, on2 = 0, sn = 0;
  GMATH_Limb *o = NULL, *o2 = NULL, *s = NULL;
  switch (op->kind) {
  case 0: {
    check(gmath_int_mul_size(op->a, op->b, GMATH_INT_BITS_MAX, &on, &sn), "mul_size");
    o = xmalloc(on * sizeof *o);
    s = xmalloc(sn * sizeof *s);
    GMATH_IntBuf out = {o, on, 0, false};
    check(gmath_int_mul(op->a, op->b, GMATH_INT_BITS_MAX, &out, s, sn), "mul");
    break;
  }
  case 1: {
    check(gmath_int_divrem_size(op->a, op->b, &on, &on2, &sn), "divrem_size");
    o = xmalloc(on * sizeof *o);
    o2 = xmalloc(on2 * sizeof *o2);
    s = xmalloc(sn * sizeof *s);
    GMATH_IntBuf q = {o, on, 0, false}, r = {o2, on2, 0, false};
    check(gmath_int_divrem(op->a, op->b, &q, &r, s, sn), "divrem");
    break;
  }
  case 2: {
    size_t cn = 0, len = 0;
    check(gmath_int_to_digits_size(op->a, 10, &cn, &sn), "to_digits_size");
    char * chars = xmalloc(cn);
    s = xmalloc(sn * sizeof *s);
    check(gmath_int_to_digits(op->a, 10, chars, cn, &len, s, sn), "to_digits");
    free(chars);
    break;
  }
  default: {
    check(gmath_int_from_digits_size(op->text, op->text_len, 10, GMATH_INT_BITS_MAX, &on, &sn),
          "from_digits_size");
    o = xmalloc(on * sizeof *o);
    s = xmalloc(sn * sizeof *s);
    GMATH_IntBuf out = {o, on, 0, false};
    check(gmath_int_from_digits(op->text, op->text_len, 10, false, GMATH_INT_BITS_MAX, &out, s,
                                sn),
          "from_digits");
    break;
  }
  }
  free(o);
  free(o2);
  free(s);
}

/* The least of five runs of (the call repeated for at least 50 ms), per call. */
static double time_op(const op_t * op) {
  double best = 1e300;
  for (int k = 0; k < 5; ++k) {
    double t0 = now(), t;
    long n = 0;
    do {
      run_op(op);
      n++;
      t = now() - t0;
    } while (t < 0.05);
    if (t / (double) n < best) {
      best = t / (double) n;
    }
  }
  return best;
}

static const uint64_t defaults[8] = {11000u, 1536u, 32u, 768u, 4u, 12000u, 4u, 512u};
#define NEVER UINT64_C(0x7FFFFFFF)

/*
 * Time op with the threshold at `old` (the method replaced) and at `new`, and
 * print the ratio.  Returns whether the new method was faster.
 */
static bool compare(const char * label, size_t size, const op_t * op, int which, uint64_t old_v,
                    uint64_t new_v) {
  gmath_bigint_tune[which] = old_v;
  double to = time_op(op);
  gmath_bigint_tune[which] = new_v;
  double tn = time_op(op);
  gmath_bigint_tune[which] = defaults[which];
  printf("  %-26s %9zu %12.1f %12.1f %8.3f\n", label, size, to * 1e6, tn * 1e6, tn / to);
  fflush(stdout);
  return tn < to;
}

static void header(const char * what) {
  printf("\n%s\n  %-26s %9s %12s %12s %8s\n", what, "case", "size", "old us", "new us",
         "new/old");
}

/* The least sampled size from which the new method is never slower. */
static void crossover(const char * what, const size_t * sizes, const bool * faster, size_t n) {
  size_t i = n;
  while (i > 0 && faster[i - 1]) {
    i--;
  }
  if (i == n) {
    printf("  %s: the new method is slower at every size sampled\n", what);
  } else {
    printf("  %s: never slower from %zu\n", what, sizes[i]);
  }
}

static void thresholds(void) {
  memcpy(gmath_bigint_tune, defaults, sizeof defaults);
  printf("defaults: ntt %" PRIu64 " div %" PRIu64 " rb %" PRIu64 " to %" PRIu64
         " toleaf %" PRIu64 " from %" PRIu64 " fromleaf %" PRIu64 " divq %" PRIu64 "\n",
         defaults[0], defaults[1], defaults[2], defaults[3], defaults[4], defaults[5],
         defaults[6], defaults[7]);

  /* Products: transform against Karatsuba, balanced, at and just past powers of two. */
  static const size_t mul_n[] = {1024, 2048, 2049,  3072,  4096,  4097,  6144,  8192,
                                 8193, 9000, 10000, 11000, 12288, 14000, 16384, 16385,
                                 20000, 24576, 24577, 32768, 32769, 40000};
  bool f[32];
  header("multiply n by n limbs: Karatsuba (old), transform (new)");
  for (size_t i = 0; i < sizeof mul_n / sizeof *mul_n; ++i) {
    size_t n = mul_n[i];
    GMATH_Limb *x = random_limbs(n), *y = random_limbs(n);
    op_t op = {0, {x, n, false}, {y, n, false}, NULL, 0};
    f[i] = compare("balanced", n, &op, T_NTT, NEVER, 1);
    free(x);
    free(y);
  }
  crossover("transform multiply", mul_n, f, sizeof mul_n / sizeof *mul_n);

  /* Unbalanced: 8n by n limbs. */
  static const size_t unb_n[] = {1024, 2048, 3072, 4096, 6144, 8192, 12288};
  header("multiply 8n by n limbs: Karatsuba pieces (old), transform (new)");
  for (size_t i = 0; i < sizeof unb_n / sizeof *unb_n; ++i) {
    size_t n = unb_n[i];
    GMATH_Limb *x = random_limbs(8u * n), *y = random_limbs(n);
    op_t op = {0, {x, 8u * n, false}, {y, n, false}, NULL, 0};
    f[i] = compare("8:1", n, &op, T_NTT, NEVER, 1);
    free(x);
    free(y);
  }
  crossover("transform multiply, 8:1", unb_n, f, sizeof unb_n / sizeof *unb_n);

  /* Division: Newton against Algorithm D; 2n by n, then n + m by n.  The
     long-divisor rule is off throughout, so that the old method is D. */
  gmath_bigint_tune[T_DIVQ] = NEVER;
  static const size_t div_n[] = {256, 512, 768, 1024, 1280, 1536, 1792, 2048, 2560, 3072, 4096};
  header("divide 2n by n limbs: Algorithm D (old), Newton (new)");
  for (size_t i = 0; i < sizeof div_n / sizeof *div_n; ++i) {
    size_t n = div_n[i];
    GMATH_Limb *x = random_limbs(2u * n), *y = random_limbs(n);
    op_t op = {1, {x, 2u * n, false}, {y, n, false}, NULL, 0};
    f[i] = compare("2:1", n, &op, T_DIV, NEVER, 2);
    free(x);
    free(y);
  }
  crossover("Newton division, 2:1", div_n, f, sizeof div_n / sizeof *div_n);
  /* A quotient of m limbs by a divisor of n: the grid of both. */
  static const size_t divd_n[] = {64, 128, 256, 512, 1024, 2048, 4096};
  static const size_t divq_n[] = {4, 8, 16, 24, 32, 48, 64, 96, 128, 192, 256, 384, 512, 1024};
  for (size_t d = 0; d < sizeof divd_n / sizeof *divd_n; ++d) {
    size_t n = divd_n[d], k = 0;
    char title[96];
    snprintf(title, sizeof title, "divide n + m by n = %zu limbs: Algorithm D (old), Newton (new)",
             n);
    header(title);
    for (size_t i = 0; i < sizeof divq_n / sizeof *divq_n && divq_n[i] <= n; ++i, ++k) {
      size_t m = divq_n[i];
      GMATH_Limb *x = random_limbs(n + m), *y = random_limbs(n);
      op_t op = {1, {x, n + m, false}, {y, n, false}, NULL, 0};
      f[i] = compare("m quotient limbs", m, &op, T_DIV, NEVER, 2);
      free(x);
      free(y);
    }
    crossover("Newton division, by quotient limbs", divq_n, f, k);
  }
  gmath_bigint_tune[T_DIVQ] = defaults[T_DIVQ];
  header("Newton's base (Algorithm D at and below it), dividing 4096 by 2048 limbs");
  static const size_t rb_n[] = {4, 8, 16, 32, 64, 128};
  for (size_t i = 0; i < sizeof rb_n / sizeof *rb_n; ++i) {
    GMATH_Limb *x = random_limbs(4096u), *y = random_limbs(2048u);
    op_t op = {1, {x, 4096u, false}, {y, 2048u, false}, NULL, 0};
    compare("base vs 32", rb_n[i], &op, T_RB, 32u, rb_n[i]);
    free(x);
    free(y);
  }

  /* Digits out: divide and conquer against division by one limb; then the leaf. */
  static const size_t to_n[] = {64,  96,  128, 160, 192, 224, 256, 288,
                                320, 384, 448, 512, 768, 1024, 4096};
  header("to_digits radix 10, n limbs: one limb at a time (old), divide and conquer (new)");
  for (size_t i = 0; i < sizeof to_n / sizeof *to_n; ++i) {
    size_t n = to_n[i];
    GMATH_Limb * x = random_limbs(n);
    op_t op = {2, {x, n, false}, {NULL, 0, false}, NULL, 0};
    f[i] = compare("radix 10", n, &op, T_TO, NEVER, 2);
    free(x);
  }
  crossover("divide-and-conquer to_digits", to_n, f, sizeof to_n / sizeof *to_n);
  header("to_digits radix 10, 16384 limbs: leaf 2^4 limbs (old) against 2^b (new)");
  for (uint64_t b = 1; b <= 7; ++b) {
    GMATH_Limb * x = random_limbs(16384u);
    op_t op = {2, {x, 16384u, false}, {NULL, 0, false}, NULL, 0};
    compare("leaf log2", (size_t) b, &op, T_TOLEAF, 4u, b);
    free(x);
  }

  /* Digits in. */
  static const size_t from_n[] = {900,  1800, 2400, 3600, 4800,  6000,
                                  7200, 8400, 9600, 12000, 19200, 38400};
  header("from_digits radix 10, n digits: Horner (old), divide and conquer (new)");
  for (size_t i = 0; i < sizeof from_n / sizeof *from_n; ++i) {
    size_t n = from_n[i];
    char * s = random_digits(n, 10);
    op_t op = {3, {NULL, 0, false}, {NULL, 0, false}, s, n};
    f[i] = compare("radix 10", n, &op, T_FROM, NEVER, 2);
    free(s);
  }
  crossover("divide-and-conquer from_digits", from_n, f, sizeof from_n / sizeof *from_n);
  header("from_digits radix 10, 150000 digits: leaf 2^4 limbs (old) against 2^b (new)");
  for (uint64_t b = 1; b <= 7; ++b) {
    char * s = random_digits(150000u, 10);
    op_t op = {3, {NULL, 0, false}, {NULL, 0, false}, s, 150000u};
    compare("leaf log2", (size_t) b, &op, T_FROMLEAF, 4u, b);
    free(s);
  }
}

static int compare_limbs(const GMATH_Limb * x, size_t xn, const GMATH_Limb * y, size_t yn) {
  if (xn != yn) {
    return xn < yn ? -1 : 1;
  }
  for (size_t i = xn; i-- > 0;) {
    if (x[i] != y[i]) {
      return x[i] < y[i] ? -1 : 1;
    }
  }
  return 0;
}

static void large(uint64_t bits) {
  memcpy(gmath_bigint_tune, defaults, sizeof defaults);
  size_t an = (size_t) ((bits + 31u) / 32u), bn = (size_t) ((bits / 2u + 31u) / 32u);
  GMATH_Limb * a = random_limbs(an);
  if (bits % 32u != 0) {
    a[an - 1] &= (UINT32_C(1) << (bits % 32u)) - 1u;
  }
  a[an - 1] |= UINT32_C(1) << ((bits - 1u) % 32u);
  GMATH_Int A = {a, an, false};
  printf("operands: a of %" PRIu64 " bits (%zu limbs); b of %" PRIu64 " bits (%zu limbs)\n",
         bits, an, bits / 2u, bn);

  /* to_digits */
  size_t cn = 0, sn = 0, len = 0;
  check(gmath_int_to_digits_size(A, 10, &cn, &sn), "to_digits_size");
  char * text = xmalloc(cn);
  GMATH_Limb * s = xmalloc(sn * sizeof *s);
  double t0 = now();
  check(gmath_int_to_digits(A, 10, text, cn, &len, s, sn), "to_digits");
  double t_to = now() - t0;
  free(s);
  printf("to_digits radix 10:   %10.2f s  (%zu digits, %zu limbs of scratch)\n", t_to, len, sn);
  fflush(stdout);

  /* from_digits, of the same text */
  size_t on = 0;
  check(gmath_int_from_digits_size(text, len, 10, GMATH_INT_BITS_MAX, &on, &sn),
        "from_digits_size");
  GMATH_Limb * o = xmalloc(on * sizeof *o);
  s = xmalloc(sn * sizeof *s);
  GMATH_IntBuf out = {o, on, 0, false};
  t0 = now();
  check(gmath_int_from_digits(text, len, 10, false, GMATH_INT_BITS_MAX, &out, s, sn),
        "from_digits");
  double t_from = now() - t0;
  free(s);
  free(text);
  bool round = compare_limbs(o, out.count, a, an) == 0;
  free(o);
  printf("from_digits radix 10: %10.2f s  (%zu limbs of scratch); round trip %s\n", t_from, sn,
         round ? "exact" : "WRONG");
  fflush(stdout);

  /* divrem of a by a bits/2-bit b */
  GMATH_Limb * b = random_limbs(bn);
  uint64_t bb = bits / 2u;
  if (bb % 32u != 0) {
    b[bn - 1] &= (UINT32_C(1) << (bb % 32u)) - 1u;
  }
  b[bn - 1] |= UINT32_C(1) << ((bb - 1u) % 32u);
  GMATH_Int B = {b, bn, false};
  size_t qn = 0, rn = 0;
  check(gmath_int_divrem_size(A, B, &qn, &rn, &sn), "divrem_size");
  GMATH_Limb *q = xmalloc(qn * sizeof *q), *r = xmalloc(rn * sizeof *r);
  s = xmalloc(sn * sizeof *s);
  GMATH_IntBuf Q = {q, qn, 0, false}, R = {r, rn, 0, false};
  t0 = now();
  check(gmath_int_divrem(A, B, &Q, &R, s, sn), "divrem");
  double t_div = now() - t0;
  free(s);
  /* q b + r = a, r < b */
  size_t pn = 0, psn = 0, xn = 0;
  GMATH_Int QI = {q, Q.count, false}, RI = {r, R.count, false};
  check(gmath_int_mul_size(QI, B, GMATH_INT_BITS_MAX, &pn, &psn), "mul_size");
  GMATH_Limb *p = xmalloc(pn * sizeof *p), *ps = xmalloc(psn * sizeof *ps);
  GMATH_IntBuf P = {p, pn, 0, false};
  check(gmath_int_mul(QI, B, GMATH_INT_BITS_MAX, &P, ps, psn), "mul");
  free(ps);
  GMATH_Int PI = {p, P.count, false};
  check(gmath_int_add_size(PI, RI, &xn), "add_size");
  GMATH_Limb * x = xmalloc(xn * sizeof *x);
  GMATH_IntBuf X = {x, xn, 0, false};
  check(gmath_int_add(PI, RI, GMATH_INT_BITS_MAX, &X), "add");
  bool exact = compare_limbs(x, X.count, a, an) == 0 && compare_limbs(r, R.count, b, bn) < 0;
  printf("divrem %" PRIu64 " by %" PRIu64 " bits: %10.2f s  (%zu limbs of scratch); q b + r = a, "
         "r < b: %s\n",
         bits, bb, t_div, sn, exact ? "yes" : "NO");
  printf("total: %.2f s\n", t_to + t_from + t_div);
  struct rusage ru;
  if (getrusage(RUSAGE_SELF, &ru) == 0) {
    printf("peak resident: %.2f GiB\n", (double) ru.ru_maxrss / (1024.0 * 1024.0));
  }
  free(x);
  free(p);
  free(q);
  free(r);
  free(b);
  free(a);
  if (!round || !exact) {
    exit(1);
  }
}

int main(int argc, char ** argv) {
  if (argc == 2 && strcmp(argv[1], "thresholds") == 0) {
    thresholds();
    return 0;
  }
  if (argc == 3 && strcmp(argv[1], "large") == 0) {
    uint64_t bits = strtoull(argv[2], NULL, 0);
    if (bits < 64 || bits > GMATH_INT_BITS_MAX) {
      fprintf(stderr, "bench-bigint: BITS from 64 to 2^32\n");
      return 2;
    }
    large(bits);
    return 0;
  }
  fprintf(stderr, "usage: bench-bigint thresholds | bench-bigint large BITS\n");
  return 2;
}
