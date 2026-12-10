/**
 * @file
 *
 * The bounded work of bigint.h's jobs: multiply, divide, power and the two
 * digit conversions, each stepped with budgets from one bit to many quanta.
 *
 * Every step must keep the header's promise: `spent < budget + Q`, where Q is
 * GMATH_INT_QUANTUM_BITS, and, unless the job finished, `spent >= budget`, so
 * every step makes progress.  The finished result must equal the direct call
 * (which the corpus test checks against Python).  Between steps every operand
 * and buffer is moved to a new address and the old one overwritten, as a
 * moving collector would, so a job that kept a pointer fails.
 *
 * The job's spent figure is its own accounting.  Built with
 * GMATH_BIGINT_WORK_PROBE (by `make check-planted-bigint`, whose control runs
 * this test so), the library counts every limb, digit and character a job
 * touches, and each step must also touch at most kTouchesPerIteration of them
 * per 32 bits it reports, plus kTouchSlack: a measure of the work that does
 * not come from the job, so an under-reported pass fails here.
 *
 * Copyright 2026 by Corey Pennycuff
 */

#include "test_helpers.h"

#include "bigint_util.h"

#include <algorithm>
#include <cstring>
#include <functional>
#include <random>
#include <string>
#include <vector>

#include <ghoti.io/math/bigint.h>

#ifdef GMATH_BIGINT_WORK_PROBE
extern "C" uint64_t gmath_bigint_probe_touched;
#endif

using bigtest::Big;
using bigtest::Buf;
using bigtest::Garbage;
using bigtest::Result;
using bigtest::ToHex;

