/**
 * @file
 *
 * gmath_atan2, gmath_exp, gmath_log, gmath_pow and gmath_hypot against the
 * multiple-precision oracle's committed corpus (tests/corpus, written by
 * tools/oracle/gen_corpus_elem.py), the special values of C99 Annex F one by
 * one, the exceptions, the exact results, and the symmetries.
 *
 * The corpus is required: a missing or short file fails, it is never skipped.
 * GMATH_TRIG_CORPUS_DIR points the test at another directory, which
 * `make check-oracle-fresh` uses for a sample drawn on the day; the committed
 * hash is checked only against the committed corpus.  (The variable has the
 * name testTrig gave it, and both tests read it.)
 *
 * Copyright 2026 by Corey Pennycuff
 */

#include "test_helpers.h"
#include "corpus_hash.h"
#include "fp_state_fixture.h"
#include <cerrno>

#include <cfenv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

namespace {

// The contract is 1 ulp (kContract).  The other bounds are what the functions
// measure plus a margin, so that a table entry or coefficient that is wrong by
// more than rounding, which is worse than that without being worse than 1, still
// shows.  (One that is wrong by a unit in the last place of a tail coefficient
// moves no result of the corpus by more than a rounding and is caught by the
// committed hash and the table tests instead; see tools/check-planted-elem.py.)
//
// All five are correctly rounded (0.5 ulp): testCorrect_rounding holds exp, log and pow to it bit
// for bit, testCorrect_rounding_inverse atan2 and testCorrect_rounding_roots hypot.  Measured, in
// ulp of the exact value, before atan2 and hypot were (story 4, 2026-10-18; the largest error of
// results of normal size, and on the next line that of results in the subnormal range, which were
// then rounded twice, once to 53 bits and once by the scaling):
//
//                                   atan2    exp      log      pow      hypot
//   committed corpus                0.5000   0.5000   0.5000   0.5000   0.5000
//     subnormal results             0.50     0.50     -        0.50     0.50
//   twelve `oracle.py fresh` samples (8,400 .. 10,500 entries each)
//                                   0.5000   0.5000   0.5000   0.5000   0.5000
//     subnormal results             0.50     0.50     -        0.50     0.50
//   150,000 random arguments in each of 4 to 6 distributions per function (seeds 1, 2, 77)
//                                   0.5000   0.5000   0.5000   0.5000   0.5000
//     subnormal results             -        0.50     -        0.50     0.75
//
// kTight is held on the committed corpus, 0.01 above its measured worst case; a sample drawn today may
// hold a new worst case a little above the old ones, so it is held to tight_fresh, 0.01 above the worst
// of all the samples.  Every bound is now 0.5: each function rounds once, subnormal results included.
// All of these are far below the contract.
constexpr double kContract = 1.0;

// tight, tight_fresh, sub: see the table above.
#define BOUNDS_ATAN2 {0.5, 0.5, 0.5}
#define BOUNDS_EXP {0.5, 0.5, 0.5}
#define BOUNDS_LOG {0.5, 0.5, 0.5}
#define BOUNDS_POW {0.5, 0.5, 0.5}
#define BOUNDS_HYPOT {0.5, 0.5, 0.5}

struct Bounds {
  double tight;        // the committed corpus, results of normal size
  double tight_fresh;  // a sample drawn on the day, and every other sample
  double sub;          // results that are subnormal (the scaling rounds a second time)
};

struct Entry {
  uint64_t a;
  uint64_t b;  // the second argument; 0 for the functions of one
  uint64_t r;
  double err;
};

double DoubleOf(uint64_t u) {
  double d;
  std::memcpy(&d, &u, sizeof d);
  return d;
}

uint64_t BitsOf(double d) {
  uint64_t u;
  std::memcpy(&u, &d, sizeof u);
  return u;
}

float FloatOf(uint32_t u) {
  float f;
  std::memcpy(&f, &u, sizeof f);
  return f;
}

const uint64_t kQNaN = 0x7ff8000000000000ull;
const double kInf = std::numeric_limits<double>::infinity();
const double kNaN = std::numeric_limits<double>::quiet_NaN();

std::string CorpusDir(bool * committed) {
  const char * env = std::getenv("GMATH_TRIG_CORPUS_DIR");
  *committed = !(env && *env);
  return *committed ? "tests/corpus" : env;
}

std::vector<Entry> Load(const std::string & dir, const char * fn, int arity) {
  std::vector<Entry> out;
  std::ifstream in(dir + "/" + fn + ".corpus");
  std::string line;
  while (std::getline(in, line)) {
    if (line.empty() || line[0] == '#') {
      continue;
    }
    unsigned long long a, b = 0, r;
    unsigned e;
    int got = arity == 1 ? std::sscanf(line.c_str(), "%llx %llx %x", &a, &r, &e)
                         : std::sscanf(line.c_str(), "%llx %llx %llx %x", &a, &b, &r, &e);
    if (got != arity + 2) {
      ADD_FAILURE() << "bad corpus line in " << fn << ": " << line;
      continue;
    }
    out.push_back({a, b, r, static_cast<double>(FloatOf(e))});
  }
  return out;
}

// |y - exact| in units of ulp(exact), given the corpus entry; infinity for a
// result that is not a number where one is expected, or the reverse.  An
// expected infinity or zero must be matched exactly (sign included).
double UlpError(double y, const Entry & e) {
  double r = DoubleOf(e.r);
  if (std::isnan(r)) {
    return (std::isnan(y) && BitsOf(y) == kQNaN) ? 0.0 : std::numeric_limits<double>::infinity();
  }
  if (std::isnan(y)) {
    return std::numeric_limits<double>::infinity();
  }
  if (r == 0.0 || std::isinf(r)) {
    return BitsOf(y) == e.r ? 0.0 : std::numeric_limits<double>::infinity();
  }
  if (std::isinf(y)) {
    return std::numeric_limits<double>::infinity();
  }
  int exp;
  double m = std::frexp(r, &exp);
  int ue = (exp - 1 < -1022 ? -1022 : exp - 1) - 52;
  // A power of two with the exact value below it: the spacing there is half.
  if (std::fabs(m) == 0.5 && exp - 1 > -1022 && (e.err < 0) == (r > 0)) {
    ue -= 1;
  }
  double u = std::ldexp(1.0, ue);
  return std::fabs((y - r) / u - e.err);
}

struct Fn {
  const char * name;
  int arity;
  double (*f1)(double);
  double (*f2)(double, double);
  Bounds bounds;
};

double Call(const Fn & f, const Entry & e) {
  return f.arity == 1 ? f.f1(DoubleOf(e.a)) : f.f2(DoubleOf(e.a), DoubleOf(e.b));
}

struct Stats {
  size_t entries = 0;
  double max_err = 0;
  double max_sub = 0;
  uint64_t max_a = 0, max_b = 0;
  size_t over = 0;
};

Stats Check(const Fn & f, const std::vector<Entry> & corpus) {
  Stats s;
  for (const Entry & e : corpus) {
    double y = Call(f, e);
    double err = UlpError(y, e);
    s.entries++;
    double r = DoubleOf(e.r);
    bool sub = r != 0.0 && std::isfinite(r) && std::fabs(r) < std::numeric_limits<double>::min();
    if (sub) {
      if (err > s.max_sub) {
        s.max_sub = err;
      }
    } else if (err > s.max_err) {
      s.max_err = err;
      s.max_a = e.a;
      s.max_b = e.b;
    }
    if (err > kContract) {
      if (++s.over <= 5) {
        ADD_FAILURE() << f.name << "(" << std::hexfloat << DoubleOf(e.a) << (f.arity == 2 ? ", " : "")
                      << (f.arity == 2 ? DoubleOf(e.b) : 0.0) << ") = " << y << " is " << std::defaultfloat << err
                      << " ulp from the exact value; the correctly rounded result is " << std::hexfloat << r;
      }
    }
  }
  std::printf("  %s: %zu corpus entries, max error %.4f ulp (a = %a, b = %a), subnormal results %.4f\n", f.name,
      s.entries, s.max_err, DoubleOf(s.max_a), DoubleOf(s.max_b), s.max_sub);
  return s;
}

size_t MinEntries() {
  const char * env = std::getenv("GMATH_TRIG_MIN_ENTRIES");
  return env && *env ? std::strtoul(env, nullptr, 10) : 1000;
}

// The `fn NAME HASH COUNT` line of tests/corpus/trig.hash.
bool CommittedHash(const char * name, unsigned long long * hash, unsigned long long * count) {
  std::ifstream in("tests/corpus/trig.hash");
  std::string line;
  while (std::getline(in, line)) {
    if (line.empty() || line[0] == '#') {
      continue;
    }
    std::istringstream ls(line);
    std::string key, fname;
    ls >> key >> fname;
    if (key == "fn" && fname == name) {
      ls >> std::hex >> *hash >> std::dec >> *count;
      return true;
    }
  }
  return false;
}

}  // namespace

