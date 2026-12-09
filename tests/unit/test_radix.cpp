/**
 * @file
 *
 * gmath_radix_to_double and gmath_radix_parse against the committed corpus
 * (tests/corpus/radix.corpus, written by tools/oracle/gen_corpus_radix.py from
 * Python's exact integers, rounded there with integer arithmetic and checked
 * against Python's own int-to-float conversion).  The values sit at and around
 * the midpoints between adjacent doubles in every radix from 2 to 36, so the
 * result must be the reference's bits and flags exactly.  The corpus is
 * required: a missing or short file fails, it is never skipped.
 * GMATH_RADIX_CORPUS_DIR points the test at another directory (a sample drawn
 * with a fresh seed by `make check-radix-corpus`).
 *
 * Copyright 2026 by Corey Pennycuff
 */

#include "test_helpers.h"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include <ghoti.io/math/decimal.h>

namespace {

uint64_t BitsOf(double d) {
  uint64_t u;
  std::memcpy(&u, &d, sizeof u);
  return u;
}

std::string CorpusDir() {
  const char * env = std::getenv("GMATH_RADIX_CORPUS_DIR");
  return env && *env ? env : "tests/corpus";
}

struct Row {
  unsigned radix;
  std::string text;
  uint64_t bits;
  unsigned flags;
};

std::vector<Row> ReadRows() {
  std::vector<Row> rows;
  std::ifstream in(CorpusDir() + "/radix.corpus");
  std::string line;
  while (std::getline(in, line)) {
    std::istringstream ss(line);
    Row r;
    std::string bits;
    if (!(ss >> r.radix >> r.text >> bits >> r.flags)) {
      ADD_FAILURE() << "bad corpus line: " << line.substr(0, 80);
      continue;
    }
    r.bits = std::stoull(bits, nullptr, 16);
    rows.push_back(r);
  }
  return rows;
}

} // namespace

TEST(RadixCorpus, EveryLiteralRoundsAsTheReference) {
  std::vector<Row> rows = ReadRows();
  ASSERT_GE(rows.size(), 20000u) << "the corpus " << CorpusDir()
                                 << "/radix.corpus is missing or short";
  size_t per_radix[37] = {};
  size_t inexact = 0, overflow = 0;
  for (const Row & r : rows) {
    SCOPED_TRACE(std::to_string(r.radix) + " " + r.text.substr(0, 60));
    double d = -1.0;
    unsigned flags = 99;
    ASSERT_EQ(gmath_radix_to_double(r.text.data(), r.text.size(), r.radix, &d, &flags),
              GMATH_OK);
    ASSERT_EQ(BitsOf(d), r.bits);
    ASSERT_EQ(flags, r.flags);
    /* The same text with something after it reads the same, and stops. */
    std::string more = r.text + (r.radix < 36 ? std::string(1, "0123456789abcdefghijklmnopqrstuvwxyz"[r.radix]) : std::string(".")) + "1";
    size_t consumed = 0;
    d = -1.0;
    flags = 99;
    ASSERT_EQ(gmath_radix_parse(more.data(), more.size(), r.radix, &d, &consumed, &flags),
              GMATH_OK);
    ASSERT_EQ(consumed, r.text.size());
    ASSERT_EQ(BitsOf(d), r.bits);
    ASSERT_EQ(flags, r.flags);
    per_radix[r.radix]++;
    inexact += (r.flags & GMATH_DECIMAL_INEXACT) != 0;
    overflow += (r.flags & GMATH_DECIMAL_OVERFLOW) != 0;
  }
  for (unsigned radix = 2; radix <= 36; radix++) {
    EXPECT_GE(per_radix[radix], 300u) << "radix " << radix;
  }
  /* The population reaches both sides of each kind of boundary. */
  EXPECT_GE(inexact, 1000u);
  EXPECT_GE(rows.size() - inexact, 1000u);
  EXPECT_GE(overflow, 100u);
}

TEST(Radix, RefusesWhatIsNotADigitOfTheRadix) {
  double d = 7.0;
  unsigned flags = 99;
  EXPECT_EQ(gmath_radix_to_double("12", 2, 2, &d, &flags), GMATH_ERR_INVALID);
  EXPECT_EQ(gmath_radix_to_double("8", 1, 8, &d, &flags), GMATH_ERR_INVALID);
  EXPECT_EQ(gmath_radix_to_double("g", 1, 16, &d, &flags), GMATH_ERR_INVALID);
  EXPECT_EQ(gmath_radix_to_double("1_0", 3, 16, &d, &flags), GMATH_ERR_INVALID);
  EXPECT_EQ(gmath_radix_to_double("-1", 2, 10, &d, &flags), GMATH_ERR_INVALID);
  EXPECT_EQ(gmath_radix_to_double(" 1", 2, 10, &d, &flags), GMATH_ERR_INVALID);
  EXPECT_EQ(gmath_radix_to_double("1", 0, 10, &d, &flags), GMATH_ERR_INVALID);
  EXPECT_EQ(gmath_radix_to_double(nullptr, 1, 10, &d, &flags), GMATH_ERR_INVALID);
  EXPECT_EQ(gmath_radix_to_double("1", 1, 1, &d, &flags), GMATH_ERR_INVALID);
  EXPECT_EQ(gmath_radix_to_double("1", 1, 37, &d, &flags), GMATH_ERR_INVALID);
  EXPECT_EQ(gmath_radix_to_double("1", 1, 10, nullptr, &flags), GMATH_ERR_INVALID);
  EXPECT_EQ(d, 7.0);
  EXPECT_EQ(flags, 99u);
  /* A bad digit after the value is already infinite is still refused. */
  std::string big = "1" + std::string(2000, '0') + "2";
  EXPECT_EQ(gmath_radix_to_double(big.data(), big.size(), 2, &d, &flags), GMATH_ERR_INVALID);
  EXPECT_EQ(d, 7.0);
}