namespace {

constexpr uint64_t kQ = GMATH_INT_QUANTUM_BITS;
constexpr uint64_t kNoLimit = GMATH_INT_BITS_MAX;

/* Each charged iteration touches at most this many limbs or characters, and a
   step touches at most kTouchSlack more for its phase changes. */
constexpr uint64_t kTouchesPerIteration = 3;
constexpr uint64_t kTouchSlack = 64;

#ifdef GMATH_BIGINT_SMALL_THRESHOLDS
constexpr bool kSmallThresholds = true;
#else
constexpr bool kSmallThresholds = false;
#endif

const uint64_t kBudgets[] = {1, 31, 32, 33, 1000, kQ - 1, kQ, kQ + 1, 3 * kQ + 7, 40 * kQ};

std::mt19937_64 & Rng() {
  static std::mt19937_64 rng(0x776f726bULL);
  return rng;
}

Big Random(size_t limbs, bool neg = false) {
  Big b;
  for (size_t i = 0; i < limbs; i++) {
    b.limbs.push_back(uint32_t(Rng()()));
  }
  if (limbs > 0 && b.limbs.back() == 0) {
    b.limbs.back() = 1;
  }
  b.neg = limbs > 0 && neg;
  return b;
}

/* Move a vector's contents to a new allocation and overwrite the old one. */
template <typename T> void Move(std::vector<T> & v) {
  std::vector<T> moved(v);
  std::fill(v.begin(), v.end(), T(0x5A));
  v.swap(moved);
}

struct Stats {
  size_t steps = 0;
  uint64_t total = 0;
  uint64_t max_spent = 0;
};

/* One step's promises.  `step` runs the step against the current buffers. */
void CheckStep(uint64_t budget, const std::function<GMATH_Result(uint64_t *, bool *)> & step,
               GMATH_Result * rc, bool * done, Stats * st) {
  uint64_t spent = UINT64_MAX;
#ifdef GMATH_BIGINT_WORK_PROBE
  uint64_t before = gmath_bigint_probe_touched;
#endif
  *done = false;
  *rc = step(&spent, done);
#ifdef GMATH_BIGINT_WORK_PROBE
  uint64_t touched = gmath_bigint_probe_touched - before;
  ASSERT_LE(touched, kTouchesPerIteration * (spent / 32u) + kTouchSlack)
      << "the step touched more than its reported work allows (budget " << budget
      << ", reported " << spent << " bits)";
#endif
  ASSERT_NE(spent, UINT64_MAX) << "spent was not written";
  ASSERT_LT(spent, budget + kQ) << "budget " << budget;
  if (*rc == GMATH_OK && !*done) {
    ASSERT_GE(spent, budget) << "an unfinished step stopped short of its budget";
  }
  st->steps++;
  st->total += spent;
  st->max_spent = std::max(st->max_spent, spent);
}

/* How often buffers move: every step for few steps, less often for many. */
bool MoveNow(const Stats & st, uint64_t budget) {
  return budget >= 1000 || st.steps % 97 == 0;
}

void StepMul(const Big & a0, const Big & b0, uint64_t budget) {
  SCOPED_TRACE("mul " + std::to_string(a0.limbs.size()) + "x" +
               std::to_string(b0.limbs.size()) + " budget " + std::to_string(budget));
  size_t on = 0, sn = 0;
  ASSERT_EQ(gmath_int_mul_size(a0.view(), b0.view(), kNoLimit, &on, &sn), GMATH_OK);
  std::vector<uint32_t> want_v = Garbage(on), ws = Garbage(sn);
  GMATH_IntBuf want = Buf(want_v);
  ASSERT_EQ(gmath_int_mul(a0.view(), b0.view(), kNoLimit, &want, ws.data(), ws.size()), GMATH_OK);

  Big a = a0, b = b0;
  GMATH_IntJob job;
  size_t on2 = 0, sn2 = 0;
  ASSERT_EQ(gmath_int_mul_begin(&job, a.view(), b.view(), kNoLimit, &on2, &sn2), GMATH_OK);
  ASSERT_EQ(on2, on);
  ASSERT_EQ(sn2, sn);
  std::vector<uint32_t> out_v = Garbage(on), s = Garbage(sn);
  size_t out_count = 0x7777;
  bool out_neg = false;
  Stats st;
  GMATH_Result rc;
  bool done = false;
  while (!done) {
    if (MoveNow(st, budget)) {
      Move(a.limbs);
      Move(b.limbs);
      Move(out_v);
      Move(s);
    }
    GMATH_IntBuf out = {out_v.data(), out_v.size(), out_count, out_neg};
    ASSERT_NO_FATAL_FAILURE(CheckStep(budget, [&](uint64_t * spent, bool * d) {
      return gmath_int_mul_step(&job, a.view(), b.view(), &out, s.data(), s.size(), budget,
                                spent, d);
    }, &rc, &done, &st));
    ASSERT_EQ(rc, GMATH_OK);
    out_count = out.count;
    out_neg = out.negative;
    ASSERT_LT(st.steps, 100000000u);
  }
  GMATH_IntBuf out = {out_v.data(), out_v.size(), out_count, out_neg};
  ASSERT_EQ(ToHex(Result(out)), ToHex(Result(want)));
  /* A finished job refuses another step. */
  uint64_t spent = 0;
  ASSERT_EQ(gmath_int_mul_step(&job, a.view(), b.view(), &out, s.data(), s.size(), budget,
                               &spent, &done),
            GMATH_ERR_INVALID);
}

void StepDiv(const Big & a0, const Big & b0, uint64_t budget) {
  SCOPED_TRACE("divrem " + std::to_string(a0.limbs.size()) + "/" +
               std::to_string(b0.limbs.size()) + " budget " + std::to_string(budget));
  size_t qn = 0, rn = 0, sn = 0;
  ASSERT_EQ(gmath_int_divrem_size(a0.view(), b0.view(), &qn, &rn, &sn), GMATH_OK);
  std::vector<uint32_t> wq_v = Garbage(qn), wr_v = Garbage(rn), ws = Garbage(sn);
  GMATH_IntBuf wq = Buf(wq_v), wr = Buf(wr_v);
  ASSERT_EQ(gmath_int_divrem(a0.view(), b0.view(), &wq, &wr, ws.data(), ws.size()), GMATH_OK);

  Big a = a0, b = b0;
  GMATH_IntJob job;
  size_t qn2 = 0, rn2 = 0, sn2 = 0;
  ASSERT_EQ(gmath_int_divrem_begin(&job, a.view(), b.view(), true, true, &qn2, &rn2, &sn2),
            GMATH_OK);
  ASSERT_EQ(qn2, qn);
  ASSERT_EQ(rn2, rn);
  ASSERT_EQ(sn2, sn);
  std::vector<uint32_t> q_v = Garbage(qn), r_v = Garbage(rn), s = Garbage(sn);
  GMATH_IntBuf q0 = Buf(q_v), r0 = Buf(r_v);
  size_t qc = q0.count, rcnt = r0.count;
  bool qneg = false, rneg = false;
  Stats st;
  GMATH_Result rc;
  bool done = false;
  while (!done) {
    if (MoveNow(st, budget)) {
      Move(a.limbs);
      Move(b.limbs);
      Move(q_v);
      Move(r_v);
      Move(s);
    }
    GMATH_IntBuf q = {q_v.data(), q_v.size(), qc, qneg};
    GMATH_IntBuf r = {r_v.data(), r_v.size(), rcnt, rneg};
    ASSERT_NO_FATAL_FAILURE(CheckStep(budget, [&](uint64_t * spent, bool * d) {
      return gmath_int_divrem_step(&job, a.view(), b.view(), &q, &r, s.data(), s.size(), budget,
                                   spent, d);
    }, &rc, &done, &st));
    ASSERT_EQ(rc, GMATH_OK);
    qc = q.count;
    qneg = q.negative;
    rcnt = r.count;
    rneg = r.negative;
    ASSERT_LT(st.steps, 100000000u);
  }
  GMATH_IntBuf q = {q_v.data(), q_v.size(), qc, qneg};
  GMATH_IntBuf r = {r_v.data(), r_v.size(), rcnt, rneg};
  ASSERT_EQ(ToHex(Result(q)), ToHex(Result(wq)));
  ASSERT_EQ(ToHex(Result(r)), ToHex(Result(wr)));
}

void StepPow(const Big & a0, uint64_t e, uint64_t budget) {
  SCOPED_TRACE("pow " + std::to_string(a0.limbs.size()) + " limbs ** " + std::to_string(e) +
               " budget " + std::to_string(budget));
  Big eb;
  if (e != 0) {
    eb.limbs.push_back(uint32_t(e));
    if (e >> 32) {
      eb.limbs.push_back(uint32_t(e >> 32));
    }
  }
  size_t on = 0, sn = 0;
  ASSERT_EQ(gmath_int_pow_size(a0.view(), eb.view(), kNoLimit, &on, &sn), GMATH_OK);
  std::vector<uint32_t> want_v = Garbage(on), ws = Garbage(sn);
  GMATH_IntBuf want = Buf(want_v);
  ASSERT_EQ(gmath_int_pow(a0.view(), eb.view(), kNoLimit, &want, ws.data(), ws.size()),
            GMATH_OK);

  Big a = a0;
  GMATH_IntJob job;
  size_t on2 = 0, sn2 = 0;
  ASSERT_EQ(gmath_int_pow_begin(&job, a.view(), eb.view(), kNoLimit, &on2, &sn2), GMATH_OK);
  ASSERT_EQ(on2, on);
  ASSERT_EQ(sn2, sn);
  std::vector<uint32_t> out_v = Garbage(on), s = Garbage(sn);
  size_t oc = 0x7777;
  bool oneg = false;
  Stats st;
  GMATH_Result rc;
  bool done = false;
  while (!done) {
    if (MoveNow(st, budget)) {
      Move(a.limbs);
      Move(out_v);
      Move(s);
    }
    GMATH_IntBuf out = {out_v.data(), out_v.size(), oc, oneg};
    ASSERT_NO_FATAL_FAILURE(CheckStep(budget, [&](uint64_t * spent, bool * d) {
      return gmath_int_pow_step(&job, a.view(), &out, s.data(), s.size(), budget, spent, d);
    }, &rc, &done, &st));
    ASSERT_EQ(rc, GMATH_OK);
    oc = out.count;
    oneg = out.negative;
    ASSERT_LT(st.steps, 100000000u);
  }
  GMATH_IntBuf out = {out_v.data(), out_v.size(), oc, oneg};
  ASSERT_EQ(ToHex(Result(out)), ToHex(Result(want)));
}

void StepFromDigits(const std::string & text0, unsigned radix, bool neg, uint64_t budget) {
  SCOPED_TRACE("from_digits radix " + std::to_string(radix) + " length " +
               std::to_string(text0.size()) + " budget " + std::to_string(budget));
  size_t on = 0, sn = 0;
  ASSERT_EQ(gmath_int_from_digits_size(text0.data(), text0.size(), radix, kNoLimit, &on, &sn),
            GMATH_OK);
  std::vector<uint32_t> want_v = Garbage(on), ws = Garbage(sn);
  GMATH_IntBuf want = Buf(want_v);
  ASSERT_EQ(gmath_int_from_digits(text0.data(), text0.size(), radix, neg, kNoLimit, &want,
                                  ws.empty() ? nullptr : ws.data(), ws.size()),
            GMATH_OK);

  std::vector<char> text(text0.begin(), text0.end());
  GMATH_IntJob job;
  size_t on2 = 0, sn2 = 0;
  ASSERT_EQ(gmath_int_from_digits_begin(&job, text.data(), text.size(), radix, neg, kNoLimit,
                                        &on2, &sn2),
            GMATH_OK);
  ASSERT_EQ(on2, on);
  ASSERT_EQ(sn2, sn);
  std::vector<uint32_t> out_v = Garbage(on), s = Garbage(sn);
  size_t oc = 0x7777;
  bool oneg = false;
  Stats st;
  GMATH_Result rc;
  bool done = false;
  while (!done) {
    if (MoveNow(st, budget)) {
      Move(text);
      Move(out_v);
      Move(s);
    }
    GMATH_IntBuf out = {out_v.data(), out_v.size(), oc, oneg};
    ASSERT_NO_FATAL_FAILURE(CheckStep(budget, [&](uint64_t * spent, bool * d) {
      return gmath_int_from_digits_step(&job, text.data(), text.size(), &out,
                                        s.empty() ? nullptr : s.data(), s.size(), budget, spent,
                                        d);
    }, &rc, &done, &st));
    ASSERT_EQ(rc, GMATH_OK);
    oc = out.count;
    oneg = out.negative;
    ASSERT_LT(st.steps, 100000000u);
  }
  GMATH_IntBuf out = {out_v.data(), out_v.size(), oc, oneg};
  ASSERT_EQ(ToHex(Result(out)), ToHex(Result(want)));
}

void StepToDigits(const Big & a0, unsigned radix, uint64_t budget) {
  SCOPED_TRACE("to_digits " + std::to_string(a0.limbs.size()) + " limbs radix " +
               std::to_string(radix) + " budget " + std::to_string(budget));
  size_t cn = 0, sn = 0;
  ASSERT_EQ(gmath_int_to_digits_size(a0.view(), radix, &cn, &sn), GMATH_OK);
  std::string want(cn, '?');
  std::vector<uint32_t> ws = Garbage(sn);
  size_t wlen = 0;
  ASSERT_EQ(gmath_int_to_digits(a0.view(), radix, want.data(), want.size(), &wlen, ws.data(),
                                ws.size()),
            GMATH_OK);
  want.resize(wlen);

  Big a = a0;
  GMATH_IntJob job;
  size_t cn2 = 0, sn2 = 0;
  ASSERT_EQ(gmath_int_to_digits_begin(&job, a.view(), radix, &cn2, &sn2), GMATH_OK);
  ASSERT_EQ(cn2, cn);
  ASSERT_EQ(sn2, sn);
  std::vector<char> chars(cn, '?');
  std::vector<uint32_t> s = Garbage(sn);
  size_t len = 0;
  Stats st;
  GMATH_Result rc;
  bool done = false;
  while (!done) {
    if (MoveNow(st, budget)) {
      Move(a.limbs);
      Move(chars);
      Move(s);
    }
    ASSERT_NO_FATAL_FAILURE(CheckStep(budget, [&](uint64_t * spent, bool * d) {
      return gmath_int_to_digits_step(&job, a.view(), chars.data(), chars.size(), &len,
                                      s.data(), s.size(), budget, spent, d);
    }, &rc, &done, &st));
    ASSERT_EQ(rc, GMATH_OK);
    ASSERT_LT(st.steps, 100000000u);
  }
  ASSERT_EQ(std::string(chars.data(), len), want);
}

std::string RandomDigits(size_t n, unsigned radix) {
  static const char kDigits[] = "0123456789abcdefghijklmnopqrstuvwxyz";
  std::string s;
  for (size_t i = 0; i < n; i++) {
    s.push_back(kDigits[Rng()() % radix]);
  }
  if (s[0] == '0') {
    s[0] = '1';
  }
  return s;
}

} // namespace

