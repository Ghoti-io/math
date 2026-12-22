/**
 * @file
 *
 * gmath_sum_init, gmath_sum_add and gmath_sum_result against sum.corpus
 * (tools/oracle/gen_corpus_numbers.py: exact rational summation), in any order,
 * with the carry propagation forced, and the special cases of Math.sumPrecise.
 *
 * Copyright 2026 by Corey Pennycuff
 */

#include "number_util.h"
#include "fp_controls.h"

#include <algorithm>
#include <cmath>
#include <random>
#include <sstream>

using number_util::BitsOf;
using number_util::DoubleOf;

namespace {

struct Case {
  uint64_t result;
  std::vector<double> values;
};

std::vector<Case> Cases() {
  std::vector<Case> cases;
  for (const std::string & line : number_util::CorpusLines("sum")) {
    std::istringstream in(line);
    std::string word;
    Case c;
    in >> word;
    c.result = std::stoull(word, nullptr, 16);
    while (in >> word) {
      c.values.push_back(DoubleOf(std::stoull(word, nullptr, 16)));
    }
    cases.push_back(c);
  }
  EXPECT_GE(cases.size(), 800u) << "sum.corpus is missing or short";
  return cases;
}

/* The sum of the values; with force, every addition ends in a propagation. */
uint64_t Sum(const std::vector<double> & values, bool force = false) {
  GMATH_Sum sum;
  EXPECT_EQ(gmath_sum_init(&sum), GMATH_OK);
  for (double v : values) {
    if (force) {
      sum.pending = (1u << 30) - 1;
    }
    EXPECT_EQ(gmath_sum_add(&sum, v), GMATH_OK);
    if (force && std::isfinite(v)) {
      EXPECT_EQ(sum.pending, 0u);
    }
  }
  double out = 0;
  EXPECT_EQ(gmath_sum_result(&sum, &out), GMATH_OK);
  return BitsOf(out);
}

size_t CheckCorpus(bool force) {
  size_t n = 0;
  for (const Case & c : Cases()) {
    uint64_t got = Sum(c.values, force);
    if (got != c.result) {
      ADD_FAILURE() << "case " << n << ": " << std::hex << got << ", not " << c.result;
      break;
    }
    n++;
  }
  return n;
}

} // namespace

TEST(Sum, CorpusEqualsTheOracle) { CheckCorpus(false); }

TEST(Sum, CorpusWithEveryAdditionPropagating) { CheckCorpus(true); }

TEST(Sum, TheOrderDoesNotMatter) {
  std::mt19937 rng(11);
  for (Case c : Cases()) {
    std::shuffle(c.values.begin(), c.values.end(), rng);
    ASSERT_EQ(Sum(c.values), c.result);
  }
}

TEST(Sum, AResultDoesNotEndTheSum) {
  GMATH_Sum sum = {};
  double out = 1;
  ASSERT_EQ(gmath_sum_result(&sum, &out), GMATH_OK); /* all zero bytes: empty */
  EXPECT_EQ(BitsOf(out), BitsOf(-0.0));
  gmath_sum_add(&sum, 1e308);
  gmath_sum_add(&sum, 1e308);
  ASSERT_EQ(gmath_sum_result(&sum, &out), GMATH_OK);
  EXPECT_EQ(out, INFINITY);
  GMATH_Sum copy = sum; /* no pointer: a copy is the same sum */
  gmath_sum_add(&copy, -1e308);
  ASSERT_EQ(gmath_sum_result(&copy, &out), GMATH_OK);
  EXPECT_EQ(out, 1e308);
  ASSERT_EQ(gmath_sum_result(&sum, &out), GMATH_OK);
  EXPECT_EQ(out, INFINITY);
}

TEST(Sum, ManyLargeValuesCancel) {
  GMATH_Sum sum = {};
  for (int i = 0; i < 200000; i++) {
    gmath_sum_add(&sum, 1.7976931348623157e308);
  }
  gmath_sum_add(&sum, 3.0);
  for (int i = 0; i < 200000; i++) {
    gmath_sum_add(&sum, -1.7976931348623157e308);
  }
  double out = 0;
  ASSERT_EQ(gmath_sum_result(&sum, &out), GMATH_OK);
  EXPECT_EQ(out, 3.0);
}

TEST(Sum, RefusesNull) {
  GMATH_Sum sum = {};
  double out = 7;
  EXPECT_EQ(gmath_sum_init(nullptr), GMATH_ERR_INVALID);
  EXPECT_EQ(gmath_sum_add(nullptr, 1.0), GMATH_ERR_INVALID);
  EXPECT_EQ(gmath_sum_result(nullptr, &out), GMATH_ERR_INVALID);
  EXPECT_EQ(gmath_sum_result(&sum, nullptr), GMATH_ERR_INVALID);
  EXPECT_EQ(out, 7);
}

TEST(SumEnvironment, NoRoundingModeChangesASumOrRaisesAnException) {
  std::vector<Case> cases = Cases();
  for (int mode : number_util::kRoundingModes) {
    ASSERT_EQ(std::fesetround(mode), 0);
    std::feclearexcept(GMATH_TEST_EXCEPTIONS);
    size_t wrong = 0;
    for (const Case & c : cases) {
      wrong += Sum(c.values) != c.result;
    }
    int raised = std::fetestexcept(GMATH_TEST_EXCEPTIONS);
    std::fesetround(FE_TONEAREST);
    EXPECT_EQ(wrong, 0u);
    EXPECT_EQ(raised, 0);
  }
}

TEST(SumEnvironment, ACommaDecimalLocaleChangesNothing) {
  if (!number_util::CommaLocale()) {
    ASSERT_FALSE(number_util::CommaLocaleRequired()) << "no comma-decimal locale";
    GTEST_SKIP() << "no comma-decimal locale here; make check-number-locale makes one";
  }
  CheckCorpus(false);
  std::setlocale(LC_ALL, "C");
}

int main(int argc, char ** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
