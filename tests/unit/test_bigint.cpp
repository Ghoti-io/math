/**
 * @file
 *
 * The arbitrary-precision integers of bigint.h against the committed corpus
 * (tests/corpus/bigint.corpus, written by tools/oracle/gen_corpus_bigint.py
 * with Python's own integers, an independent implementation): every operation
 * has one correct answer, so the limbs and the sign must equal the oracle's.
 * The corpus is required: a missing or short file fails, it is never skipped.
 * tests/corpus/bigint-large.corpus (gen_corpus_bigint_large.py) holds the
 * operations whose method changes with size, at sizes past each threshold.
 * GMATH_BIGINT_CORPUS_DIR points the test at another directory (a sample drawn
 * with a fresh seed by `make check-bigint-corpus`).
 *
 * Then the interface's promises: every result fits its measure, a buffer one
 * limb short and overlapping buffers are refused, a non-canonical operand is
 * refused, a refused call writes no count or sign, GMATH_ERR_LIMIT and
 * GMATH_ERR_INVALID each come back where the header says, and every operation
 * at a 2^30-bit limit and one bit past it.
 *
 * Copyright 2026 by Corey Pennycuff
 */

#include "test_helpers.h"

#include "bigint_util.h"

#include <cmath>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include <ghoti.io/math/bigint.h>

using bigtest::Big;
using bigtest::Buf;
using bigtest::FromHex;
using bigtest::Garbage;
using bigtest::Result;
using bigtest::ToHex;