namespace {

const Fn kFns[] = {
  {"atan2", 2, nullptr, gmath_atan2, BOUNDS_ATAN2},
  {"exp", 1, gmath_exp, nullptr, BOUNDS_EXP},
  {"log", 1, gmath_log, nullptr, BOUNDS_LOG},
  {"pow", 2, nullptr, gmath_pow, BOUNDS_POW},
  {"hypot", 2, nullptr, gmath_hypot, BOUNDS_HYPOT},
};

}  // namespace

TEST(Elementary, CorpusIsWithinOneUlp) {
  bool committed;
  std::string dir = CorpusDir(&committed);
  for (const Fn & f : kFns) {
    std::vector<Entry> corpus = Load(dir, f.name, f.arity);
    ASSERT_GE(corpus.size(), MinEntries()) << dir << "/" << f.name << ".corpus is missing or short";
    Stats s = Check(f, corpus);
    EXPECT_EQ(s.over, 0u) << f.name;
    EXPECT_LE(s.max_err, committed ? f.bounds.tight : f.bounds.tight_fresh)
        << f.name << " is within the contract but no longer as accurate as it was";
    EXPECT_LE(s.max_sub, f.bounds.sub) << f.name << ": results in the subnormal range";
    if (committed) {
      uint64_t hash = GMATH_FNV_BASIS;
      for (const Entry & e : corpus) {
        hash = gmath_fnv_double(hash, Call(f, e));
      }
      unsigned long long want_hash = 0, want_count = 0;
      ASSERT_TRUE(CommittedHash(f.name, &want_hash, &want_count)) << "tests/corpus/trig.hash has no line for " << f.name;
      ASSERT_NE(want_count, 0u) << "tests/corpus/trig.hash is missing or empty";
      EXPECT_EQ(corpus.size(), want_count) << f.name;
      EXPECT_EQ(hash, want_hash) << "the results of " << f.name << " over the committed corpus changed";
    }
  }
}

namespace {

::testing::AssertionResult SameBits(double got, double want) {
  if (BitsOf(got) == BitsOf(want)) {
    return ::testing::AssertionSuccess();
  }
  return ::testing::AssertionFailure() << std::hexfloat << "got " << got << " (0x" << std::hex << BitsOf(got)
                                       << "), want " << std::hexfloat << want << " (0x" << std::hex << BitsOf(want) << ")";
}

#define EXPECT_BITS(got, want) EXPECT_TRUE(SameBits((got), (want)))

const double kPi = 0x1.921fb54442d18p+1;
const double kPi2 = 0x1.921fb54442d18p+0;
const double kPi4 = 0x1.921fb54442d18p-1;
const double k3Pi4 = 0x1.2d97c7f3321d2p+1;
const double kMin = std::numeric_limits<double>::min();
const double kMax = std::numeric_limits<double>::max();
const double kDenorm = std::numeric_limits<double>::denorm_min();

struct Flags {
  Flags() { std::feclearexcept(GMATH_TEST_EXCEPTIONS); }
  bool Raised(int f) const { return std::fetestexcept(f) != 0; }
};

}  // namespace

TEST(Elementary, Atan2QuadrantsAndSignedZeros) {
  // C99 F.9.1.4, row by row.
  EXPECT_BITS(gmath_atan2(0.0, 0.0), 0.0);
  EXPECT_BITS(gmath_atan2(-0.0, 0.0), -0.0);
  EXPECT_BITS(gmath_atan2(0.0, -0.0), kPi);
  EXPECT_BITS(gmath_atan2(-0.0, -0.0), -kPi);
  EXPECT_BITS(gmath_atan2(0.0, 1.0), 0.0);
  EXPECT_BITS(gmath_atan2(-0.0, 1.0), -0.0);
  EXPECT_BITS(gmath_atan2(0.0, -1.0), kPi);
  EXPECT_BITS(gmath_atan2(-0.0, -1.0), -kPi);
  EXPECT_BITS(gmath_atan2(0.0, kDenorm), 0.0);
  EXPECT_BITS(gmath_atan2(-0.0, -kDenorm), -kPi);
  EXPECT_BITS(gmath_atan2(1.0, 0.0), kPi2);
  EXPECT_BITS(gmath_atan2(1.0, -0.0), kPi2);
  EXPECT_BITS(gmath_atan2(-1.0, 0.0), -kPi2);
  EXPECT_BITS(gmath_atan2(-1.0, -0.0), -kPi2);
  EXPECT_BITS(gmath_atan2(kDenorm, 0.0), kPi2);
  EXPECT_BITS(gmath_atan2(1.0, kInf), 0.0);
  EXPECT_BITS(gmath_atan2(-1.0, kInf), -0.0);
  EXPECT_BITS(gmath_atan2(1.0, -kInf), kPi);
  EXPECT_BITS(gmath_atan2(-1.0, -kInf), -kPi);
  EXPECT_BITS(gmath_atan2(kInf, 1.0), kPi2);
  EXPECT_BITS(gmath_atan2(-kInf, 1.0), -kPi2);
  EXPECT_BITS(gmath_atan2(kInf, -1.0), kPi2);
  EXPECT_BITS(gmath_atan2(kInf, 0.0), kPi2);
  EXPECT_BITS(gmath_atan2(kInf, kInf), kPi4);
  EXPECT_BITS(gmath_atan2(-kInf, kInf), -kPi4);
  EXPECT_BITS(gmath_atan2(kInf, -kInf), k3Pi4);
  EXPECT_BITS(gmath_atan2(-kInf, -kInf), -k3Pi4);
  // The four quadrants of the unit diagonal.
  EXPECT_BITS(gmath_atan2(1.0, 1.0), kPi4);
  EXPECT_BITS(gmath_atan2(1.0, -1.0), k3Pi4);
  EXPECT_BITS(gmath_atan2(-1.0, -1.0), -k3Pi4);
  EXPECT_BITS(gmath_atan2(-1.0, 1.0), -kPi4);
  // Extreme ratios: past the range of the doubles, the angle is the axis (or the
  // axis less a zero's worth).
  EXPECT_BITS(gmath_atan2(kDenorm, kMax), 0.0);
  EXPECT_BITS(gmath_atan2(-kDenorm, kMax), -0.0);
  EXPECT_BITS(gmath_atan2(kDenorm, -kMax), kPi);
  EXPECT_BITS(gmath_atan2(kMax, kDenorm), kPi2);
  EXPECT_BITS(gmath_atan2(-kMax, -kDenorm), -kPi2);
  EXPECT_BITS(gmath_atan2(kDenorm, kDenorm), kPi4);
  EXPECT_BITS(gmath_atan2(kDenorm, 1.0), kDenorm);
  EXPECT_BITS(gmath_atan2(-kDenorm, 1.0), -kDenorm);
  EXPECT_BITS(gmath_atan2(kMax, kMax), kPi4);
  EXPECT_BITS(gmath_atan2(kMin, kMin), kPi4);
  EXPECT_BITS(gmath_atan2(1e-300, 1e300), 0.0);
  EXPECT_BITS(gmath_atan2(1e300, 1e-300), kPi2);
  // NaN in either argument.
  EXPECT_BITS(gmath_atan2(kNaN, 1.0), DoubleOf(kQNaN));
  EXPECT_BITS(gmath_atan2(1.0, kNaN), DoubleOf(kQNaN));
  EXPECT_BITS(gmath_atan2(kNaN, kNaN), DoubleOf(kQNaN));
  EXPECT_BITS(gmath_atan2(kInf, kNaN), DoubleOf(kQNaN));
  EXPECT_BITS(gmath_atan2(DoubleOf(0xfff8000000000123ull), 0.0), DoubleOf(kQNaN));
  EXPECT_BITS(gmath_atan2(0.0, DoubleOf(0x7ff0000000000001ull)), DoubleOf(kQNaN));
}

