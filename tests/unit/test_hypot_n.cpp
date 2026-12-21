/**
 * @file
 *
 * gmath_hypot_init, gmath_hypot_add and gmath_hypot_result against
 * hypot-n.corpus (tools/oracle/gen_corpus_hypot_n.py: Python's exact integers),
 * in any order, and the special cases of Math.hypot.
 *
 * Copyright 2026 by Corey Pennycuff
 */

#include "number_util.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <random>
#include <sstream>

#include <ghoti.io/math/sum.h>

using number_util::BitsOf;
using number_util::DoubleOf;

namespace {

uint64_t Hypot(const std::vector<double> & values) {
  GMATH_Hypot h;
  EXPECT_EQ(gmath_hypot_init(&h), GMATH_OK);
  for (double v : values) {
    EXPECT_EQ(gmath_hypot_add(&h, v), GMATH_OK);
  }
  double out = 0;
  EXPECT_EQ(gmath_hypot_result(&h, &out), GMATH_OK);
  return BitsOf(out);
}

} // namespace

TEST(HypotN, MatchesExactIntegersInAnyOrder) {
  std::mt19937 rng(1);
  size_t cases = 0;
  for (const std::string & line : number_util::CorpusLines("hypot-n")) {
    std::istringstream in(line);
    std::string word;
    in >> word;
    uint64_t want = std::stoull(word, nullptr, 16);
    std::vector<double> values;
    while (in >> word) {
      values.push_back(DoubleOf(std::stoull(word, nullptr, 16)));
    }
    ASSERT_EQ(Hypot(values), want) << line;
    std::shuffle(values.begin(), values.end(), rng);
    ASSERT_EQ(Hypot(values), want) << "shuffled: " << line;
    cases++;
  }
  EXPECT_GE(cases, 1000u) << "hypot-n.corpus is missing or short";
}

TEST(HypotN, SpecialValuesAreThoseOfMathHypot) {
  const double inf = std::numeric_limits<double>::infinity();
  const double nan = std::numeric_limits<double>::quiet_NaN();
  EXPECT_EQ(Hypot({}), BitsOf(0.0));
  EXPECT_EQ(Hypot({-0.0, -0.0}), BitsOf(0.0));
  EXPECT_EQ(Hypot({nan, -inf, 1.0}), BitsOf(inf));
  EXPECT_EQ(Hypot({-inf}), BitsOf(inf));
  EXPECT_EQ(Hypot({1.0, nan}), UINT64_C(0x7FF8000000000000));
  EXPECT_EQ(Hypot({-nan}), UINT64_C(0x7FF8000000000000));
  EXPECT_EQ(Hypot({-3.0, 4.0}), BitsOf(5.0));
}

TEST(HypotN, RefusesNull) {
  GMATH_Hypot h{};
  double out = 7;
  EXPECT_EQ(gmath_hypot_init(nullptr), GMATH_ERR_INVALID);
  EXPECT_EQ(gmath_hypot_add(nullptr, 1.0), GMATH_ERR_INVALID);
  EXPECT_EQ(gmath_hypot_result(nullptr, &out), GMATH_ERR_INVALID);
  EXPECT_EQ(gmath_hypot_result(&h, nullptr), GMATH_ERR_INVALID);
  EXPECT_EQ(out, 7);
}

int main(int argc, char ** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
