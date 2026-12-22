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
 * gmath_sinh, gmath_cosh, gmath_tanh, gmath_asinh, gmath_acosh and gmath_atanh are
 * correctly rounded (to nearest, ties to even).  For each of them, as
 * test_correct_rounding.cpp does for exp and log:
 *
 *   - every entry of its corpus (MPFR's values) is matched bit for bit, by the function
 *     and by the slow path alone;
 *   - the fast path's error stays below half its bound, measured against the slow
 *     path, and few arguments spread over the range are left undecided;
 *   - the slow path is as accurate as the rounding argument needs, by identities over
 *     exact arguments: sinh and cosh of twice an argument and of exact sums, tanh of
 *     exact sums and as sinh over cosh, asinh of sinh, cosh of acosh less 1 and acosh
 *     as asinh, tanh of atanh, and sums of atanh as half the logarithm of an exact
 *     quotient;
 *   - arguments next to a midpoint (the published hard cases) are ones the fast test
 *     refuses, and below 2^-27 the answer of gmath_cr_tiny is the rounding of the
 *     series.
 *
 * src/elementary/exp_log.c is included here, under other names for its public
 * functions, to reach the paths.
 *
 * Copyright 2026 by Corey Pennycuff
 */

#include "test_helpers.h"

#include <ghoti.io/math/elementary.h>

#undef gmath_exp
#undef gmath_expm1
#undef gmath_log
#undef gmath_log1p
#undef gmath_log2
#undef gmath_log10
#undef gmath_pow
#undef gmath_sinh
#undef gmath_cosh
#undef gmath_tanh
#undef gmath_asinh
#undef gmath_acosh
#undef gmath_atanh
#define gmath_exp test_copy_of_gmath_exp
#define gmath_expm1 test_copy_of_gmath_expm1
#define gmath_log test_copy_of_gmath_log
#define gmath_log1p test_copy_of_gmath_log1p
#define gmath_log2 test_copy_of_gmath_log2
#define gmath_log10 test_copy_of_gmath_log10
#define gmath_pow test_copy_of_gmath_pow
#define gmath_sinh test_copy_of_gmath_sinh
#define gmath_cosh test_copy_of_gmath_cosh
#define gmath_tanh test_copy_of_gmath_tanh
#define gmath_asinh test_copy_of_gmath_asinh
#define gmath_acosh test_copy_of_gmath_acosh
#define gmath_atanh test_copy_of_gmath_atanh
#define GMATH_NO_FUSED_CHOICE 1 /* the functions included here, not the other copy of them */
#include "../../src/elementary/exp_log.c"
#undef gmath_exp
#undef gmath_expm1
#undef gmath_log
#undef gmath_log1p
#undef gmath_log2
#undef gmath_log10
#undef gmath_pow
#undef gmath_sinh
#undef gmath_cosh
#undef gmath_tanh
#undef gmath_asinh
#undef gmath_acosh
#undef gmath_atanh
#define gmath_exp GHOTIIO_MATH(gmath_exp)
#define gmath_expm1 GHOTIIO_MATH(gmath_expm1)
#define gmath_log GHOTIIO_MATH(gmath_log)
#define gmath_log1p GHOTIIO_MATH(gmath_log1p)
#define gmath_log2 GHOTIIO_MATH(gmath_log2)
#define gmath_log10 GHOTIIO_MATH(gmath_log10)
#define gmath_pow GHOTIIO_MATH(gmath_pow)
#define gmath_sinh GHOTIIO_MATH(gmath_sinh)
#define gmath_cosh GHOTIIO_MATH(gmath_cosh)
#define gmath_tanh GHOTIIO_MATH(gmath_tanh)
#define gmath_asinh GHOTIIO_MATH(gmath_asinh)
#define gmath_acosh GHOTIIO_MATH(gmath_acosh)
#define gmath_atanh GHOTIIO_MATH(gmath_atanh)

#include "correct_rounding.h"

namespace {

/* ----- the functions ----- */

bool SinhOrdinary(double x) {
  return std::fabs(x) >= GMATH_CR_HYP_TINY && std::fabs(x) < GMATH_CR_HYP_OVER;
}

bool TanhOrdinary(double x) {
  return std::fabs(x) >= GMATH_CR_HYP_TINY && std::fabs(x) < GMATH_CR_TANH_ONE;
}

bool AsinhOrdinary(double x) {
  return std::fabs(x) >= GMATH_CR_HYP_TINY && std::isfinite(x);
}

bool AcoshOrdinary(double x) {
  return x > 1.0 && std::isfinite(x);
}

bool AtanhOrdinary(double x) {
  return std::fabs(x) >= GMATH_CR_HYP_TINY && std::fabs(x) < 1.0;
}

/* A fast result of a magnitude, with a sign. */
Fast Signed(gmath_pair v, double err, bool negative, int k = 0) {
  Fast f = {};
  f.v.hi = negative ? -v.hi : v.hi;
  f.v.lo = negative ? -v.lo : v.lo;
  f.err = err;
  f.k = k;
  return f;
}

Fast SinhCoshFast(double x, int cosh) {
  double ax = std::fabs(x), err;
  int k = 0;
  gmath_pair v = ax < GMATH_CR_HYP_SERIES ? (cosh ? gmath_cr_cosh_series(ax, &err) : gmath_cr_sinh_series(ax, &err))
                                          : gmath_cr_sinh_cosh_fast(ax, cosh, &err, &k);
  return Signed(v, err, !cosh && x < 0, k);
}

Fast SinhFast(double x) {
  return SinhCoshFast(x, 0);
}

Fast CoshFast(double x) {
  return SinhCoshFast(x, 1);
}

Fast TanhFast(double x) {
  double err;
  gmath_pair v = gmath_cr_tanh_fast(std::fabs(x), &err);
  return Signed(v, err, x < 0);
}

Fast AsinhFast(double x) {
  double err;
  gmath_pair v = gmath_cr_asinh_fast(std::fabs(x), &err);
  return Signed(v, err, x < 0);
}

Fast AcoshFast(double x) {
  double err;
  gmath_pair v = gmath_cr_acosh_fast(x, &err);
  return Signed(v, err, false);
}

Fast AtanhFast(double x) {
  double err;
  gmath_pair v = gmath_cr_atanh_fast(std::fabs(x), &err);
  return Signed(v, err, x < 0);
}

/* The slow paths on 256-bit arguments of any sign (cosh and acosh: of their own
 * domain). */
rmp Odd(rmp (*f)(rmp), rmp x) {
  bool negative = x.s != 0;
  rmp v = f(MpAbs(x));
  return negative ? rm_neg(v) : v;
}

rmp SinhMp(rmp x) {
  return Odd([](rmp a) { return gmath_cr_sinh_cosh_mp(a, 0); }, x);
}

rmp CoshMp(rmp x) {
  return gmath_cr_sinh_cosh_mp(MpAbs(x), 1);
}

rmp TanhMp(rmp x) {
  return Odd(gmath_cr_tanh_mp, x);
}

rmp AsinhMp(rmp x) {
  return Odd(gmath_cr_asinh_mp, x);
}

rmp AtanhMp(rmp x) {
  return Odd(gmath_cr_atanh_mp, x);
}

rmp SinhExact(double x) {
  return SinhMp(Mp(x));
}

rmp CoshExact(double x) {
  return CoshMp(Mp(x));
}

rmp TanhExact(double x) {
  return TanhMp(Mp(x));
}

rmp AsinhExact(double x) {
  return AsinhMp(Mp(x));
}

rmp AcoshExact(double x) {
  return gmath_cr_acosh_mp(Mp(x));
}

rmp AtanhExact(double x) {
  return AtanhMp(Mp(x));
}

double Sign(uint64_t * s) {
  return Next(s) % 2 ? 1.0 : -1.0;
}

/* A random double of an exponent in [lo, hi). */
double Magnitude(uint64_t * s, int lo, int hi) {
  double f = gmath_double(gmath_bits(1.0) | (Next(s) >> 12));
  return std::ldexp(f, lo + static_cast<int>(Next(s) % static_cast<uint64_t>(hi - lo)));
}

/* Kinds 0 and 1 spread over the range; 2 and 3 at the edges of the paths. */
double SinhArgument(uint64_t * s, int i) {
  switch (i % 4) {
  case 0: return Sign(s) * Magnitude(s, -27, 10);
  case 1: return Uniform(s, -710.0, 710.0);
  case 2: return Sign(s) * GMATH_CR_HYP_SERIES * (1.0 + Uniform(s, -0x1p-6, 0x1p-6));
  default: return Sign(s) * (Next(s) % 2 ? Magnitude(s, -27, -20) : Uniform(s, 30.0, 45.0));
  }
}

double TanhArgument(uint64_t * s, int i) {
  switch (i % 4) {
  case 0: return Sign(s) * Magnitude(s, -27, 5);
  case 1: return Uniform(s, -GMATH_CR_TANH_ONE, GMATH_CR_TANH_ONE);
  case 2: return Sign(s) * GMATH_CR_HYP_SERIES * (1.0 + Uniform(s, -0x1p-6, 0x1p-6));
  default: return Sign(s) * Uniform(s, 17.0, GMATH_CR_TANH_ONE);
  }
}

double AsinhArgument(uint64_t * s, int i) {
  switch (i % 4) {
  case 0: return Sign(s) * Magnitude(s, -27, 1024);
  case 1: return Sign(s) * Magnitude(s, -27, 30);
  case 2: {
    const double edges[] = {GMATH_CR_ARC_NEAR, 0.125, GMATH_CR_ARC_LARGE, 0x1p500};
    return Sign(s) * edges[Next(s) % 4] * (1.0 + Uniform(s, -0x1p-8, 0x1p-8));
  }
  default: return Sign(s) * Magnitude(s, -10, 4);
  }
}

double AcoshArgument(uint64_t * s, int i) {
  switch (i % 4) {
  case 0: return 1.0 + Magnitude(s, -52, 1023);
  case 1: return 1.0 + Magnitude(s, -52, 30);
  case 2: {
    const double edges[] = {1.05, GMATH_CR_ARC_LARGE, 0x1p500, 1.0 + GMATH_CR_ARC_NEAR * GMATH_CR_ARC_NEAR / 2};
    return edges[Next(s) % 4] * (1.0 + Uniform(s, -0x1p-12, 0x1p-12));
  }
  default: return 1.0 + Magnitude(s, -52, -10);
  }
}

double AtanhArgument(uint64_t * s, int i) {
  switch (i % 4) {
  case 0: return Sign(s) * Magnitude(s, -27, 0);
  case 1: return Uniform(s, -1.0, 1.0);
  case 2: return Sign(s) * (1.0 - Magnitude(s, -53, -1));
  default: return Sign(s) * 0x1.fp-9 * (1.0 + Uniform(s, -0x1p-4, 0x1p-4));
  }
}

double Sinh(double x) {
  return gmath_sinh(x);
}

double Cosh(double x) {
  return gmath_cosh(x);
}

double Tanh(double x) {
  return gmath_tanh(x);
}

double Asinh(double x) {
  return gmath_asinh(x);
}

double Acosh(double x) {
  return gmath_acosh(x);
}

double Atanh(double x) {
  return gmath_atanh(x);
}

const Function kSinh = {"sinh", Sinh, SinhOrdinary, SinhFast, SinhExact, SinhArgument};
const Function kCosh = {"cosh", Cosh, SinhOrdinary, CoshFast, CoshExact, SinhArgument};
const Function kTanh = {"tanh", Tanh, TanhOrdinary, TanhFast, TanhExact, TanhArgument};
const Function kAsinh = {"asinh", Asinh, AsinhOrdinary, AsinhFast, AsinhExact, AsinhArgument};
const Function kAcosh = {"acosh", Acosh, AcoshOrdinary, AcoshFast, AcoshExact, AcoshArgument};
const Function kAtanh = {"atanh", Atanh, AtanhOrdinary, AtanhFast, AtanhExact, AtanhArgument};

/* ----- identities ----- */

/* |a - b| <= 2^-bits scale. */
bool Within(rmp a, rmp b, rmp scale, int bits) {
  return rm_cmp(MpAbs(rm_sub(a, b)), rm_scale(MpAbs(scale), -bits)) <= 0;
}

/* The bound of the identities: each evaluation is within 2^-240, and an identity
 * combines a few, so 2^-236 of the size of its terms. */
const int kIdentity = GMATH_CR_MP_ERROR - 4;

/* Two random multiples of 2^shift for a random shift in [lo, hi], below
 * 2^(48 + shift): their sum is exact. */
void RandomMultiples(uint64_t * s, int lo, int hi, double * a, double * b) {
  int shift = lo + static_cast<int>(Next(s) % static_cast<uint64_t>(hi - lo + 1));
  *a = Multiple(s, shift);
  *b = Multiple(s, shift);
}

}  // namespace

TEST(CorrectRoundingHyperbolic, SinhCorpusBitForBit) {
  ExpectCorpusBitForBit(kSinh);
}

TEST(CorrectRoundingHyperbolic, CoshCorpusBitForBit) {
  ExpectCorpusBitForBit(kCosh);
}

TEST(CorrectRoundingHyperbolic, TanhCorpusBitForBit) {
  ExpectCorpusBitForBit(kTanh);
}

TEST(CorrectRoundingHyperbolic, AsinhCorpusBitForBit) {
  ExpectCorpusBitForBit(kAsinh);
}

TEST(CorrectRoundingHyperbolic, AcoshCorpusBitForBit) {
  ExpectCorpusBitForBit(kAcosh);
}

TEST(CorrectRoundingHyperbolic, AtanhCorpusBitForBit) {
  ExpectCorpusBitForBit(kAtanh);
}

TEST(CorrectRoundingHyperbolic, SinhFastPathStaysWithinItsBound) {
  ExpectFastPathWithinBound(kSinh);
}

TEST(CorrectRoundingHyperbolic, CoshFastPathStaysWithinItsBound) {
  ExpectFastPathWithinBound(kCosh);
}

TEST(CorrectRoundingHyperbolic, TanhFastPathStaysWithinItsBound) {
  ExpectFastPathWithinBound(kTanh);
}

TEST(CorrectRoundingHyperbolic, AsinhFastPathStaysWithinItsBound) {
  ExpectFastPathWithinBound(kAsinh);
}

TEST(CorrectRoundingHyperbolic, AcoshFastPathStaysWithinItsBound) {
  ExpectFastPathWithinBound(kAcosh);
}

TEST(CorrectRoundingHyperbolic, AtanhFastPathStaysWithinItsBound) {
  ExpectFastPathWithinBound(kAtanh);
}

/* The hard cases of Lefevre and Muller (2001), tables 14 to 17, for rounding to
 * nearest, and the closest small arguments of tools/oracle/check_tiny_breakpoints.py:
 * next to a midpoint, refused by the fast test, and in the corpus. */
TEST(CorrectRoundingHyperbolic, HardCasesAreRefusedByTheFastTest) {
  ExpectRefused(kSinh, {0x3fc0dc68d5e8f959ull, 0x4007f0046225d651ull, 0x3e57137449123ef6ull});
  ExpectRefused(kCosh, {0x3fe03923f2b47c07ull, 0x400ea5f2f2e4b0c5ull, 0x3e50000000000000ull});
  ExpectRefused(kTanh, {0x3e4d12ed0af1a27full});
  ExpectRefused(kAsinh, {0x3f887239bbd78f6eull, 0x400fd2634ca3c97cull, 0x3e57137449123ef7ull});
  ExpectRefused(kAcosh, {0x40c297de35d02e90ull, 0x3ff0002131b3764bull, 0x3ff00005bb03fa74ull});
  ExpectRefused(kAtanh, {0x3e6fd51bf2069fe0ull, 0x3e5a6a58d55e307bull});
  /* The tables' cases for the directed roundings, next to a double, are in the corpus. */
  ExpectInCorpus(kSinh, {0x3ebdfffffffffe3eull, 0x3eddffffffffe3e0ull, 0x3fa135e31fdd05d3ull, 0x3fd616cc75d49226ull,
                         0x3ff3ffc12b81cbc2ull, 0x403c089fcf166171ull, 0x404e07e71bfcf06full, 0x40654cd1fea7663aull,
                         0x407d6479eba7c971ull});
  ExpectInCorpus(kCosh, {0x3f917d8a9f206217ull, 0x3fcbf0305e2c6c37ull, 0x3fea6031cd5f93baull, 0x3ff104b648f113a1ull});
  ExpectInCorpus(kAsinh, {0x3ebe000000000fd2ull, 0x4265c452e0e37569ull, 0x6a462a88613629b6ull});
  ExpectInCorpus(kAcosh, {0x3ff9efdca62b700aull});
}

/* sinh 2a = 2 sinh a cosh a and cosh 2a = 2 cosh^2 a - 1: both sides are sums of
 * terms of one sign (2 cosh^2 a - 1 >= cosh^2 a), so relative errors are seen at their
 * size, for a on both sides of the series' edge. */
TEST(CorrectRoundingHyperbolic, SinhAndCoshOfTwiceAnArgument) {
  uint64_t s = 0x243f6a8885a308d3ull;
  size_t wrong = 0;
  for (int i = 0; i < 1500; ++i) {
    double a = i % 3 == 0 ? Magnitude(&s, -27, 9) : i % 3 == 1 ? Uniform(&s, 0.2, 0.5) : Uniform(&s, 0.5, 355.0);
    rmp sa = SinhExact(a), ca = CoshExact(a);
    rmp s2 = SinhExact(2.0 * a), c2 = CoshExact(2.0 * a);
    rmp twice = rm_scale(rm_mul(sa, ca), 1);
    rmp square = rm_sub(rm_scale(rm_mul(ca, ca), 1), rm_uint(1));
    if (!Within(s2, twice, s2, kIdentity) || !Within(c2, square, c2, kIdentity)) {
      if (++wrong <= 5) {
        ADD_FAILURE() << "sinh or cosh of twice " << std::hexfloat << a;
      }
    }
  }
  EXPECT_EQ(wrong, 0u);
}

/* sinh(a + b) and cosh(a + b) from the values at a and b, over exact sums of either sign:
 * the bound is relative to the size of the terms. */
TEST(CorrectRoundingHyperbolic, SinhAndCoshOfExactSums) {
  uint64_t s = 0x13198a2e03707344ull;
  size_t wrong = 0;
  for (int i = 0; i < 1500; ++i) {
    double a, b;
    RandomMultiples(&s, -75, -42, &a, &b);
    rmp sa = SinhExact(a), ca = CoshExact(a), sb = SinhExact(b), cb = CoshExact(b);
    rmp p = rm_mul(sa, cb), q = rm_mul(ca, sb), r = rm_mul(ca, cb), t = rm_mul(sa, sb);
    if (!Within(SinhExact(a + b), rm_add(p, q), rm_add(MpAbs(p), MpAbs(q)), kIdentity) ||
        !Within(CoshExact(a + b), rm_add(r, t), rm_add(r, MpAbs(t)), kIdentity)) {
      if (++wrong <= 5) {
        ADD_FAILURE() << "sinh or cosh of " << std::hexfloat << a << " + " << b;
      }
    }
  }
  EXPECT_EQ(wrong, 0u);
}

/* tanh(a + b) = (tanh a + tanh b)/(1 + tanh a tanh b) for a, b >= 0, and tanh x cosh x =
 * sinh x, which ties the exponential of 2x to the series and to e^x. */
TEST(CorrectRoundingHyperbolic, TanhOfExactSumsAndAsSinhOverCosh) {
  uint64_t s = 0xa4093822299f31d0ull;
  size_t wrong = 0;
  for (int i = 0; i < 1500; ++i) {
    double a, b;
    RandomMultiples(&s, -75, -45, &a, &b);
    a = std::fabs(a);
    b = std::fabs(b);
    rmp ta = TanhExact(a), tb = TanhExact(b);
    rmp sum = rm_div(rm_add(ta, tb), rm_add(rm_uint(1), rm_mul(ta, tb)));
    rmp t = TanhExact(a + b);
    double x = i % 2 ? Magnitude(&s, -27, 4) : Uniform(&s, 0.4, GMATH_CR_TANH_ONE);
    rmp sx = SinhExact(x);
    if (!Within(t, sum, t, kIdentity) || !Within(rm_mul(TanhExact(x), CoshExact(x)), sx, sx, kIdentity)) {
      if (++wrong <= 5) {
        ADD_FAILURE() << "tanh at " << std::hexfloat << a << " + " << b << " or " << x;
      }
    }
  }
  EXPECT_EQ(wrong, 0u);
}

/* asinh(sinh x) = x through the two slow paths: asinh moves by less than the relative
 * change of its argument, so each path is seen at its own accuracy, over the whole
 * range of asinh. */
TEST(CorrectRoundingHyperbolic, AsinhOfSinh) {
  uint64_t s = 0x082efa98ec4e6c89ull;
  size_t wrong = 0;
  for (int i = 0; i < 1500; ++i) {
    double x = i % 2 ? Magnitude(&s, -27, 9) : Uniform(&s, 1.0, 710.0);
    rmp xx = Mp(x);
    if (!Within(AsinhMp(SinhMp(xx)), xx, xx, kIdentity) || !AgreesToTheSlowBound(AsinhExact(-x), rm_neg(AsinhExact(x)))) {
      if (++wrong <= 5) {
        ADD_FAILURE() << "asinh of sinh " << std::hexfloat << x;
      }
    }
  }
  EXPECT_EQ(wrong, 0u);
}

/* acosh y = asinh sqrt(y^2 - 1), and cosh(acosh y) - 1 = 2 sinh^2(acosh y / 2) = y - 1,
 * which a relative error of acosh y moves by at most 2 + acosh y times as much. */
TEST(CorrectRoundingHyperbolic, AcoshAsAsinhAndCoshOfAcosh) {
  uint64_t s = 0x452821e638d01377ull;
  size_t wrong = 0;
  for (int i = 0; i < 1500; ++i) {
    double y = i % 3 == 0 ? 1.0 + Magnitude(&s, -52, -4) : i % 3 == 1 ? 1.0 + Magnitude(&s, -4, 30)
                                                                      : Magnitude(&s, 30, 1024);
    rmp yy = Mp(y);
    rmp a = gmath_cr_acosh_mp(yy);
    rmp t = rm_sub(yy, rm_uint(1));
    rmp root = gmath_cr_sqrt_mp(rm_mul(t, rm_add(t, rm_uint(2))));
    bool ok = Within(a, AsinhMp(root), a, kIdentity);
    if (y < 0x1p40) {
      rmp half = SinhMp(rm_scale(a, -1));
      rmp less = rm_scale(rm_mul(half, half), 1);
      double grow = 2.0 + gmath_double(rm_pack(a, 52, 1023));
      ok = ok && Within(less, t, t, kIdentity - static_cast<int>(std::ceil(std::log2(grow))));
    }
    if (!ok && ++wrong <= 5) {
      ADD_FAILURE() << "acosh at " << std::hexfloat << y;
    }
  }
  EXPECT_EQ(wrong, 0u);
}

/* tanh(atanh x) = x, where tanh moves by less than the relative change of its argument;
 * and atanh a + atanh b = log((1 + a)(1 + b)/((1 - a)(1 - b)))/2, the quotient of exact
 * products, for a and b where the logarithm is not small, next to 1 included. */
TEST(CorrectRoundingHyperbolic, AtanhSumsAndTanhOfAtanh) {
  uint64_t s = 0xbe5466cf34e90c6cull;
  size_t wrong = 0;
  for (int i = 0; i < 1500; ++i) {
    double x = Magnitude(&s, -27, 0);
    rmp xx = Mp(x);
    bool ok = Within(TanhMp(AtanhMp(xx)), xx, xx, kIdentity);
    double a = i % 2 ? Uniform(&s, 0.125, 1.0) : 1.0 - Magnitude(&s, -53, -3);
    double b = i % 3 ? Uniform(&s, 0.125, 1.0) : 1.0 - Magnitude(&s, -53, -3);
    rmp one = rm_uint(1), ma = Mp(a), mb = Mp(b);
    rmp q = rm_div(rm_mul(rm_add(one, ma), rm_add(one, mb)), rm_mul(rm_sub(one, ma), rm_sub(one, mb)));
    rmp sum = rm_add(AtanhExact(a), AtanhExact(b));
    ok = ok && Within(sum, rm_scale(gmath_cr_log_mp(q), -1), sum, kIdentity);
    if (!ok && ++wrong <= 5) {
      ADD_FAILURE() << "atanh at " << std::hexfloat << x << ", " << a << " + " << b;
    }
  }
  EXPECT_EQ(wrong, 0u);
}

/* Below 2^-27 the result is x (or 1 for cosh), with no rounding test: the slow path's
 * series, which holds there too, rounds to the same, and decides. */
TEST(CorrectRoundingHyperbolic, TinyArgumentsRoundAsTheSeries) {
  uint64_t s = 0x3f84d5b5b5470917ull;
  size_t wrong = 0;
  const Function * fns[] = {&kSinh, &kCosh, &kTanh, &kAsinh, &kAtanh};
  for (int i = 0; i < 4000; ++i) {
    double x = Sign(&s) * (i % 4 == 0 ? std::nextafter(GMATH_CR_HYP_TINY, 0.0) * (1.0 - Uniform(&s, 0.0, 0x1p-40))
                                      : Magnitude(&s, -1000, -27));
    if (i % 8 == 1) {
      x = Sign(&s) * std::ldexp(1.0, -27 - static_cast<int>(Next(&s) % 900));
    }
    for (const Function * fn : fns) {
      uint64_t bits;
      bool decided = gmath_cr_mp_test(fn->exact(x), GMATH_CR_MP_ERROR, &bits);
      if ((!decided || bits != gmath_bits(fn->call(x))) && ++wrong <= 5) {
        ADD_FAILURE() << fn->name << " at " << std::hexfloat << x;
      }
    }
  }
  EXPECT_EQ(wrong, 0u);
}

int main(int argc, char ** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