TEST(Elementary, Atan2IsOddInYAndTheMirrorAcrossTheAxes) {
  uint64_t s = 0x2545f4914f6cdd1dull;
  for (int i = 0; i < 20000; i++) {
    s = s * 6364136223846793005ull + 1442695040888963407ull;
    uint64_t t = s * 0x9e3779b97f4a7c15ull;
    double y = DoubleOf(s & 0x7fffffffffffffffull);
    double x = DoubleOf(t & 0x7fffffffffffffffull);
    if (!std::isfinite(x) || !std::isfinite(y)) {
      continue;
    }
    double a = gmath_atan2(y, x);
    EXPECT_BITS(gmath_atan2(-y, x), -a);
    EXPECT_BITS(gmath_atan2(-y, -x), -gmath_atan2(y, -x));
    // atan2(y, x) + atan2(y, -x) is pi to rounding, so the reflection is the table's, not a drift.
    EXPECT_NEAR(a + gmath_atan2(y, -x), kPi, 6e-16) << std::hexfloat << y << " " << x;
    // Within the first quadrant atan2(y, x) + atan2(x, y) = pi/2.
    EXPECT_NEAR(a + gmath_atan2(x, y), kPi2, 3e-16) << std::hexfloat << y << " " << x;
  }
}

TEST(Elementary, ExpSpecialValuesOverflowUnderflowAndSubnormals) {
  EXPECT_BITS(gmath_exp(0.0), 1.0);
  EXPECT_BITS(gmath_exp(-0.0), 1.0);
  EXPECT_BITS(gmath_exp(kInf), kInf);
  EXPECT_BITS(gmath_exp(-kInf), 0.0);
  EXPECT_BITS(gmath_exp(kNaN), DoubleOf(kQNaN));
  EXPECT_BITS(gmath_exp(DoubleOf(0x7ff0000000000001ull)), DoubleOf(kQNaN));
  EXPECT_BITS(gmath_exp(DoubleOf(0xfff8000000000042ull)), DoubleOf(kQNaN));
  // exp 1 is e, correctly rounded here (the result is a quarter of an ulp from the double).
  EXPECT_NEAR(gmath_exp(1.0), 2.718281828459045, 1e-15);
  EXPECT_BITS(gmath_exp(kDenorm), 1.0);
  EXPECT_BITS(gmath_exp(-kDenorm), 1.0);
  EXPECT_BITS(gmath_exp(0x1p-54), 1.0);
  EXPECT_BITS(gmath_exp(-0x1p-54), 1.0);
  EXPECT_BITS(gmath_exp(0x1p-52), 1.0 + 0x1p-52);
  // The overflow threshold: the largest x with a finite result, and the next double.
  const double over = 0x1.62e42fefa39efp+9;
  EXPECT_TRUE(std::isfinite(gmath_exp(over)));
  EXPECT_GT(gmath_exp(over), 1.79769e308);
  EXPECT_BITS(gmath_exp(std::nextafter(over, kInf)), kInf);
  EXPECT_BITS(gmath_exp(710.0), kInf);
  EXPECT_BITS(gmath_exp(1e300), kInf);
  EXPECT_BITS(gmath_exp(kMax), kInf);
  // The underflow threshold: the least x with a result above zero, and the double below it.
  const double under = -0x1.74910d52d3051p+9;
  EXPECT_BITS(gmath_exp(under), kDenorm);
  EXPECT_BITS(gmath_exp(std::nextafter(under, -kInf)), 0.0);
  EXPECT_BITS(gmath_exp(-746.0), 0.0);
  EXPECT_BITS(gmath_exp(-1e300), 0.0);
  EXPECT_BITS(gmath_exp(-kMax), 0.0);
  // The boundary of the normals: ln(2^-1022) is -708.396418532264; below it the result is subnormal.
  EXPECT_GE(gmath_exp(-708.39), kMin);
  EXPECT_LT(gmath_exp(-708.4), kMin);
  EXPECT_GT(gmath_exp(-708.4), 0.0);
  EXPECT_LT(gmath_exp(-720.0), kMin);
  EXPECT_GT(gmath_exp(-744.0), 0.0);
  // Monotone through the subnormals.
  double prev = gmath_exp(-708.0);
  for (double x = -708.0; x > -745.2; x -= 0.01) {
    double y = gmath_exp(x);
    EXPECT_LE(y, prev) << x;
    prev = y;
  }
}

TEST(Elementary, ExpExceptions) {
  for (double x : {709.8, 710.0, 711.0, 1000.0, 1e300, kMax}) {
    Flags f;
    volatile double y = gmath_exp(x);
    (void)y;
    EXPECT_TRUE(f.Raised(FE_OVERFLOW)) << x;
    EXPECT_TRUE(f.Raised(FE_INEXACT)) << x;
  }
  for (double x : {-745.2, -746.0, -747.0, -1000.0, -1e300, -kMax}) {
    Flags f;
    volatile double y = gmath_exp(x);
    (void)y;
    EXPECT_TRUE(f.Raised(FE_UNDERFLOW)) << x;
    EXPECT_TRUE(f.Raised(FE_INEXACT)) << x;
  }
  {
    Flags f;
    volatile double y = gmath_exp(-740.0);
    (void)y;
    EXPECT_TRUE(f.Raised(FE_UNDERFLOW));
  }
  {
    Flags f;
    volatile double y = gmath_exp(1.0);
    (void)y;
    EXPECT_FALSE(f.Raised(FE_OVERFLOW));
    EXPECT_FALSE(f.Raised(FE_UNDERFLOW));
    EXPECT_FALSE(f.Raised(FE_DIVBYZERO));
    EXPECT_FALSE(f.Raised(FE_INVALID));
  }
  {
    Flags f;
    volatile double y = gmath_exp(kInf);
    (void)y;
    EXPECT_FALSE(f.Raised(FE_OVERFLOW));
    EXPECT_FALSE(f.Raised(FE_INVALID));
  }
  {
    Flags f;
    volatile double y = gmath_exp(0.0);
    (void)y;
    EXPECT_FALSE(f.Raised(FE_INEXACT));
  }
  {
    Flags f;
    volatile double y = gmath_exp(DoubleOf(0x7ff0000000000001ull));
    (void)y;
    EXPECT_TRUE(f.Raised(FE_INVALID));
  }
}

