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
 * gmath_sin, gmath_cos and gmath_tan are correctly rounded (to nearest, ties to
 * even), for every finite argument.  For each of them, as test_correct_rounding.cpp
 * does for the exponentials and logarithms:
 *
 *   - every entry of its corpus (MPFR's values, the published hardest arguments and
 *     the doubles nearest to the multiples of pi/2 in every binade among them) is
 *     matched bit for bit, by the function and by the slow path alone;
 *   - the fast path's error stays below half its bound, measured against the slow
 *     path;
 *   - the slow path is as accurate as the rounding argument needs: by the
 *     addition theorem and other identities over exact arguments, and, for the
 *     constants 2/pi and pi/2, which no identity can see (a wrong pi is a consistent
 *     change of the unit of angle), by multiplying them with a pi computed here;
 *   - arguments next to a midpoint are ones the fast test refuses.
 *
 * src/elementary/trig.c is included here, under other names for its public functions,
 * to reach its two paths.
 *
 * Copyright 2026 by Corey Pennycuff
 */

#include "test_helpers.h"

#include <ghoti.io/math/elementary.h>

#undef gmath_sin
#undef gmath_cos
#undef gmath_tan
#define gmath_sin test_copy_of_gmath_sin
#define gmath_cos test_copy_of_gmath_cos
#define gmath_tan test_copy_of_gmath_tan
#define GMATH_NO_FUSED_CHOICE 1 /* the functions included here, not the other copy of them */
#include "../../src/elementary/trig.c"
#undef gmath_sin
#undef gmath_cos
#undef gmath_tan
#define gmath_sin GHOTIIO_MATH(gmath_sin)
#define gmath_cos GHOTIIO_MATH(gmath_cos)
#define gmath_tan GHOTIIO_MATH(gmath_tan)

#include "correct_rounding.h"

namespace {

/* ----- the functions ----- */

bool TrigOrdinary(double x) {
  return std::isfinite(x) && std::fabs(x) >= GMATH_TRIG_TINY;
}

/* A fast result with its sign, for an argument of either sign. */
Fast Signed(gmath_pair v, double err, uint64_t sign) {
  Fast f = {};
  f.v.hi = gmath_double(gmath_bits(v.hi) ^ sign);
  f.v.lo = gmath_double(gmath_bits(v.lo) ^ sign);
  f.err = err;
  return f;
}

Fast SinFast(double x) {
  uint64_t sign;
  double err;
  gmath_pair v = gmath_trig_sin_fast(std::fabs(x), 0, &sign, &err);
  return Signed(v, err, sign ^ (gmath_bits(x) & GMATH_SIGN_BIT));
}

Fast CosFast(double x) {
  uint64_t sign;
  double err;
  gmath_pair v = gmath_trig_sin_fast(std::fabs(x), 1, &sign, &err);
  return Signed(v, err, sign);
}

Fast TanFast(double x) {
  uint64_t sign;
  double err;
  gmath_pair v = gmath_trig_tan_fast(std::fabs(x), &sign, &err);
  return Signed(v, err, sign ^ (gmath_bits(x) & GMATH_SIGN_BIT));
}

rmp SinExact(double x) {
  return gmath_trig_sin_mp(x, 0);
}

rmp CosExact(double x) {
  return gmath_trig_sin_mp(x, 1);
}

double TrigArgument(uint64_t * s, int i) {
  double sign = Next(s) % 2 ? 1.0 : -1.0;
  switch (i % 4) {
  case 0: /* every exponent from the tiny threshold up */
    return sign * gmath_double(gmath_bits(GMATH_TRIG_TINY) + Next(s) % (GMATH_INF_BITS - gmath_bits(GMATH_TRIG_TINY)));
  case 1: return Uniform(s, -1000.0, 1000.0);
  case 2: { /* next to a multiple of pi/2, for all three reductions */
    double k = std::ldexp(Uniform(s, 1.0, 2.0), static_cast<int>(Next(s) % 45));
    double x = std::floor(k) * GMATH_PIO2_HI;
    return sign * (x + std::ldexp(Uniform(s, -1.0, 1.0), -static_cast<int>(Next(s) % 60)));
  }
  default: { /* the edges of the table's rows, where the series are longest */
    double h = (2.0 * static_cast<double>(Next(s) % 201) + 1.0) / 512 + Uniform(s, -0x1p-40, 0x1p-40);
    return sign * (h + static_cast<double>(Next(s) % 4) * GMATH_PIO2_HI);
  }
  }
}

const Function kSin = {"sin", gmath_sin, TrigOrdinary, SinFast, SinExact, TrigArgument};
const Function kCos = {"cos", gmath_cos, TrigOrdinary, CosFast, CosExact, TrigArgument};
const Function kTan = {"tan", gmath_tan, TrigOrdinary, TanFast, gmath_trig_tan_mp, TrigArgument};

/* |a - b| <= 2^-237, for values up to 1 made of up to four evaluations. */
bool AgreesAbsolutely(rmp a, rmp b) {
  return rm_cmp(MpAbs(rm_sub(a, b)), rm_scale(rm_uint(1), 3 - GMATH_CR_MP_ERROR)) <= 0;
}

/* ----- integers of many words, least significant first, for pi ----- */

using Big = std::vector<uint32_t>;

Big Divide(Big a, uint32_t d) {
  uint64_t r = 0;
  for (size_t i = a.size(); i-- > 0;) {
    uint64_t v = (r << 32) | a[i];
    a[i] = static_cast<uint32_t>(v / d);
    r = v % d;
  }
  return a;
}

/* a += m * b, or a -= m * b, for sizes that agree and no overflow. */
void Accumulate(Big * a, const Big & b, int64_t m) {
  int64_t carry = 0;
  for (size_t i = 0; i < a->size(); ++i) {
    int64_t v = static_cast<int64_t>((*a)[i]) + m * static_cast<int64_t>(b[i]) + carry;
    (*a)[i] = static_cast<uint32_t>(v & 0xffffffff);
    carry = (v - static_cast<int64_t>((*a)[i])) / 4294967296;
  }
}

/* pi * 2^(32 words), Stormer's formula: pi = 24 arctan(1/8) + 8 arctan(1/57) +
 * 4 arctan(1/239). */
Big Pi(size_t words) {
  Big pi(words + 2, 0);
  const uint32_t terms[3][2] = {{24, 8}, {8, 57}, {4, 239}};
  for (const auto & t : terms) {
    Big power(words + 2, 0);
    power[words] = 1;
    power = Divide(power, t[1]);
    for (uint32_t k = 0; k < 32 * words / 6 + 2; ++k) {
      Accumulate(&pi, Divide(power, 2 * k + 1), k % 2 ? -static_cast<int64_t>(t[0]) : static_cast<int64_t>(t[0]));
      power = Divide(power, t[1] * t[1]);
    }
  }
  return pi;
}

}  // namespace

