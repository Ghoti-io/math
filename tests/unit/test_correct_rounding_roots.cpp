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
 * gmath_cbrt and gmath_hypot are correctly rounded (to nearest, ties to even).  For each:
 *
 *   - every entry of its corpus (MPFR's values) is matched bit for bit by the function,
 *     by the exact path alone, and by the fast path wherever its test decides;
 *   - the fast path's error stays below half its bound, measured exactly, over the
 *     corpus and over random arguments, and few random arguments are left undecided;
 *   - the corpus holds arguments the fast test refuses, so that the exact path is seen
 *     to decide them: for cbrt the roots closest to a midpoint, for hypot the exact
 *     midpoints, which round to the even neighbor;
 *   - the exceptions are those of the result: an exact cube root raises nothing, and an
 *     exact hypotenuse nothing when it is subnormal or has at most 26 bits;
 *   - cbrt of every exact cube c^3 2^(3q) is c 2^q, and hypot(x, y) is gmath_hypot_result
 *     of x and y, on random pairs.
 *
 * src/elementary/cbrt.c and src/elementary/hypot.c are included here, under other names
 * for their public functions, to reach the paths.
 *
 * Copyright 2026 by Corey Pennycuff
 */

#include "test_helpers.h"
#include "fp_controls.h"

#include <ghoti.io/math/elementary.h>
#include <ghoti.io/math/sum.h>

#undef gmath_cbrt
#undef gmath_hypot
#undef gmath_hypotf
#define gmath_cbrt test_copy_of_gmath_cbrt
#define gmath_hypot test_copy_of_gmath_hypot
#define gmath_hypotf test_copy_of_gmath_hypotf
#include "../../src/elementary/cbrt.c"
#include "../../src/elementary/hypot.c"
#undef gmath_cbrt
#undef gmath_hypot
#undef gmath_hypotf
#define gmath_cbrt GHOTIIO_MATH(gmath_cbrt)
#define gmath_hypot GHOTIIO_MATH(gmath_hypot)
#define gmath_hypotf GHOTIIO_MATH(gmath_hypotf)

#include <cfenv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace {

std::string CorpusDir() {
  const char * env = std::getenv("GMATH_TRIG_CORPUS_DIR");
  return env && *env ? env : "tests/corpus";
}

uint64_t Next(uint64_t * s) {
  *s ^= *s << 13;
  *s ^= *s >> 7;
  *s ^= *s << 17;
  return *s;
}

double Uniform(uint64_t * s, double a, double b) {
  return a + (b - a) * (static_cast<double>(Next(s) >> 11) * 0x1p-53);
}

rmp Mp(double x) {
  return rm_raw(gmath_bits(x), 52, 1023);
}

constexpr uint64_t kAbs = 0x7fffffffffffffffull;
constexpr uint64_t kInf = 0x7ff0000000000000ull;
constexpr uint64_t kMin = 0x0010000000000000ull;

struct Flags {
  Flags() { std::feclearexcept(GMATH_TEST_EXCEPTIONS); }
  bool Raised(int f) const { return std::fetestexcept(f) != 0; }
};

bool Finite(uint64_t a) {
  return (a & kAbs) != 0 && (a & kAbs) < kInf;
}

/* ----- cube root ----- */

struct Entry {
  uint64_t a, r;
};

std::vector<Entry> LoadCbrt() {
  std::ifstream in(CorpusDir() + "/cbrt.corpus");
  std::vector<Entry> out;
  std::string line;
  while (std::getline(in, line)) {
    unsigned long long a, r;
    if (!line.empty() && line[0] != '#' && std::sscanf(line.c_str(), "%llx %llx", &a, &r) == 2) {
      out.push_back({a, r});
    }
  }
  return out;
}

/* |x| = a 2^(3q) with 1 <= a < 8, by frexp: independent of cbrt.c's reduction. */
double CbrtReduce(double x, int * q, uint64_t * fraction, int * r) {
  int e;
  double m = 2.0 * std::frexp(std::fabs(x), &e);
  --e;
  *q = e >= 0 ? e / 3 : -((2 - e) / 3);
  *r = e - 3 * *q;
  *fraction = gmath_bits(m) & 0x000fffffffffffffull;
  return std::ldexp(m, *r);
}

gmath_pair CbrtFast(double x) {
  int q, r;
  uint64_t fraction;
  double a = CbrtReduce(x, &q, &fraction, &r);
  return cbrt_fast(a, fraction, r);
}

/* The exact path alone: the double z, 1 <= z <= 2, whose rounding interval holds the root
 * of a, found from any start by the exact midpoint comparison only.  (The root is below 2,
 * but next to 8 it rounds to 2.) */
double CbrtExact(double x) {
  int q, r;
  uint64_t fraction;
  double a = CbrtReduce(x, &q, &fraction, &r);
  double z = std::cbrt(a); /* only a start: the comparisons decide */
  z = z < 1.0 ? 1.0 : z > 2.0 ? 2.0 : z;
  /* The start is within a few ulps; a walk much longer means the comparison is wrong. */
  int steps = 0;
  while (z < 2.0 && cbrt_above_midpoint(a, z) && ++steps < 64) {
    z = std::nextafter(z, 2.0);
  }
  while (z > 1.0 && !cbrt_above_midpoint(a, std::nextafter(z, 0.0)) && ++steps < 64) {
    z = std::nextafter(z, 0.0);
  }
  if (steps >= 64) {
    return std::numeric_limits<double>::quiet_NaN();
  }
  return std::copysign(std::ldexp(z, q), x);
}

/* The fast path's result where its test decides; *decided says whether it does. */
double CbrtFastResult(double x, bool * decided) {
  int q, r;
  uint64_t fraction;
  (void)CbrtReduce(x, &q, &fraction, &r);
  gmath_pair v = CbrtFast(x);
  double root;
  *decided = gmath_cr_test(v.hi, v.lo, GMATH_CBRT_ERROR * v.hi, &root) != 0;
  return std::copysign(std::ldexp(root, q), x);
}

/* |z - (hi + lo)| / (GMATH_CBRT_ERROR hi) for the root z of a: a - s^3 = 3 s^2 d + ...
 * for d = z - s, so d is (a - s^3) / (3 s^2) to a relative 2^-50, all exact in 256 bits. */
double CbrtRatio(double x) {
  int q, r;
  uint64_t fraction;
  double a = CbrtReduce(x, &q, &fraction, &r);
  gmath_pair v = cbrt_fast(a, fraction, r);
  rmp s = rm_add(Mp(v.hi), Mp(v.lo));
  double residual = gmath_double(rm_pack(rm_sub(Mp(a), rm_mul(rm_mul(s, s), s)), 52, 1023));
  return std::fabs(residual / (3.0 * v.hi * v.hi)) / (GMATH_CBRT_ERROR * v.hi);
}

/* An argument of a kind: 0 in [1, 8), 1 any exponent, 2 subnormal, 3 any bits. */
double CbrtArgument(uint64_t * s, int i) {
  switch (i % 4) {
    case 0:
      return Uniform(s, 1.0, 8.0);
    case 1:
      return std::ldexp(Uniform(s, 1.0, 2.0), static_cast<int>(Next(s) % 2046) - 1022);
    case 2:
      return gmath_double(Next(s) >> 12 | 1);
    default:
      return gmath_double((Next(s) % (kInf - 1)) + 1);
  }
}

/* ----- hypotenuse ----- */

struct Pair {
  uint64_t a, b, r;
  uint32_t err;
};

std::vector<Pair> LoadHypot() {
  std::ifstream in(CorpusDir() + "/hypot.corpus");
  std::vector<Pair> out;
  std::string line;
  while (std::getline(in, line)) {
    unsigned long long a, b, r;
    unsigned e;
    if (!line.empty() && line[0] != '#' && std::sscanf(line.c_str(), "%llx %llx %llx %x", &a, &b, &r, &e) == 4) {
      out.push_back({a, b, r, e});
    }
  }
  return out;
}

/* The arms of gmath_hypot that come before the paths. */
bool HypotOrdinary(uint64_t xb, uint64_t yb) {
  uint64_t a = xb & kAbs, b = yb & kAbs;
  if (a < b) {
    std::swap(a, b);
  }
  return a < kInf && b != 0 && a - b < (28ull << 52);
}

/* The exact path alone. */
double HypotExact(double x, double y) {
  return hypot_exact(std::fabs(x), std::fabs(y));
}

struct HypotFastValue {
  gmath_pair v;
  double bound;   /* the error bound hypot_fast is tested with */
  double unscale; /* 0: the units of 2^-1074 of hypot_units */
  double sa, sb;  /* the legs given to hypot_fast */
};

HypotFastValue HypotFastOf(double x, double y) {
  double a = std::fmax(std::fabs(x), std::fabs(y)), b = std::fmin(std::fabs(x), std::fabs(y));
  HypotFastValue f;
  if (gmath_bits(a) < kMin) {
    f.sa = gmath_double(0x4330000000000000ull | gmath_bits(a)) - 0x1p52;
    f.sb = gmath_double(0x4330000000000000ull | gmath_bits(b)) - 0x1p52;
    f.unscale = 0;
    f.v = hypot_fast(f.sa, f.sb);
    f.bound = GMATH_HYPOT_UNIT_ERROR;
    return f;
  }
  double scale = a > 0x1p300 ? 0x1p-600 : a < 0x1p-300 ? 0x1p600 : 1.0;
  f.sa = a * scale;
  f.sb = b * scale;
  f.unscale = 1 / scale;
  f.v = hypot_fast(f.sa, f.sb);
  f.bound = GMATH_HYPOT_ERROR * f.v.hi;
  return f;
}

/* The fast path's result where it decides (and where R came out 0, which needs no test). */
double HypotFastResult(double x, double y, bool * decided) {
  double a = std::fmax(std::fabs(x), std::fabs(y)), b = std::fmin(std::fabs(x), std::fabs(y));
  if (gmath_bits(a) < kMin) {
    uint64_t bits = 0;
    *decided = hypot_units(gmath_bits(a), gmath_bits(b), &bits) != 0;
    return gmath_double(bits);
  }
  HypotFastValue f = HypotFastOf(x, y);
  double result = f.v.hi;
  *decided = f.v.lo == 0 || gmath_cr_test(f.v.hi, f.v.lo, f.bound, &result);
  return result * f.unscale;
}

/* |sqrt(S) - (hi + lo)| / bound, S = sa^2 + sb^2 exactly: S - s^2 = 2 s d + d^2. */
double HypotRatio(double x, double y) {
  HypotFastValue f = HypotFastOf(x, y);
  rmp s = rm_add(Mp(f.v.hi), Mp(f.v.lo));
  rmp sum = rm_add(rm_mul(Mp(f.sa), Mp(f.sa)), rm_mul(Mp(f.sb), Mp(f.sb)));
  double residual = gmath_double(rm_pack(rm_sub(sum, rm_mul(s, s)), 52, 1023));
  return std::fabs(residual / (2.0 * f.v.hi)) / f.bound;
}

/* Whether x^2 + y^2 is r^2 exactly, for finite x, y, r.  The sum is exact in 256 bits
 * unless the legs are 2^64 apart or more, and then it is not a square: a^2 < S < (a + u)^2
 * for the spacing u at the larger leg a. */
bool HypotIsExact(double x, double y, double r) {
  if (x != 0 && y != 0 && std::abs(std::ilogb(x) - std::ilogb(y)) >= 64) {
    return false;
  }
  rmp sum = rm_add(rm_mul(Mp(x), Mp(x)), rm_mul(Mp(y), Mp(y)));
  return rm_cmp(sum, rm_mul(Mp(r), Mp(r))) == 0;
}

/* A pair of a kind: similar legs, any ratio, subnormal, huge, small-integer legs, and the
 * gap where the larger leg is the result. */
void HypotArgument(uint64_t * s, int i, double * x, double * y) {
  switch (i % 6) {
    case 0:
      *x = Uniform(s, 0.5, 2.0);
      *y = Uniform(s, 0.5, 2.0);
      return;
    case 1:
      *x = std::ldexp(Uniform(s, 1.0, 2.0), static_cast<int>(Next(s) % 2046) - 1022);
      *y = *x * std::ldexp(Uniform(s, 1.0, 2.0), -static_cast<int>(Next(s) % 30));
      return;
    case 2:
      *x = gmath_double(Next(s) >> 12);
      *y = gmath_double(Next(s) >> (12 + Next(s) % 40));
      return;
    case 3:
      *x = std::ldexp(Uniform(s, 1.0, 2.0), 1000 + static_cast<int>(Next(s) % 24));
      *y = std::ldexp(Uniform(s, 1.0, 2.0), 990 + static_cast<int>(Next(s) % 34));
      return;
    case 4:
      *x = static_cast<double>(Next(s) % 100000);
      *y = static_cast<double>(Next(s) % 100000);
      return;
    default:
      *x = Uniform(s, 1.0, 2.0);
      *y = std::ldexp(Uniform(s, 1.0, 2.0), -26 - static_cast<int>(Next(s) % 4));
      return;
  }
}

}  // namespace