TEST(Elementary, LogSpecialValuesAndExceptions) {
  EXPECT_BITS(gmath_log(1.0), 0.0);
  EXPECT_BITS(gmath_log(0.0), -kInf);
  EXPECT_BITS(gmath_log(-0.0), -kInf);
  EXPECT_BITS(gmath_log(kInf), kInf);
  EXPECT_BITS(gmath_log(-kInf), DoubleOf(kQNaN));
  EXPECT_BITS(gmath_log(-1.0), DoubleOf(kQNaN));
  EXPECT_BITS(gmath_log(-kDenorm), DoubleOf(kQNaN));
  EXPECT_BITS(gmath_log(-kMax), DoubleOf(kQNaN));
  EXPECT_BITS(gmath_log(kNaN), DoubleOf(kQNaN));
  EXPECT_BITS(gmath_log(DoubleOf(0xfff8000000000042ull)), DoubleOf(kQNaN));
  {
    Flags f;
    volatile double y = gmath_log(0.0);
    (void)y;
    EXPECT_TRUE(f.Raised(FE_DIVBYZERO));
    EXPECT_FALSE(f.Raised(FE_INVALID));
  }
  {
    Flags f;
    volatile double y = gmath_log(-2.0);
    (void)y;
    EXPECT_TRUE(f.Raised(FE_INVALID));
    EXPECT_FALSE(f.Raised(FE_DIVBYZERO));
  }
  {
    Flags f;
    volatile double y = gmath_log(2.0);
    (void)y;
    EXPECT_FALSE(f.Raised(FE_INVALID));
    EXPECT_FALSE(f.Raised(FE_DIVBYZERO));
    EXPECT_FALSE(f.Raised(FE_OVERFLOW));
    EXPECT_FALSE(f.Raised(FE_UNDERFLOW));
  }
  // Subnormals and the extremes have ordinary logarithms.
  EXPECT_NEAR(gmath_log(kDenorm), -744.4400719213812, 1e-12);
  EXPECT_NEAR(gmath_log(kMax), 709.782712893384, 1e-12);
  EXPECT_NEAR(gmath_log(kMin), -708.3964185322641, 1e-12);
  // Near 1 the result keeps its relative accuracy: log(1 + 2^-52) is 2^-52 less a hair.
  EXPECT_BITS(gmath_log(1.0 + 0x1p-52), 0x1.fffffffffffffp-53);
  EXPECT_BITS(gmath_log(1.0 - 0x1p-53), -0x1p-53);
  EXPECT_LT(gmath_log(std::nextafter(1.0, 0.0)), 0.0);
  EXPECT_GT(gmath_log(std::nextafter(1.0, 2.0)), 0.0);
  // log of a power of two is k ln2 to 1 ulp, and exactly odd-symmetric.
  for (int k = -1074; k <= 1023; k++) {
    double x = std::ldexp(1.0, k);
    double y = gmath_log(x);
    if (k != 0) {
      EXPECT_NEAR(y / (k * 0.6931471805599453), 1.0, 4e-16) << k;
    }
    if (k > 0 && k <= 1022) {
      EXPECT_BITS(gmath_log(std::ldexp(1.0, -k)), -gmath_log(std::ldexp(1.0, k)));
    }
  }
}

TEST(Elementary, ExpAndLogAreInversesToAFewUlp) {
  uint64_t s = 0x9e3779b97f4a7c15ull;
  for (int i = 0; i < 20000; i++) {
    s = s * 6364136223846793005ull + 1442695040888963407ull;
    double x = (static_cast<double>(s >> 11) * 0x1p-53 * 2 - 1) * 700.0;
    double back = gmath_log(gmath_exp(x));
    EXPECT_NEAR(back, x, 4e-16 * std::fabs(x) + 4e-16) << x;
  }
}

