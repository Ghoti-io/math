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
 */

/**
 * @file
 *
 * Print the exact products of src/elementary/elem_common.h, as built, over fixed
 * factors: the hash of every hi and lo, after the name of the way they are made.
 * Two builds that differ in that way must print the same hash.  For products of
 * two integers below 2^53 the 106 bits are also checked against the integer
 * product, so that two wrong ways cannot agree.  tools/check-product.sh runs it.
 */

#include "../src/elementary/elem_common.h"

#include <stdio.h>

static uint64_t state = 0x9e3779b97f4a7c15ull;

static uint64_t next(void) {
  state ^= state << 13;
  state ^= state >> 7;
  state ^= state << 17;
  return state;
}

static uint64_t hash = 0xcbf29ce484222325ull;

static void add(double x) {
  hash = (hash ^ gmath_bits(x)) * 0x100000001b3ull;
}

/* A double with a random significand, some of them short, and an exponent within e of 0. */
static double factor(int e) {
  uint64_t r = next();
  uint64_t m = next() & 0x000fffffffffffffull;
  if ((r & 7u) == 0) {
    m &= ~0ull << (r >> 58); /* 0 to 63 low bits cleared */
  }
  uint64_t biased = (uint64_t)(1023 - e + (int)((r >> 8) % (uint64_t)(2 * e + 1)));
  return gmath_double(((r >> 63) << 63) | (biased << 52) | (m & 0x000fffffffffffffull));
}

/* The low 64 bits of the integer |x| < 2^106 with 53 significant bits. */
static uint64_t low_bits(double x) {
  uint64_t b = gmath_bits(x) & GMATH_ABS_MASK;
  if (b == 0) {
    return 0;
  }
  int shift = (int)(b >> 52) - 1075;
  uint64_t m = (b & 0x000fffffffffffffull) | 0x0010000000000000ull;
  uint64_t v = shift >= 64 ? 0 : shift >= 0 ? m << shift : m >> -shift;
  return gmath_bits(x) & GMATH_SIGN_BIT ? 0 - v : v;
}

int main(void) {
  unsigned wrong = 0;
  for (int i = 0; i < 2000000; ++i) {
    double a = factor(200), b = factor(200);
    gmath_pair p = gmath_two_prod(a, b);
    gmath_pair s = gmath_two_sqr(a);
    add(p.hi);
    add(p.lo);
    add(s.hi);
    add(s.lo);
    /* Integers of 53 bits: hi + lo is the product, modulo 2^64. */
    double m = gmath_double((gmath_bits(a) & 0x000fffffffffffffull) | 0x4330000000000000ull);
    double n = gmath_double((gmath_bits(b) & 0x000fffffffffffffull) | 0x4330000000000000ull);
    p = gmath_two_prod(m, n);
    s = gmath_two_sqr(m);
    wrong += low_bits(p.hi) + low_bits(p.lo) != low_bits(m) * low_bits(n);
    wrong += low_bits(s.hi) + low_bits(s.lo) != low_bits(m) * low_bits(m);
  }
#ifdef GMATH_FUSED_PRODUCT
  printf("fused %016llx\n", (unsigned long long)hash);
#else
  printf("dekker %016llx\n", (unsigned long long)hash);
#endif
  if (wrong != 0) {
    fprintf(stderr, "probe-product: %u products are not the integer product\n", wrong);
  }
  return wrong != 0;
}
