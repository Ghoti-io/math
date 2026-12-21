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
 * gmath_exp, gmath_expm1, gmath_log, gmath_log1p, gmath_log2 and gmath_log10
 * are correctly rounded (to nearest, ties to even).  For each of them:
 *
 *   - every entry of its corpus (MPFR's values, the published hardest arguments
 *     among them where there are any) is matched bit for bit;
 *   - the multiprecision slow path alone gives the same values, so it is tested
 *     on every entry and not only on the few the fast path hands to it, and its
 *     error interval decides every one of them;
 *   - the fast path's error bound holds, measured against the slow path, over
 *     the corpus and random arguments;
 *   - the slow path is as accurate as the rounding argument needs, by
 *     identities over exact arguments;
 *   - arguments next to a midpoint are ones the fast test refuses, and ordinary
 *     ones are decided by it almost always.
 *
 * src/elementary/exp_log.c is included here, under other names for its public
 * functions, to reach its two paths.  GMATH_TRIG_CORPUS_DIR points the test at
 * another directory, as for testElementary.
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
#define gmath_exp test_copy_of_gmath_exp
#define gmath_expm1 test_copy_of_gmath_expm1
#define gmath_log test_copy_of_gmath_log
#define gmath_log1p test_copy_of_gmath_log1p
#define gmath_log2 test_copy_of_gmath_log2
#define gmath_log10 test_copy_of_gmath_log10
#include "../../src/elementary/exp_log.c"
#undef gmath_exp
#undef gmath_expm1
#undef gmath_log
#undef gmath_log1p
#undef gmath_log2
#undef gmath_log10
#define gmath_exp GHOTIIO_MATH(gmath_exp)
#define gmath_expm1 GHOTIIO_MATH(gmath_expm1)
#define gmath_log GHOTIIO_MATH(gmath_log)
#define gmath_log1p GHOTIIO_MATH(gmath_log1p)
#define gmath_log2 GHOTIIO_MATH(gmath_log2)
#define gmath_log10 GHOTIIO_MATH(gmath_log10)

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