TEST(Elementary, PowSpecialValues) {
  // C99 F.9.4.4, row by row.
  const double nan_ = DoubleOf(kQNaN);
  // pow(x, +-0) = 1 and pow(+1, y) = 1 for any x and y, a NaN included.
  for (double x : {0.0, -0.0, 1.0, -1.0, 2.0, -2.5, kInf, -kInf, kNaN, kMax, kDenorm}) {
    EXPECT_BITS(gmath_pow(x, 0.0), 1.0);
    EXPECT_BITS(gmath_pow(x, -0.0), 1.0);
  }
  for (double y : {0.0, -0.0, 1.0, -1.0, 2.5, -2.5, kInf, -kInf, kNaN, kMax, kDenorm}) {
    EXPECT_BITS(gmath_pow(1.0, y), 1.0);
  }
  EXPECT_BITS(gmath_pow(-1.0, kInf), 1.0);
  EXPECT_BITS(gmath_pow(-1.0, -kInf), 1.0);
  EXPECT_BITS(gmath_pow(kNaN, 1.0), nan_);
  EXPECT_BITS(gmath_pow(2.0, kNaN), nan_);
  EXPECT_BITS(gmath_pow(kNaN, kNaN), nan_);
  EXPECT_BITS(gmath_pow(-1.0, kNaN), nan_);
  EXPECT_BITS(gmath_pow(kNaN, -1.0), nan_);
  // pow(+-0, y)
  EXPECT_BITS(gmath_pow(0.0, -1.0), kInf);
  EXPECT_BITS(gmath_pow(-0.0, -1.0), -kInf);
  EXPECT_BITS(gmath_pow(0.0, -3.0), kInf);
  EXPECT_BITS(gmath_pow(-0.0, -3.0), -kInf);
  EXPECT_BITS(gmath_pow(0.0, -2.0), kInf);
  EXPECT_BITS(gmath_pow(-0.0, -2.0), kInf);
  EXPECT_BITS(gmath_pow(0.0, -0.5), kInf);
  EXPECT_BITS(gmath_pow(-0.0, -0.5), kInf);
  EXPECT_BITS(gmath_pow(-0.0, -kInf), kInf);
  EXPECT_BITS(gmath_pow(0.0, -kInf), kInf);
  EXPECT_BITS(gmath_pow(0.0, 1.0), 0.0);
  EXPECT_BITS(gmath_pow(-0.0, 1.0), -0.0);
  EXPECT_BITS(gmath_pow(-0.0, 3.0), -0.0);
  EXPECT_BITS(gmath_pow(-0.0, 2.0), 0.0);
  EXPECT_BITS(gmath_pow(-0.0, 0.5), 0.0);
  EXPECT_BITS(gmath_pow(0.0, 2.0), 0.0);
  EXPECT_BITS(gmath_pow(-0.0, kInf), 0.0);
  EXPECT_BITS(gmath_pow(-0.0, 9007199254740991.0), -0.0);
  EXPECT_BITS(gmath_pow(-0.0, 9007199254740992.0), 0.0);
  EXPECT_BITS(gmath_pow(-0.0, -9007199254740991.0), -kInf);
  // pow(+-inf, y)
  EXPECT_BITS(gmath_pow(kInf, 1.0), kInf);
  EXPECT_BITS(gmath_pow(kInf, -1.0), 0.0);
  EXPECT_BITS(gmath_pow(kInf, kInf), kInf);
  EXPECT_BITS(gmath_pow(kInf, -kInf), 0.0);
  EXPECT_BITS(gmath_pow(-kInf, 3.0), -kInf);
  EXPECT_BITS(gmath_pow(-kInf, 2.0), kInf);
  EXPECT_BITS(gmath_pow(-kInf, 0.5), kInf);
  EXPECT_BITS(gmath_pow(-kInf, -3.0), -0.0);
  EXPECT_BITS(gmath_pow(-kInf, -2.0), 0.0);
  EXPECT_BITS(gmath_pow(-kInf, -0.5), 0.0);
  EXPECT_BITS(gmath_pow(-kInf, kInf), kInf);
  EXPECT_BITS(gmath_pow(-kInf, -kInf), 0.0);
  // pow(x, +-inf)
  EXPECT_BITS(gmath_pow(0.5, kInf), 0.0);
  EXPECT_BITS(gmath_pow(-0.5, kInf), 0.0);
  EXPECT_BITS(gmath_pow(2.0, kInf), kInf);
  EXPECT_BITS(gmath_pow(-2.0, kInf), kInf);
  EXPECT_BITS(gmath_pow(0.5, -kInf), kInf);
  EXPECT_BITS(gmath_pow(-0.5, -kInf), kInf);
  EXPECT_BITS(gmath_pow(2.0, -kInf), 0.0);
  EXPECT_BITS(gmath_pow(-2.0, -kInf), 0.0);
  EXPECT_BITS(gmath_pow(kDenorm, -kInf), kInf);
  EXPECT_BITS(gmath_pow(kMax, kInf), kInf);
  // a finite negative x and a finite non-integer y
  EXPECT_BITS(gmath_pow(-2.0, 0.5), nan_);
  EXPECT_BITS(gmath_pow(-2.0, -0.5), nan_);
  EXPECT_BITS(gmath_pow(-0.5, 1.5), nan_);
  EXPECT_BITS(gmath_pow(-kDenorm, 0.1), nan_);
  EXPECT_BITS(gmath_pow(-kMax, 1e-300), nan_);
  // a finite negative x and an integer y: the sign follows the parity, up to and past 2^53
  EXPECT_BITS(gmath_pow(-2.0, 3.0), -8.0);
  EXPECT_BITS(gmath_pow(-2.0, 2.0), 4.0);
  EXPECT_BITS(gmath_pow(-2.0, -3.0), -0.125);
  EXPECT_BITS(gmath_pow(-1.0, 9007199254740991.0), -1.0);
  EXPECT_BITS(gmath_pow(-1.0, 9007199254740992.0), 1.0);
  EXPECT_BITS(gmath_pow(-1.0, 1e300), 1.0);
  EXPECT_BITS(gmath_pow(-1.0, -9007199254740991.0), -1.0);
  EXPECT_BITS(gmath_pow(-1.0, 0.5), nan_);
  EXPECT_BITS(gmath_pow(-0.5, 9007199254740991.0), -0.0);
  EXPECT_BITS(gmath_pow(-0.5, 1e300), 0.0);
  EXPECT_BITS(gmath_pow(-2.0, 1e300), kInf);
  EXPECT_BITS(gmath_pow(-2.0, 1025.0), -kInf);
  EXPECT_BITS(gmath_pow(-2.0, 1024.0), kInf);
  EXPECT_BITS(gmath_pow(-2.0, -1075.0), -0.0);
  EXPECT_BITS(gmath_pow(-2.0, -1076.0), 0.0);
  // overflow, underflow and the subnormals
  EXPECT_BITS(gmath_pow(2.0, 1024.0), kInf);
  EXPECT_BITS(gmath_pow(2.0, 1023.0), 0x1p1023);
  EXPECT_BITS(gmath_pow(2.0, -1074.0), kDenorm);
  EXPECT_BITS(gmath_pow(2.0, -1075.0), 0.0);
  EXPECT_BITS(gmath_pow(2.0, -1022.0), kMin);
  EXPECT_NEAR(gmath_pow(10.0, 308.0) / 1e308, 1.0, 3e-16);
  EXPECT_BITS(gmath_pow(10.0, 309.0), kInf);
  EXPECT_BITS(gmath_pow(10.0, -323.0), 9.88131291682493e-324);
  EXPECT_BITS(gmath_pow(10.0, -400.0), 0.0);
  EXPECT_BITS(gmath_pow(kMax, 2.0), kInf);
  EXPECT_BITS(gmath_pow(kMax, 1.0), kMax);
  EXPECT_BITS(gmath_pow(kDenorm, 2.0), 0.0);
  EXPECT_BITS(gmath_pow(kDenorm, 0.5), 2.2227587494850775e-162);
  // huge exponents
  EXPECT_BITS(gmath_pow(1.0 + 0x1p-52, 1e300), kInf);
  EXPECT_BITS(gmath_pow(1.0 + 0x1p-52, -1e300), 0.0);
  EXPECT_BITS(gmath_pow(1.0 - 0x1p-53, 1e300), 0.0);
  EXPECT_BITS(gmath_pow(1.0 - 0x1p-53, -1e300), kInf);
  EXPECT_BITS(gmath_pow(0.5, kMax), 0.0);
  EXPECT_BITS(gmath_pow(2.0, kMax), kInf);
  EXPECT_BITS(gmath_pow(2.0, -kMax), 0.0);
  EXPECT_BITS(gmath_pow(1.5, 0x1p64), kInf);
  EXPECT_BITS(gmath_pow(0.75, 0x1p64), 0.0);
  // tiny exponents give 1
  EXPECT_BITS(gmath_pow(2.0, kDenorm), 1.0);
  EXPECT_BITS(gmath_pow(kMax, 0x1p-60), 1.0 + 3 * 0x1p-52);
}

TEST(Elementary, PowExceptions) {
  {
    Flags f;
    volatile double y = gmath_pow(0.0, -1.0);
    (void)y;
    EXPECT_TRUE(f.Raised(FE_DIVBYZERO));
  }
  {
    Flags f;
    volatile double y = gmath_pow(-0.0, -3.0);
    (void)y;
    EXPECT_TRUE(f.Raised(FE_DIVBYZERO));
  }
  {
    Flags f;
    volatile double y = gmath_pow(-2.0, 0.5);
    (void)y;
    EXPECT_TRUE(f.Raised(FE_INVALID));
  }
  {
    Flags f;
    volatile double y = gmath_pow(2.0, 1024.0);
    (void)y;
    EXPECT_TRUE(f.Raised(FE_OVERFLOW));
  }
  {
    Flags f;
    volatile double y = gmath_pow(2.0, -1076.0);
    (void)y;
    EXPECT_TRUE(f.Raised(FE_UNDERFLOW));
  }
  {
    Flags f;
    volatile double y = gmath_pow(1.0 + 0x1p-52, 1e300);
    (void)y;
    EXPECT_TRUE(f.Raised(FE_OVERFLOW));
  }
  // an exponent too large to multiply: the answer is the overflow or the underflow and nothing else
  for (double x : {0x1p-100, 0.5, 1e-100}) {
    Flags f;
    volatile double y = gmath_pow(x, kMax);
    (void)y;
    EXPECT_TRUE(f.Raised(FE_UNDERFLOW)) << x;
    EXPECT_FALSE(f.Raised(FE_OVERFLOW)) << x;
    EXPECT_FALSE(f.Raised(FE_INVALID)) << x;
  }
  for (double x : {0x1p100, 2.0, 1e100}) {
    Flags f;
    volatile double y = gmath_pow(x, kMax);
    (void)y;
    EXPECT_TRUE(f.Raised(FE_OVERFLOW)) << x;
    EXPECT_FALSE(f.Raised(FE_UNDERFLOW)) << x;
    EXPECT_FALSE(f.Raised(FE_INVALID)) << x;
  }
  {
    Flags f;
    volatile double y = gmath_pow(0.0, -kInf);
    (void)y;
    EXPECT_TRUE(f.Raised(FE_DIVBYZERO));
  }
  {
    Flags f;
    volatile double y = gmath_pow(-0.0, -kInf);
    (void)y;
    EXPECT_TRUE(f.Raised(FE_DIVBYZERO));
  }
  {
    Flags f;
    volatile double y = gmath_pow(1.0, kNaN);
    (void)y;
    EXPECT_FALSE(f.Raised(FE_INVALID));
  }
  {
    Flags f;
    volatile double y = gmath_pow(3.0, 2.0);
    (void)y;
    EXPECT_FALSE(f.Raised(FE_INVALID));
    EXPECT_FALSE(f.Raised(FE_DIVBYZERO));
    EXPECT_FALSE(f.Raised(FE_OVERFLOW));
    EXPECT_FALSE(f.Raised(FE_UNDERFLOW));
  }
  {
    Flags f;
    volatile double y = gmath_pow(0.0, 2.0);
    (void)y;
    EXPECT_FALSE(f.Raised(FE_DIVBYZERO));
  }
  // an exact subnormal result does not underflow, and an inexact one does
  struct Tiny {
    double x, y, result;
    bool underflow;
  };
  const Tiny tiny[] = {
      {2.0, -1074.0, kDenorm, false}, {0x1p-537, 2.0, kDenorm, false}, {0x3p-214, 5.0, 243 * 0x1p-1070, false},
      {0x9p-428, 2.5, 243 * 0x1p-1070, false}, {0x3p-215, 5.0, 122 * kDenorm, true} /* 121.5 */,
      {0x5p-215, 5.0, 1562 * kDenorm, true} /* 1562.5 */, {2.0, -1075.0, 0.0, true}, {2.0, -1074.5, kDenorm, true},
      {3.0, -660.0, 0.0 /* not compared */, true}};
  for (const Tiny & t : tiny) {
    Flags f;
    volatile double y = gmath_pow(t.x, t.y);
    bool underflow = f.Raised(FE_UNDERFLOW), inexact = f.Raised(FE_INEXACT);
    EXPECT_EQ(underflow, t.underflow) << t.x << " " << t.y;
    EXPECT_TRUE(inexact || !t.underflow) << t.x << " " << t.y;
    EXPECT_FALSE(f.Raised(FE_OVERFLOW));
    if (t.x != 3.0) {
      EXPECT_BITS(y, t.result);
    }
  }
  // a result that rounds to 1 is inexact, and does not underflow however small y is
  for (double small : {1e-300, -1e-300, kDenorm, 0x1p-66, -0x1p-64}) {
    Flags f;
    volatile double y = gmath_pow(3.0, small);
    bool underflow = f.Raised(FE_UNDERFLOW), inexact = f.Raised(FE_INEXACT);
    EXPECT_BITS(y, 1.0);
    EXPECT_TRUE(inexact);
    EXPECT_FALSE(underflow);
  }
}