TEST(BigIntWork, MultiplyStaysWithinEveryBudget) {
  /* Through every method: 11,000 limbs is the transform's threshold.  The
     build with the least thresholds (check-bigint-subquadratic) takes every
     method at the small shapes already, so it leaves out the largest. */
  const size_t shapes[][2] = {{1, 1},       {5, 3},     {33, 33},   {64, 31},
                              {100, 100},   {257, 129}, {700, 700}, {1100, 1100},
                              {3000, 40},   {2500, 2500}, {11000, 11000}};
  for (const auto & sh : shapes) {
    if (kSmallThresholds && sh[0] > 3000) {
      continue;
    }
    Big a = Random(sh[0], true), b = Random(sh[1]);
    for (uint64_t budget : kBudgets) {
      ASSERT_NO_FATAL_FAILURE(StepMul(a, b, budget));
    }
  }
  /* a zero factor */
  for (uint64_t budget : {uint64_t(1), kQ}) {
    ASSERT_NO_FATAL_FAILURE(StepMul(Random(5000), Big(), budget));
  }
}

TEST(BigIntWork, DivideStaysWithinEveryBudget) {
  /* Algorithm D, and Newton's reciprocal both for a quotient of 1,536 limbs
     or more and for a divisor of 512 or more four times the quotient. */
  const size_t shapes[][2] = {{2, 1},       {100, 1},     {5000, 1},    {100, 50},
                              {700, 300},   {2000, 1000}, {3000, 2900}, {40, 60},
                              {3100, 1540}, {2100, 2000}};
  for (const auto & sh : shapes) {
    Big a = Random(sh[0], true), b = Random(sh[1], true);
    for (uint64_t budget : kBudgets) {
      ASSERT_NO_FATAL_FAILURE(StepDiv(a, b, budget));
    }
  }
}