namespace {

constexpr uint64_t kNoLimit = GMATH_INT_BITS_MAX;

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

uint64_t ParseU64Hex(const std::string & s) {
  return std::stoull(s, nullptr, 16);
}

/* A linear binary operation measured and filled: the measure must hold the
   result, and a buffer one limb short of the measure must be refused. */
using BinFn = GMATH_Result (*)(GMATH_Int, GMATH_Int, uint64_t, GMATH_IntBuf *);
using BinSize = GMATH_Result (*)(GMATH_Int, GMATH_Int, size_t *);

Big RunBin(BinFn fn, BinSize size, const Big & a, const Big & b) {
  size_t need = 0;
  EXPECT_EQ(size(a.view(), b.view(), &need), GMATH_OK);
  if (need > 0) {
    std::vector<uint32_t> shortv = Garbage(need - 1);
    GMATH_IntBuf s = Buf(shortv);
    EXPECT_EQ(fn(a.view(), b.view(), kNoLimit, &s), GMATH_ERR_INVALID);
    EXPECT_EQ(s.count, 0x7777u);
  }
  std::vector<uint32_t> v = Garbage(need);
  GMATH_IntBuf o = Buf(v);
  EXPECT_EQ(fn(a.view(), b.view(), kNoLimit, &o), GMATH_OK);
  return Result(o);
}

Big Mul(const Big & a, const Big & b, uint64_t max_bits = kNoLimit) {
  size_t on = 0, sn = 0;
  EXPECT_EQ(gmath_int_mul_size(a.view(), b.view(), max_bits, &on, &sn), GMATH_OK);
  std::vector<uint32_t> o = Garbage(on), s = Garbage(sn);
  GMATH_IntBuf ob = Buf(o);
  EXPECT_EQ(gmath_int_mul(a.view(), b.view(), max_bits, &ob, s.empty() ? nullptr : s.data(),
                          s.size()),
            GMATH_OK);
  return Result(ob);
}

void DivRem(const Big & a, const Big & b, Big * q, Big * r) {
  size_t qn = 0, rn = 0, sn = 0;
  ASSERT_EQ(gmath_int_divrem_size(a.view(), b.view(), &qn, &rn, &sn), GMATH_OK);
  std::vector<uint32_t> qv = Garbage(qn), rv = Garbage(rn), s = Garbage(sn);
  GMATH_IntBuf qb = Buf(qv), rb = Buf(rv);
  ASSERT_EQ(gmath_int_divrem(a.view(), b.view(), &qb, &rb, s.empty() ? nullptr : s.data(),
                             s.size()),
            GMATH_OK);
  *q = Result(qb);
  *r = Result(rb);
  /* Each alone gives the same answer as both together. */
  std::vector<uint32_t> q2 = Garbage(qn), r2 = Garbage(rn);
  GMATH_IntBuf qb2 = Buf(q2), rb2 = Buf(r2);
  ASSERT_EQ(gmath_int_divrem(a.view(), b.view(), &qb2, nullptr, s.empty() ? nullptr : s.data(),
                             s.size()),
            GMATH_OK);
  ASSERT_EQ(gmath_int_divrem(a.view(), b.view(), nullptr, &rb2, s.empty() ? nullptr : s.data(),
                             s.size()),
            GMATH_OK);
  EXPECT_TRUE(Result(qb2) == *q);
  EXPECT_TRUE(Result(rb2) == *r);
}

GMATH_Result Pow(const Big & a, const Big & e, uint64_t max_bits, Big * out) {
  size_t on = 0, sn = 0;
  GMATH_Result r = gmath_int_pow_size(a.view(), e.view(), max_bits, &on, &sn);
  if (r != GMATH_OK) {
    return r;
  }
  std::vector<uint32_t> o = Garbage(on), s = Garbage(sn);
  GMATH_IntBuf ob = Buf(o);
  r = gmath_int_pow(a.view(), e.view(), max_bits, &ob, s.empty() ? nullptr : s.data(), s.size());
  if (r == GMATH_OK) {
    *out = Result(ob);
  }
  return r;
}

Big Small(int64_t v) {
  Big b;
  uint64_t m = v < 0 ? uint64_t(0) - uint64_t(v) : uint64_t(v);
  while (m) {
    b.limbs.push_back(uint32_t(m));
    m >>= 32;
  }
  b.neg = v < 0;
  return b;
}

std::string ToDigits(const Big & a, unsigned radix) {
  size_t cn = 0, sn = 0;
  EXPECT_EQ(gmath_int_to_digits_size(a.view(), radix, &cn, &sn), GMATH_OK);
  std::string text(cn, '?');
  std::vector<uint32_t> s = Garbage(sn);
  size_t len = 0;
  EXPECT_EQ(gmath_int_to_digits(a.view(), radix, text.data(), text.size(), &len,
                                s.empty() ? nullptr : s.data(), s.size()),
            GMATH_OK);
  EXPECT_LE(len, cn);
  text.resize(len);
  return text;
}

GMATH_Result FromDigits(const std::string & text, unsigned radix, bool neg, uint64_t max_bits,
                        Big * out) {
  size_t on = 0, sn = 0;
  GMATH_Result r =
      gmath_int_from_digits_size(text.data(), text.size(), radix, max_bits, &on, &sn);
  if (r != GMATH_OK) {
    return r;
  }
  std::vector<uint32_t> o = Garbage(on), s = Garbage(sn);
  GMATH_IntBuf ob = Buf(o);
  r = gmath_int_from_digits(text.data(), text.size(), radix, neg, max_bits, &ob,
                            s.empty() ? nullptr : s.data(), s.size());
  if (r == GMATH_OK) {
    *out = Result(ob);
  }
  return r;
}

class Corpus : public ::testing::Test {
protected:
  static void SetUpTestSuite() { rows_ = bigtest::ReadCorpus("bigint.corpus"); }
  static std::vector<std::vector<std::string>> rows_;
};
std::vector<std::vector<std::string>> Corpus::rows_;

/* tests/corpus/bigint-large.corpus: the sizes past each default threshold. */
class LargeCorpus : public ::testing::Test {
protected:
  static void SetUpTestSuite() { rows_ = bigtest::ReadCorpus("bigint-large.corpus"); }
  static std::vector<std::vector<std::string>> rows_;
};
std::vector<std::vector<std::string>> LargeCorpus::rows_;

void CheckRows(const std::vector<std::vector<std::string>> & rows, size_t * checked);

} // namespace

TEST_F(Corpus, EveryOperationIsPresentManyTimes) {
  std::map<std::string, size_t> seen;
  for (const auto & r : rows_) seen[r[0]]++;
  for (const char * op : {"add", "sub", "mul", "divrem", "pow", "shl", "and", "or", "xor", "not",
                          "cmp", "asuint", "asint", "todbl", "cmpd", "fromdbl", "digits",
                          "parse"}) {
    EXPECT_GE(seen[op], 300u) << "the corpus " << bigtest::CorpusDir()
                              << "/bigint.corpus is missing or short in " << op;
  }
}

TEST_F(Corpus, EveryResultEqualsTheOracles) {
  size_t checked = 0;
  CheckRows(rows_, &checked);
  EXPECT_GE(checked, 30000u) << "the corpus is missing or short";
}

