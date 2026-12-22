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
 * gmath_asin, gmath_acos, gmath_atan and gmath_atan2 are correctly rounded (to nearest,
 * ties to even).  For each of them, as test_correct_rounding_trig.cpp does for the
 * trigonometric functions:
 *
 *   - every entry of its corpus (MPFR's values) is matched bit for bit, by the function
 *     and by the slow path alone;
 *   - the fast path's error stays below half its bound, measured against the slow
 *     path;
 *   - the slow path is as accurate as the rounding argument needs, by identities over
 *     exact arguments: the sine and the cosine of the angle, from the series of trig.c,
 *     which shares nothing with the arctangent but the arithmetic, and sums of angles;
 *   - arguments next to a midpoint are ones the fast test refuses.
 *
 * Quotients too small for the two paths have a rounding argument of their own, checked
 * against the exact quotient.
 *
 * src/elementary/atan2.c and src/elementary/trig.c are included here, under other names
 * for their public functions, to reach their paths.
 *
 * Copyright 2026 by Corey Pennycuff
 */

#include "test_helpers.h"
#include "fp_controls.h"

#include <ghoti.io/math/elementary.h>

#undef gmath_asin
#define gmath_asin test_copy_of_gmath_asin
#undef gmath_acos
#define gmath_acos test_copy_of_gmath_acos
#undef gmath_atan
#define gmath_atan test_copy_of_gmath_atan
#undef gmath_atan2
#define gmath_atan2 test_copy_of_gmath_atan2
#undef gmath_atanf
#define gmath_atanf test_copy_of_gmath_atanf
#undef gmath_atan2f
#define gmath_atan2f test_copy_of_gmath_atan2f
#undef gmath_sin
#define gmath_sin test_copy_of_gmath_sin
#undef gmath_cos
#define gmath_cos test_copy_of_gmath_cos
#undef gmath_tan
#define gmath_tan test_copy_of_gmath_tan
#define GMATH_NO_FUSED_CHOICE 1 /* the functions included here, not the other copy of them */
#include "../../src/elementary/atan2.c"
#include "../../src/elementary/trig.c"
#undef gmath_asin
#define gmath_asin GHOTIIO_MATH(gmath_asin)
#undef gmath_acos
#define gmath_acos GHOTIIO_MATH(gmath_acos)
#undef gmath_atan
#define gmath_atan GHOTIIO_MATH(gmath_atan)
#undef gmath_atan2
#define gmath_atan2 GHOTIIO_MATH(gmath_atan2)
#undef gmath_atanf
#define gmath_atanf GHOTIIO_MATH(gmath_atanf)
#undef gmath_atan2f
#define gmath_atan2f GHOTIIO_MATH(gmath_atan2f)
#undef gmath_sin
#define gmath_sin GHOTIIO_MATH(gmath_sin)
#undef gmath_cos
#define gmath_cos GHOTIIO_MATH(gmath_cos)
#undef gmath_tan
#define gmath_tan GHOTIIO_MATH(gmath_tan)

#include "correct_rounding.h"

#include <cfenv>

namespace {

/* ----- the functions of one argument ----- */

bool AsinOrdinary(double x) {
  return std::fabs(x) >= GMATH_ARC_TINY && std::fabs(x) < 1.0;
}

bool AcosOrdinary(double x) {
  return std::fabs(x) >= GMATH_ARC_COS_TINY && std::fabs(x) < 1.0;
}

bool AtanOrdinary(double x) {
  return std::fabs(x) >= GMATH_ARC_TINY && std::fabs(x) < GMATH_ARC_LARGE;
}

/* A fast result of a magnitude, with a sign. */
Fast Signed(gmath_pair v, double err, bool negative) {
  Fast f = {};
  f.v.hi = negative ? -v.hi : v.hi;
  f.v.lo = negative ? -v.lo : v.lo;
  f.err = err;
  return f;
}

Fast AsinFast(double x) {
  double err;
  gmath_pair v = gmath_arc_unit_fast(std::fabs(x), 0, 0, &err);
  return Signed(v, err, x < 0);
}

Fast AcosFast(double x) {
  double err;
  gmath_pair v = gmath_arc_unit_fast(std::fabs(x), 1, x < 0, &err);
  return Signed(v, err, false);
}

Fast AtanFast(double x) {
  double err;
  gmath_pair v = gmath_arc_tan_fast(std::fabs(x), &err);
  return Signed(v, err, x < 0);
}

rmp AsinExact(double x) {
  return gmath_arc_unit_mp(x, 0);
}

rmp AcosExact(double x) {
  return gmath_arc_unit_mp(x, 1);
}

rmp AtanExact(double x) {
  return gmath_arc_atan2_mp(x, 1.0);
}

double Sign(uint64_t * s) {
  return Next(s) % 2 ? 1.0 : -1.0;
}

/* The edge between two rows of the table, where the series is longest: a tangent. */
double RowEdge(uint64_t * s) {
  return (2.0 * static_cast<double>(Next(s) % 64) + 1.0) / 128 + Uniform(s, -0x1p-40, 0x1p-40);
}

double UnitArgument(uint64_t * s, int i, double tiny) {
  switch (i % 4) {
  case 0: /* every exponent from the threshold up */
    return Sign(s) * gmath_double(gmath_bits(tiny) + Next(s) % (gmath_bits(1.0) - gmath_bits(tiny)));
  case 1: return Uniform(s, -1.0, 1.0);
  case 2: /* next to 1 */
    return Sign(s) * (1.0 - std::ldexp(Uniform(s, 0.5, 1.0), -static_cast<int>(Next(s) % 52)));
  default: {
    double t = RowEdge(s);
    double h = std::sqrt(1.0 + t * t);
    return Sign(s) * (Next(s) % 2 ? t / h : 1.0 / h);
  }
  }
}

double AsinArgument(uint64_t * s, int i) {
  return UnitArgument(s, i, GMATH_ARC_TINY);
}

double AcosArgument(uint64_t * s, int i) {
  return UnitArgument(s, i, GMATH_ARC_COS_TINY);
}

double AtanArgument(uint64_t * s, int i) {
  switch (i % 4) {
  case 0:
    return Sign(s) *
        gmath_double(gmath_bits(GMATH_ARC_TINY) + Next(s) % (gmath_bits(GMATH_ARC_LARGE) - gmath_bits(GMATH_ARC_TINY)));
  case 1: return Uniform(s, -8.0, 8.0);
  case 2: return Sign(s) * (1.0 + Uniform(s, -1.0, 1.0) * std::ldexp(1.0, -static_cast<int>(Next(s) % 52)));
  default: {
    double t = RowEdge(s);
    return Sign(s) * (Next(s) % 2 ? t : 1.0 / t);
  }
  }
}

const Function kAsin = {"asin", gmath_asin, AsinOrdinary, AsinFast, AsinExact, AsinArgument};
const Function kAcos = {"acos", gmath_acos, AcosOrdinary, AcosFast, AcosExact, AcosArgument};
const Function kAtan = {"atan", gmath_atan, AtanOrdinary, AtanFast, AtanExact, AtanArgument};

/* ----- atan2 ----- */

struct Pair {
  double y;
  double x;
};

struct PairEntry {
  Pair p;
  uint64_t r;
};

std::vector<PairEntry> LoadPairs() {
  std::ifstream in(CorpusDir() + "/atan2.corpus");
  std::vector<PairEntry> out;
  std::string line;
  while (std::getline(in, line)) {
    unsigned long long y, x, r;
    if (std::sscanf(line.c_str(), "%llx %llx %llx", &y, &x, &r) == 3) {
      out.push_back({{gmath_double(y), gmath_double(x)}, r});
    }
  }
  return out;
}

/* The exponent of |y| less that of |x|. */
int Gap(Pair p) {
  return std::ilogb(p.y) - std::ilogb(p.x);
}

bool PairOrdinary(Pair p) {
  return std::isfinite(p.y) && std::isfinite(p.x) && p.y != 0.0 && p.x != 0.0 && std::abs(Gap(p)) <= GMATH_ATAN2_GAP;
}

/* The fast path, brought into its range by a power of two. */
Fast PairFast(Pair p) {
  int e = std::ilogb(std::fmax(std::fabs(p.y), std::fabs(p.x)));
  double y = std::scalbn(std::fabs(p.y), -e);
  double x = std::scalbn(std::fabs(p.x), -e);
  bool steep = y > x;
  gmath_pair u = {steep ? x : y, 0.0};
  gmath_pair v = {steep ? y : x, 0.0};
  double err;
  gmath_pair w = gmath_arc_fast(u, v, 2u * (p.x < 0) + (steep ? 1u : 0u), &err);
  return Signed(w, err, p.y < 0);
}

double PairRatio(Pair p, bool * decided) {
  Fast f = PairFast(p);
  double y;
  *decided = gmath_cr_test(f.v.hi, f.v.lo, f.err, &y) != 0;
  return Distance(gmath_arc_atan2_mp(p.y, p.x), rm_add(Mp(f.v.hi), Mp(f.v.lo)), f.err);
}

double Significand(uint64_t * s) {
  return gmath_double(gmath_bits(1.0) | (Next(s) >> 12));
}

/* A nonzero finite double of any exponent, subnormal ones included. */
double AnyDouble(uint64_t * s) {
  return Sign(s) * gmath_double(1 + Next(s) % (GMATH_INF_BITS - 1));
}

/* The rounding of atan(y/x) for a quotient below 2^-55: that of a number below y/x by
 * less than the distance to any double or midpoint but y/x itself. */
uint64_t BelowTheQuotient(double y, double x) {
  rmp q = rm_div(Mp(y), Mp(x));
  return rm_pack(rm_sub(q, rm_scale(q, -200)), 52, 1023);
}

/* ----- identities ----- */

/* The sine (first = 1) or cosine (first = 0) of an angle in (0, pi), by trig.c's
 * series. */
rmp Circular(rmp angle, unsigned first) {
  rmp half_pi = gmath_cr_pi_half;
  if (rm_cmp(angle, rm_scale(half_pi, -1)) <= 0) {
    return gmath_trig_series_mp(angle, first);
  }
  if (rm_cmp(angle, rm_scale(rm_mul(rm_uint(3), half_pi), -1)) <= 0) {
    rmp v = gmath_trig_series_mp(rm_sub(angle, half_pi), first ^ 1u);
    return first ? v : rm_neg(v);
  }
  rmp v = gmath_trig_series_mp(rm_sub(angle, rm_scale(half_pi, 1)), first);
  return rm_neg(v);
}

/* Whether the angle is that of the point (x, y), y > 0, to within 2^-238 of itself:
 * |x sin - y cos| is the distance to the point times the sine of the error. */
bool IsTheAngleOf(rmp angle, rmp x, rmp y) {
  rmp sin = Circular(angle, 1);
  rmp cos = Circular(angle, 0);
  rmp cross = rm_sub(rm_mul(x, sin), rm_mul(y, cos));
  rmp dot = rm_add(rm_mul(x, cos), rm_mul(y, sin));
  rmp bound = rm_scale(rm_mul(angle, dot), 2 - GMATH_CR_MP_ERROR);
  return dot.s == 0 && rm_nonzero(dot) && rm_cmp(MpAbs(cross), bound) <= 0;
}

/* a and b, magnitudes up to pi, within 2^-237. */
bool AgreesAbsolutely(rmp a, rmp b) {
  return rm_cmp(MpAbs(rm_sub(a, b)), rm_scale(rm_uint(1), 3 - GMATH_CR_MP_ERROR)) <= 0;
}

}  // namespace

TEST(CorrectRoundingInverse, AsinCorpusBitForBit) {
  ExpectCorpusBitForBit(kAsin);
}

TEST(CorrectRoundingInverse, AcosCorpusBitForBit) {
  ExpectCorpusBitForBit(kAcos);
}

TEST(CorrectRoundingInverse, AtanCorpusBitForBit) {
  ExpectCorpusBitForBit(kAtan);
}

TEST(CorrectRoundingInverse, Atan2CorpusBitForBit) {
  std::vector<PairEntry> corpus = LoadPairs();
  ASSERT_GE(corpus.size(), 5000u);
  size_t wrong = 0, wrong_slow = 0, undecided = 0, slow = 0;
  for (const PairEntry & c : corpus) {
    uint64_t got = gmath_bits(gmath_atan2(c.p.y, c.p.x));
    if (got != c.r && ++wrong <= 5) {
      ADD_FAILURE() << std::hexfloat << "atan2 of " << c.p.y << ", " << c.p.x << ": got " << gmath_double(got) << ", want "
                    << gmath_double(c.r);
    }
    if (PairOrdinary(c.p)) {
      ++slow;
      uint64_t bits;
      undecided += !gmath_cr_mp_test(gmath_arc_atan2_mp(c.p.y, c.p.x), GMATH_CR_MP_ERROR, &bits);
      if (bits != c.r && ++wrong_slow <= 5) {
        ADD_FAILURE() << std::hexfloat << "slow path of atan2 at " << c.p.y << ", " << c.p.x;
      }
    }
  }
  EXPECT_EQ(wrong, 0u);
  EXPECT_EQ(wrong_slow, 0u);
  EXPECT_EQ(undecided, 0u);
  EXPECT_GE(slow, corpus.size() / 3);
}

TEST(CorrectRoundingInverse, AsinFastPathStaysWithinItsBound) {
  ExpectFastPathWithinBound(kAsin);
}

TEST(CorrectRoundingInverse, AcosFastPathStaysWithinItsBound) {
  ExpectFastPathWithinBound(kAcos);
}

TEST(CorrectRoundingInverse, AtanFastPathStaysWithinItsBound) {
  ExpectFastPathWithinBound(kAtan);
}

TEST(CorrectRoundingInverse, Atan2FastPathStaysWithinItsBound) {
  uint64_t s = 0x9e3779b97f4a7c15ull;
  double worst = 0.0;
  int undecided = 0;
  const int n = 40000;
  for (int i = 0; i < n; ++i) {
    double x = Significand(&s);
    double y;
    if (i % 4 == 3) {
      double t = RowEdge(&s);
      y = Next(&s) % 2 ? t * x : x / t;
    }
    else {
      int e = i % 4 == 0 ? 2 : i % 4 == 1 ? 26 : GMATH_ATAN2_GAP;
      y = std::ldexp(Significand(&s), static_cast<int>(Next(&s) % (2 * static_cast<uint64_t>(e) + 1)) - e);
    }
    bool decided;
    worst = std::fmax(worst, PairRatio({Sign(&s) * y, Sign(&s) * x}, &decided));
    /* Quotients from 2^-26 on; below, y/x can lie next to a midpoint by itself. */
    undecided += i % 4 < 2 && !decided;
  }
  for (const PairEntry & c : LoadPairs()) {
    if (PairOrdinary(c.p)) {
      bool decided;
      worst = std::fmax(worst, PairRatio(c.p, &decided));
    }
  }
  std::printf("  atan2 fast path: worst error %.3f of its bound, %d of %d spread arguments undecided\n", worst, undecided, n / 2);
  EXPECT_LE(worst, 0.5);
  EXPECT_LE(undecided, n / 2 / 1000);
}

/* Both coordinates next to one power of two, and to each other: the leading halves of
 * their significands round up to that power, above the coordinates themselves, and the
 * angle beyond the table's pi/4 is so small that an error of one bit in the sum
 * v + F u shows. */
TEST(CorrectRoundingInverse, Atan2FastPathHoldsNextToTheDiagonal) {
  uint64_t s = 0x9e3779b97f4a7c15ull;
  double worst = 0.0;
  for (int i = 0; i < 40000; ++i) {
    double top = std::ldexp(1.0, static_cast<int>(Next(&s) % 5) - 2);
    int bits = 1 + static_cast<int>(Next(&s) % 40);
    double x = top * (1.0 - static_cast<double>(Next(&s) >> (64 - bits)) * 0x1p-53);
    double y = top * (1.0 - static_cast<double>(Next(&s) >> (64 - bits)) * 0x1p-53);
    bool decided;
    worst = std::fmax(worst, PairRatio({Sign(&s) * y, Sign(&s) * x}, &decided));
  }
  EXPECT_LE(worst, 0.5);
}

/* Arguments whose values lie within 2^-101 of a midpoint: those that
 * tools/oracle/check_tiny_breakpoints.py prints, and the hardest for rounding to
 * nearest of the published ones. */
TEST(CorrectRoundingInverse, NearMidpointsTakeTheSlowPath) {
  ExpectRefused(kAsin, {0x3e57137449123ef6ull, 0x3e64f747439b3489ull});
  ExpectRefused(kAtan, {0x3e4d12ed0af1a27full, 0x3e5f51a62037e957ull, 0x3e5250bfe1b082f5ull});
}

/* The hardest arguments of Lefevre and Muller, "Worst cases for correct rounding of the
 * elementary functions in double precision" (2001). */
TEST(CorrectRoundingInverse, PublishedWorstCasesAreInTheCorpus) {
  ExpectInCorpus(kAsin, {gmath_bits(0x1.dfffffffff02ep-20), gmath_bits(0x1.dffffffffc0b8p-19), gmath_bits(0x1.e9950730c4696p-2)});
  ExpectInCorpus(kAcos, {gmath_bits(0x1.fd737be914578p-11)});
  ExpectInCorpus(kAtan, {gmath_bits(0x1.e000000000546p-21), gmath_bits(0x1.22e8d75e2bc7fp-11),
      gmath_bits(0x1.a933fe176b375p-3), gmath_bits(0x1.7ba49f739829fp-1), gmath_bits(4621447055448553.0 / 2048)});
}

/* ----- the slow path ----- */

TEST(CorrectRoundingInverse, SlowSquareRootMeetsItsBound) {
  uint64_t s = 0x2545f4914f6cdd1dull;
  int wrong = 0;
  for (int i = 0; i < 4000; ++i) {
    /* Exact squares of 128 bits, so the root is known. */
    rmp root = rm_add(Mp(Significand(&s)), rm_scale(Mp(Significand(&s)), -60));
    root = rm_scale(root, static_cast<int>(Next(&s) % 200) - 100);
    rmp off = MpAbs(rm_sub(gmath_cr_sqrt_mp(rm_mul(root, root)), root));
    wrong += rm_cmp(off, rm_scale(root, -253)) > 0;
  }
  EXPECT_EQ(wrong, 0);
}

/* The angles of random points of all exponents that reach the path, by their sines and
 * cosines. */
TEST(CorrectRoundingInverse, SlowPathMeetsItsBoundBySineAndCosine) {
  uint64_t s = 0x2545f4914f6cdd1dull;
  int wrong = 0;
  for (int i = 0; i < 4000; ++i) {
    double x = Sign(&s) * Significand(&s);
    double y = std::ldexp(Significand(&s), static_cast<int>(Next(&s) % (i % 2 ? 5 : 111)) - (i % 2 ? 2 : 55));
    wrong += !IsTheAngleOf(gmath_arc_atan2_mp(y, x), Mp(x), Mp(y));
  }
  EXPECT_EQ(wrong, 0);
}

/* sin(asin x) = x and 1 - cos(acos x) = 1 - x = 2 sin(acos(x)/2)^2, relative to the
 * value however small, where the angle is sensitive to them; asin x + acos x = pi/2 and
 * acos x + acos(-x) = pi for the rest. */
TEST(CorrectRoundingInverse, SlowPathOfAsinAndAcosMeetsItsBound) {
  size_t wrong[4] = {0, 0, 0, 0}, tried = 0;
  rmp one = rm_uint(1);
  for (const Entry & c : Load("asin")) {
    double x = gmath_double(c.a);
    if (!AsinOrdinary(x)) {
      continue;
    }
    ++tried;
    rmp asin = AsinExact(x), acos = AcosExact(x);
    if (std::fabs(x) <= 0.7) {
      wrong[0] += !AgreesToTheSlowBound(gmath_trig_series_mp(asin, 1), Mp(x));
    }
    if (x > 0) {
      rmp sin = gmath_trig_series_mp(rm_scale(acos, -1), 1);
      wrong[1] += !AgreesToTheSlowBound(rm_scale(rm_mul(sin, sin), 1), rm_sub(one, Mp(x)));
    }
    wrong[2] += !AgreesAbsolutely(rm_add(asin, acos), gmath_cr_pi_half);
    wrong[3] += !AgreesAbsolutely(rm_add(acos, AcosExact(-x)), rm_scale(gmath_cr_pi_half, 1));
  }
  EXPECT_GE(tried, 1000u);
  EXPECT_EQ(wrong[0], 0u) << "sin(asin x)";
  EXPECT_EQ(wrong[1], 0u) << "2 sin(acos(x)/2)^2";
  EXPECT_EQ(wrong[2], 0u) << "asin + acos";
  EXPECT_EQ(wrong[3], 0u) << "acos x + acos -x";
}

/* atan a + atan b = the angle of (1 - a b, a + b), which is exact here, and Machin's
 * formula, pi/4 = 4 atan(1/5) - atan(1/239), against the constant the trigonometric
 * functions are tested with. */
TEST(CorrectRoundingInverse, SlowPathMeetsItsBoundByTheAdditionTheorem) {
  uint64_t s = 0x2545f4914f6cdd1dull;
  int wrong = 0;
  rmp one = rm_uint(1);
  for (int i = 0; i < 4000; ++i) {
    double a = std::fabs(Multiple(&s, -36 - static_cast<int>(Next(&s) % 40)));
    double b = std::fabs(Multiple(&s, -36 - static_cast<int>(Next(&s) % 40)));
    if (a == 0.0 || b == 0.0) {
      continue;
    }
    rmp sum = gmath_arc_mp(rm_sub(one, rm_mul(Mp(a), Mp(b))), rm_add(Mp(a), Mp(b)));
    wrong += !AgreesToTheSlowBound(rm_add(AtanExact(a), AtanExact(b)), sum);
  }
  EXPECT_EQ(wrong, 0);
  rmp fifth = gmath_arc_mp(rm_uint(5), one), last = gmath_arc_mp(rm_uint(239), one);
  EXPECT_TRUE(AgreesToTheSlowBound(rm_sub(rm_scale(fifth, 2), last), rm_scale(gmath_cr_pi_half, -1)));
}

/* ----- quotients below 2^-55 ----- */

/* Dividends that are multiples of the divisor's odd part, for a quotient that is
 * exactly n 2^-1075, n odd (the midpoint of two subnormals, from 0 and 2^-1074 up to
 * the largest and 2^-1022), and n 2^-1074 (a double). */
TEST(CorrectRoundingInverse, Atan2BelowAMidpointOfSubnormalsRoundsDown) {
  uint64_t s = 0x2545f4914f6cdd1dull;
  size_t wrong = 0, up = 0;
  for (int i = 0; i < 40000; ++i) {
    int width = static_cast<int>(Next(&s) % 53) + 1;
    uint64_t n = (Next(&s) >> (64 - width)) | 1u;
    if (i == 0) {
      n = 1;
    }
    else if (i == 1) {
      n = (1ull << 53) - 1;
    }
    int room = 53 - static_cast<int>(std::ilogb(static_cast<double>(n)) + 1);
    uint64_t q = room == 0 ? 1 : (Next(&s) >> (64 - room)) | 1u;
    if (i > 1 && n * q >= 1ull << 53) {
      q = 1;
    }
    int f = static_cast<int>(Next(&s) % 971); /* the divisor's exponent */
    double x = std::ldexp(static_cast<double>(q), f);
    double y = std::ldexp(static_cast<double>(n * q), f - 1075);
    if (y == 0.0 || std::ldexp(y, 1075 - f) != static_cast<double>(n * q)) {
      continue; /* not a double */
    }
    uint64_t got = gmath_bits(gmath_atan2(y, x));
    wrong += got != (n - 1) / 2;
    wrong += gmath_bits(gmath_atan2(-y, x)) != (((n - 1) / 2) | GMATH_SIGN_BIT);
    up += gmath_bits(y / x) != got;
    double twice = 2.0 * y;
    wrong += gmath_bits(gmath_atan2(twice, x)) != n;
  }
  EXPECT_EQ(wrong, 0u);
  EXPECT_GE(up, 5000u) << "the quotient itself rounds to even";
}

TEST(CorrectRoundingInverse, Atan2OfTinyQuotientsIsJustBelowTheQuotient) {
  uint64_t s = 0x2545f4914f6cdd1dull;
  size_t wrong = 0, tried = 0, subnormal = 0;
  for (int i = 0; i < 200000; ++i) {
    double y = std::fabs(AnyDouble(&s));
    double x = std::fabs(AnyDouble(&s));
    if (i % 4 == 0) { /* results around 2^-1022, and small integers for exact quotients */
      double a = static_cast<double>(1 + Next(&s) % 64), b = static_cast<double>(1 + Next(&s) % 64);
      int f = static_cast<int>(Next(&s) % 900);
      y = std::ldexp(a, f - 1060 - static_cast<int>(Next(&s) % 14));
      x = std::ldexp(b, f);
    }
    else if (i % 4 == 1) {
      x = std::ldexp(Significand(&s), static_cast<int>(Next(&s) % 1000));
      y = std::ldexp(Significand(&s), std::ilogb(x) - 1010 - static_cast<int>(Next(&s) % 70));
    }
    if (y == 0.0 || Gap({y, x}) >= -GMATH_ATAN2_GAP) {
      continue;
    }
    ++tried;
    uint64_t want = BelowTheQuotient(y, x);
    subnormal += want != 0 && want < 0x0010000000000000ull;
    wrong += gmath_bits(gmath_atan2(y, x)) != want;
  }
  EXPECT_EQ(wrong, 0u);
  EXPECT_GE(tried, 100000u);
  EXPECT_GE(subnormal, 20000u);
}

/* The value is never the quotient, so it is inexact even if that is exact, and it
 * underflows exactly if the result is subnormal or zero; the constants are inexact only. */
TEST(CorrectRoundingInverse, Atan2OfTinyQuotientsRaisesWhatTheResultSays) {
  struct Case {
    Pair p;
    double want;
    int flags;
  };
  const double denorm = 0x1p-1074;
  const int tiny = FE_UNDERFLOW | FE_INEXACT;
  const Case cases[] = {
      {{denorm, 1.0}, denorm, tiny}, {{0x1p-1000, 0x1p60}, 0x1p-1060, tiny}, {{0x1p-1000, 0x1.8p60}, 0x1.5555p-1061, tiny},
      {{denorm, 2.0}, 0.0, tiny}, {{3 * denorm, 2.0}, denorm, tiny}, {{denorm, 0x1p1000}, 0.0, tiny},
      {{0x1p-1000, 0x1p22}, 0x1p-1022, FE_INEXACT}, {{0x1p-60, 1.0}, 0x1p-60, FE_INEXACT}, {{0x1p-700, 0x1p300}, 0x1p-1000, FE_INEXACT},
      {{denorm, -1.0}, GMATH_PI_HI, FE_INEXACT}, {{1.0, denorm}, GMATH_PIO2_HI, FE_INEXACT},
      {{0x1p1000, -0x1p-1000}, GMATH_PIO2_HI, FE_INEXACT}};
  for (const Case & c : cases) {
    for (double sign : {1.0, -1.0}) {
      volatile double y = sign * c.p.y, x = c.p.x;
      std::feclearexcept(GMATH_TEST_EXCEPTIONS);
      double got = gmath_atan2(y, x);
      int flags = std::fetestexcept(GMATH_TEST_EXCEPTIONS);
      EXPECT_EQ(gmath_bits(got), gmath_bits(sign * c.want)) << std::hexfloat << y << " " << x;
      EXPECT_EQ(flags, c.flags) << std::hexfloat << y << " " << x;
    }
  }
}

/* The two sides of the gap agree: the slow path (which holds for any quotient above
 * 2^-110, where the cubic term is still visible to it) against the exact quotient. */
TEST(CorrectRoundingInverse, Atan2IsTheSameOnBothSidesOfTheGap) {
  uint64_t s = 0x2545f4914f6cdd1dull;
  size_t wrong = 0;
  for (int i = 0; i < 20000; ++i) {
    double x = Significand(&s);
    double y = std::ldexp(Significand(&s), -53 - static_cast<int>(Next(&s) % 5));
    if (i % 2) { /* an exact quotient of 53 bits */
      x = std::ldexp(1.0, static_cast<int>(Next(&s) % 3));
    }
    uint64_t bits;
    wrong += !gmath_cr_mp_test(gmath_arc_atan2_mp(y, x), GMATH_CR_MP_ERROR, &bits);
    wrong += gmath_bits(gmath_atan2(y, x)) != bits;
    for (Pair p : {Pair{y, -x}, Pair{x, y}, Pair{x, -y}}) {
      wrong += !gmath_cr_mp_test(gmath_arc_atan2_mp(p.y, p.x), GMATH_CR_MP_ERROR, &bits);
      wrong += gmath_bits(gmath_atan2(p.y, p.x)) != bits;
    }
  }
  EXPECT_EQ(wrong, 0u);
}

/* The angle does not depend on the distance: every scale at which both coordinates are
 * normal gives the bits of the first, which the slow path confirms.  At the top of the
 * range v + F u would overflow, and at the bottom low parts would be lost. */
TEST(CorrectRoundingInverse, Atan2IsTheSameAtEveryScale) {
  uint64_t s = 0x9e3779b97f4a7c15ull;
  size_t wrong = 0;
  for (int i = 0; i < 4000; ++i) {
    double x = Significand(&s) * (i % 2 ? 1.0 : -1.0);
    double y = std::ldexp(Significand(&s), 1 - static_cast<int>(Next(&s) % 12));
    if (i % 4 > 1) {
      std::swap(x, y);
    }
    int top = 1023 - std::max(std::ilogb(x), std::ilogb(y));
    int bottom = -1022 - std::min(std::ilogb(x), std::ilogb(y));
    uint64_t bits;
    wrong += !gmath_cr_mp_test(gmath_arc_atan2_mp(y, x), GMATH_CR_MP_ERROR, &bits);
    for (int k : {0, top, top - 1, 500 - top % 3, 446, -446, -500, bottom + 60, bottom + 1, bottom}) {
      wrong += gmath_bits(gmath_atan2(std::ldexp(y, k), std::ldexp(x, k))) != bits;
    }
  }
  EXPECT_EQ(wrong, 0u);
}

int main(int argc, char ** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
