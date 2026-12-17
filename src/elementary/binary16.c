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
 * binary16.h: conversion between double and binary16 on the bits alone.
 */

#include <ghoti.io/math/macros.h>

#include <ghoti.io/math/binary16.h>

#include <string.h>

uint16_t gmath_binary16_from_double(double x) {
  uint64_t bits;
  memcpy(&bits, &x, sizeof bits);
  unsigned sign = (unsigned) (bits >> 48) & 0x8000u;
  unsigned biased = (unsigned) (bits >> 52) & 0x7ffu;
  uint64_t frac = bits & 0x000fffffffffffffull;
  if (biased == 0x7ffu) {
    if (frac == 0) {
      return (uint16_t) (sign | 0x7c00u);
    }
    return (uint16_t) (sign | 0x7e00u | (unsigned) (frac >> 42));
  }
  int e = (int) biased - 1023;
  if (e > 15) {
    return (uint16_t) (sign | 0x7c00u);
  }
  if (e < -25) {
    return (uint16_t) sign; /* below half the smallest subnormal */
  }
  /* The significand with its leading bit, shifted to binary16's unit: 2^(e-10)
   * for a normal result and 2^-24 for a subnormal one. */
  uint64_t significand = frac | ((uint64_t) 1 << 52);
  int shift = e >= -14 ? 42 : 42 + (-14 - e);
  uint64_t kept = significand >> shift;
  uint64_t rest = significand & (((uint64_t) 1 << shift) - 1u);
  uint64_t half = (uint64_t) 1 << (shift - 1);
  if (rest > half || (rest == half && (kept & 1u) != 0)) {
    kept++;
  }
  /* A normal result's leading bit adds one to the exponent field, and so does a
   * carry: into the next binade, to infinity, or from the largest subnormal to
   * the smallest normal. */
  unsigned exponent = e >= -14 ? (unsigned) (e + 14) << 10 : 0u;
  return (uint16_t) (sign | (exponent + (unsigned) kept));
}

double gmath_binary16_to_double(uint16_t bits) {
  uint64_t sign = (uint64_t) (bits & 0x8000u) << 48;
  unsigned biased = ((unsigned) bits >> 10) & 0x1fu;
  uint64_t frac = bits & 0x3ffu;
  uint64_t u;
  if (biased == 0x1fu) {
    u = 0x7ff0000000000000ull | (frac << 42);
    if (frac != 0) {
      u |= 0x0008000000000000ull; /* quiet */
    }
  } else if (biased != 0) {
    u = ((uint64_t) (biased - 15 + 1023) << 52) | (frac << 42);
  } else if (frac != 0) {
    int e = -14;
    while ((frac & 0x400u) == 0) {
      frac <<= 1;
      e--;
    }
    u = ((uint64_t) (e + 1023) << 52) | ((frac & 0x3ffu) << 42);
  } else {
    u = 0;
  }
  u |= sign;
  double result;
  memcpy(&result, &u, sizeof result);
  return result;
}