TEST_F(LargeCorpus, EveryOperationIsPresent) {
  std::map<std::string, size_t> seen;
  for (const auto & r : rows_) seen[r[0]]++;
  for (const char * op : {"mul", "divrem", "pow", "digits", "parse"}) {
    EXPECT_GE(seen[op], 4u) << "the corpus " << bigtest::CorpusDir()
                            << "/bigint-large.corpus is missing or short in " << op;
  }
}

TEST_F(LargeCorpus, EveryResultEqualsTheOracles) {
  size_t checked = 0;
  CheckRows(rows_, &checked);
  EXPECT_GE(checked, 90u) << "the corpus is missing or short";
}

namespace {

void CheckRows(const std::vector<std::vector<std::string>> & rows, size_t * checked_out) {
  size_t & checked = *checked_out;
  for (const auto & f : rows) {
    const std::string & op = f[0];
    SCOPED_TRACE(op + " " + f[1].substr(0, 40));
    if (op == "add" || op == "sub" || op == "and" || op == "or" || op == "xor") {
      Big a = FromHex(f[1]), b = FromHex(f[2]), want = FromHex(f[3]);
      BinFn fn = op == "add" ? gmath_int_add
                 : op == "sub" ? gmath_int_sub
                 : op == "and" ? gmath_int_and
                 : op == "or"  ? gmath_int_or
                               : gmath_int_xor;
      BinSize size = (op == "add" || op == "sub") ? gmath_int_add_size : gmath_int_bitwise_size;
      Big got = RunBin(fn, size, a, b);
      ASSERT_EQ(ToHex(got), ToHex(want));
    } else if (op == "not") {
      Big a = FromHex(f[1]), want = FromHex(f[2]);
      size_t need = 0;
      ASSERT_EQ(gmath_int_bitwise_size(a.view(), Big().view(), &need), GMATH_OK);
      std::vector<uint32_t> v = Garbage(need);
      GMATH_IntBuf o = Buf(v);
      ASSERT_EQ(gmath_int_not(a.view(), kNoLimit, &o), GMATH_OK);
      ASSERT_EQ(ToHex(Result(o)), ToHex(want));
    } else if (op == "cmp") {
      int order = 9;
      ASSERT_EQ(gmath_int_compare(FromHex(f[1]).view(), FromHex(f[2]).view(), &order), GMATH_OK);
      ASSERT_EQ(order, std::stoi(f[3]));
    } else if (op == "mul") {
      ASSERT_EQ(ToHex(Mul(FromHex(f[1]), FromHex(f[2]))), ToHex(FromHex(f[3])));
    } else if (op == "divrem") {
      Big q, r;
      DivRem(FromHex(f[1]), FromHex(f[2]), &q, &r);
      ASSERT_EQ(ToHex(q), ToHex(FromHex(f[3])));
      ASSERT_EQ(ToHex(r), ToHex(FromHex(f[4])));
    } else if (op == "pow") {
      Big got;
      ASSERT_EQ(Pow(FromHex(f[1]), FromHex(f[2]), kNoLimit, &got), GMATH_OK);
      ASSERT_EQ(ToHex(got), ToHex(FromHex(f[3])));
    } else if (op == "shl") {
      Big a = FromHex(f[1]), want = FromHex(f[3]);
      Big s = Small(std::stoll(f[2]));
      size_t need = 0;
      ASSERT_EQ(gmath_int_shift_left_size(a.view(), s.view(), kNoLimit, &need), GMATH_OK);
      std::vector<uint32_t> v = Garbage(need);
      GMATH_IntBuf o = Buf(v);
      ASSERT_EQ(gmath_int_shift_left(a.view(), s.view(), kNoLimit, &o), GMATH_OK);
      ASSERT_EQ(ToHex(Result(o)), ToHex(want));
    } else if (op == "asuint" || op == "asint") {
      uint64_t n = std::stoull(f[1]);
      Big a = FromHex(f[2]), want = FromHex(f[3]);
      size_t need = 0;
      if (op == "asuint") {
        ASSERT_EQ(gmath_int_as_uint_n_size(a.view(), n, kNoLimit, &need), GMATH_OK);
      } else {
        ASSERT_EQ(gmath_int_as_int_n_size(a.view(), n, &need), GMATH_OK);
      }
      std::vector<uint32_t> v = Garbage(need);
      GMATH_IntBuf o = Buf(v);
      if (op == "asuint") {
        ASSERT_EQ(gmath_int_as_uint_n(a.view(), n, kNoLimit, &o), GMATH_OK);
      } else {
        ASSERT_EQ(gmath_int_as_int_n(a.view(), n, kNoLimit, &o), GMATH_OK);
      }
      ASSERT_EQ(ToHex(Result(o)), ToHex(want));
    } else if (op == "todbl") {
      double d = 0;
      unsigned flags = 99;
      ASSERT_EQ(gmath_int_to_double(FromHex(f[1]).view(), &d, &flags), GMATH_OK);
      ASSERT_EQ(BitsOf(d), ParseU64Hex(f[2]));
      ASSERT_EQ(flags, unsigned(std::stoul(f[3])));
    } else if (op == "cmpd") {
      int order = 9;
      ASSERT_EQ(gmath_int_compare_double(FromHex(f[1]).view(), DoubleOf(ParseU64Hex(f[2])),
                                         &order),
                GMATH_OK);
      ASSERT_EQ(order, std::stoi(f[3]));
    } else if (op == "fromdbl") {
      double d = DoubleOf(ParseU64Hex(f[1]));
      size_t need = 0;
      ASSERT_EQ(gmath_int_from_double_size(d, kNoLimit, &need), GMATH_OK);
      std::vector<uint32_t> v = Garbage(need);
      GMATH_IntBuf o = Buf(v);
      ASSERT_EQ(gmath_int_from_double(d, kNoLimit, &o), GMATH_OK);
      ASSERT_EQ(ToHex(Result(o)), f[2]);
    } else if (op == "digits") {
      unsigned radix = unsigned(std::stoul(f[1]));
      Big a = FromHex(f[2]);
      ASSERT_EQ(ToDigits(a, radix), f[3]);
      /* and back: the digits without the sign read to the same value */
      std::string text = f[3];
      bool neg = !text.empty() && text[0] == '-';
      Big back;
      ASSERT_EQ(FromDigits(neg ? text.substr(1) : text, radix, neg, kNoLimit, &back), GMATH_OK);
      ASSERT_EQ(ToHex(back), ToHex(a));
    } else if (op == "parse") {
      Big got;
      ASSERT_EQ(FromDigits(f[2], unsigned(std::stoul(f[1])), false, kNoLimit, &got), GMATH_OK);
      ASSERT_EQ(ToHex(got), ToHex(FromHex(f[3])));
    } else {
      ADD_FAILURE() << "unknown corpus operation " << op;
    }
    checked++;
  }
}

} // namespace