/* ----- cbrt ----- */

TEST(CorrectRoundingRoots, CbrtCorpusBitForBitThroughEachPath) {
  std::vector<Entry> corpus = LoadCbrt();
  ASSERT_GE(corpus.size(), 20000u);
  size_t wrong = 0, wrong_copy = 0, wrong_exact = 0, wrong_fast = 0, fast = 0, exact = 0;
  for (const Entry & c : corpus) {
    double x = gmath_double(c.a);
    if (gmath_bits(gmath_cbrt(x)) != c.r && ++wrong <= 5) {
      ADD_FAILURE() << std::hex << "cbrt of " << c.a << ", want " << c.r;
    }
    if (gmath_bits(test_copy_of_gmath_cbrt(x)) != c.r && ++wrong_copy <= 5) {
      ADD_FAILURE() << std::hex << "the copy, cbrt of " << c.a;
    }
    if (!Finite(c.a)) {
      continue;
    }
    ++exact;
    if (gmath_bits(CbrtExact(x)) != c.r && ++wrong_exact <= 5) {
      ADD_FAILURE() << std::hex << "the exact path, cbrt of " << c.a << ", want " << c.r;
    }
    bool decided;
    double r = CbrtFastResult(x, &decided);
    if (decided) {
      ++fast;
      if (gmath_bits(r) != c.r && ++wrong_fast <= 5) {
        ADD_FAILURE() << std::hex << "the fast path, cbrt of " << c.a << ", want " << c.r;
      }
    }
  }
  EXPECT_EQ(wrong, 0u);
  EXPECT_EQ(wrong_copy, 0u);
  EXPECT_EQ(wrong_exact, 0u);
  EXPECT_EQ(wrong_fast, 0u);
  EXPECT_GE(fast, exact * 9 / 10);
}