TEST(Radix, ParseReadsTheLongestRunOfDigits) {
  double d = 7.0;
  size_t consumed = 99;
  unsigned flags = 99;
  EXPECT_EQ(gmath_radix_parse("0x1f", 4, 16, &d, &consumed, &flags), GMATH_OK);
  EXPECT_EQ(consumed, 1u); /* the "0"; the prefix is the caller's */
  EXPECT_EQ(d, 0.0);
  EXPECT_FALSE(std::signbit(d));
  EXPECT_EQ(gmath_radix_parse("1fZ", 3, 16, &d, &consumed, &flags), GMATH_OK);
  EXPECT_EQ(consumed, 2u);
  EXPECT_EQ(d, 31.0);
  EXPECT_EQ(gmath_radix_parse("Zz", 2, 36, &d, &consumed, &flags), GMATH_OK);
  EXPECT_EQ(d, 1295.0);
  EXPECT_EQ(flags, 0u);
  consumed = 99;
  d = 7.0;
  EXPECT_EQ(gmath_radix_parse("x1", 2, 16, &d, &consumed, &flags), GMATH_ERR_FORMAT);
  EXPECT_EQ(gmath_radix_parse("", 0, 16, &d, &consumed, &flags), GMATH_ERR_FORMAT);
  EXPECT_EQ(gmath_radix_parse(nullptr, 0, 16, &d, &consumed, &flags), GMATH_ERR_FORMAT);
  EXPECT_EQ(gmath_radix_parse(nullptr, 1, 16, &d, &consumed, &flags), GMATH_ERR_INVALID);
  EXPECT_EQ(gmath_radix_parse("1", 1, 37, &d, &consumed, &flags), GMATH_ERR_INVALID);
  EXPECT_EQ(gmath_radix_parse("1", 1, 10, nullptr, &consumed, &flags), GMATH_ERR_INVALID);
  EXPECT_EQ(consumed, 99u);
  EXPECT_EQ(d, 7.0);
  /* NULL consumed and flags are allowed */
  EXPECT_EQ(gmath_radix_parse("10", 2, 2, &d, nullptr, nullptr), GMATH_OK);
  EXPECT_EQ(d, 2.0);
}

/* What the corpus already holds, spelled out where a reader can check it. */
TEST(Radix, KnownValues) {
  double d;
  unsigned flags;
  /* 2^53 + 1 rounds to 2^53 (the tie goes to the even significand). */
  ASSERT_EQ(gmath_radix_to_double("20000000000001", 14, 16, &d, &flags), GMATH_OK);
  EXPECT_EQ(d, 9007199254740992.0);
  EXPECT_EQ(flags, GMATH_DECIMAL_INEXACT);
  /* 2^53 + 3 rounds up to 2^53 + 4. */
  ASSERT_EQ(gmath_radix_to_double("20000000000003", 14, 16, &d, &flags), GMATH_OK);
  EXPECT_EQ(d, 9007199254740996.0);
  /* The largest double, in hexadecimal, exactly. */
  std::string max = std::string(13, 'f') + "8" + std::string(242, '0');
  ASSERT_EQ(gmath_radix_to_double(max.data(), max.size(), 16, &d, &flags), GMATH_OK);
  EXPECT_EQ(d, 1.7976931348623157e308);
  EXPECT_EQ(flags, 0u);
  /* The midpoint above it, 2^1024 - 2^970, is infinity; one below is not. */
  std::string tie = std::string(13, 'f') + "c" + std::string(242, '0');
  ASSERT_EQ(gmath_radix_to_double(tie.data(), tie.size(), 16, &d, &flags), GMATH_OK);
  EXPECT_TRUE(std::isinf(d));
  EXPECT_EQ(flags, GMATH_DECIMAL_OVERFLOW | GMATH_DECIMAL_INEXACT);
  std::string under = std::string(13, 'f') + "b" + std::string(242, 'f');
  ASSERT_EQ(gmath_radix_to_double(under.data(), under.size(), 16, &d, &flags), GMATH_OK);
  EXPECT_EQ(d, 1.7976931348623157e308);
  EXPECT_EQ(flags, GMATH_DECIMAL_INEXACT);
  /* Leading zeros of any number do not matter. */
  std::string zeros = std::string(100000, '0') + "777";
  ASSERT_EQ(gmath_radix_to_double(zeros.data(), zeros.size(), 8, &d, &flags), GMATH_OK);
  EXPECT_EQ(d, 511.0);
  /* parseInt("1e3", 10) reads "1"; in radix 36 it is 1 * 1296 + 14 * 36 + 3. */
  ASSERT_EQ(gmath_radix_to_double("1e3", 3, 36, &d, &flags), GMATH_OK);
  EXPECT_EQ(d, 1803.0);
}

int main(int argc, char ** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