/* ------------------------------------------------------------------------ */
/* The interface's promises                                                  */
/* ------------------------------------------------------------------------ */

TEST(BigIntInterface, NonCanonicalOperandsAreRefused) {
  uint32_t limbs[2] = {5, 0};
  GMATH_Int top_zero = {limbs, 2, false};
  GMATH_Int neg_zero = {nullptr, 0, true};
  GMATH_Int null_limbs = {nullptr, 1, false};
  GMATH_Int ok = {limbs, 1, false};
  size_t n = 0;
  for (GMATH_Int bad : {top_zero, neg_zero, null_limbs}) {
    EXPECT_EQ(gmath_int_add_size(bad, ok, &n), GMATH_ERR_INVALID);
    EXPECT_EQ(gmath_int_add_size(ok, bad, &n), GMATH_ERR_INVALID);
    size_t s = 0;
    EXPECT_EQ(gmath_int_mul_size(bad, ok, kNoLimit, &n, &s), GMATH_ERR_INVALID);
    int o = 0;
    EXPECT_EQ(gmath_int_compare(bad, ok, &o), GMATH_ERR_INVALID);
    double d = 0;
    EXPECT_EQ(gmath_int_to_double(bad, &d, nullptr), GMATH_ERR_INVALID);
  }
}

TEST(BigIntInterface, OverlappingBuffersAreRefused) {
  std::vector<uint32_t> store = {1, 2, 3, 4, 5, 6, 7, 8};
  GMATH_Int a = {store.data(), 2, false};
  GMATH_IntBuf out = {store.data() + 1, 4, 0x7777, false};
  EXPECT_EQ(gmath_int_add(a, a, kNoLimit, &out), GMATH_ERR_INVALID);
  EXPECT_EQ(out.count, 0x7777u);
  std::vector<uint32_t> s(64);
  GMATH_IntBuf out2 = {s.data(), 4, 0x7777, false};
  EXPECT_EQ(gmath_int_mul(a, a, kNoLimit, &out2, s.data() + 2, 60), GMATH_ERR_INVALID);
}

