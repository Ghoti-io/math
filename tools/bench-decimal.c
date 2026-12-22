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
 * Time gmath_decimal_parse against the host's strtod, and gmath_decimal_shortest
 * against snprintf with "%.17g", per kind of number.  snprintf does a different
 * job (17 digits, not the fewest that read back), so its figure is a scale and
 * not a rival.  Not part of `make test` (it measures, it asserts nothing); `make
 * bench` builds and runs it.  The numbers describe this machine and this compiler
 * and mean nothing elsewhere; print them with the CPU and compiler.
 *
 * Each kind has 4096 numbers from a fixed generator, so a run is repeatable, and
 * the best of the repeats is kept.
 *
 * Usage: bench-decimal [repeats]
 */

#define _POSIX_C_SOURCE 200809L

#include <ghoti.io/math/decimal.h>

#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define N 4096
#define TEXT 64

static char text[N][TEXT];
static size_t length[N];
static double value[N];
static volatile uint64_t sink;

static uint64_t rng_state;

static uint64_t next_u64(void) {
  rng_state ^= rng_state << 13;
  rng_state ^= rng_state >> 7;
  rng_state ^= rng_state << 17;
  return rng_state;
}

static double now_ns(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double) t.tv_sec * 1e9 + (double) t.tv_nsec;
}

/* A finite double with any bits whose exponent field is in [lo, hi]. */
static double any_bits(unsigned lo, unsigned hi) {
  uint64_t exponent = lo + next_u64() % (hi - lo + 1u);
  uint64_t bits = (next_u64() & 0x800fffffffffffffull) | (exponent << 52);
  double x;
  memcpy(&x, &bits, sizeof x);
  return x;
}

typedef enum {
  INTEGERS,
  HALVES,
  TWO_PLACES,
  SIX_PLACES,
  NEAR_ONE, /* from here on, %.17g of a double, but for the last */
  ANY,
  LARGE,
  SMALL,
  SUBNORMAL,
  LONG_DIGITS,
  KINDS
} kind;

static const char * const names[KINDS] = {
    "integers below 10^6",
    "halves, 12.5",
    "two places, 123.45",
    "six places, 123.456789",
    "17 digits, 2^-20 to 2^20",
    "17 digits, any exponent",
    "17 digits, above 2^900",
    "17 digits, below 2^-900",
    "17 digits, subnormal",
    "30 digits, any exponent",
};

static void fill(kind k) {
  rng_state = 0x9e3779b97f4a7c15ull;
  for (int i = 0; i < N; ++i) {
    char * t = text[i];
    uint64_t r = next_u64();
    double x = 0;
    switch (k) {
    case INTEGERS:
      snprintf(t, TEXT, "%" PRIu64, r % 1000000u);
      break;
    case HALVES:
      snprintf(t, TEXT, "%" PRIu64 ".5", r % 1000u);
      break;
    case TWO_PLACES:
      snprintf(t, TEXT, "%" PRIu64 ".%02" PRIu64, r % 1000u, (r >> 32) % 100u);
      break;
    case SIX_PLACES:
      snprintf(t, TEXT, "%" PRIu64 ".%06" PRIu64, r % 1000u, (r >> 32) % 1000000u);
      break;
    case NEAR_ONE:
      x = any_bits(1003, 1043);
      break;
    case LARGE:
      x = any_bits(1923, 2046);
      break;
    case SMALL:
      x = any_bits(1, 123);
      break;
    case SUBNORMAL:
      x = any_bits(0, 0);
      break;
    default:
      x = any_bits(1, 2046);
      break;
    }
    if (k == LONG_DIGITS) {
      snprintf(t, TEXT, "%.29e", x);
    } else if (k >= NEAR_ONE) {
      snprintf(t, TEXT, "%.17g", x);
    }
    length[i] = strlen(t);
    value[i] = strtod(t, NULL);
  }
}

/* The best time per number, in ns, of one of the four conversions. */
static double best(int which, int repeats) {
  double least = 1e30;
  for (int r = 0; r < repeats; ++r) {
    uint64_t sum = 0;
    double start = now_ns();
    for (int i = 0; i < N; ++i) {
      double x = 0;
      uint64_t u = 0;
      GMATH_Decimal d;
      char buffer[TEXT];
      switch (which) {
      case 0:
        gmath_decimal_parse(text[i], length[i], &x, NULL, NULL);
        memcpy(&u, &x, sizeof u);
        break;
      case 1:
        x = strtod(text[i], NULL);
        memcpy(&u, &x, sizeof u);
        break;
      case 2:
        gmath_decimal_shortest(value[i], &d);
        u = (uint64_t) d.length;
        break;
      default:
        u = (uint64_t) snprintf(buffer, sizeof buffer, "%.17g", value[i]);
        break;
      }
      sum += u;
    }
    double each = (now_ns() - start) / N;
    sink += sum;
    if (each < least) {
      least = each;
    }
  }
  return least;
}

int main(int argc, char ** argv) {
  int repeats = argc > 1 ? atoi(argv[1]) : 50;
  if (repeats < 1) {
    fprintf(stderr, "usage: bench-decimal [repeats]\n");
    return 2;
  }
  printf("decimal, ns per number       parse   strtod   shortest   %%.17g\n");
  for (int k = 0; k < KINDS; ++k) {
    fill((kind) k);
    double t[4];
    for (int w = 0; w < 4; ++w) {
      t[w] = best(w, repeats);
    }
    printf("  %-25s %7.1f  %7.1f    %7.1f  %7.1f\n", names[k], t[0], t[1], t[2], t[3]);
  }
  return 0;
}
