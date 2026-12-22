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
 * What the tests of the correctly rounded functions share: the corpus, and the checks
 * of a fast path, a slow path and the result of both against it.  Include it after
 * the library file under test (which brings cr_driver.h).
 *
 * Copyright 2026 by Corey Pennycuff
 */

#ifndef GHOTI_IO_GMATH_TESTS_CORRECT_ROUNDING_H
#define GHOTI_IO_GMATH_TESTS_CORRECT_ROUNDING_H

#include "test_helpers.h"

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

std::string CorpusDir() {
  const char * env = std::getenv("GMATH_TRIG_CORPUS_DIR");
  return env && *env ? env : "tests/corpus";
}

/* Most corpora are "input result ...".  Some functions share one, whose lines are
 * "width input" and then "result flags low high" for each: log1p with expm1, asin with
 * acos, sinh with cosh and tanh, and asinh with acosh and atanh. */
std::vector<Entry> Load(const std::string & fn) {
  static const struct {
    const char * fn;
    const char * file;
    int column;
  } shared[] = {{"log1p", "log1p-expm1", 0}, {"expm1", "log1p-expm1", 1}, {"asin", "inverse-trig", 0},
                {"acos", "inverse-trig", 1}, {"sinh", "hyperbolic", 0}, {"cosh", "hyperbolic", 1},
                {"tanh", "hyperbolic", 2}, {"asinh", "inverse-hyperbolic", 0}, {"acosh", "inverse-hyperbolic", 1},
                {"atanh", "inverse-hyperbolic", 2}};
  std::string file = fn;
  int column = -1;
  for (const auto & sh : shared) {
    if (fn == sh.fn) {
      file = sh.file;
      column = sh.column;
    }
  }
  std::ifstream in(CorpusDir() + "/" + file + ".corpus");
  std::vector<Entry> out;
  std::string line;
  while (std::getline(in, line)) {
    unsigned long long a, r[3];
    if (line.empty() || line[0] == '#') {
      continue;
    }
    if (column >= 0) {
      int n = std::sscanf(line.c_str(), "64 %llx %llx %*s %*s %*s %llx %*s %*s %*s %llx", &a, &r[0], &r[1], &r[2]);
      if (n >= 2 + column) {
        out.push_back({a, r[column]});
      }
    }
    else if (std::sscanf(line.c_str(), "%llx %llx", &a, &r[0]) == 2) {
      out.push_back({a, r[0]});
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

rmp Mp(double x) {
  return rm_raw(gmath_bits(x), 52, 1023);
}

rmp MpAbs(rmp a) {
  a.s = 0;
  return a;
}

/* |a - b| / scale as a double. */
double Distance(rmp a, rmp b, double scale) {
  return std::fabs(gmath_double(rm_pack(rm_sub(a, b), 52, 1023))) / scale;
}

/* ----- the checks ----- */

/* |v - fast| / bound; *decided says whether the fast test decides. */
double Ratio(const Function & fn, double x, bool * decided) {
  Fast f = fn.fast(x);
  double y;
  *decided = gmath_cr_test(f.v.hi, f.v.lo, f.err, &y) != 0;
  return Distance(rm_scale(fn.exact(x), -f.k), rm_add(Mp(f.v.hi), Mp(f.v.lo)), f.err);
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
      undecided += !gmath_cr_mp_test(fn.exact(x), GMATH_CR_MP_ERROR, &bits);
      if (bits != c.r && ++wrong_slow <= 5) {
        ADD_FAILURE() << std::hex << "slow path of " << fn.name << " at " << c.a << ": got " << bits << ", want " << c.r;
      }
    }
  }
  EXPECT_EQ(wrong, 0u);
  EXPECT_EQ(wrong_slow, 0u);
  EXPECT_EQ(undecided, 0u);
  EXPECT_GE(slow, corpus.size() / 6);
}

/* The bound is at least twice what the analysis in the function's file gives, so no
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
     * exponentials, log1p and the trigonometric functions) and 1 (the logarithms)
     * many values really are next to a double or a midpoint. */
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
  return rm_cmp(MpAbs(rm_sub(a, b)), rm_scale(MpAbs(b), 2 - GMATH_CR_MP_ERROR)) <= 0;
}

/* A random multiple of 2^shift below 2^(48 + shift) in magnitude. */
double Multiple(uint64_t * s, int shift) {
  return std::ldexp(static_cast<double>(static_cast<int64_t>(Next(s) >> 15)) - 0x1p48, shift);
}

}  // namespace

#endif /* GHOTI_IO_GMATH_TESTS_CORRECT_ROUNDING_H */
