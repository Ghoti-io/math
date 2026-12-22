/**
 * @file
 *
 * gmath_decimal_round_fraction, gmath_decimal_round_significant and
 * gmath_radix_shortest against the committed corpora (decimal_digits.corpus,
 * radix_digits.corpus, written by tools/oracle/gen_corpus_numbers.py from exact
 * rationals), the cases ECMA-262 makes matter, and the round trip.
 *
 * Copyright 2026 by Corey Pennycuff
 */

#include "number_util.h"
#include "fp_controls.h"

#include <cmath>
#include <random>
#include <sstream>

#include "../../src/decimal/bignum.h"

using number_util::BitsOf;
using number_util::DoubleOf;

namespace {

/* "digits e exponent", with a sign: enough to compare two results. */
std::string Spell(const GMATH_DecimalDigits & d) {
  EXPECT_EQ(d.length, std::strlen(d.digits));
  return std::string(d.negative ? "-" : "") + d.digits + "e" + std::to_string(d.exponent);
}

std::string Spell(const GMATH_RadixDigits & d) {
  EXPECT_EQ(d.length, std::strlen(d.digits));
  return std::string(d.negative ? "-" : "") + d.digits + "e" + std::to_string(d.exponent);
}

std::string Fraction(double x, unsigned f, GMATH_DecimalTie tie = GMATH_DECIMAL_TIE_AWAY) {
  GMATH_DecimalDigits d;
  EXPECT_EQ(gmath_decimal_round_fraction(x, f, tie, &d), GMATH_OK);
  return Spell(d);
}

std::string Significant(double x, unsigned p, GMATH_DecimalTie tie = GMATH_DECIMAL_TIE_AWAY) {
  GMATH_DecimalDigits d;
  EXPECT_EQ(gmath_decimal_round_significant(x, p, tie, &d), GMATH_OK);
  return Spell(d);
}

std::string Radix(double x, unsigned radix) {
  GMATH_RadixDigits d;
  EXPECT_EQ(gmath_radix_shortest(x, radix, &d), GMATH_OK);
  return Spell(d);
}

/* Both corpora, spelled as the two functions above spell. */
size_t CheckDecimalCorpus() {
  size_t ties = 0;
  std::vector<std::string> lines = number_util::CorpusLines("decimal_digits");
  std::string previous;
  for (const std::string & line : lines) {
    std::istringstream in(line);
    char mode;
    unsigned count;
    int tie, negative, exponent;
    std::string bits, digits;
    if (!(in >> mode >> count >> tie >> bits >> negative >> digits >> exponent)) {
      ADD_FAILURE() << "bad line " << line;
      break;
    }
    double x = DoubleOf(std::stoull(bits, nullptr, 16));
    std::string want = std::string(negative ? "-" : "") + digits + "e" + std::to_string(exponent);
    GMATH_DecimalTie t = tie ? GMATH_DECIMAL_TIE_AWAY : GMATH_DECIMAL_TIE_EVEN;
    std::string got = mode == 'f' ? Fraction(x, count, t) : Significant(x, count, t);
    if (got != want) {
      ADD_FAILURE() << line << " gave " << got;
      break;
    }
    /* The two tie rules give two answers only on an exact halfway case. */
    if (tie == 1) {
      ties += want != previous;
    }
    previous = want;
  }
  EXPECT_GE(lines.size(), 5000u) << "decimal_digits.corpus is missing or short";
  return ties;
}

void CheckRadixCorpus() {
  std::vector<std::string> lines = number_util::CorpusLines("radix_digits");
  size_t per_radix[37] = {};
  for (const std::string & line : lines) {
    std::istringstream in(line);
    unsigned radix;
    int negative, exponent;
    std::string bits, digits;
    if (!(in >> radix >> bits >> negative >> digits >> exponent)) {
      ADD_FAILURE() << "bad line " << line;
      break;
    }
    double x = DoubleOf(std::stoull(bits, nullptr, 16));
    std::string want = std::string(negative ? "-" : "") + digits + "e" + std::to_string(exponent);
    std::string got = Radix(x, radix);
    if (got != want) {
      ADD_FAILURE() << line << " gave " << got;
      break;
    }
    per_radix[radix]++;
  }
  for (unsigned radix = 2; radix <= 36; radix++) {
    EXPECT_GE(per_radix[radix], 200u) << "radix " << radix;
  }
}

/* Whether digits * radix^exponent rounds to |x| (nonzero), by exact integers. */
bool RoundsTo(double x, unsigned radix, const GMATH_RadixDigits & d) {
  uint64_t u = BitsOf(x);
  unsigned biased = (unsigned) ((u >> 52) & 0x7ff);
  uint64_t frac = u & 0xfffffffffffffull;
  uint64_t m = biased == 0 ? frac : (frac | (1ull << 52));
  int f = (biased == 0 ? -1074 : (int) biased - 1075) - 2;
  gmath_big value, lower, upper;
  gmath_big_set_u64(&value, 0);
  for (size_t i = 0; i < d.length; i++) {
    char c = d.digits[i];
    EXPECT_TRUE(gmath_big_mul_add_u32(&value, radix, (uint32_t) (c <= '9' ? c - '0' : c - 'a' + 10)));
  }
  gmath_big_set_u64(&lower, 4 * m - ((frac == 0 && biased > 1) ? 1 : 2));
  gmath_big_set_u64(&upper, 4 * m + 2);
  for (int i = 0; i < d.exponent; i++) {
    EXPECT_TRUE(gmath_big_mul_add_u32(&value, radix, 0));
  }
  for (int i = 0; i < -d.exponent; i++) {
    EXPECT_TRUE(gmath_big_mul_add_u32(&lower, radix, 0));
    EXPECT_TRUE(gmath_big_mul_add_u32(&upper, radix, 0));
  }
  if (f >= 0) {
    EXPECT_TRUE(gmath_big_shl(&lower, (size_t) f));
    EXPECT_TRUE(gmath_big_shl(&upper, (size_t) f));
  } else {
    EXPECT_TRUE(gmath_big_shl(&value, (size_t) -f));
  }
  int lo = gmath_big_cmp(&value, &lower);
  int hi = gmath_big_cmp(&value, &upper);
  return (m & 1) == 0 ? (lo >= 0 && hi <= 0) : (lo > 0 && hi < 0);
}

} // namespace