TEST(CorrectRoundingRoots, CbrtFastPathWithinHalfItsBound) {
  uint64_t s = 0x9e3779b97f4a7c15ull;
  double worst = 0.0;
  int undecided = 0;
  const int n = 200000;
  for (int i = 0; i < n; ++i) {
    double x = CbrtArgument(&s, i);
    worst = std::fmax(worst, CbrtRatio(x));
    bool decided;
    (void)CbrtFastResult(x, &decided);
    undecided += !decided;
  }
  for (const Entry & c : LoadCbrt()) {
    if (Finite(c.a)) {
      worst = std::fmax(worst, CbrtRatio(gmath_double(c.a)));
    }
  }
  std::printf("  cbrt fast path: worst error %.3f of its bound, %d of %d random arguments undecided\n", worst,
      undecided, n);
  EXPECT_LE(worst, 0.5);
  EXPECT_LE(undecided, n / 1000);
}

/* The corpus's roots closest to a midpoint are refused by the fast test, and the exact
 * path decides them: the comparison with the midpoint's cube is never equal. */
TEST(CorrectRoundingRoots, CbrtHardCasesReachTheExactPath) {
  size_t refused = 0;
  for (const Entry & c : LoadCbrt()) {
    if (!Finite(c.a)) {
      continue;
    }
    double x = gmath_double(c.a);
    bool decided;
    (void)CbrtFastResult(x, &decided);
    if (!decided) {
      ++refused;
      EXPECT_EQ(gmath_bits(CbrtExact(x)), c.r) << std::hex << c.a;
    }
  }
  std::printf("  cbrt corpus: %zu arguments refused by the fast test\n", refused);
  EXPECT_GE(refused, 20u);
}