TEST(BigIntWork, PowerStaysWithinEveryBudget) {
  Big three;
  three.limbs = {3};
  Big minus_seven;
  minus_seven.limbs = {7};
  minus_seven.neg = true;
  Big two;
  two.limbs = {2};
  for (uint64_t budget : kBudgets) {
    ASSERT_NO_FATAL_FAILURE(StepPow(three, 20000, budget));
    ASSERT_NO_FATAL_FAILURE(StepPow(minus_seven, 5001, budget));
    ASSERT_NO_FATAL_FAILURE(StepPow(Random(3), 300, budget));
    ASSERT_NO_FATAL_FAILURE(StepPow(two, 300000, budget)); /* the shift */
    ASSERT_NO_FATAL_FAILURE(StepPow(Random(40), 0, budget));
  }
}

TEST(BigIntWork, DigitsBothWaysStayWithinEveryBudget) {
  /* Each way on both sides of its divide-and-conquer threshold. */
  std::string dec = RandomDigits(13000, 10), short_dec = RandomDigits(500, 10);
  std::string hex = RandomDigits(9000, 16);
  std::string seven = RandomDigits(3000, 7);
  std::string bin = std::string(5000, '0') + RandomDigits(4000, 2);
  std::string zeros(7000, '0');
  Big x = Random(900, true), short_x = Random(60, true);
  for (uint64_t budget : kBudgets) {
    ASSERT_NO_FATAL_FAILURE(StepFromDigits(dec, 10, true, budget));
    ASSERT_NO_FATAL_FAILURE(StepFromDigits(short_dec, 10, false, budget));
    ASSERT_NO_FATAL_FAILURE(StepFromDigits(hex, 16, false, budget));
    ASSERT_NO_FATAL_FAILURE(StepFromDigits(seven, 7, false, budget));
    ASSERT_NO_FATAL_FAILURE(StepFromDigits(bin, 2, true, budget));
    ASSERT_NO_FATAL_FAILURE(StepFromDigits(zeros, 36, true, budget));
    for (unsigned radix : {10u, 16u, 36u, 3u}) {
      ASSERT_NO_FATAL_FAILURE(StepToDigits(x, radix, budget));
    }
    ASSERT_NO_FATAL_FAILURE(StepToDigits(short_x, 10, budget));
    ASSERT_NO_FATAL_FAILURE(StepToDigits(Big(), 10, budget));
  }
}