TEST(Elementary, PowExactResultsAreExact) {
  // An exactly representable result must come back exactly.  Every shape of one is in
  // testCorrect_rounding (PowExactCasesAreFound).
  for (int k = -1074; k <= 1023; k++) {
    EXPECT_BITS(gmath_pow(2.0, k), std::ldexp(1.0, k));
    EXPECT_BITS(gmath_pow(0.5, -k), std::ldexp(1.0, k));
  }
  double p3 = 1.0;
  double p5 = 1.0;
  double p10 = 1.0;
  double p7 = 1.0;
  for (int k = 0; k <= 33; k++) {  // 3^33 < 2^53.2: exact up to 3^33
    if (k <= 33) {
      EXPECT_BITS(gmath_pow(3.0, k), p3) << k;
      EXPECT_BITS(gmath_pow(-3.0, k), (k & 1) ? -p3 : p3) << k;
    }
    if (k <= 22) {
      EXPECT_BITS(gmath_pow(5.0, k), p5) << k;
      EXPECT_BITS(gmath_pow(10.0, k), p10) << k;
    }
    if (k <= 18) {
      EXPECT_BITS(gmath_pow(7.0, k), p7) << k;
    }
    p3 *= 3.0;
    p5 *= 5.0;
    p10 *= 10.0;
    p7 *= 7.0;
  }
  // squares and other small powers of representable numbers
  uint64_t s = 0x2545f4914f6cdd1dull;
  for (int i = 0; i < 2000; i++) {
    s = s * 6364136223846793005ull + 1442695040888963407ull;
    double x = static_cast<double>((s >> 38) | 1);  // an odd integer below 2^26
    EXPECT_BITS(gmath_pow(x, 2.0), x * x) << x;
    EXPECT_BITS(gmath_pow(x, 1.0), x) << x;
    EXPECT_BITS(gmath_pow(x * x, 0.5), x) << x;
  }
  EXPECT_BITS(gmath_pow(1.5, 2.0), 2.25);
  EXPECT_BITS(gmath_pow(0.25, 0.5), 0.5);
  EXPECT_BITS(gmath_pow(4.0, 0.5), 2.0);
  EXPECT_BITS(gmath_pow(4.0, 1.5), 8.0);
  EXPECT_BITS(gmath_pow(1e10, 2.0), 1e20);
  EXPECT_BITS(gmath_pow(2.0, 0.5), 1.4142135623730951);
}

TEST(Elementary, HypotSpecialValues) {
  const double nan_ = DoubleOf(kQNaN);
  EXPECT_BITS(gmath_hypot(0.0, 0.0), 0.0);
  EXPECT_BITS(gmath_hypot(-0.0, -0.0), 0.0);
  EXPECT_BITS(gmath_hypot(-0.0, 0.0), 0.0);
  EXPECT_BITS(gmath_hypot(3.0, -0.0), 3.0);
  EXPECT_BITS(gmath_hypot(-0.0, -4.5), 4.5);
  EXPECT_BITS(gmath_hypot(kDenorm, 0.0), kDenorm);
  EXPECT_BITS(gmath_hypot(-kMax, 0.0), kMax);
  // infinity beats NaN, in either argument and with either sign
  for (double inf : {kInf, -kInf}) {
    for (double y : {0.0, -0.0, 1.0, -7.5, kMax, kDenorm, kInf, -kInf, kNaN, DoubleOf(0x7ff0000000000001ull),
             DoubleOf(0xfff8000000000042ull)}) {
      EXPECT_BITS(gmath_hypot(inf, y), kInf);
      EXPECT_BITS(gmath_hypot(y, inf), kInf);
    }
  }
  EXPECT_BITS(gmath_hypot(kNaN, 1.0), nan_);
  EXPECT_BITS(gmath_hypot(1.0, kNaN), nan_);
  EXPECT_BITS(gmath_hypot(kNaN, kNaN), nan_);
  EXPECT_BITS(gmath_hypot(kNaN, 0.0), nan_);
  EXPECT_BITS(gmath_hypot(DoubleOf(0xfff8000000000042ull), 3.0), nan_);
  // Pythagorean triples, scaled by powers of two, are exact.
  const int triples[][3] = {{3, 4, 5}, {5, 12, 13}, {8, 15, 17}, {7, 24, 25}, {20, 21, 29}, {9, 40, 41},
      {12, 35, 37}, {11, 60, 61}, {13, 84, 85}, {16, 63, 65}, {33, 56, 65}, {48, 55, 73}, {65, 72, 97}};
  for (const auto & t : triples) {
    for (int k = -1000; k <= 1000; k += 7) {
      double a = std::ldexp(t[0], k), b = std::ldexp(t[1], k), c = std::ldexp(t[2], k);
      EXPECT_BITS(gmath_hypot(a, b), c) << t[0] << "," << t[1] << " * 2^" << k;
      EXPECT_BITS(gmath_hypot(-b, a), c);
    }
    EXPECT_BITS(gmath_hypot(t[0] * 1e10, t[1] * 1e10), t[2] * 1e10) << t[0];
  }
  // overflow only when the result does not fit, and none spurious
  EXPECT_BITS(gmath_hypot(kMax, kMax), kInf);
  EXPECT_BITS(gmath_hypot(kMax, 1.0), kMax);
  EXPECT_BITS(gmath_hypot(kMax, 1e290), kMax);
  EXPECT_TRUE(std::isfinite(gmath_hypot(1e308, 1e308)));
  EXPECT_NEAR(gmath_hypot(1e308, 1e308) / 1.4142135623730951e308, 1.0, 2e-16);
  EXPECT_NEAR(gmath_hypot(kMax / 1.5, kMax / 1.5) / (kMax / 1.5 * 1.4142135623730951), 1.0, 2e-16);
  EXPECT_BITS(gmath_hypot(kMax * 0.75, kMax * 0.75), kInf);
  // and none of the underflow that squaring would give
  EXPECT_NEAR(gmath_hypot(1e-200, 1e-200) / 1.4142135623730951e-200, 1.0, 2e-16);
  EXPECT_NEAR(gmath_hypot(kMin, kMin) / (kMin * 1.4142135623730951), 1.0, 2e-16);
  EXPECT_BITS(gmath_hypot(kDenorm, kDenorm), kDenorm);
  EXPECT_BITS(gmath_hypot(kDenorm * 3, kDenorm * 4), kDenorm * 5);
  EXPECT_BITS(gmath_hypot(1e-300, 1e-310), 1e-300);
  {
    Flags f;
    volatile double y = gmath_hypot(1e-200, 1e-200);
    (void)y;
    EXPECT_FALSE(f.Raised(FE_UNDERFLOW));
    EXPECT_FALSE(f.Raised(FE_OVERFLOW));
  }
  {
    Flags f;
    volatile double y = gmath_hypot(1e200, 1e200);
    (void)y;
    EXPECT_FALSE(f.Raised(FE_OVERFLOW));
    EXPECT_FALSE(f.Raised(FE_UNDERFLOW));
  }
  {
    Flags f;
    volatile double y = gmath_hypot(kMax, kMax);
    (void)y;
    EXPECT_TRUE(f.Raised(FE_OVERFLOW));
  }
  {
    Flags f;
    volatile double y = gmath_hypot(kInf, kNaN);
    (void)y;
    EXPECT_FALSE(f.Raised(FE_INVALID));
  }
  // Correctly rounded, the exceptions are those of the result: an exact one raises
  // nothing, a larger leg returned across the exponent gap is inexact, and an
  // inexact subnormal result underflows.
  {
    Flags f;
    EXPECT_BITS(gmath_hypot(3.0, 4.0), 5.0);
    EXPECT_BITS(gmath_hypot(kDenorm * 3, kDenorm * 4), kDenorm * 5);
    EXPECT_BITS(gmath_hypot(0x1p-1030 * 20, 0x1p-1030 * 21), 0x1p-1030 * 29);
    EXPECT_FALSE(f.Raised(FE_INEXACT));
    EXPECT_FALSE(f.Raised(FE_UNDERFLOW));
  }
  {
    Flags f;
    EXPECT_BITS(gmath_hypot(1.0, 0x1p-28), 1.0);
    EXPECT_TRUE(f.Raised(FE_INEXACT));
    EXPECT_FALSE(f.Raised(FE_UNDERFLOW));
  }
  {
    Flags f;
    EXPECT_BITS(gmath_hypot(kDenorm, kDenorm), kDenorm);
    EXPECT_TRUE(f.Raised(FE_INEXACT));
    EXPECT_TRUE(f.Raised(FE_UNDERFLOW));
  }
  {
    Flags f;
    EXPECT_BITS(gmath_hypot(1.0, 1.0), 1.4142135623730951);
    EXPECT_TRUE(f.Raised(FE_INEXACT));
    EXPECT_FALSE(f.Raised(FE_UNDERFLOW));
    EXPECT_FALSE(f.Raised(FE_OVERFLOW));
  }
}