TEST(CorrectRoundingTrig, SinCorpusBitForBit) {
  ExpectCorpusBitForBit(kSin);
}

TEST(CorrectRoundingTrig, CosCorpusBitForBit) {
  ExpectCorpusBitForBit(kCos);
}

TEST(CorrectRoundingTrig, TanCorpusBitForBit) {
  ExpectCorpusBitForBit(kTan);
}

TEST(CorrectRoundingTrig, SinFastPathStaysWithinItsBound) {
  ExpectFastPathWithinBound(kSin);
}

TEST(CorrectRoundingTrig, CosFastPathStaysWithinItsBound) {
  ExpectFastPathWithinBound(kCos);
}

TEST(CorrectRoundingTrig, TanFastPathStaysWithinItsBound) {
  ExpectFastPathWithinBound(kTan);
}

/* Arguments whose values lie within 2^-103 of the midpoint of two doubles: those that
 * tools/oracle/check_tiny_breakpoints.py prints, and the hardest for rounding to
 * nearest of the published ones. */
TEST(CorrectRoundingTrig, NearMidpointsTakeTheSlowPath) {
  ExpectRefused(kSin, {0x3e57137449123ef6ull, 0x3e68db9cb7511e9eull, 0x3e6e3cf476542bd1ull});
  ExpectRefused(kCos, {0x3e46a09e667f3bcdull, 0x3e46a09e667f3bccull, 0x3e594c583ada5b53ull,
      gmath_bits(0x1.b7fe89bf86037p+917)});
  ExpectRefused(kTan, {0x3e4d12ed0af1a27full, 0x3e5250bfe1b082f5ull, gmath_bits(0x1.8b4c4b528e351p+578)});
}

/* The hardest arguments of Lefevre and Muller, "Worst cases for correct rounding of the
 * elementary functions in double precision" (2001), and of Lefevre, Ly and
 * Zimmermann, "Computing hard-to-round cases of sin, cos, tan in double precision"
 * (ARITH 2026), and the double nearest to a multiple of pi/2. */
TEST(CorrectRoundingTrig, PublishedWorstCasesAreInTheCorpus) {
  ExpectInCorpus(kSin, {gmath_bits(0x1.6ac5b262ca1ffp+849), gmath_bits(0x1.b951f1572eba5p+23),
      gmath_bits(0x1.fe767739d0f6dp-2)});
  ExpectInCorpus(kCos, {gmath_bits(0x1.6ac5b262ca1ffp+850), gmath_bits(0x1.6ac5b262ca1ffp+851),
      gmath_bits(0x1.8000000000009p-23)});
  ExpectInCorpus(kTan, {gmath_bits(0x1.fe6e530194af6p+681), gmath_bits(0x1.20e3e80d2b617p+990),
      gmath_bits(0x1.dffffffffff1fp-22)});
}

/* sin(a + b) = sin a cos b + cos a sin b and cos(a + b) = cos a cos b - sin a sin b for
 * exact sums, from fractions to 2^1000, so that a wrong quotient, remainder or
 * quadrant of the reduction shows as well as a wrong series. */