TEST(BigIntInterface, ZeroDivisorNegativeExponentAndBadRadixAreInvalid) {
  Big a = Small(7), z;
  size_t q, r, s;
  EXPECT_EQ(gmath_int_divrem_size(a.view(), z.view(), &q, &r, &s), GMATH_ERR_INVALID);
  EXPECT_EQ(gmath_int_pow_size(a.view(), Small(-1).view(), kNoLimit, &q, &s), GMATH_ERR_INVALID);
  EXPECT_EQ(gmath_int_to_digits_size(a.view(), 1, &q, &s), GMATH_ERR_INVALID);
  EXPECT_EQ(gmath_int_to_digits_size(a.view(), 37, &q, &s), GMATH_ERR_INVALID);
  EXPECT_EQ(gmath_int_from_digits_size("1", 1, 37, kNoLimit, &q, &s), GMATH_ERR_INVALID);
  EXPECT_EQ(gmath_int_from_digits_size("", 0, 10, kNoLimit, &q, &s), GMATH_ERR_INVALID);
  Big out;
  EXPECT_EQ(FromDigits("12x4", 36, false, kNoLimit, &out), GMATH_OK); /* x is 33 */
  EXPECT_EQ(FromDigits("12x4", 16, false, kNoLimit, &out), GMATH_ERR_INVALID);
  EXPECT_EQ(FromDigits("19", 8, false, kNoLimit, &out), GMATH_ERR_INVALID);
  EXPECT_EQ(FromDigits("1 ", 10, false, kNoLimit, &out), GMATH_ERR_INVALID);
  EXPECT_EQ(FromDigits("-1", 10, false, kNoLimit, &out), GMATH_ERR_INVALID);
  EXPECT_EQ(gmath_int_add_size(a.view(), a.view(), nullptr), GMATH_ERR_INVALID);
  std::vector<uint32_t> v(4);
  GMATH_IntBuf o = Buf(v);
  EXPECT_EQ(gmath_int_add(a.view(), a.view(), GMATH_INT_BITS_MAX + 1, &o), GMATH_ERR_INVALID);
}

TEST(BigIntInterface, FromDoubleRefusesWhatIsNotAnInteger) {
  size_t n = 0;
  for (double d : {0.5, -1.5, 5e-324, std::nan(""), HUGE_VAL, -HUGE_VAL}) {
    EXPECT_EQ(gmath_int_from_double_size(d, kNoLimit, &n), GMATH_ERR_INVALID) << d;
  }
  EXPECT_EQ(gmath_int_from_double_size(-0.0, kNoLimit, &n), GMATH_OK);
  EXPECT_EQ(n, 0u);
  EXPECT_EQ(gmath_int_from_double_size(0x1p100, 100, &n), GMATH_ERR_LIMIT);
  EXPECT_EQ(gmath_int_from_double_size(0x1p100, 101, &n), GMATH_OK);
  // The conversion refuses the same inputs, and leaves its buffer alone.
  std::vector<uint32_t> v(4, 0xA5A5A5A5u);
  GMATH_IntBuf o = Buf(v);
  EXPECT_EQ(gmath_int_from_double(0.5, kNoLimit, &o), GMATH_ERR_INVALID);
  EXPECT_EQ(gmath_int_from_double(std::nan(""), kNoLimit, &o), GMATH_ERR_INVALID);
  EXPECT_EQ(gmath_int_from_double(0x1p100, 100, &o), GMATH_ERR_LIMIT);
  EXPECT_EQ(gmath_int_from_double(0x1p100, 101, nullptr), GMATH_ERR_INVALID);
  EXPECT_EQ(v, std::vector<uint32_t>(4, 0xA5A5A5A5u));
}

TEST(BigIntInterface, ZeroIsNeverNegative) {
  Big m = Small(-5), p = Small(5), out;
  EXPECT_EQ(ToHex(RunBin(gmath_int_add, gmath_int_add_size, m, p)), "0");
  EXPECT_EQ(ToHex(Mul(Small(-3), Big())), "0");
  Big q, r;
  DivRem(Small(-3), Small(5), &q, &r);
  EXPECT_FALSE(q.neg);
  EXPECT_EQ(ToHex(r), "-3");
  ASSERT_EQ(FromDigits("000", 10, true, kNoLimit, &out), GMATH_OK);
  EXPECT_FALSE(out.neg);
  EXPECT_EQ(ToDigits(Big(), 7), "0");
  std::vector<uint32_t> v(2);
  GMATH_IntBuf o = Buf(v);
  ASSERT_EQ(gmath_int_neg(Big().view(), &o), GMATH_OK);
  EXPECT_FALSE(o.negative);
}