TEST(CorrectRoundingRoots, CbrtMidpointCubesAreNeverDoubles) {
  uint64_t s = 0x2545f4914f6cdd1dull;
  for (int i = 0; i < 100000; ++i) {
    uint64_t t = (Next(&s) >> 10) | (1ull << 53) | 1u; /* odd, 54 bits */
    rmp m = rm_scale(rm_uint(t), -53);
    rmp cube = rm_mul(rm_mul(m, m), m);
    double a = gmath_double(rm_pack(cube, 52, 1023));
    EXPECT_NE(rm_cmp(Mp(a), cube), 0) << t;
    EXPECT_EQ(cbrt_above_midpoint(a, gmath_double(gmath_bits(1.0) | ((t >> 1) & 0x000fffffffffffffull))) != 0,
        rm_cmp(Mp(a), cube) > 0)
        << t;
  }
}

TEST(CorrectRoundingRoots, CbrtOfEveryExactCube) {
  size_t wrong = 0;
  int raised = 0;
  for (uint64_t c = 1; c * c * c < (1ull << 53); c += 2) {
    double cube = static_cast<double>(c * c * c);
    for (int q : {-358, -350, -300, -1, 0, 1, 3, 100, 330, 341}) {
      double x = std::ldexp(cube, 3 * q);
      if (x == 0 || std::isinf(x) || std::ldexp(x, -3 * q) != cube) {
        continue;
      }
      double want = std::ldexp(static_cast<double>(c), q);
      std::feclearexcept(GMATH_TEST_EXCEPTIONS);
      double up = gmath_cbrt(x), down = gmath_cbrt(-x);
      raised |= std::fetestexcept(GMATH_TEST_EXCEPTIONS);
      wrong += gmath_bits(up) != gmath_bits(want);
      wrong += gmath_bits(down) != gmath_bits(-want);
    }
  }
  EXPECT_EQ(wrong, 0u);
  EXPECT_EQ(raised, 0);
  {
    Flags g;
    (void)gmath_cbrt(std::nextafter(27.0, 0.0));
    EXPECT_TRUE(g.Raised(FE_INEXACT));
  }
  {
    Flags g;
    (void)gmath_cbrt(gmath_double(28)); /* the subnormal after 27 2^-1074 */
    EXPECT_TRUE(g.Raised(FE_INEXACT));
    EXPECT_FALSE(g.Raised(FE_UNDERFLOW));
  }
}