TEST(BigIntWork, AStepRefusesAnotherJobsOperandsOrABadBudget) {
  Big a = Random(100), b = Random(60);
  GMATH_IntJob job;
  size_t on = 0, sn = 0;
  ASSERT_EQ(gmath_int_mul_begin(&job, a.view(), b.view(), kNoLimit, &on, &sn), GMATH_OK);
  std::vector<uint32_t> o = Garbage(on), s = Garbage(sn);
  GMATH_IntBuf out = Buf(o);
  uint64_t spent = 0;
  bool done = false;
  Big shorter = Random(99), negated = a;
  negated.neg = true;
  EXPECT_EQ(gmath_int_mul_step(&job, shorter.view(), b.view(), &out, s.data(), s.size(), kQ,
                               &spent, &done),
            GMATH_ERR_INVALID);
  EXPECT_EQ(gmath_int_mul_step(&job, negated.view(), b.view(), &out, s.data(), s.size(), kQ,
                               &spent, &done),
            GMATH_ERR_INVALID);
  EXPECT_EQ(gmath_int_mul_step(&job, a.view(), b.view(), &out, s.data(), s.size(), 0, &spent,
                               &done),
            GMATH_ERR_INVALID);
  EXPECT_EQ(gmath_int_mul_step(&job, a.view(), b.view(), &out, s.data(), sn - 1, kQ, &spent,
                               &done),
            GMATH_ERR_INVALID);
  /* a divide step on a multiply job */
  GMATH_IntBuf r = Buf(s);
  EXPECT_EQ(gmath_int_divrem_step(&job, a.view(), b.view(), &out, &r, nullptr, 0, kQ, &spent,
                                  &done),
            GMATH_ERR_INVALID);
  /* an uninitialised job */
  GMATH_IntJob fresh;
  std::memset(&fresh, 0, sizeof fresh);
  EXPECT_EQ(gmath_int_mul_step(&fresh, a.view(), b.view(), &out, s.data(), s.size(), kQ,
                               &spent, &done),
            GMATH_ERR_INVALID);
  /* and the right call still runs to the right answer */
  do {
    ASSERT_EQ(gmath_int_mul_step(&job, a.view(), b.view(), &out, s.data(), s.size(), kQ, &spent,
                                 &done),
              GMATH_OK);
  } while (!done);
}