TEST(CorrectRoundingTrig, SlowPathMeetsItsBoundByTheAdditionTheorem) {
  uint64_t s = 0x2545f4914f6cdd1dull;
  int wrong = 0;
  for (int i = 0; i < 6000; ++i) {
    int shift = i % 3 == 0 ? -48 - static_cast<int>(Next(&s) % 20) : static_cast<int>(Next(&s) % 1000) - 48;
    double a = Multiple(&s, shift);
    double b = Multiple(&s, shift);
    if (a == 0.0 || b == 0.0 || a + b == 0.0) {
      continue;
    }
    rmp sa = SinExact(a), ca = CosExact(a), sb = SinExact(b), cb = CosExact(b);
    wrong += !AgreesAbsolutely(rm_add(rm_mul(sa, cb), rm_mul(ca, sb)), SinExact(a + b));
    wrong += !AgreesAbsolutely(rm_sub(rm_mul(ca, cb), rm_mul(sa, sb)), CosExact(a + b));
  }
  EXPECT_EQ(wrong, 0);
}

/* Relative to the value, however small it is: sin 2x = 2 sin x cos x, tan x = sin x /
 * cos x and sin^2 + cos^2 = 1, over the corpus, which has the smallest remainders of
 * every binade. */
TEST(CorrectRoundingTrig, SlowPathMeetsItsBoundNextToMultiplesOfPi) {
  size_t wrong[3] = {0, 0, 0}, tried = 0;
  for (const Entry & c : Load("sin")) {
    double x = gmath_double(c.a);
    if (!TrigOrdinary(x) || !std::isfinite(2.0 * x)) {
      continue;
    }
    ++tried;
    rmp sin = SinExact(x), cos = CosExact(x);
    wrong[0] += !AgreesToTheSlowBound(rm_scale(rm_mul(sin, cos), 1), SinExact(2.0 * x));
    wrong[1] += !AgreesToTheSlowBound(rm_div(sin, cos), gmath_trig_tan_mp(x));
    wrong[2] += !AgreesToTheSlowBound(rm_add(rm_mul(sin, sin), rm_mul(cos, cos)), rm_uint(1));
  }
  EXPECT_GE(tried, 15000u);
  EXPECT_EQ(wrong[0], 0u) << "sin 2x";
  EXPECT_EQ(wrong[1], 0u) << "tan";
  EXPECT_EQ(wrong[2], 0u) << "sin^2 + cos^2";
}

/* The table is 2/pi truncated, in every bit: F pi <= 2 * 2^(32 words) < (F + 1) pi. */
TEST(CorrectRoundingTrig, EveryWordOfTwoOverPiIsRight) {
  const size_t words = GMATH_TWO_OVER_PI_WORDS - 2;
  EXPECT_EQ(gmath_two_over_pi[0], 0u);
  EXPECT_EQ(gmath_two_over_pi[1], 0u);
  Big pi = Pi(words + 2); /* two words more than the check needs */
  Big product(2 * words + 8, 0);
  for (size_t i = 0; i < words; ++i) {
    uint64_t carry = 0;
    for (size_t j = 0; j < pi.size(); ++j) {
      uint64_t v = static_cast<uint64_t>(gmath_two_over_pi[GMATH_TWO_OVER_PI_WORDS - 1 - i]) * pi[j] + product[i + j] + carry;
      product[i + j] = static_cast<uint32_t>(v);
      carry = v >> 32;
    }
    product[i + pi.size()] = static_cast<uint32_t>(carry);
  }
  /* product = F pi 2^(32 (words + 2)), F < 2^(32 words): below 2 in the word at
   * 2 words + 2, and with one more pi not below. */
  const size_t top = 2 * words + 2;
  EXPECT_LT(product[top], 2u);
  uint64_t carry = 0;
  for (size_t j = 0; j < product.size(); ++j) {
    uint64_t v = static_cast<uint64_t>(product[j]) + (j < pi.size() ? pi[j] : 0u) + carry;
    product[j] = static_cast<uint32_t>(v);
    carry = v >> 32;
  }
  EXPECT_EQ(product[top], 2u);
  /* The longest window ends inside the table: DBL_MAX has q = 971. */
  EXPECT_LE((971 + 62) / 32 + GMATH_TRIG_WINDOW_MP + 1, GMATH_TWO_OVER_PI_WORDS);
}

TEST(CorrectRoundingTrig, ThePiConstantsAreRight) {
  /* pi/2 is between 1 and 2, so its 256 bits are pi's from the word above the point. */
  Big pi = Pi(10);
  for (int i = 0; i < 8; ++i) {
    /* pi * 2^320 >> (320 + 1 - 255): bit 66 of the integer is bit 0 of the constant. */
    uint32_t want = (pi[static_cast<size_t>(i) + 2] >> 2) | (pi[static_cast<size_t>(i) + 3] << 30);
    EXPECT_EQ(gmath_cr_pi_half.w[i], want) << i;
  }
  EXPECT_EQ(gmath_cr_pi_half.e, 0);
  EXPECT_EQ(gmath_cr_pi_half.s, 0);
  /* The pair is within 2^-107 of it, relatively. */
  EXPECT_LE(Distance(rm_add(Mp(GMATH_PIO2_HI), Mp(GMATH_PIO2_LO)), gmath_cr_pi_half, 1.5), 0x1p-107);
}

int main(int argc, char ** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