/* ----- hypot ----- */

TEST(CorrectRoundingRoots, HypotCorpusBitForBitThroughEachPath) {
  std::vector<Pair> corpus = LoadHypot();
  ASSERT_GE(corpus.size(), 18000u);
  size_t wrong = 0, wrong_copy = 0, wrong_exact = 0, wrong_fast = 0, fast = 0, ordinary = 0;
  for (const Pair & c : corpus) {
    double x = gmath_double(c.a), y = gmath_double(c.b);
    if (gmath_bits(gmath_hypot(x, y)) != c.r && ++wrong <= 5) {
      ADD_FAILURE() << std::hex << "hypot of " << c.a << " " << c.b << ", want " << c.r;
    }
    if (gmath_bits(test_copy_of_gmath_hypot(x, y)) != c.r && ++wrong_copy <= 5) {
      ADD_FAILURE() << std::hex << "the copy, hypot of " << c.a << " " << c.b;
    }
    if (!HypotOrdinary(c.a, c.b)) {
      continue;
    }
    ++ordinary;
    if (gmath_bits(HypotExact(x, y)) != c.r && ++wrong_exact <= 5) {
      ADD_FAILURE() << std::hex << "the exact path, hypot of " << c.a << " " << c.b << ", want " << c.r;
    }
    bool decided;
    double r = HypotFastResult(x, y, &decided);
    if (decided) {
      ++fast;
      if (gmath_bits(r) != c.r && ++wrong_fast <= 5) {
        ADD_FAILURE() << std::hex << "the fast path, hypot of " << c.a << " " << c.b << ", want " << c.r;
      }
    }
  }
  EXPECT_EQ(wrong, 0u);
  EXPECT_EQ(wrong_copy, 0u);
  EXPECT_EQ(wrong_exact, 0u);
  EXPECT_EQ(wrong_fast, 0u);
  EXPECT_GE(ordinary, corpus.size() / 2);
  EXPECT_GE(fast, ordinary * 8 / 10);
}