TEST(DecimalDigits, CorpusEqualsTheOracle) {
  /* Enough lines must tell the two tie rules apart. */
  EXPECT_GE(CheckDecimalCorpus(), 300u);
}

TEST(DecimalDigits, TheCasesEcmaScriptReadersKnow) {
  /* 1.005 is below 1.005; 2.5 and 1.25 are exact halfway cases. */
  EXPECT_EQ(Fraction(1.005, 2), "100e-2");
  EXPECT_EQ(Fraction(2.5, 0), "3e0");
  EXPECT_EQ(Fraction(2.5, 0, GMATH_DECIMAL_TIE_EVEN), "2e0");
  EXPECT_EQ(Fraction(-1.25, 1), "-13e-1");
  EXPECT_EQ(Fraction(0.5, 0), "1e0");
  EXPECT_EQ(Fraction(0.5, 0, GMATH_DECIMAL_TIE_EVEN), "0e0");
  EXPECT_EQ(Fraction(1000000000000000128.0, 0), "1000000000000000128e0");
  EXPECT_EQ(Fraction(-1e-7, 2), "-0e-2");
  EXPECT_EQ(Fraction(-0.0, 3), "-0e-3");
  EXPECT_EQ(Significant(0.0, 4), "0000e-3");
  EXPECT_EQ(Significant(99.5, 2), "10e1");
  EXPECT_EQ(Significant(123.456, 4), "1235e-1");
  /* toExponential(100) is 101 significant digits. */
  EXPECT_EQ(Significant(1.0, 101).size(), 101u + std::strlen("e-100"));
}