TEST(BigIntInterface, PowerOfZeroOneAndMinusOne) {
  Big got;
  ASSERT_EQ(Pow(Big(), Big(), kNoLimit, &got), GMATH_OK); /* 0 ** 0 = 1 */
  EXPECT_EQ(ToHex(got), "1");
  Big huge = FromHex("1000000000000000000000000000000");
  ASSERT_EQ(Pow(Small(-1), huge, 1, &got), GMATH_OK);
  EXPECT_EQ(ToHex(got), "1");
  ASSERT_EQ(Pow(Small(-1), FromHex("1000000000000000000000000000001"), 1, &got), GMATH_OK);
  EXPECT_EQ(ToHex(got), "-1");
  ASSERT_EQ(Pow(Big(), huge, 1, &got), GMATH_OK);
  EXPECT_EQ(ToHex(got), "0");
  EXPECT_EQ(Pow(Small(2), huge, kNoLimit, &got), GMATH_ERR_LIMIT);
}

TEST(BigIntInterface, CompareWithDoubleSpecialValues) {
  int o = 9;
  ASSERT_EQ(gmath_int_compare_double(Big().view(), -0.0, &o), GMATH_OK);
  EXPECT_EQ(o, 0);
  ASSERT_EQ(gmath_int_compare_double(Small(-7).view(), std::nan(""), &o), GMATH_OK);
  EXPECT_EQ(o, GMATH_INT_UNORDERED);
  ASSERT_EQ(gmath_int_compare_double(FromHex("1" + std::string(300, '0')).view(), HUGE_VAL, &o),
            GMATH_OK);
  EXPECT_EQ(o, -1);
  ASSERT_EQ(gmath_int_compare_double(Small(2).view(), 2.5, &o), GMATH_OK);
  EXPECT_EQ(o, -1);
  ASSERT_EQ(gmath_int_compare_double(Small(-2).view(), -2.5, &o), GMATH_OK);
  EXPECT_EQ(o, 1);
  ASSERT_EQ(gmath_int_compare_double(Small(0).view(), 5e-324, &o), GMATH_OK);
  EXPECT_EQ(o, -1);
}

TEST(BigIntInterface, ARefusedLimitWritesNoCountOrSign) {
  Big a = Small(0xFFFFFFFF);
  std::vector<uint32_t> v = Garbage(2);
  GMATH_IntBuf o = Buf(v);
  EXPECT_EQ(gmath_int_add(a.view(), Small(1).view(), 32, &o), GMATH_ERR_LIMIT);
  EXPECT_EQ(o.count, 0x7777u);
  EXPECT_EQ(gmath_int_add(a.view(), Small(1).view(), 33, &o), GMATH_OK);
  EXPECT_EQ(o.count, 2u);
}

/* The limit is the result's width in bits: at max_bits it is allowed, one bit
   past it is GMATH_ERR_LIMIT, for every operation that can grow a value,
   here at small widths (multiply, power and digits decided only once
   computed) and below at 2^30. */