/* A LIMIT found part way through a job ends it, and the step that found it
   kept the bound too. */
TEST(BigIntWork, ALimitFoundWhileSteppingEndsTheJob) {
  Big three;
  three.limbs = {3};
  Big e;
  e.limbs = {631};
  GMATH_IntJob job;
  size_t on = 0, sn = 0;
  ASSERT_EQ(gmath_int_pow_begin(&job, three.view(), e.view(), 1000, &on, &sn), GMATH_OK);
  std::vector<uint32_t> o = Garbage(on), s = Garbage(sn);
  GMATH_IntBuf out = Buf(o);
  uint64_t spent = 0;
  bool done = false;
  GMATH_Result rc;
  size_t steps = 0;
  do {
    rc = gmath_int_pow_step(&job, three.view(), &out, s.data(), s.size(), 1, &spent, &done);
    ASSERT_LT(spent, 1 + kQ);
    ASSERT_LT(++steps, 1000000u);
  } while (rc == GMATH_OK && !done);
  EXPECT_EQ(rc, GMATH_ERR_LIMIT);
  EXPECT_EQ(out.count, 0x7777u);
  EXPECT_EQ(gmath_int_pow_step(&job, three.view(), &out, s.data(), s.size(), 1, &spent, &done),
            GMATH_ERR_INVALID);
}

/* The bound does not depend on the operands' size: a step of a multiply of
   two 2^29-bit operands (a 2^30-bit product) is as short as any other.  The
   job is abandoned after a few steps. */
TEST(BigIntWorkLarge, AStepOfATwoToTheThirtyBitMultiplyIsBounded) {
  const size_t n = size_t(1) << 24; /* 2^29 bits */
  Big a = Random(n), b = Random(n);
  GMATH_IntJob job;
  size_t on = 0, sn = 0;
  ASSERT_EQ(gmath_int_mul_begin(&job, a.view(), b.view(), uint64_t(1) << 30, &on, &sn),
            GMATH_OK);
  std::vector<uint32_t> o(on), s(sn);
  size_t count = 0x7777;
  Stats st;
  for (uint64_t budget : {uint64_t(1), kQ, 10 * kQ, uint64_t(1000), uint64_t(1) << 20}) {
    GMATH_IntBuf out = {o.data(), o.size(), count, false};
    GMATH_Result rc;
    bool done = true;
    ASSERT_NO_FATAL_FAILURE(CheckStep(budget, [&](uint64_t * spent, bool * d) {
      return gmath_int_mul_step(&job, a.view(), b.view(), &out, s.data(), s.size(), budget,
                                spent, d);
    }, &rc, &done, &st));
    ASSERT_EQ(rc, GMATH_OK);
    ASSERT_FALSE(done);
  }
}

int main(int argc, char ** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