TEST(DecimalDigits, TheLongestResultFits) {
  GMATH_DecimalDigits d;
  ASSERT_EQ(gmath_decimal_round_fraction(-1.7976931348623157e308, GMATH_DECIMAL_MAX_FRACTION,
                                         GMATH_DECIMAL_TIE_AWAY, &d),
            GMATH_OK);
  EXPECT_EQ(d.length, (size_t) GMATH_DECIMAL_FIXED_MAX_DIGITS);
  EXPECT_EQ(d.exponent, -100);
}

TEST(DecimalDigits, RefusesBadArgumentsAndWritesNothing) {
  GMATH_DecimalDigits d;
  std::memset(&d, 'x', sizeof d);
  GMATH_DecimalDigits before = d;
  GMATH_DecimalTie even = GMATH_DECIMAL_TIE_EVEN;
  EXPECT_EQ(gmath_decimal_round_fraction(INFINITY, 1, even, &d), GMATH_ERR_INVALID);
  EXPECT_EQ(gmath_decimal_round_fraction(NAN, 1, even, &d), GMATH_ERR_INVALID);
  EXPECT_EQ(gmath_decimal_round_fraction(1.0, 101, even, &d), GMATH_ERR_INVALID);
  EXPECT_EQ(gmath_decimal_round_fraction(1.0, 1, (GMATH_DecimalTie) 2, &d), GMATH_ERR_INVALID);
  EXPECT_EQ(gmath_decimal_round_fraction(1.0, 1, even, nullptr), GMATH_ERR_INVALID);
  EXPECT_EQ(gmath_decimal_round_significant(-INFINITY, 1, even, &d), GMATH_ERR_INVALID);
  EXPECT_EQ(gmath_decimal_round_significant(1.0, 0, even, &d), GMATH_ERR_INVALID);
  EXPECT_EQ(gmath_decimal_round_significant(1.0, 102, even, &d), GMATH_ERR_INVALID);
  EXPECT_EQ(gmath_decimal_round_significant(1.0, 1, (GMATH_DecimalTie) -1, &d), GMATH_ERR_INVALID);
  EXPECT_EQ(gmath_decimal_round_significant(1.0, 1, even, nullptr), GMATH_ERR_INVALID);
  EXPECT_EQ(std::memcmp(&d, &before, sizeof d), 0);
}

TEST(RadixShortest, CorpusEqualsTheOracle) { CheckRadixCorpus(); }

TEST(RadixShortest, TiesInAnOddRadixTakeTheEvenInteger) {
  /* 1.5 is 1.111... in radix 3 and 1.222... in radix 5, exactly midway between
   * s and s + 1 units at every length.  s is even when its digit sum is, which
   * in radix 5 is when its last digit is odd or it was raised. */
  for (unsigned radix : {3u, 5u, 7u, 35u}) {
    GMATH_RadixDigits d;
    ASSERT_EQ(gmath_radix_shortest(1.5, radix, &d), GMATH_OK);
    size_t sum = 0;
    for (size_t i = 0; i < d.length; i++) {
      char c = d.digits[i];
      sum += (size_t) (c <= '9' ? c - '0' : c - 'a' + 10);
    }
    EXPECT_EQ(sum % 2, 0u) << radix << " " << d.digits;
  }
  /* Below a power of two the lower neighbour is out of reach: no tie. */
  EXPECT_EQ(Radix(0.5, 3), "1111111111111111111111111111111112e-34");
  EXPECT_EQ(Radix(255.0, 16), "ffe0");
  EXPECT_EQ(Radix(-255.5, 16), "-ff8e-1");
  EXPECT_EQ(Radix(1152921504606846976.0, 2), "1e60");
  EXPECT_EQ(Radix(-0.0, 7), "-0e0");
  EXPECT_EQ(Radix(35.0, 36), "ze0");
}