TEST(Elementary, HypotIsSymmetricInSignAndOrder) {
  uint64_t s = 0x2545f4914f6cdd1dull;
  for (int i = 0; i < 20000; i++) {
    s = s * 6364136223846793005ull + 1442695040888963407ull;
    uint64_t t = s * 0x9e3779b97f4a7c15ull;
    double x = DoubleOf(s & 0x7fffffffffffffffull);
    double y = DoubleOf(t & 0x7fffffffffffffffull);
    if (!std::isfinite(x) || !std::isfinite(y)) {
      continue;
    }
    double h = gmath_hypot(x, y);
    EXPECT_BITS(gmath_hypot(y, x), h);
    EXPECT_BITS(gmath_hypot(-x, y), h);
    EXPECT_BITS(gmath_hypot(x, -y), h);
    EXPECT_BITS(gmath_hypot(-x, -y), h);
    EXPECT_GE(h, std::fmax(x, y));
  }
}

TEST(Elementary, NonFiniteArgumentsGiveTheSameQuietNan) {
  const double inputs[] = {kNaN, DoubleOf(0xfff8000000000000ull), DoubleOf(0x7ff8000000000123ull),
      DoubleOf(0x7ff0000000000001ull), DoubleOf(0xfff0000000000007ull)};
  for (double x : inputs) {
    EXPECT_BITS(gmath_exp(x), DoubleOf(kQNaN));
    EXPECT_BITS(gmath_log(x), DoubleOf(kQNaN));
    EXPECT_BITS(gmath_atan2(x, 2.0), DoubleOf(kQNaN));
    EXPECT_BITS(gmath_atan2(2.0, x), DoubleOf(kQNaN));
    EXPECT_BITS(gmath_pow(x, 2.0), DoubleOf(kQNaN));
    EXPECT_BITS(gmath_pow(2.0, x), DoubleOf(kQNaN));
    EXPECT_BITS(gmath_hypot(x, 2.0), DoubleOf(kQNaN));
    EXPECT_BITS(gmath_hypot(2.0, x), DoubleOf(kQNaN));
  }
}


using gmath_test::FenvGuard;
using gmath_test::kStateFlags;
using gmath_test::StateProfile;

TEST(Elementary, PairedDispatchAndSlowExpPreserveCallerState) {
  FenvGuard saved;
  const uint64_t sn = UINT64_C(0x7ff0000000000001);
  const uint64_t qn = UINT64_C(0x7ff8000000000007);
  const uint64_t inf = UINT64_C(0x7ff0000000000000);
  struct Pair { bool power; uint64_t a, b, result; };
  const Pair pairs[] = {
      {true, sn, 0, BitsOf(1.0)}, {true, sn, UINT64_C(0x8000000000000000), BitsOf(1.0)},
      {true, BitsOf(1.0), sn, BitsOf(1.0)},
      {true, 0, sn, inf | UINT64_C(0x8000000000000)},
      {true, UINT64_C(0x8000000000000000), sn, inf | UINT64_C(0x8000000000000)},
      {true, sn, BitsOf(1.0), inf | UINT64_C(0x8000000000000)}, {true, qn, sn, inf | UINT64_C(0x8000000000000)},
      {true, sn, qn, inf | UINT64_C(0x8000000000000)},
      {false, inf, sn, inf}, {false, sn, inf, inf},
      {false, qn, sn, inf | UINT64_C(0x8000000000000)},
      {false, sn, qn, inf | UINT64_C(0x8000000000000)}};
  for (int mode : {FE_TONEAREST, FE_DOWNWARD, FE_UPWARD, FE_TOWARDZERO})
    for (unsigned profile = 0; profile < 3; ++profile) {
      ASSERT_EQ(std::fesetround(mode), 0);
      if (!StateProfile(profile)) continue;
      for (int seed : {0, FE_INVALID | FE_DIVBYZERO, FE_OVERFLOW | FE_UNDERFLOW, kStateFlags}) {
        for (const Pair &pair : pairs) {
          ASSERT_EQ(std::feclearexcept(kStateFlags), 0);
          ASSERT_EQ(std::feraiseexcept(seed), 0);
          int entry = std::fetestexcept(kStateFlags);
          uint64_t controls = gmath_test_controls();
          errno = E2BIG;
          double result = pair.power ? gmath_pow(DoubleOf(pair.a), DoubleOf(pair.b))
                                     : gmath_hypot(DoubleOf(pair.a), DoubleOf(pair.b));
          int returned_errno = errno;
          int flags = std::fetestexcept(kStateFlags);
          EXPECT_EQ(BitsOf(result), pair.result);
          EXPECT_EQ(returned_errno, E2BIG);
          EXPECT_EQ(flags & entry, entry);
          EXPECT_EQ(std::fegetround(), mode);
          EXPECT_EQ(gmath_test_controls(), controls);
        }
        for (double input : {-740.0, -1000.0, 1000.0, DoubleOf(sn)}) {
          ASSERT_EQ(std::feclearexcept(kStateFlags), 0);
          ASSERT_EQ(std::feraiseexcept(seed), 0);
          int entry = std::fetestexcept(kStateFlags);
          // These fixtures require exactly UF/IX, OF/IX or signaling invalid;
          // flushing changes result bits, not the documented exception class.
          int required = (BitsOf(input) & UINT64_C(0x7fffffffffffffff)) > inf
              ? FE_INVALID : input > 0 ? FE_OVERFLOW | FE_INEXACT
                                       : FE_UNDERFLOW | FE_INEXACT;
          uint64_t controls = gmath_test_controls();
          errno = E2BIG;
          volatile double result = gmath_exp(input);
          (void)result;
          int returned_errno = errno;
          int flags = std::fetestexcept(kStateFlags);
          EXPECT_EQ(returned_errno, E2BIG);
          EXPECT_EQ(flags & (required | entry), required | entry);
          EXPECT_EQ(flags & ~(required | entry), 0);
          EXPECT_EQ(std::fegetround(), mode);
          EXPECT_EQ(gmath_test_controls(), controls);
        }
      }
    }
}