TEST(CorrectRoundingRoots, HypotFastPathWithinHalfItsBound) {
  uint64_t s = 0x9e3779b97f4a7c15ull;
  double worst = 0.0;
  int undecided = 0, counted = 0;
  const int n = 240000;
  for (int i = 0; i < n; ++i) {
    double x, y;
    HypotArgument(&s, i, &x, &y);
    if (!HypotOrdinary(gmath_bits(x), gmath_bits(y))) {
      continue;
    }
    worst = std::fmax(worst, HypotRatio(x, y));
    bool decided;
    (void)HypotFastResult(x, y, &decided);
    /* Small-integer legs are often exact or a midpoint: not counted in the rate. */
    if (i % 6 != 4) {
      ++counted;
      undecided += !decided;
    }
  }
  for (const Pair & c : LoadHypot()) {
    if (HypotOrdinary(c.a, c.b)) {
      worst = std::fmax(worst, HypotRatio(gmath_double(c.a), gmath_double(c.b)));
    }
  }
  std::printf("  hypot fast path: worst error %.3f of its bound, %d of %d random pairs undecided\n", worst,
      undecided, counted);
  EXPECT_LE(worst, 0.5);
  EXPECT_LE(undecided, counted / 1000);
}

/* Whether x^2 + y^2 is the square of the midpoint of r and a neighbor, exactly. */
bool HypotIsTie(double x, double y, double r) {
  uint64_t bits = gmath_bits(r);
  rmp sum = rm_add(rm_mul(Mp(x), Mp(x)), rm_mul(Mp(y), Mp(y)));
  rmp up = bits + 1 < kInf ? Mp(gmath_double(bits + 1)) : rm_scale(rm_uint(1), 1024);
  for (rmp n : {up, Mp(gmath_double(bits - 1))}) {
    rmp m = rm_scale(rm_add(Mp(r), n), -1);
    if (rm_cmp(sum, rm_mul(m, m)) == 0) {
      return true;
    }
  }
  return false;
}

/* Every exact midpoint of the corpus is refused by the fast test and rounds to the even
 * neighbor, of both parities of the neighbor below. */
TEST(CorrectRoundingRoots, HypotTiesAreDecidedExactly) {
  size_t ties = 0, up = 0, refused = 0;
  for (const Pair & c : LoadHypot()) {
    if (!HypotOrdinary(c.a, c.b)) {
      continue;
    }
    double x = gmath_double(c.a), y = gmath_double(c.b);
    bool decided;
    (void)HypotFastResult(x, y, &decided);
    refused += !decided;
    if ((c.r & kAbs) >= kInf || !HypotIsTie(x, y, gmath_double(c.r))) {
      continue;
    }
    EXPECT_EQ(c.err & 0x7fffffffu, 0x3f000000u) << std::hex << c.a << " " << c.b;
    ++ties;
    up += (c.err & 0x80000000u) != 0; /* rounded up: the neighbor below was odd */
    EXPECT_FALSE(decided) << std::hex << c.a << " " << c.b;
    EXPECT_EQ(c.r & 1u, 0u) << std::hex << c.a << " " << c.b;
    EXPECT_EQ(gmath_bits(gmath_hypot(x, y)), c.r);
  }
  std::printf("  hypot corpus: %zu exact midpoints (%zu rounded up), %zu pairs refused by the fast test\n", ties, up,
      refused);
  EXPECT_GE(ties, 300u);
  EXPECT_GE(up, 100u);
  EXPECT_LE(up, ties - 100);
  EXPECT_GE(refused, ties + 100);
}

