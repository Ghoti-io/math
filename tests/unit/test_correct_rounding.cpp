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
 * gmath_exp, gmath_expm1, gmath_log, gmath_log1p, gmath_log2, gmath_log10 and
 * gmath_pow are correctly rounded (to nearest, ties to even).  For each of them:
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
 * For pow also: gmath_cr_pow_exact, which decides the exact results and the exact
 * midpoints, finds every one that is built here from its shape, claims none that
 * integer arithmetic does not confirm, and passes over none that lies within the
 * slow path's error of a number of 54 bits.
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
#undef gmath_pow
#define gmath_exp test_copy_of_gmath_exp
#define gmath_expm1 test_copy_of_gmath_expm1
#define gmath_log test_copy_of_gmath_log
#define gmath_log1p test_copy_of_gmath_log1p
#define gmath_log2 test_copy_of_gmath_log2
#define gmath_log10 test_copy_of_gmath_log10
#define gmath_pow test_copy_of_gmath_pow
#include "../../src/elementary/exp_log.c"
#undef gmath_exp
#undef gmath_expm1
#undef gmath_log
#undef gmath_log1p
#undef gmath_log2
#undef gmath_log10
#undef gmath_pow
#define gmath_exp GHOTIIO_MATH(gmath_exp)
#define gmath_expm1 GHOTIIO_MATH(gmath_expm1)
#define gmath_log GHOTIIO_MATH(gmath_log)
#define gmath_log1p GHOTIIO_MATH(gmath_log1p)
#define gmath_log2 GHOTIIO_MATH(gmath_log2)
#define gmath_log10 GHOTIIO_MATH(gmath_log10)
#define gmath_pow GHOTIIO_MATH(gmath_pow)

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
std::string CorpusDir() {
  const char * env = std::getenv("GMATH_TRIG_CORPUS_DIR");
  return env && *env ? env : "tests/corpus";
}