// The guard the tests rely on: a control that outlives it changes what the next test measures.
TEST(Elementary, TheStateGuardRestoresEveryControl) {
  const uint64_t before = gmath_test_controls();
  for (unsigned profile = 0; profile < 3; ++profile) {
    {
      FenvGuard guard;
      ASSERT_EQ(std::fesetround(FE_UPWARD), 0);
      if (StateProfile(profile) && profile) {
        EXPECT_NE(gmath_test_controls(), before);
      }
    }
    EXPECT_EQ(gmath_test_controls(), before) << "profile " << profile;
    EXPECT_EQ(std::fegetround(), FE_TONEAREST);
  }
}

int main(int argc, char ** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}

// Ratio classification and reflected tails must not underflow merely because
// the inputs or an intermediate quotient are tiny. All expected normal bits
// are taken from the same exactly scaled ratio in the ordinary domain; the
// independent committed corpus separately checks the numerical kernel.
TEST(Elementary, Atan2RangeFlagsReflectFinalAngle) {
  struct Restore {
    fenv_t env;
    int error, status;
    Restore() : error(errno), status(fegetenv(&env)) {}
    ~Restore() { if (!status) fesetenv(&env); errno = error; }
  } restore;
  ASSERT_EQ(restore.status, 0);
  const int modes[] = {FE_TONEAREST, FE_DOWNWARD, FE_UPWARD, FE_TOWARDZERO};
  const int flag_bits[] = {FE_INVALID, FE_DIVBYZERO, FE_OVERFLOW, FE_UNDERFLOW, FE_INEXACT};
  struct Case { double y, x, normal_y, normal_x; };
  const Case cases[] = {
      {kDenorm, 2*kDenorm, 1.0, 2.0},
      {2*kDenorm, kDenorm, 2.0, 1.0},
      {kDenorm, kDenorm, 1.0, 1.0},
      {kMax, 2.0, 0x1p100, 1.0},
      {kMax, kDenorm, 0x1p100, 1.0},
      {kDenorm, kMax, 1.0, 0x1p100},
      {1023*kDenorm, 0x1p-1034, 1023.0, 0x1p40},
      {1024*kDenorm, 0x1p-1034, 1024.0, 0x1p40},
      {1025*kDenorm, 0x1p-1034, 1025.0, 0x1p40},
      {0x1p-61, 1.0, 0x1p-61, 1.0},
      {0x1.fffffffffffffp-61, 1.0, 0x1.fffffffffffffp-61, 1.0},
      {0x1p-60, 1.0, 0x1p-60, 1.0},
      {0x1.0000000000001p-60, 1.0, 0x1.0000000000001p-60, 1.0},
      {0x1.fffffffffffffp-31, 1.0, 0x1.fffffffffffffp-31, 1.0},
      {0x1p-30, 1.0, 0x1p-30, 1.0},
      {0x1.0000000000001p-30, 1.0, 0x1.0000000000001p-30, 1.0}};
  for (int mode : modes) {
    ASSERT_EQ(std::fesetround(mode), 0);
    if (mode == FE_TONEAREST) {
      // Independent nearest encodings: these ratios are far smaller than
      // either pi/2 or pi's distance from its rounding midpoint. For a direct
      // normal ratio, the cubic atan correction is far below half an ULP.
      for (double q : {0x1.fffffffffffffp-61, 0x1p-60, 0x1.0000000000001p-60})
        for (int sy : {-1, 1}) {
          double sign = sy < 0 ? -1.0 : 1.0;
          EXPECT_BITS(gmath_atan2(sign*q, 1.0), sign*q);
          EXPECT_BITS(gmath_atan2(sign*q, -1.0), sign*kPi);
          EXPECT_BITS(gmath_atan2(sign, q), sign*kPi2);
          EXPECT_BITS(gmath_atan2(sign, -q), sign*kPi2);
        }
    }
    for (const Case &c : cases) for (int sy : {-1, 1}) for (int sx : {-1, 1}) {
      // The extreme direct positive-x ratio has a genuinely tiny final angle,
      // so it belongs in the explicit underflow controls below.
      if (c.y == kDenorm && c.x == kMax && sx > 0) continue;
      double y = sy < 0 ? -c.y : c.y, x = sx < 0 ? -c.x : c.x;
      double ny = sy < 0 ? -c.normal_y : c.normal_y;
      double nx = sx < 0 ? -c.normal_x : c.normal_x;
      double expected = gmath_atan2(ny, nx);
      for (unsigned mask = 0; mask < 32; ++mask) {
        ASSERT_EQ(std::feclearexcept(GMATH_TEST_EXCEPTIONS), 0);
        int incoming = 0;
        for (unsigned bit = 0; bit < 5; ++bit) if (mask & (1u << bit)) incoming |= flag_bits[bit];
        ASSERT_EQ(std::feraiseexcept(incoming), 0);
        int seeded = std::fetestexcept(GMATH_TEST_EXCEPTIONS);
        uint64_t controls = gmath_test_controls();
        errno = 47;
        double result = gmath_atan2(y, x);
        int observed = std::fetestexcept(GMATH_TEST_EXCEPTIONS);
        EXPECT_BITS(result, expected);
        EXPECT_EQ(observed & seeded, seeded);
        if (c.y > c.x || sx < 0) { EXPECT_NE(observed & FE_INEXACT, 0); }
        EXPECT_EQ(observed & (FE_INVALID|FE_DIVBYZERO|FE_OVERFLOW|FE_UNDERFLOW),
            seeded & (FE_INVALID|FE_DIVBYZERO|FE_OVERFLOW|FE_UNDERFLOW));
        EXPECT_EQ(errno, 47);
        EXPECT_EQ(std::fegetround(), mode);
        EXPECT_EQ(gmath_test_controls(), controls);
      }
    }
    for (double y : {kDenorm, -kDenorm}) for (double x : {2.0, kMax}) {
      ASSERT_EQ(std::feclearexcept(GMATH_TEST_EXCEPTIONS), 0);
      double result = gmath_atan2(y, x);
      int flags = std::fetestexcept(FE_UNDERFLOW|FE_INEXACT);
      // Preserve the established quotient rounding and final sign attachment;
      // this is not a claim of general directed-mode angle accuracy.
      double magnitude = mode == FE_UPWARD ? kDenorm : 0.0;
      double expected = y < 0 ? -magnitude : magnitude;
      EXPECT_BITS(result, expected);
      EXPECT_EQ(flags, FE_UNDERFLOW|FE_INEXACT);
    }
  }
}