namespace {

struct Entry {
  uint64_t a;
  uint64_t r;
};

/* The fast path's value, 2^k (v.hi + v.lo) to within 2^k err. */
struct Fast {
  gmath_pair v;
  double err;
  int k;
};

struct Function {
  const char * name;
  double (*call)(double);
  bool (*ordinary)(double); /* the arguments that reach the two paths */
  Fast (*fast)(double);
  rmp (*exact)(double);
  double (*argument)(uint64_t *, int); /* a random one; the kinds 0 and 1 of i % 4 are spread over the range */
};

/* log1p and expm1 share a corpus: "width input log1p flags low high expm1 ...". */
std::vector<Entry> Load(const std::string & fn) {
  const char * env = std::getenv("GMATH_TRIG_CORPUS_DIR");
  std::string dir = env && *env ? env : "tests/corpus";
  bool pair = fn == "log1p" || fn == "expm1";
  std::ifstream in(dir + "/" + (pair ? "log1p-expm1" : fn) + ".corpus");
  std::vector<Entry> out;
  std::string line;
  while (std::getline(in, line)) {
    unsigned long long a, r, r2;
    if (line.empty() || line[0] == '#') {
      continue;
    }
    if (pair) {
      if (std::sscanf(line.c_str(), "64 %llx %llx %*s %*s %*s %llx", &a, &r, &r2) == 3) {
        out.push_back({a, fn == "log1p" ? r : r2});
      }
    }
    else if (std::sscanf(line.c_str(), "%llx %llx", &a, &r) == 2) {
      out.push_back({a, r});
    }
  }
  return out;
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

/* ----- the six functions ----- */

bool ExpOrdinary(double x) {
  return std::fabs(x) >= 0x1p-54 && x >= -746.0 && x <= 710.0;
}

bool Expm1Ordinary(double x) {
  return std::fabs(x) >= 0x1p-54 && x > -40.0 && x < GMATH_CR_EXPM1_OVER;
}

bool LogOrdinary(double x) {
  return std::isfinite(x) && x > 0.0 && x != 1.0;
}

bool Log1pOrdinary(double x) {
  return std::isfinite(x) && x > -1.0 && std::fabs(x) >= 0x1p-54;
}

bool Log2Ordinary(double x) {
  int e;
  return std::isfinite(x) && x > 0.0 && std::frexp(x, &e) != 0.5;
}

bool Log10Ordinary(double x) {
  return LogOrdinary(x) && gmath_cr_ten_exponent(x) < 0;
}

Fast ExpFast(double x) {
  Fast f;
  f.v = gmath_cr_exp_fast(x, &f.k);
  f.err = f.v.hi * GMATH_CR_EXP_ERROR;
  return f;
}

Fast Expm1Fast(double x) {
  Fast f = {};
  f.v = std::fabs(x) < GMATH_CR_EXPM1_SERIES ? gmath_cr_expm1_series(x, &f.err) : gmath_cr_expm1_fast(x, &f.k, &f.err);
  return f;
}

Fast LogFast(double x) {
  Fast f = {};
  int e;
  double m;
  const double * row = gmath_cr_log_split(gmath_bits(x), &e, &m);
  f.v = gmath_cr_log_fast(e, m, row, &f.err);
  return f;
}

Fast Log1pFast(double x) {
  Fast f = {};
  f.v = gmath_cr_log1p_fast(x, &f.err);
  return f;
}

Fast Log2Fast(double x) {
  Fast f = LogFast(x);
  f.v = gmath_cr_log_rebase(f.v, GMATH_LOG2_INV_HI, GMATH_LOG2_INV_LO, &f.err);
  return f;
}

Fast Log10Fast(double x) {
  Fast f = LogFast(x);
  f.v = gmath_cr_log_rebase(f.v, GMATH_LOG10_INV_HI, GMATH_LOG10_INV_LO, &f.err);
  return f;
}

rmp LogExact(double x) {
  return gmath_cr_log_mp(rm_raw(gmath_bits(x), 52, 1023));
}

rmp Log2Exact(double x) {
  return gmath_cr_log_rebase_mp(x, gmath_cr_inv_ln2);
}

rmp Log10Exact(double x) {
  return gmath_cr_log_rebase_mp(x, gmath_cr_inv_ln10);
}

/* The reduced argument of the exponential at its largest. */
double HalfwayExponent(uint64_t * s, int low, int high) {
  int n = low + static_cast<int>(Next(s) % static_cast<uint64_t>(high - low));
  return (static_cast<double>(n) + 0.5) * (0x1.62e42fefa39efp-1 / 128);
}

double ExpArgument(uint64_t * s, int i) {
  switch (i % 4) {
  case 0: return Uniform(s, -746.0, 710.0);
  case 1: return Uniform(s, -1.0, 1.0);
  case 2: return std::ldexp(Uniform(s, -2.0, 2.0), -static_cast<int>(Next(s) % 53));
  default: return HalfwayExponent(s, -90000, 90000);
  }
}

double Expm1Argument(uint64_t * s, int i) {
  switch (i % 4) {
  case 0: return Uniform(s, -40.0, 709.0);
  case 1: return Uniform(s, -1.0, 1.0);
  case 2: return std::ldexp(Uniform(s, -2.0, 2.0), -static_cast<int>(Next(s) % 53));
  default: return HalfwayExponent(s, i % 8 == 3 ? -200 : -7000, i % 8 == 3 ? 200 : 100000);
  }
}

double LogArgument(uint64_t * s, int i) {
  switch (i % 4) {
  case 0: return gmath_double(Next(s) % GMATH_INF_BITS);
  case 1: return Uniform(s, 0.5, 2.0);
  case 2: return 1.0 + std::ldexp(Uniform(s, -1.0, 1.0), -static_cast<int>(Next(s) % 52));
  default: /* the edges of the table's rows */
    return gmath_double(GMATH_LOG_OFF + ((Next(s) % 128) << 45) + Next(s) % 9 - 4);
  }
}

double Log1pArgument(uint64_t * s, int i) {
  switch (i % 4) {
  case 0: return gmath_double(0x3c90000000000000ull + Next(s) % (GMATH_INF_BITS - 0x3c90000000000000ull));
  case 1: return Uniform(s, -1.0, 4.0);
  case 2: return std::ldexp(Uniform(s, -2.0, 2.0), -static_cast<int>(Next(s) % 54));
  default: { /* 1 + x at the edges of the table's rows, and rounded for most */
    double edge = gmath_double(GMATH_LOG_OFF + ((Next(s) % 128) << 45));
    return std::ldexp(edge, static_cast<int>(Next(s) % 60)) - 1.0 + Uniform(s, -0x1p-50, 0x1p-50);
  }
  }
}

const Function kExp = {"exp", gmath_exp, ExpOrdinary, ExpFast, gmath_cr_exp_mp, ExpArgument};
const Function kExpm1 = {"expm1", gmath_expm1, Expm1Ordinary, Expm1Fast, gmath_cr_expm1_mp, Expm1Argument};
const Function kLog = {"log", gmath_log, LogOrdinary, LogFast, LogExact, LogArgument};
const Function kLog1p = {"log1p", gmath_log1p, Log1pOrdinary, Log1pFast, gmath_cr_log1p_mp, Log1pArgument};
const Function kLog2 = {"log2", gmath_log2, Log2Ordinary, Log2Fast, Log2Exact, LogArgument};
const Function kLog10 = {"log10", gmath_log10, Log10Ordinary, Log10Fast, Log10Exact, LogArgument};

/* ----- the checks ----- */

/* |v - fast| / bound; *decided says whether the fast test decides. */
double Ratio(const Function & fn, double x, bool * decided) {
  Fast f = fn.fast(x);
  double y;
  *decided = gmath_cr_test(f.v.hi, f.v.lo, f.err, &y) != 0;
  rmp fast = rm_add(rm_raw(gmath_bits(f.v.hi), 52, 1023), rm_raw(gmath_bits(f.v.lo), 52, 1023));
  rmp exact = rm_scale(fn.exact(x), -f.k);
  return std::fabs(gmath_double(rm_pack(rm_sub(exact, fast), 52, 1023))) / f.err;
}

void ExpectCorpusBitForBit(const Function & fn) {
  std::vector<Entry> corpus = Load(fn.name);
  ASSERT_GE(corpus.size(), 1000u);
  size_t wrong = 0, wrong_slow = 0, undecided = 0, slow = 0;
  for (const Entry & c : corpus) {
    double x = gmath_double(c.a);
    uint64_t got = gmath_bits(fn.call(x));
    if (got != c.r && ++wrong <= 5) {
      ADD_FAILURE() << std::hex << fn.name << " of " << c.a << ": got " << got << ", want " << c.r;
    }
    if (fn.ordinary(x)) {
      ++slow;
      uint64_t bits;
      undecided += !gmath_cr_mp_test(fn.exact(x), &bits);
      if (bits != c.r && ++wrong_slow <= 5) {
        ADD_FAILURE() << std::hex << "slow path of " << fn.name << " at " << c.a << ": got " << bits << ", want " << c.r;
      }
    }
  }
  EXPECT_EQ(wrong, 0u);
  EXPECT_EQ(wrong_slow, 0u);
  EXPECT_EQ(undecided, 0u);
  EXPECT_GE(slow, corpus.size() / 3);
}

/* The bound is at least twice what the analysis in exp_log.c gives, so no
 * argument may come above half of it. */
void ExpectFastPathWithinBound(const Function & fn) {
  uint64_t s = 0x9e3779b97f4a7c15ull;
  double worst = 0.0;
  int undecided = 0;
  const int n = 40000;
  for (int i = 0; i < n; ++i) {
    double x = fn.argument(&s, i);
    if (!fn.ordinary(x)) {
      continue;
    }
    bool decided;
    worst = std::fmax(worst, Ratio(fn, x, &decided));
    /* The rate is counted over arguments spread over the range: next to 0 (the
     * exponentials and log1p) and 1 (the logarithms) many values really are
     * next to a double or a midpoint. */
    if (i % 4 < 2) {
      undecided += !decided;
    }
  }
  for (const Entry & c : Load(fn.name)) {
    double x = gmath_double(c.a);
    if (fn.ordinary(x)) {
      bool decided;
      worst = std::fmax(worst, Ratio(fn, x, &decided));
    }
  }
  std::printf("  %s fast path: worst error %.3f of its bound, %d of %d spread arguments undecided\n", fn.name, worst,
      undecided, n / 2);
  EXPECT_LE(worst, 0.5);
  EXPECT_LE(undecided, n / 2 / 1000);
}

/* The corpus must hold these arguments. */
void ExpectInCorpus(const Function & fn, const std::vector<uint64_t> & hard) {
  std::vector<Entry> corpus = Load(fn.name);
  for (uint64_t a : hard) {
    size_t found = 0;
    for (const Entry & c : corpus) {
      found += c.a == a;
    }
    EXPECT_EQ(found, 1u) << fn.name << ".corpus lacks " << std::hex << a;
  }
}

/* The corpus must hold these arguments, whose values lie next to the midpoint of
 * two doubles, and the fast test must refuse them. */
void ExpectRefused(const Function & fn, const std::vector<uint64_t> & hard) {
  for (uint64_t a : hard) {
    bool decided = true;
    (void)Ratio(fn, gmath_double(a), &decided);
    EXPECT_FALSE(decided) << fn.name << " " << std::hex << a;
  }
  ExpectInCorpus(fn, hard);
}

/* |a - b| <= 2^-238 |b|: three evaluations, each within 2^-240. */
bool AgreesToTheSlowBound(rmp a, rmp b) {
  rmp diff = rm_sub(a, b);
  diff.s = 0;
  b.s = 0;
  return rm_cmp(diff, rm_scale(b, 2 - GMATH_CR_MP_ERROR)) <= 0;
}

/* A random multiple of 2^shift below 2^(48 + shift) in magnitude. */
double Multiple(uint64_t * s, int shift) {
  return std::ldexp(static_cast<double>(static_cast<int64_t>(Next(s) >> 15)) - 0x1p48, shift);
}

}  // namespace

TEST(CorrectRounding, ExpCorpusBitForBit) {
  ExpectCorpusBitForBit(kExp);
}

TEST(CorrectRounding, Expm1CorpusBitForBit) {
  ExpectCorpusBitForBit(kExpm1);
}

TEST(CorrectRounding, LogCorpusBitForBit) {
  ExpectCorpusBitForBit(kLog);
}

TEST(CorrectRounding, Log1pCorpusBitForBit) {
  ExpectCorpusBitForBit(kLog1p);
}

TEST(CorrectRounding, Log2CorpusBitForBit) {
  ExpectCorpusBitForBit(kLog2);
}

TEST(CorrectRounding, Log10CorpusBitForBit) {
  ExpectCorpusBitForBit(kLog10);
}

TEST(CorrectRounding, ExpFastPathStaysWithinItsBound) {
  ExpectFastPathWithinBound(kExp);
}

TEST(CorrectRounding, Expm1FastPathStaysWithinItsBound) {
  ExpectFastPathWithinBound(kExpm1);
}

TEST(CorrectRounding, LogFastPathStaysWithinItsBound) {
  ExpectFastPathWithinBound(kLog);
}

TEST(CorrectRounding, Log1pFastPathStaysWithinItsBound) {
  ExpectFastPathWithinBound(kLog1p);
}

TEST(CorrectRounding, Log2FastPathStaysWithinItsBound) {
  ExpectFastPathWithinBound(kLog2);
}

TEST(CorrectRounding, Log10FastPathStaysWithinItsBound) {
  ExpectFastPathWithinBound(kLog10);
}

/* exp x = 1 + x + x^2/2 + ..., expm1 x = x + x^2/2 + x^3/6 + ... and
 * log1p x = x - x^2/2 + x^3/3 - ... fall next to a midpoint where the terms
 * before the last one written do; the logarithms are hard cases of Lefevre and
 * Muller's tables 5 and 7, and for log10 the hardest that a search found. */
TEST(CorrectRounding, NearMidpointsTakeTheSlowPath) {
  ExpectRefused(kExp, {0x3ca0000000000000ull /* 2^-53 */, 0x3cb8000000000000ull /* 3 2^-53 */,
      0xbc90000000000000ull /* -2^-54 */});
  ExpectRefused(kExpm1, {0xbca0000000000000ull /* -2^-53 */, 0x3cb0000000000000ull /* 2^-52 */,
      0x3cd8000000000000ull /* 3 2^-51 */, 0x3cbbb67ae8584caaull, 0xbcbbb67ae8584cabull});
  ExpectRefused(kLog, {0x27f9476e304cd7c7ull, 0x3dc613955dc802f8ull});
  ExpectRefused(kLog1p, {0x3ca0000000000000ull /* 2^-53 */, 0xbcb0000000000000ull /* -2^-52 */,
      0x3cd8000000000000ull /* 3 2^-51 */, 0x3ca6a09e667f3bcdull, 0xbca6a09e667f3bccull});
  ExpectRefused(kLog2, {0x3fedf5afdcdf96b4ull, 0x4066e576a5c8135eull, 0x40655545d7d198b5ull});
  ExpectRefused(kLog10, {0x5333af43a502640full, 0x465eadddcd2da97dull, 0x417155464f707121ull});
}

/* The published hardest arguments: Lefevre and Muller, "Worst cases for correct
 * rounding of the elementary functions in double precision", tables 4, 5 and 7,
 * and for log1p table 4 of Brisebarre, Hanrot, Muller and Zimmermann,
 * "Correctly-rounded evaluation of a function: why, how, and at what cost?".
 * Most are hard for the directed roundings. */
TEST(CorrectRounding, PublishedWorstCasesAreInTheCorpus) {
  ExpectInCorpus(kExp, {0xbe4ed318efb627eaull, 0xbd14000000000032ull, 0xbcc0000000000001ull, 0x3cafffffffffffffull,
      0x3d1fffffffffff80ull, 0x3d21ffffffffffafull, 0x40183d4bcdebb3f4ull});
  ExpectInCorpus(kLog, {0x202ea71d85cee020ull, 0x27f9476e304cd7c7ull, 0x31726e9c4d327960ull, 0x3dc613955dc802f8ull,
      0x6a562a88613629b6ull});
  ExpectInCorpus(kLog2, {0x1fe61555f75885b4ull, 0x5ff61555f75885b4ull});
  ExpectInCorpus(kLog1p, {0x3cd8000000000003ull, 0xbcd7fffffffffffdull});
}

/* A corpus value shows an error of a slow path only when it moves a rounding, so
 * the accuracy the rounding argument rests on is checked by identities over exact
 * arguments: exp a exp b = exp(a + b), (1 + expm1 a)(1 + expm1 b) =
 * 1 + expm1(a + b), log a + log b = log(a b) in the three bases, and
 * log1p a + log1p b = log1p(a + b + a b). */
TEST(CorrectRounding, ExpSlowPathMeetsItsBound) {
  uint64_t s = 0x6a09e667f3bcc909ull;
  int wrong = 0;
  for (int i = 0; i < 2000; ++i) {
    int shift = i % 2 == 0 ? -40 : -70;
    double a = Multiple(&s, shift), b = Multiple(&s, shift);
    wrong += !AgreesToTheSlowBound(rm_mul(gmath_cr_exp_mp(a), gmath_cr_exp_mp(b)), gmath_cr_exp_mp(a + b));
  }
  EXPECT_EQ(wrong, 0);
}

TEST(CorrectRounding, Expm1SlowPathMeetsItsBound) {
  uint64_t s = 0xbb67ae8584caa73bull;
  int wrong = 0;
  const int shifts[] = {-40, -47, -49, -51, -70, -95}; /* up to 256, and at both sides of 1/2, and small */
  for (int i = 0; i < 3000; ++i) {
    /* of one sign, so that the terms do not cancel */
    double a = std::fabs(Multiple(&s, shifts[i % 6])), b = std::fabs(Multiple(&s, shifts[i % 6]));
    if (i % 4 < 2) {
      a = -a;
      b = -b;
    }
    if (a == 0.0 || b == 0.0) {
      continue;
    }
    rmp ea = gmath_cr_expm1_mp(a), eb = gmath_cr_expm1_mp(b);
    wrong += !AgreesToTheSlowBound(rm_add(rm_add(ea, eb), rm_mul(ea, eb)), gmath_cr_expm1_mp(a + b));
  }
  EXPECT_EQ(wrong, 0);
}

TEST(CorrectRounding, LogSlowPathsMeetTheirBound) {
  uint64_t s = 0x3c6ef372fe94f82bull;
  int wrong[3] = {0, 0, 0};
  const Function * functions[] = {&kLog, &kLog2, &kLog10};
  for (int i = 0; i < 2000; ++i) {
    /* 26-bit significands: an exact product.  Both on one side of 1, so that
     * the two logarithms do not cancel. */
    double v[2];
    for (int j = 0; j < 2; ++j) {
      /* anywhere in (1, 2), or next to 1 */
      double m = 1.0 + std::ldexp(static_cast<double>(1 + Next(&s) % (i % 4 < 2 ? 0x1ffffffu : 1023u)), -25);
      int e = i % 3 == 0 ? 0 : static_cast<int>(Next(&s) % 400);
      v[j] = i % 8 < 4 ? std::ldexp(m, e) : std::ldexp(2.0 - m, -e);
    }
    for (int f = 0; f < 3; ++f) {
      wrong[f] += !AgreesToTheSlowBound(rm_add(functions[f]->exact(v[0]), functions[f]->exact(v[1])),
          functions[f]->exact(v[0] * v[1]));
    }
  }
  EXPECT_EQ(wrong[0], 0) << "log";
  EXPECT_EQ(wrong[1], 0) << "log2";
  EXPECT_EQ(wrong[2], 0) << "log10";
  /* The scale of the other two bases, which a sum of logarithms does not show. */
  for (int k = 1; k < 23; ++k) {
    EXPECT_TRUE(AgreesToTheSlowBound(Log2Exact(std::ldexp(1.0, 40 * k)), rm_int(40 * k)));
    EXPECT_TRUE(AgreesToTheSlowBound(Log10Exact(gmath_cr_ten_powers[k]), rm_int(k)));
  }
}

TEST(CorrectRounding, Log1pSlowPathMeetsItsBound) {
  uint64_t s = 0xa54ff53a5f1d36f1ull;
  int wrong = 0;
  for (int i = 0; i < 3000; ++i) {
    /* a and b are multiples of 2^-g below 2^(h-g), so a + b + a b is a multiple
     * of 2^-2g below 2^53 of them: exact, as the sum of a + b and a b */
    static const struct {
      int g, h;
    } grid[] = {{25, 25}, {40, 12}, {50, 2}, {10, 16}};
    int g = grid[i % 4].g;
    uint64_t range = 1ull << grid[i % 4].h;
    double a = std::ldexp(static_cast<double>(1 + Next(&s) % (range - 1)), -g);
    double b = std::ldexp(static_cast<double>(1 + Next(&s) % (range - 1)), -g);
    if (i % 8 < 4 && g != 10) {
      a = -a;
      b = -b;
    }
    double c = (a + b) + a * b;
    wrong += !AgreesToTheSlowBound(rm_add(gmath_cr_log1p_mp(a), gmath_cr_log1p_mp(b)), gmath_cr_log1p_mp(c));
  }
  EXPECT_EQ(wrong, 0);
}

/* ln 2 = 2 atanh(1/3), in the multiprecision arithmetic itself. */
TEST(CorrectRounding, TheLn2ConstantIsItsSeries) {
  rmp third = rm_over(rm_uint(1), 3);
  rmp ninth = rm_over(rm_uint(1), 9);
  rmp term = third, sum = third;
  for (unsigned k = 1; k < 90; ++k) {
    term = rm_mul(term, ninth);
    sum = rm_add(sum, rm_over(term, 2 * k + 1));
  }
  rmp diff = rm_sub(rm_scale(sum, 1), gmath_cr_ln2);
  diff.s = 0;
  EXPECT_LT(rm_cmp(diff, rm_scale(rm_uint(1), -247)), 0);
}

int main(int argc, char ** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