TEST(BigIntInterface, LimitIsExactlyTheResultsWidth) {
  for (uint64_t w : {1u, 31u, 32u, 33u, 64u, 100u, 1000u}) {
    SCOPED_TRACE(w);
    Big ones = FromHex(std::string(1, "137f"[(w - 1) % 4]) + std::string((w - 1) / 4, 'f'));
    ASSERT_EQ(gmath_int_compare(ones.view(), ones.view(), nullptr), GMATH_ERR_INVALID);
    std::vector<uint32_t> v = Garbage(w / 32 + 3);
    GMATH_IntBuf o = Buf(v);
    /* ones has w bits; ones + 1 has w + 1 */
    EXPECT_EQ(gmath_int_add(ones.view(), Big().view(), w, &o), GMATH_OK);
    EXPECT_EQ(gmath_int_add(ones.view(), Small(1).view(), w, &o), GMATH_ERR_LIMIT);
    EXPECT_EQ(gmath_int_add(ones.view(), Small(1).view(), w + 1, &o), GMATH_OK);
    EXPECT_EQ(gmath_int_not(ones.view(), w, &o), GMATH_ERR_LIMIT); /* -(ones + 1) */
    EXPECT_EQ(gmath_int_not(ones.view(), w + 1, &o), GMATH_OK);
    Big one_less = ones;
    one_less.neg = true;
    EXPECT_EQ(gmath_int_sub(one_less.view(), Small(1).view(), w, &o), GMATH_ERR_LIMIT);
  }
  /* A product decided only once computed: (2^k - 1)(2^32 - 1) has k + 32 bits,
     2^(k-1) 2^31 has k + 31. */
  for (uint64_t k : {40u, 100u, 300u}) {
    Big ones = FromHex(std::string(1, "137f"[(k - 1) % 4]) + std::string((k - 1) / 4, 'f'));
    Big b = Small(0xFFFFFFFF);
    size_t on, sn;
    ASSERT_EQ(gmath_int_mul_size(ones.view(), b.view(), k + 31, &on, &sn), GMATH_OK);
    std::vector<uint32_t> o = Garbage(on), s = Garbage(sn);
    GMATH_IntBuf ob = Buf(o);
    EXPECT_EQ(gmath_int_mul(ones.view(), b.view(), k + 31, &ob, s.data(), s.size()),
              GMATH_ERR_LIMIT);
    EXPECT_EQ(ob.count, 0x7777u);
    ob = Buf(o);
    EXPECT_EQ(gmath_int_mul(ones.view(), b.view(), k + 32, &ob, s.data(), s.size()), GMATH_OK);
  }
  /* A power decided only during the computation: 3^630 has 999 bits and
     3^631 has 1001 (630 log2 3 = 998.5). */
  Big got;
  EXPECT_EQ(Pow(Small(3), Small(630), 999, &got), GMATH_OK);
  EXPECT_EQ(Pow(Small(3), Small(630), 998, &got), GMATH_ERR_LIMIT);
  EXPECT_EQ(Pow(Small(3), Small(631), 1000, &got), GMATH_ERR_LIMIT);
  EXPECT_EQ(Pow(Small(3), Small(631), 1001, &got), GMATH_OK);
  /* Digits: 36^k - 1 in a radix that is not a power of two. */
  EXPECT_EQ(FromDigits("zz", 36, false, 11, &got), GMATH_OK);   /* 1295: 11 bits */
  EXPECT_EQ(FromDigits("zz", 36, false, 10, &got), GMATH_ERR_LIMIT);
  EXPECT_EQ(FromDigits("0000000zz", 36, false, 11, &got), GMATH_OK);
  EXPECT_EQ(FromDigits("ff", 16, false, 8, &got), GMATH_OK);
  EXPECT_EQ(FromDigits("1ff", 16, false, 8, &got), GMATH_ERR_LIMIT);
}

/* ------------------------------------------------------------------------ */
/* At 2^30 bits and one past                                                 */
/* ------------------------------------------------------------------------ */

namespace {
constexpr uint64_t kCap = uint64_t(1) << 30;
constexpr size_t kCapLimbs = size_t(1) << 25;

/* 2^30 - 1 bits of ones: the widest value that one more bit refuses. */
Big CapOnes() {
  Big b;
  b.limbs.assign(kCapLimbs, 0xFFFFFFFFu);
  b.limbs.back() = 0x7FFFFFFFu; /* 2^30 - 1 bits */
  return b;
}
} // namespace