std::vector<Entry> Load(const std::string & fn) {
  std::string dir = CorpusDir();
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

/* ----- the six functions of one argument ----- */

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
  f.v = gmath_cr_exp_fast(x, -0.0, &f.k);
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

rmp ExpExact(double x) {
  return gmath_cr_exp_mp(Mp(x));
}

rmp LogExact(double x) {
  return gmath_cr_log_mp(Mp(x));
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

const Function kExp = {"exp", gmath_exp, ExpOrdinary, ExpFast, ExpExact, ExpArgument};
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
  return rm_cmp(MpAbs(rm_sub(a, b)), rm_scale(MpAbs(b), 2 - GMATH_CR_MP_ERROR)) <= 0;
}

/* A random multiple of 2^shift below 2^(48 + shift) in magnitude. */
double Multiple(uint64_t * s, int shift) {
  return std::ldexp(static_cast<double>(static_cast<int64_t>(Next(s) >> 15)) - 0x1p48, shift);
}

/* ----- pow ----- */

struct PowEntry {
  uint64_t x, y, r;
};

std::vector<PowEntry> LoadPow() {
  std::ifstream in(CorpusDir() + "/pow.corpus");
  std::vector<PowEntry> out;
  std::string line;
  while (std::getline(in, line)) {
    unsigned long long x, y, r;
    if (!line.empty() && line[0] != '#' && std::sscanf(line.c_str(), "%llx %llx %llx", &x, &y, &r) == 3) {
      out.push_back({x, y, r});
    }
  }
  return out;
}

/* Whether |x|^y reaches the paths: no special value, and y log |x| neither tiny
 * nor certain to overflow or underflow. */
bool PowOrdinary(double x, double y) {
  if (!std::isfinite(x) || !std::isfinite(y) || x == 0.0 || std::fabs(y) < GMATH_CR_POW_Y_SMALL ||
      std::fabs(y) >= GMATH_CR_POW_Y_LARGE || (x < 0.0 && y != std::floor(y))) {
    return false;
  }
  double w = gmath_cr_pow_exponent(std::fabs(x), y).hi;
  return std::fabs(w) >= GMATH_CR_POW_TINY && w <= GMATH_CR_EXP_OVER && w >= GMATH_CR_EXP_UNDER;
}

struct PowFast {
  gmath_pair w, v;
  double err;
  int k;
  double r;
  bool decided;
};

PowFast PowFastPath(double x, double y) {
  PowFast f = {};
  f.w = gmath_cr_pow_exponent(x, y);
  f.v = gmath_cr_exp_fast(f.w.hi, f.w.lo, &f.k);
  f.err = gmath_cr_pow_error(f.v, f.w.hi);
  f.decided = gmath_cr_exp_round(f.v, f.err, f.k, &f.r) != 0;
  return f;
}

/* A random x, near 1 for an odd kind, and the y that puts y log x at w. */
void PowArgument(uint64_t * s, int kind, double w, double * x, double * y) {
  do {
    *x = kind % 2 == 0 ? std::ldexp(Uniform(s, 1.0, 2.0), static_cast<int>(Next(s) % 2040) - 1020)
                       : 1.0 + std::ldexp(Uniform(s, -1.0, 1.0), -static_cast<int>(Next(s) % 40) - 1);
  } while (*x == 1.0);
  *y = w / std::log(*x);
}

/* The distance of u from the nearest number of 54 bits is within the slow path's bound. */
bool NextToABreakpoint(rmp u) {
  rmp below = u;
  for (int i = 0; i < 6; ++i) {
    below.w[i] = 0;
  }
  below.w[6] &= 0xfffffc00u;
  rmp above = rm_add(below, rm_scale(rm_uint(1), u.e - 53));
  rmp limit = rm_scale(u, -GMATH_CR_POW_MP_ERROR);
  return rm_cmp(rm_sub(u, below), limit) <= 0 || rm_cmp(MpAbs(rm_sub(above, u)), limit) <= 0;
}

/* base^n as little-endian words. */
std::vector<uint32_t> IntegerPower(uint64_t base, unsigned n) {
  std::vector<uint32_t> out = {1};
  for (unsigned i = 0; i < n; ++i) {
    std::vector<uint32_t> next(out.size() + 2, 0);
    for (int half = 0; half < 2; ++half) {
      uint64_t factor = half == 0 ? base & 0xffffffffu : base >> 32, carry = 0;
      for (size_t j = 0; j + static_cast<size_t>(half) < next.size(); ++j) {
        size_t at = j + static_cast<size_t>(half);
        uint64_t t = (j < out.size() ? out[j] * factor : 0) + next[at] + carry;
        next[at] = static_cast<uint32_t>(t);
        carry = t >> 32;
      }
    }
    while (next.size() > 1 && next.back() == 0) {
      next.pop_back();
    }
    out = next;
  }
  return out;
}

/* x = 2^*e m with m odd, by the C library. */
uint64_t OddPart(double x, int * e) {
  double f = std::ldexp(std::frexp(std::fabs(x), e), 53);
  *e -= 53;
  uint64_t m = static_cast<uint64_t>(f);
  for (; m % 2 == 0; m /= 2) {
    ++*e;
  }
  return m;
}

/* Whether value = x^y exactly, for y a multiple of 1/64 below 2^12: with N = 64 |y|,
 * value^64 = x^(+-N), odd parts and powers of two apart. */
bool IsExactPower(rmp value, double x, double y) {
  int ex;
  uint64_t m = OddPart(x, &ex);
  int ev = value.e - 255;
  while (!rm_bit(value, 0)) { /* to an odd integer */
    for (int i = 0; i < 8; ++i) {
      value.w[i] = (value.w[i] >> 1) | (i < 7 ? value.w[i + 1] << 31 : 0);
    }
    ++ev;
  }
  uint64_t odd = value.w[0] | static_cast<uint64_t>(value.w[1]) << 32;
  for (int i = 2; i < 8; ++i) {
    if (value.w[i] != 0) {
      return false;
    }
  }
  double scaled = std::fabs(y) * 64.0;
  unsigned n = static_cast<unsigned>(scaled);
  if (static_cast<double>(n) != scaled || ev * 64 != ex * (y < 0 ? -static_cast<int>(n) : static_cast<int>(n))) {
    return false;
  }
  if (m == 1 || odd == 1) {
    return m == odd;
  }
  return y > 0 && IntegerPower(odd, 64) == IntegerPower(m, n);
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
    wrong += !AgreesToTheSlowBound(rm_mul(ExpExact(a), ExpExact(b)), ExpExact(a + b));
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
  EXPECT_LT(rm_cmp(MpAbs(rm_sub(rm_scale(sum, 1), gmath_cr_ln2)), rm_scale(rm_uint(1), -247)), 0);
}

/* The split of the logarithms: x = 2^e m, and the row of m is in the table and has
 * a multiplier that leaves c m - 1 small. */
TEST(CorrectRounding, LogRowsAreInRangeForEveryArgument) {
  const uint64_t edges[] = {1, 2, 0x000fffffffffffffull, 0x0010000000000000ull, 0x0010000000000001ull,
      0x3fe69fffffffffffull, 0x3fe6a00000000000ull, 0x3fefffffffffffffull, 0x3ff0000000000000ull,
      0x3ff69fffffffffffull, 0x3ff6a00000000000ull, 0x7fe0000000000000ull, 0x7fefffffffffffffull};
  uint64_t s = 0x9e3779b97f4a7c15ull;
  for (size_t i = 0; i < 200000; ++i) {
    uint64_t xb = i < sizeof edges / sizeof edges[0] ? edges[i] : 1 + Next(&s) % (GMATH_INF_BITS - 1);
    if (i % 16 == 15) {
      xb = 1 + (xb & 0x000ffffffffffffeull) / 2; /* a subnormal */
    }
    int e;
    double m;
    const double * row = gmath_cr_log_split(xb, &e, &m);
    ASSERT_GE(row, &gmath_log_rows[0][0]) << std::hex << xb;
    ASSERT_LT(row, &gmath_log_rows[0][0] + 128 * 4) << std::hex << xb;
    ASSERT_GE(m, 0.707) << std::hex << xb;
    ASSERT_LT(m, 1.4143) << std::hex << xb;
    ASSERT_EQ(std::ldexp(m, e), gmath_double(xb)) << std::hex << xb;
    ASSERT_LE(std::fabs(m * row[0] - 1.0), 0x1p-7) << std::hex << xb;
  }
}

/* Every corpus value by gmath_pow, by the fast path where it decides, and by the
 * path behind it on every ordinary entry. */
TEST(CorrectRounding, PowCorpusBitForBit) {
  std::vector<PowEntry> corpus = LoadPow();
  ASSERT_GE(corpus.size(), 1000u);
  size_t wrong[3] = {0, 0, 0};
  size_t ordinary = 0, exact = 0, undecided = 0;
  auto check = [&](int path, const PowEntry & c, uint64_t got, uint64_t want) {
    static const char * const names[] = {"pow", "fast path", "slow path"};
    if (got != want && ++wrong[path] <= 5) {
      ADD_FAILURE() << std::hex << names[path] << " of " << c.x << " " << c.y << ": got " << got << ", want " << want;
    }
  };
  for (const PowEntry & c : corpus) {
    double x = gmath_double(c.x), y = gmath_double(c.y);
    check(0, c, gmath_bits(gmath_pow(x, y)), c.r);
    if (!PowOrdinary(x, y)) {
      continue;
    }
    ++ordinary;
    double ax = std::fabs(x);
    uint64_t want = c.r & GMATH_ABS_MASK;
    PowFast f = PowFastPath(ax, y);
    if (f.decided) {
      check(1, c, gmath_bits(f.r), want);
    }
    check(2, c, gmath_bits(gmath_cr_pow_slow(ax, y)), want);
    rmp value;
    uint64_t bits;
    if (gmath_cr_pow_exact(ax, y, &value)) {
      ++exact;
    }
    else {
      undecided += !gmath_cr_mp_test(gmath_cr_pow_mp(ax, y), GMATH_CR_POW_MP_ERROR, &bits);
    }
  }
  EXPECT_EQ(wrong[0], 0u);
  EXPECT_EQ(wrong[1], 0u);
  EXPECT_EQ(wrong[2], 0u);
  EXPECT_EQ(undecided, 0u);
  EXPECT_GE(ordinary, corpus.size() / 3);
  EXPECT_GE(exact, ordinary / 50);
}

/* Half of each bound, as for the other functions: that of y log x by itself, which
 * the exponential's would hide where |y log x| is small, and that of the result.
 * The rate is that of a |y log x| up to 708, and of the largest, 600 to 708. */
TEST(CorrectRounding, PowFastPathStaysWithinItsBound) {
  uint64_t s = 0x510e527fade682d1ull;
  double worst_w = 0.0, worst = 0.0;
  int undecided[2] = {0, 0};
  auto measure = [&](double x, double y) {
    PowFast f = PowFastPath(x, y);
    double aw = std::fabs(f.w.hi);
    rmp w = rm_mul(Mp(y), gmath_cr_log_mp(Mp(x)));
    worst_w = std::fmax(worst_w, Distance(w, rm_add(Mp(f.w.hi), Mp(f.w.lo)), aw * GMATH_CR_POW_LOG_ERROR));
    worst = std::fmax(worst, Distance(rm_scale(gmath_cr_exp_mp(w), -f.k), rm_add(Mp(f.v.hi), Mp(f.v.lo)), f.err));
    return f.decided;
  };
  const int n = 40000;
  for (int i = 0; i < n; ++i) {
    int large = i % 2;
    double w = large ? Uniform(&s, 600.0, 708.0) : Uniform(&s, 0.0, 708.0), x, y;
    PowArgument(&s, i / 2, i % 8 < 4 ? w : -w, &x, &y);
    undecided[large] += PowOrdinary(x, y) && !measure(x, y);
  }
  /* the first rows on both sides of 1, at their widest, where the bound of log x is tightest */
  for (int i = 0; i < 20000; ++i) {
    double x = 1.0 + (i % 2 ? Uniform(&s, 0x1p-8, 0x1p-7) : -Uniform(&s, 0x1p-9, 0x1p-8)), w = Uniform(&s, -708.0, 708.0);
    (void)measure(x, w / std::log(x));
  }
  for (const PowEntry & c : LoadPow()) {
    double x = gmath_double(c.x), y = gmath_double(c.y);
    if (PowOrdinary(x, y)) {
      (void)measure(std::fabs(x), y);
    }
  }
  std::printf("  pow fast path: worst error %.3f of its bound, y log x %.3f of its own, %d and %d of %d undecided\n", worst,
      worst_w, undecided[0], undecided[1], n / 2);
  EXPECT_LE(worst_w, 0.5);
  EXPECT_LE(worst, 0.5);
  EXPECT_LE(undecided[0], n / 2 / 1000);
  EXPECT_LE(undecided[1], n / 2 / 1000);
}

/* x^-x = 1 + d - d^3/2 + ... for x = 1 - d: with d an odd multiple of 2^-53 these are
 * the closest to a midpoint that is known, 2^-160 for the first.  The others are the
 * hardest of a random search. */
TEST(CorrectRounding, PowNearMidpointsTakeTheSlowPath) {
  std::vector<PowEntry> corpus = LoadPow();
  const uint64_t hard[][2] = {{0x3fefffffffffffffull, 0xbfefffffffffffffull}, {0x3feffffffffffffdull, 0xbfeffffffffffffdull},
      {0x40620ebf64666e6aull, 0x401888465d9018f0ull}, {0x3f15647984222ef4ull, 0xc02cf8a6a8991bf5ull},
      {0x40b407d4f7e713e8ull, 0x40149ab174b72044ull}, {0x5c5d1d75a5087148ull, 0xc0012b18626f14d8ull}};
  for (const auto & h : hard) {
    double x = gmath_double(h[0]), y = gmath_double(h[1]);
    rmp value;
    EXPECT_FALSE(PowFastPath(x, y).decided) << std::hex << h[0];
    EXPECT_FALSE(gmath_cr_pow_exact(x, y, &value)) << std::hex << h[0];
    size_t found = 0;
    for (const PowEntry & c : corpus) {
      found += c.x == h[0] && c.y == h[1];
    }
    EXPECT_EQ(found, 1u) << "pow.corpus lacks " << std::hex << h[0];
  }
  /* 2^-160 is what it is said to be: 1 + 2^-53 less than 2^-159 and more than 2^-161 above */
  rmp gap = rm_sub(rm_add(rm_uint(1), rm_scale(rm_uint(1), -53)), gmath_cr_pow_mp(0x1.fffffffffffffp-1, -0x1.fffffffffffffp-1));
  EXPECT_EQ(gap.s, 0);
  EXPECT_GT(rm_cmp(gap, rm_scale(rm_uint(1), -161)), 0);
  EXPECT_LT(rm_cmp(gap, rm_scale(rm_uint(1), -159)), 0);
}

/* The powers (s 2^t)^n and their roots, built from s, t, n and q as x = (s 2^t)^q and
 * y = n/q: found, with their value, up to the last s whose s^n has 54 bits, and not
 * beyond it. */
TEST(CorrectRounding, PowExactCasesAreFound) {
  uint64_t s = 0x1f83d9abfb41bd6bull;
  const uint64_t limit = 1ull << 54;
  int found = 0, midpoints = 0, refused = 0;
  auto power = [](uint64_t base, unsigned n, uint64_t top) { /* base^n, or 0 if that is top or more */
    uint64_t p = 1;
    for (unsigned i = 0; i < n; ++i) {
      if (p > (top - 1) / base) {
        return uint64_t{0};
      }
      p *= base;
    }
    return p;
  };
  auto check = [&](uint64_t base, int t, unsigned n, unsigned q) {
    uint64_t root = power(base, q, 1ull << 53);
    if (root == 0) {
      return;
    }
    double x = std::ldexp(static_cast<double>(root), t * static_cast<int>(q));
    if (x == 0.0 || !std::isfinite(x) || std::ldexp(x, -t * static_cast<int>(q)) != static_cast<double>(root) || x == 1.0) {
      return;
    }
    double y = static_cast<double>(n) / q;
    uint64_t want = power(base, n, limit);
    rmp value;
    int got = gmath_cr_pow_exact(x, y, &value);
    ASSERT_EQ(got, want != 0) << base << " " << t << " " << n << "/" << q;
    if (want == 0) {
      ++refused;
      return;
    }
    ++found;
    midpoints += want >> 53 != 0;
    ASSERT_EQ(rm_cmp(value, rm_scale(rm_uint(want), t * static_cast<int>(n))), 0) << base << " " << t << " " << n << "/" << q;
    ASSERT_EQ(gmath_cr_pow_exact(x, -y, &value), base == 1) << base << " " << t << " -" << n << "/" << q;
  };
  for (unsigned q = 1; q <= 64; q *= 2) {
    for (unsigned n = 1; n <= 41; n += q == 1 ? 1 : 2) {
      const int scales[] = {0, 1, -1, 7, -static_cast<int>(1074 / n), -static_cast<int>(Next(&s) % (1 + 1000 / n))};
      for (int t : scales) {
        for (uint64_t base = 1; base < 200; base += 2) {
          check(base, t, n, q);
        }
        /* both sides of the last base */
        uint64_t last = static_cast<uint64_t>(std::pow(2.0, std::fmin(54.0 / n, 53.0 / q))) | 1;
        for (uint64_t base = last > 41 ? last - 40 : 1; base <= last + 40; base += 2) {
          check(base, t, n, q);
        }
        for (int i = 0; i < 20; ++i) {
          check((Next(&s) % last) | 1, t, n, q);
        }
      }
    }
  }
  std::printf("  pow exact cases: %d found, %d of them midpoints, %d of too many bits refused\n", found, midpoints, refused);
  EXPECT_GE(found, 10000);
  EXPECT_GE(midpoints, 1000);
  EXPECT_GE(refused, 1000);
}

/* Arguments that are exact cases or almost: a perfect power or a neighbor of one, and a y
 * that is a multiple of 1/64 or a neighbor of one.  What gmath_cr_pow_exact claims must be
 * x^y in integers; what it does not claim must be further than the slow path's error from
 * every number of 54 bits, which shows that it is not one. */
TEST(CorrectRounding, PowExactClassifierNeitherMissesNorInvents) {
  uint64_t s = 0x5be0cd19137e2179ull;
  int claimed = 0, passed = 0, missed = 0, invented = 0;
  for (int i = 0; i < 60000; ++i) {
    unsigned q = 1u << Next(&s) % 7;
    uint64_t base = 1 + 2 * (Next(&s) % (i % 3 == 0 ? 4 : i % 3 == 1 ? 50 : 4000));
    double x = std::ldexp(std::pow(static_cast<double>(base), q), static_cast<int>(q) * (static_cast<int>(Next(&s) % 13) - 6));
    if (Next(&s) % 4 == 0) {
      x *= 2.0; /* the power of two is not one of q */
    }
    if (Next(&s) % 8 == 0) {
      x = gmath_double(gmath_bits(x) + Next(&s) % 5 - 2);
    }
    double y = static_cast<double>(1 + Next(&s) % (Next(&s) % 2 ? 40 : 40 * q)) / q;
    if (Next(&s) % 8 == 0) {
      y = gmath_double(gmath_bits(y) + Next(&s) % 5 - 2);
    }
    if (Next(&s) % 4 == 0) {
      y = -y;
    }
    if (!std::isfinite(x) || x == 1.0 || !PowOrdinary(x, y)) {
      continue;
    }
    rmp value;
    if (gmath_cr_pow_exact(x, y, &value)) {
      ++claimed;
      invented += !IsExactPower(value, x, y);
    }
    else {
      ++passed;
      missed += NextToABreakpoint(gmath_cr_pow_mp(x, y));
    }
  }
  std::printf("  pow classifier: %d claimed, %d passed over\n", claimed, passed);
  EXPECT_EQ(invented, 0);
  EXPECT_EQ(missed, 0);
  EXPECT_GE(claimed, 5000);
  EXPECT_GE(passed, 10000);
}

/* The slow path against integer powers, which the format holds exactly, and in two
 * identities.  x^a x^b = x^(a + b) is blind to an error of log x, which is the same in
 * all three.  m^(2y) = (m^2)^y is not: for m next to sqrt 2, where the series of the
 * logarithm is slowest, m^2 is next to 2, where it is over at once.  Both are allowed
 * a power of two times the bound that covers their two or three evaluations. */
TEST(CorrectRounding, PowSlowPathMeetsItsBound) {
  uint64_t s = 0xcbbb9d5dc1059ed8ull;
  int wrong_powers = 0, wrong_sums = 0, wrong_squares = 0;
  for (int i = 0; i < 3000; ++i) {
    unsigned n = 1 + static_cast<unsigned>(Next(&s) % 9);
    /* 28 bits: n of them fit in 256.  A third of them next to sqrt 2, where the series is slowest. */
    uint64_t m = i % 3 == 0 ? 0xb504f33u - Next(&s) % 64 : 0x8000001u + Next(&s) % 0x7fffffeu;
    /* n log x up to 708, of either sign */
    int range = 1020 / static_cast<int>(n);
    int e = i % 2 == 0 ? range - 1 - static_cast<int>(Next(&s) % 4) : static_cast<int>(Next(&s) % static_cast<uint64_t>(range));
    e = (i % 4 < 2 ? e : -e) - 27;
    rmp exact = rm_uint(1);
    for (unsigned j = 0; j < n; ++j) {
      exact = rm_mul(exact, rm_uint(m));
    }
    rmp got = gmath_cr_pow_mp(std::ldexp(static_cast<double>(m), e), n);
    exact = rm_scale(exact, e * static_cast<int>(n));
    wrong_powers += rm_cmp(MpAbs(rm_sub(got, exact)), rm_scale(exact, -GMATH_CR_POW_MP_ERROR)) > 0;
  }
  EXPECT_EQ(wrong_powers, 0);
  for (int i = 0; i < 2000; ++i) {
    double x, unused;
    PowArgument(&s, i, 1.0, &x, &unused);
    /* a and b are multiples of 2^-47 of the y that puts y log x at 350, so the sum is exact */
    int e;
    (void)std::frexp(350.0 / std::log(x), &e);
    double a = std::ldexp(static_cast<double>(1 + Next(&s) % (1ull << 46)), e - 47);
    double b = std::ldexp(static_cast<double>(1 + Next(&s) % (1ull << 46)), e - 47);
    if (i % 4 < 2) {
      a = -a;
      b = -b;
    }
    rmp product = rm_mul(gmath_cr_pow_mp(x, a), gmath_cr_pow_mp(x, b)), sum = gmath_cr_pow_mp(x, a + b);
    wrong_sums += rm_cmp(MpAbs(rm_sub(product, sum)), rm_scale(sum, 2 - GMATH_CR_POW_MP_ERROR)) > 0;
  }
  EXPECT_EQ(wrong_sums, 0);
  for (int i = 0; i < 1000; ++i) {
    /* 26 bits, so the square is exact, on both sides of sqrt 2 */
    double m = std::ldexp(static_cast<double>(0x2d413ccu + Next(&s) % 64 - 32), -25);
    double y = Uniform(&s, 300.0, 354.0) / std::log(m) / 2.0 * (i % 2 == 0 ? 1.0 : -1.0);
    rmp once = gmath_cr_pow_mp(m, 2.0 * y), squared = gmath_cr_pow_mp(m * m, y);
    wrong_squares += rm_cmp(MpAbs(rm_sub(once, squared)), rm_scale(once, 1 - GMATH_CR_POW_MP_ERROR)) > 0;
  }
  EXPECT_EQ(wrong_squares, 0);
}

int main(int argc, char ** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
