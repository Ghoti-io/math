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
 * gmath_exp and gmath_log are correctly rounded (to nearest, ties to even).
 *
 *   - every entry of tests/corpus/exp.corpus and log.corpus (MPFR's values, the
 *     published hardest arguments among them) is matched bit for bit;
 *   - the multiprecision slow path alone gives the same values, so it is tested
 *     on every entry and not only on the few the fast path hands to it;
 *   - the fast path's error bound holds, measured against the slow path, over
 *     the corpus and random arguments;
 *   - the slow paths are as accurate as the rounding argument needs, by
 *     identities over exact arguments;
 *   - the hardest arguments are ones the fast test refuses, and ordinary ones
 *     are decided by it almost always.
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
#undef gmath_log
#define gmath_exp test_copy_of_gmath_exp
#define gmath_log test_copy_of_gmath_log
#include "../../src/elementary/exp_log.c"
#undef gmath_exp
#undef gmath_log
#define gmath_exp GHOTIIO_MATH(gmath_exp)
#define gmath_log GHOTIIO_MATH(gmath_log)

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

std::vector<Entry> Load(const char * fn) {
  const char * env = std::getenv("GMATH_TRIG_CORPUS_DIR");
  std::string dir = env && *env ? env : "tests/corpus";
  std::ifstream in(dir + "/" + fn + ".corpus");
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

bool ExpIsOrdinary(double x) {
  return std::isfinite(x) && std::fabs(x) >= 0x1p-54 && x >= -746.0 && x <= 710.0;
}

bool LogIsOrdinary(double x) {
  return std::isfinite(x) && x > 0.0;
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

double ExpArgument(uint64_t * s, int i) {
  switch (i % 4) {
  case 0: return Uniform(s, -746.0, 710.0);
  case 1: return Uniform(s, -1.0, 1.0);
  case 2: return std::ldexp(Uniform(s, -2.0, 2.0), -static_cast<int>(Next(s) % 53));
  default: /* the reduced argument at its largest */
    return (static_cast<double>(static_cast<int>(Next(s) % 180000) - 90000) + 0.5) * (0x1.62e42fefa39efp-1 / 128);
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

/* |v - fast| / bound for exp x; *decided says whether the fast test decides. */
double ExpRatio(double x, bool * decided) {
  int k;
  gmath_pair v = gmath_cr_exp_fast(x, &k);
  double e = v.hi * GMATH_CR_EXP_ERROR;
  double y;
  *decided = gmath_cr_test(v.hi, v.lo, e, &y) != 0;
  rmp exact = rm_scale(gmath_cr_exp_mp(x), -k);
  rmp fast = rm_add(rm_raw(gmath_bits(v.hi), 52, 1023), rm_raw(gmath_bits(v.lo), 52, 1023));
  return std::fabs(gmath_double(rm_pack(rm_sub(exact, fast), 52, 1023))) / e;
}

double LogRatio(double x, bool * decided) {
  int e;
  double m, err, y;
  const double * row = gmath_cr_log_split(gmath_bits(x), &e, &m);
  gmath_pair v = gmath_cr_log_fast(e, m, row, &err);
  *decided = gmath_cr_test(v.hi, v.lo, err, &y) != 0;
  if (x == 1.0) {
    return 0.0;
  }
  rmp fast = rm_add(rm_raw(gmath_bits(v.hi), 52, 1023), rm_raw(gmath_bits(v.lo), 52, 1023));
  return std::fabs(gmath_double(rm_pack(rm_sub(gmath_cr_log_mp(e, m), fast), 52, 1023))) / err;
}

/* Arguments whose value lies next to the midpoint of two doubles, which the
 * fast path cannot decide at any bound it has: exp x = 1 + x + x^2/2 + ... at
 * small multiples of 2^-53 and 2^-54, and the two logarithms of Lefevre and
 * Muller's table 5 that are hard to the nearest. */
const uint64_t kMidExp[] = {
  0x3ca0000000000000ull /* 2^-53 */, 0x3cb8000000000000ull /* 3 2^-53 */, 0xbc90000000000000ull /* -2^-54 */,
};
const uint64_t kMidLog[] = {
  0x27f9476e304cd7c7ull, 0x3dc613955dc802f8ull,
};

/* The published hardest arguments (Lefevre and Muller, "Worst cases for correct
 * rounding of the elementary functions in double precision", tables 4 and 5;
 * most are hard for the directed roundings): the corpus must hold them. */
const uint64_t kWorstExp[] = {
  0xbe4ed318efb627eaull, 0xbd14000000000032ull, 0xbcc0000000000001ull, 0x3cafffffffffffffull,
  0x3d1fffffffffff80ull, 0x3d21ffffffffffafull, 0x40183d4bcdebb3f4ull,
};
const uint64_t kWorstLog[] = {
  0x202ea71d85cee020ull, 0x27f9476e304cd7c7ull, 0x31726e9c4d327960ull, 0x3dc613955dc802f8ull,
  0x6a562a88613629b6ull,
};

template <size_t N>
void ExpectInCorpus(const char * fn, const uint64_t (&hard)[N]) {
  std::vector<Entry> corpus = Load(fn);
  for (uint64_t a : hard) {
    size_t found = 0;
    for (const Entry & c : corpus) {
      found += c.a == a;
    }
    EXPECT_EQ(found, 1u) << fn << ".corpus lacks " << std::hex << a;
  }
}

}  // namespace

TEST(CorrectRounding, ExpCorpusBitForBit) {
  std::vector<Entry> corpus = Load("exp");
  ASSERT_GE(corpus.size(), 1000u);
  size_t wrong = 0, wrong_slow = 0, slow = 0;
  for (const Entry & c : corpus) {
    double x = gmath_double(c.a);
    uint64_t got = gmath_bits(gmath_exp(x));
    if (got != c.r && ++wrong <= 5) {
      ADD_FAILURE() << std::hex << "exp of " << c.a << ": got " << got << ", want " << c.r;
    }
    if (ExpIsOrdinary(x)) {
      ++slow;
      if (gmath_bits(gmath_cr_exp_slow(x)) != c.r && ++wrong_slow <= 5) {
        ADD_FAILURE() << std::hex << "slow path of exp at " << c.a << ", want " << c.r;
      }
    }
  }
  EXPECT_EQ(wrong, 0u);
  EXPECT_EQ(wrong_slow, 0u);
  EXPECT_GE(slow, corpus.size() / 2);
}

TEST(CorrectRounding, LogCorpusBitForBit) {
  std::vector<Entry> corpus = Load("log");
  ASSERT_GE(corpus.size(), 1000u);
  size_t wrong = 0, wrong_slow = 0, slow = 0;
  for (const Entry & c : corpus) {
    double x = gmath_double(c.a);
    uint64_t got = gmath_bits(gmath_log(x));
    if (got != c.r && ++wrong <= 5) {
      ADD_FAILURE() << std::hex << "log of " << c.a << ": got " << got << ", want " << c.r;
    }
    if (LogIsOrdinary(x)) {
      ++slow;
      int e;
      double m;
      (void)gmath_cr_log_split(c.a, &e, &m);
      if (gmath_bits(gmath_cr_log_slow(e, m)) != c.r && ++wrong_slow <= 5) {
        ADD_FAILURE() << std::hex << "slow path of log at " << c.a << ", want " << c.r;
      }
    }
  }
  EXPECT_EQ(wrong, 0u);
  EXPECT_EQ(wrong_slow, 0u);
  EXPECT_GE(slow, corpus.size() / 2);
}

TEST(CorrectRounding, NearMidpointsTakeTheSlowPath) {
  for (uint64_t a : kMidExp) {
    bool decided = true;
    (void)ExpRatio(gmath_double(a), &decided);
    EXPECT_FALSE(decided) << std::hex << a;
  }
  for (uint64_t a : kMidLog) {
    bool decided = true;
    (void)LogRatio(gmath_double(a), &decided);
    EXPECT_FALSE(decided) << std::hex << a;
  }
  ExpectInCorpus("exp", kMidExp);
  ExpectInCorpus("log", kMidLog);
  ExpectInCorpus("exp", kWorstExp);
  ExpectInCorpus("log", kWorstLog);
}

/* The bound is twice what the analysis in exp_log.c gives, so no argument may
 * come above half of it. */
TEST(CorrectRounding, ExpFastPathStaysWithinItsBound) {
  uint64_t s = 0x9e3779b97f4a7c15ull;
  double worst = 0.0;
  int undecided = 0;
  const int n = 40000;
  for (int i = 0; i < n; ++i) {
    double x = ExpArgument(&s, i);
    if (!ExpIsOrdinary(x)) {
      continue;
    }
    bool decided;
    worst = std::fmax(worst, ExpRatio(x, &decided));
    /* The rate is counted over arguments spread over the range: near 0 (exp)
     * and near 1 (log) many values are intrinsically next to a double or a
     * midpoint. */
    if (i % 4 < 2) {
      undecided += !decided;
    }
  }
  for (const Entry & c : Load("exp")) {
    double x = gmath_double(c.a);
    if (ExpIsOrdinary(x)) {
      bool decided;
      worst = std::fmax(worst, ExpRatio(x, &decided));
    }
  }
  std::printf("  exp fast path: worst error %.3f of its bound, %d of %d spread arguments undecided\n", worst,
      undecided, n / 2);
  EXPECT_LE(worst, 0.5);
  EXPECT_LE(undecided, n / 2 / 1000);
}

TEST(CorrectRounding, LogFastPathStaysWithinItsBound) {
  uint64_t s = 0x2545f4914f6cdd1dull;
  double worst = 0.0;
  int undecided = 0;
  const int n = 40000;
  for (int i = 0; i < n; ++i) {
    double x = LogArgument(&s, i);
    if (!LogIsOrdinary(x)) {
      continue;
    }
    bool decided;
    worst = std::fmax(worst, LogRatio(x, &decided));
    /* The rate is counted over arguments spread over the range: near 0 (exp)
     * and near 1 (log) many values are intrinsically next to a double or a
     * midpoint. */
    if (i % 4 < 2) {
      undecided += !decided;
    }
  }
  for (const Entry & c : Load("log")) {
    double x = gmath_double(c.a);
    if (LogIsOrdinary(x)) {
      bool decided;
      worst = std::fmax(worst, LogRatio(x, &decided));
    }
  }
  std::printf("  log fast path: worst error %.3f of its bound, %d of %d spread arguments undecided\n", worst,
      undecided, n / 2);
  EXPECT_LE(worst, 0.5);
  EXPECT_LE(undecided, n / 2 / 1000);
}

/* |a - b| <= 2^-238 |b|: three evaluations, each within 2^-240. */
bool AgreesToTheSlowBound(rmp a, rmp b) {
  rmp diff = rm_sub(a, b);
  diff.s = 0;
  b.s = 0;
  return rm_cmp(diff, rm_scale(b, 2 - GMATH_CR_MP_ERROR)) <= 0;
}

/* A corpus value shows an error of the slow path only when it moves a rounding,
 * so the accuracy the rounding argument rests on is checked by identities over
 * exact arguments: exp a exp b = exp(a + b) and log a + log b = log(a b). */
TEST(CorrectRounding, SlowPathsMeetTheirBound) {
  uint64_t s = 0x6a09e667f3bcc909ull;
  int wrong_exp = 0, wrong_log = 0;
  for (int i = 0; i < 2000; ++i) {
    /* multiples of 2^-40 below 2^9, or of 2^-70 below 2^-21: exact sums */
    int shift = i % 2 == 0 ? -40 : -70;
    double a = std::ldexp(static_cast<double>(static_cast<int64_t>(Next(&s) >> 15)) - 0x1p48, shift);
    double b = std::ldexp(static_cast<double>(static_cast<int64_t>(Next(&s) >> 15)) - 0x1p48, shift);
    wrong_exp += !AgreesToTheSlowBound(rm_mul(gmath_cr_exp_mp(a), gmath_cr_exp_mp(b)), gmath_cr_exp_mp(a + b));

    /* 26-bit significands: an exact product.  Both on one side of 1, so that
     * the two logarithms do not cancel. */
    double v[3];
    for (int j = 0; j < 2; ++j) {
      /* anywhere in (1, 2), or next to 1 */
      double m = 1.0 + std::ldexp(static_cast<double>(1 + Next(&s) % (i % 4 < 2 ? 0x1ffffffu : 1023u)), -25);
      int e = i % 3 == 0 ? 0 : static_cast<int>(Next(&s) % 400);
      v[j] = i % 8 < 4 ? std::ldexp(m, e) : std::ldexp(2.0 - m, -e);
    }
    v[2] = v[0] * v[1];
    rmp l[3];
    for (int j = 0; j < 3; ++j) {
      int e;
      double m;
      (void)gmath_cr_log_split(gmath_bits(v[j]), &e, &m);
      l[j] = gmath_cr_log_mp(e, m);
    }
    wrong_log += !AgreesToTheSlowBound(rm_add(l[0], l[1]), l[2]);
  }
  EXPECT_EQ(wrong_exp, 0);
  EXPECT_EQ(wrong_log, 0);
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