/* The exceptions are those of the result. */
TEST(CorrectRoundingRoots, HypotExceptionsFollowTheResult) {
  size_t exact = 0, exact_raising = 0;
  for (const Pair & c : LoadHypot()) {
    double x = gmath_double(c.a), y = gmath_double(c.b);
    if (!Finite(c.a) || !Finite(c.b)) {
      continue;
    }
    Flags f;
    double r = gmath_hypot(x, y);
    bool inexact = f.Raised(FE_INEXACT), underflow = f.Raised(FE_UNDERFLOW), overflow = f.Raised(FE_OVERFLOW);
    EXPECT_FALSE(f.Raised(FE_INVALID | FE_DIVBYZERO)) << std::hex << c.a << " " << c.b;
    if (std::isinf(r)) {
      EXPECT_TRUE(overflow && inexact) << std::hex << c.a << " " << c.b;
      continue;
    }
    EXPECT_FALSE(overflow) << std::hex << c.a << " " << c.b;
    bool is_exact = HypotIsExact(x, y, r);
    bool subnormal = gmath_bits(r) < kMin;
    if (!is_exact) {
      EXPECT_TRUE(inexact) << std::hex << c.a << " " << c.b;
      EXPECT_EQ(underflow, subnormal) << std::hex << c.a << " " << c.b;
      continue;
    }
    ++exact;
    EXPECT_FALSE(underflow) << std::hex << c.a << " " << c.b;
    /* 26 bits: the low 27 stored bits are clear */
    if (subnormal || (gmath_bits(r) & 0x7ffffffu) == 0) {
      EXPECT_FALSE(inexact) << std::hex << c.a << " " << c.b;
    }
    exact_raising += inexact;
  }
  std::printf("  hypot corpus: %zu exact results, %zu of them raising inexact\n", exact, exact_raising);
  EXPECT_GE(exact, 1000u);
}

/* Two subnormal legs whose sum of squares may be a square take the exact path; one
 * that is not must still raise inexact, and underflow only when the result is
 * subnormal.  The corpus has few such pairs with a normal result, so they are made here. */
TEST(CorrectRoundingRoots, HypotSubnormalLegsTakingTheExactPath) {
  size_t normal = 0, subnormal = 0;
  for (uint64_t a = 0x000fffffffffffffull; (normal < 200 || subnormal < 200) && a > 0x000ffffffff00000ull; --a) {
    for (uint64_t b : {a, a - 1, a - 7, a / 2, a / 3 + 5, uint64_t{0x123457}}) {
      if (!hypot_maybe_square(a, b)) {
        continue;
      }
      double x = gmath_double(a), y = gmath_double(b);
      Flags f;
      double r = gmath_hypot(x, y);
      bool inexact = f.Raised(FE_INEXACT), underflow = f.Raised(FE_UNDERFLOW);
      EXPECT_EQ(r, HypotExact(x, y)) << std::hex << a << " " << b;
      if (HypotIsExact(x, y, r)) {
        EXPECT_FALSE(inexact || underflow) << std::hex << a << " " << b;
        continue;
      }
      bool tiny = gmath_bits(r) < kMin;
      EXPECT_TRUE(inexact) << std::hex << a << " " << b;
      EXPECT_EQ(underflow, tiny) << std::hex << a << " " << b;
      ++(tiny ? subnormal : normal);
    }
  }
  std::printf("  hypot: %zu normal and %zu subnormal inexact results of subnormal legs on the exact path\n",
      normal, subnormal);
  EXPECT_GE(normal, 200u);
  EXPECT_GE(subnormal, 200u);
}

TEST(CorrectRoundingRoots, HypotIsTheHypotOfTwoTerms) {
  uint64_t s = 0x853c49e6748fea9bull;
  size_t wrong = 0;
  for (int i = 0; i < 120000; ++i) {
    double x, y;
    HypotArgument(&s, i, &x, &y);
    if (Next(&s) & 1) {
      x = -x;
    }
    GMATH_Hypot sum;
    double want = 0;
    ASSERT_EQ(gmath_hypot_init(&sum), GMATH_OK);
    ASSERT_EQ(gmath_hypot_add(&sum, x), GMATH_OK);
    ASSERT_EQ(gmath_hypot_add(&sum, y), GMATH_OK);
    (void)gmath_hypot_result(&sum, &want);
    if (gmath_bits(gmath_hypot(x, y)) != gmath_bits(want) && ++wrong <= 5) {
      ADD_FAILURE() << std::hexfloat << x << " " << y;
    }
  }
  EXPECT_EQ(wrong, 0u);
}

int main(int argc, char ** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