TEST(RadixShortest, RandomDoublesRoundTrip) {
  std::mt19937_64 rng(5);
  size_t through_reader = 0;
  for (int i = 0; i < 60000; i++) {
    double x = DoubleOf(rng());
    if (!std::isfinite(x) || x == 0) {
      continue;
    }
    if (i % 3 == 0) { /* integers, which the radix reader takes */
      x = std::floor(std::fabs(x) < 1 ? x * 0x1p70 : x);
      if (!std::isfinite(x) || x == 0) {
        continue;
      }
    }
    unsigned radix = 2 + (unsigned) (rng() % 35);
    GMATH_RadixDigits d;
    ASSERT_EQ(gmath_radix_shortest(x, radix, &d), GMATH_OK);
    ASSERT_LE(d.length, (size_t) GMATH_RADIX_SHORTEST_MAX_DIGITS);
    ASSERT_TRUE(RoundsTo(x, radix, d)) << radix << " " << BitsOf(x) << " " << Spell(d);
    if (d.exponent >= 0) {
      std::string text = std::string(d.digits) + std::string((size_t) d.exponent, '0');
      double back = 0;
      ASSERT_EQ(gmath_radix_to_double(text.data(), text.size(), radix, &back, nullptr), GMATH_OK);
      ASSERT_EQ(BitsOf(back), BitsOf(std::fabs(x))) << radix << " " << text;
      through_reader++;
    }
  }
  EXPECT_GE(through_reader, 5000u);
}

TEST(RadixShortest, RadixTenIsTheShortestDecimal) {
  std::mt19937_64 rng(6);
  for (int i = 0; i < 100000; i++) {
    double x = DoubleOf(rng());
    if (!std::isfinite(x)) {
      continue;
    }
    GMATH_Decimal want;
    ASSERT_EQ(gmath_decimal_shortest(x, &want), GMATH_OK);
    ASSERT_EQ(Radix(x, 10), std::string(want.negative ? "-" : "") + want.digits + "e" +
                                std::to_string(want.exponent))
        << BitsOf(x);
  }
}

TEST(RadixShortest, RefusesBadArgumentsAndWritesNothing) {
  GMATH_RadixDigits d;
  std::memset(&d, 'x', sizeof d);
  GMATH_RadixDigits before = d;
  EXPECT_EQ(gmath_radix_shortest(1.0, 1, &d), GMATH_ERR_INVALID);
  EXPECT_EQ(gmath_radix_shortest(1.0, 37, &d), GMATH_ERR_INVALID);
  EXPECT_EQ(gmath_radix_shortest(INFINITY, 10, &d), GMATH_ERR_INVALID);
  EXPECT_EQ(gmath_radix_shortest(NAN, 10, &d), GMATH_ERR_INVALID);
  EXPECT_EQ(gmath_radix_shortest(1.0, 10, nullptr), GMATH_ERR_INVALID);
  EXPECT_EQ(std::memcmp(&d, &before, sizeof d), 0);
}

TEST(DigitsEnvironment, NoRoundingModeChangesADigitOrRaisesAnException) {
  const double values[] = {1.005, -2.5, 0.1, 1e300, 5e-324, 123456.789, 0.0};
  std::vector<std::string> want;
  for (int mode : number_util::kRoundingModes) {
    ASSERT_EQ(std::fesetround(mode), 0);
    std::feclearexcept(GMATH_TEST_EXCEPTIONS);
    std::vector<std::string> got;
    for (double x : values) {
      got.push_back(Fraction(x, 20));
      got.push_back(Significant(x, 7));
      got.push_back(Radix(x, 7));
    }
    int raised = std::fetestexcept(GMATH_TEST_EXCEPTIONS);
    std::fesetround(FE_TONEAREST);
    EXPECT_EQ(raised, 0);
    if (want.empty()) {
      want = got;
    }
    EXPECT_EQ(got, want);
  }
}

TEST(DigitsEnvironment, ACommaDecimalLocaleChangesNothing) {
  if (!number_util::CommaLocale()) {
    ASSERT_FALSE(number_util::CommaLocaleRequired()) << "no comma-decimal locale";
    GTEST_SKIP() << "no comma-decimal locale here; make check-number-locale makes one";
  }
  CheckDecimalCorpus();
  CheckRadixCorpus();
  std::setlocale(LC_ALL, "C");
}

int main(int argc, char ** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
