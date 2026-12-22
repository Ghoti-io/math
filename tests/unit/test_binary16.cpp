/**
 * @file
 *
 * gmath_binary16_from_double and gmath_binary16_to_double: every binary16
 * value, every rounding boundary between two of them, and binary16.corpus
 * (tools/oracle/gen_corpus_numbers.py: exact rationals).
 *
 * Copyright 2026 by Corey Pennycuff
 */

#include "number_util.h"
#include "fp_controls.h"

#include <cmath>
#include <sstream>

using number_util::BitsOf;
using number_util::DoubleOf;

namespace {

/* The value of a finite binary16, from the format's definition.  0x7c00 counts
 * as 65536, the value rounding treats it as. */
double Value(unsigned h) {
  unsigned e = (h >> 10) & 0x1f;
  unsigned f = h & 0x3ff;
  double a = e == 0 ? std::ldexp((double) f, -24) : std::ldexp((double) (1024 + f), (int) e - 25);
  return (h & 0x8000) ? -a : a;
}

size_t CheckCorpus() {
  std::vector<std::string> lines = number_util::CorpusLines("binary16");
  size_t n = 0;
  for (const std::string & line : lines) {
    std::istringstream in(line);
    uint64_t bits;
    unsigned half;
    in >> std::hex >> bits >> half;
    unsigned got = gmath_binary16_from_double(DoubleOf(bits));
    if (got != half) {
      ADD_FAILURE() << line << " gave " << std::hex << got;
      break;
    }
    n++;
  }
  EXPECT_GE(lines.size(), 8000u) << "binary16.corpus is missing or short";
  return n;
}

} // namespace

TEST(Binary16, EveryValueWidensExactlyAndComesBack) {
  for (unsigned h = 0; h <= 0xffff; h++) {
    double d = gmath_binary16_to_double((uint16_t) h);
    if ((h & 0x7c00) != 0x7c00) {
      ASSERT_EQ(BitsOf(d), BitsOf(Value(h))) << std::hex << h;
      ASSERT_EQ(gmath_binary16_from_double(d), h) << std::hex << h;
    } else if ((h & 0x3ff) == 0) {
      ASSERT_EQ(d, (h & 0x8000) ? -INFINITY : INFINITY);
      ASSERT_EQ(gmath_binary16_from_double(d), h);
    } else {
      /* A NaN: the sign and payload, quiet. */
      uint64_t want = ((uint64_t) (h & 0x8000) << 48) | 0x7ff8000000000000ull |
                      ((uint64_t) (h & 0x3ff) << 42);
      ASSERT_EQ(BitsOf(d), want) << std::hex << h;
      ASSERT_EQ(gmath_binary16_from_double(d), h | 0x200) << std::hex << h;
    }
  }
}

TEST(Binary16, EveryRoundingBoundaryRoundsOnce) {
  for (unsigned h = 0; h < 0x7c00; h++) {
    double mid = (Value(h) + Value(h + 1)) / 2; /* exact in a double */
    unsigned even = (h & 1) == 0 ? h : h + 1;
    ASSERT_EQ(gmath_binary16_from_double(mid), even) << std::hex << h;
    ASSERT_EQ(gmath_binary16_from_double(std::nextafter(mid, 0.0)), h) << std::hex << h;
    ASSERT_EQ(gmath_binary16_from_double(std::nextafter(mid, INFINITY)), h + 1) << std::hex << h;
    ASSERT_EQ(gmath_binary16_from_double(-mid), even | 0x8000) << std::hex << h;
    ASSERT_EQ(gmath_binary16_from_double(-std::nextafter(mid, 0.0)), h | 0x8000) << std::hex << h;
    ASSERT_EQ(gmath_binary16_from_double(-std::nextafter(mid, INFINITY)), (h + 1) | 0x8000)
        << std::hex << h;
  }
}

TEST(Binary16, ItDoesNotRoundThroughFloat) {
  /* ECMA-262's own example for Math.f16round. */
  volatile double k = 1.00048828125000022204;
  EXPECT_EQ(gmath_binary16_to_double(gmath_binary16_from_double(k)), 1.0009765625);
  EXPECT_EQ(gmath_binary16_to_double(gmath_binary16_from_double((float) k)), 1.0);
}

TEST(Binary16, CorpusEqualsTheOracle) { CheckCorpus(); }

TEST(Binary16Environment, NoRoundingModeChangesAResultOrRaisesAnException) {
  for (int mode : number_util::kRoundingModes) {
    ASSERT_EQ(std::fesetround(mode), 0);
    std::feclearexcept(GMATH_TEST_EXCEPTIONS);
    volatile double x[] = {1.00048828125000022204, 65520.0, 1e-30, -3.141592653589793};
    unsigned got[4];
    for (int i = 0; i < 4; i++) {
      got[i] = gmath_binary16_from_double(x[i]);
    }
    int raised = std::fetestexcept(GMATH_TEST_EXCEPTIONS);
    std::fesetround(FE_TONEAREST);
    EXPECT_EQ(raised, 0);
    EXPECT_EQ(got[0], 0x3c01u);
    EXPECT_EQ(got[1], 0x7c00u);
    EXPECT_EQ(got[2], 0u);
    EXPECT_EQ(got[3], 0xc248u);
  }
}

TEST(Binary16Environment, ACommaDecimalLocaleChangesNothing) {
  if (!number_util::CommaLocale()) {
    ASSERT_FALSE(number_util::CommaLocaleRequired()) << "no comma-decimal locale";
    GTEST_SKIP() << "no comma-decimal locale here; make check-number-locale makes one";
  }
  CheckCorpus();
  std::setlocale(LC_ALL, "C");
}

int main(int argc, char ** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