TEST(BigIntAtTheCap, AddShiftNotAndAsUintNAtAndOnePastTwoToTheThirty) {
  Big ones = CapOnes(); /* 2^30 - 1 bits */
  std::vector<uint32_t> v = Garbage(kCapLimbs + 2);
  GMATH_IntBuf o = Buf(v);
  /* ones + ones = 2^(2^30) - 2: 2^30 bits */
  EXPECT_EQ(gmath_int_add(ones.view(), ones.view(), kCap, &o), GMATH_OK);
  EXPECT_EQ(o.count, kCapLimbs);
  EXPECT_EQ(gmath_int_add(ones.view(), ones.view(), kCap - 1, &o), GMATH_ERR_LIMIT);
  /* 1 << (2^30 - 1) has 2^30 bits; 1 << 2^30 has one more */
  Big one = Small(1);
  size_t need = 0;
  EXPECT_EQ(gmath_int_shift_left_size(one.view(), Small(int64_t(kCap - 1)).view(), kCap, &need),
            GMATH_OK);
  EXPECT_EQ(gmath_int_shift_left(one.view(), Small(int64_t(kCap - 1)).view(), kCap, &o),
            GMATH_OK);
  EXPECT_EQ(o.count, kCapLimbs);
  EXPECT_EQ(gmath_int_shift_left_size(one.view(), Small(int64_t(kCap)).view(), kCap, &need),
            GMATH_ERR_LIMIT);
  /* asUintN(2^30, -1) = 2^(2^30) - 1; asUintN(2^30 + 1, -1) is one bit wider */
  Big m1 = Small(-1);
  EXPECT_EQ(gmath_int_as_uint_n_size(m1.view(), kCap, kCap, &need), GMATH_OK);
  EXPECT_EQ(gmath_int_as_uint_n(m1.view(), kCap, kCap, &o), GMATH_OK);
  EXPECT_EQ(o.count, kCapLimbs);
  EXPECT_EQ(gmath_int_as_uint_n_size(m1.view(), kCap + 1, kCap, &need), GMATH_ERR_LIMIT);
  /* ~(2^(2^30) - 1) = -2^(2^30): one bit past */
  Big full = Result(o);
  std::vector<uint32_t> v2 = Garbage(kCapLimbs + 2);
  GMATH_IntBuf o2 = Buf(v2);
  EXPECT_EQ(gmath_int_not(full.view(), kCap, &o2), GMATH_ERR_LIMIT);
  EXPECT_EQ(gmath_int_not(full.view(), kCap + 1, &o2), GMATH_OK);
  EXPECT_EQ(o2.count, kCapLimbs + 1);
  EXPECT_TRUE(o2.negative);
  /* asIntN(2^30, x) of a 2^30-bit x wraps it negative, inside the limit */
  EXPECT_EQ(gmath_int_as_int_n(full.view(), kCap, kCap, &o2), GMATH_OK);
  EXPECT_EQ(ToHex(Result(o2)), "-1");
}

TEST(BigIntAtTheCap, MultiplyPowerDigitsAndDivideAtAndOnePastTwoToTheThirty) {
  Big ones = CapOnes(); /* 2^30 - 1 bits */
  /* ones * 2 has 2^30 bits, ones * 3 has 2^30 + 1 (decided once computed) */
  size_t on, sn;
  ASSERT_EQ(gmath_int_mul_size(ones.view(), Small(3).view(), kCap, &on, &sn), GMATH_OK);
  std::vector<uint32_t> o = Garbage(on), s = Garbage(sn);
  GMATH_IntBuf ob = Buf(o);
  EXPECT_EQ(gmath_int_mul(ones.view(), Small(2).view(), kCap, &ob, s.data(), s.size()),
            GMATH_OK);
  EXPECT_EQ(ob.count, kCapLimbs);
  ob = Buf(o);
  EXPECT_EQ(gmath_int_mul(ones.view(), Small(3).view(), kCap, &ob, s.data(), s.size()),
            GMATH_ERR_LIMIT);
  /* decided by the measure: ones * 2^32 has at least 2^30 + 32 bits */
  EXPECT_EQ(gmath_int_mul_size(ones.view(), Small(int64_t(1) << 32).view(), kCap, &on, &sn),
            GMATH_ERR_LIMIT);
  /* 2 ** (2^30 - 1) has 2^30 bits; 2 ** 2^30 has one more */
  Big got;
  EXPECT_EQ(Pow(Small(2), Small(int64_t(kCap - 1)), kCap, &got), GMATH_OK);
  EXPECT_EQ(got.limbs.size(), kCapLimbs);
  EXPECT_EQ(Pow(Small(-2), Small(int64_t(kCap)), kCap, &got), GMATH_ERR_LIMIT);
  /* digits: "8" and 2^28 - 1 zeros in hex is 2^30 bits; one more zero is past */
  std::string hex(size_t(1) << 28, '0');
  hex[0] = '8';
  EXPECT_EQ(FromDigits(hex, 16, true, kCap, &got), GMATH_OK);
  EXPECT_EQ(got.limbs.size(), kCapLimbs);
  EXPECT_TRUE(got.neg);
  std::string text = ToDigits(got, 16);
  EXPECT_EQ(text.size(), hex.size() + 1);
  EXPECT_EQ(text.substr(0, 3), "-80");
  hex.push_back('0');
  EXPECT_EQ(FromDigits(hex, 16, false, kCap, &got), GMATH_ERR_LIMIT);
  /* a 2^30-bit dividend by a one-limb divisor */
  Big q, r;
  DivRem(ones, Small(0x10000), &q, &r);
  EXPECT_EQ(q.limbs.size(), kCapLimbs);
  EXPECT_EQ(ToHex(r), "ffff");
}

int main(int argc, char ** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
