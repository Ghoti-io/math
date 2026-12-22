/**
 * @file
 *
 * The argument reductions of the fast path of src/elementary/trig.c, each held to
 * the error bound its comment derives, against the 256-bit reduction of the slow
 * path: the two of Cody and Waite's method to 2^-79 of the remainder, and the one of
 * Payne and Hanek's to 2^-92.
 *
 * The corpus cannot say this: the slow path answers for a fast path whose error has
 * grown but which knows it, and a result is wrong for about one argument in 2^20 when
 * it does not.  This also says that the fast reductions are in fact taken: one that
 * always declines gives right answers, slowly.
 *
 * trig.c is included here under other names for its three public functions
 * (the library's own are linked in as well) so that its static reductions
 * and the constants are reachable.
 *
 * Copyright 2026 by Corey Pennycuff
 */

#include "test_helpers.h"

#include <ghoti.io/math/elementary.h>

#undef gmath_sin
#undef gmath_cos
#undef gmath_tan
#define gmath_sin test_copy_of_gmath_sin
#define gmath_cos test_copy_of_gmath_cos
#define gmath_tan test_copy_of_gmath_tan

#define GMATH_NO_FUSED_CHOICE 1 /* the functions included here, not the other copy of them */
#include "../../src/elementary/trig.c"

#include <cmath>
#include <cstdint>
#include <cstdio>

namespace {

struct Rng {
  uint64_t s = 0x9e3779b97f4a7c15ull;
  uint64_t next() {
    s ^= s << 13;
    s ^= s >> 7;
    s ^= s << 17;
    return s;
  }
  // [0, 1) with 53 random bits.
  double unit() { return static_cast<double>(next() >> 11) * 0x1p-53; }
};

// |(rh + rl) - r| / |r| for the remainder r = x - n*pi/2 of the slow path, x > 0;
// infinity if n is not its quotient mod 4.
double ReductionError(double x, int n, double rh, double rl) {
  rmp r;
  if (gmath_trig_reduce_mp(x, &r) != n) {
    return HUGE_VAL;
  }
  rmp sum = rm_add(rm_raw(gmath_bits(rh), 52, 1023), rm_raw(gmath_bits(rl), 52, 1023));
  return std::fabs(gmath_double(rm_pack(rm_div(rm_sub(sum, r), r), 52, 1023)));
}

// The fraction of a turn that gmath_trig_turns gives, from the product of m and the whole
// table of 2/pi and not a window of it: every exact reduction, that of the slow path
// included, starts from gmath_trig_turns, so no comparison among them sees a defect in it.
void WholeTurns(double x, int words, uint32_t * turns) {
  uint64_t b = gmath_bits(x);
  const uint32_t m[2] = {static_cast<uint32_t>(b), static_cast<uint32_t>((b >> 32) & 0xfffffu) | 0x100000u};
  const int count = GMATH_TWO_OVER_PI_WORDS;  // the first two are zero: the value is T * 2^(64 - 32 count)
  uint32_t product[GMATH_TWO_OVER_PI_WORDS + 3] = {0};
  for (int j = 0; j < 2; j++) {
    uint64_t carry = 0;
    for (int i = 0; i < count; i++) {
      uint64_t v = static_cast<uint64_t>(m[j]) * gmath_two_over_pi[count - 1 - i] + product[i + j] + carry;
      product[i + j] = static_cast<uint32_t>(v);
      carry = v >> 32;
    }
    product[count + j] = static_cast<uint32_t>(carry);
  }
  // x * 2/pi = product * 2^(q + 64 - 32 count); a unit of turns is 2^(2 - 32 words) of it.
  int right = 32 * count - 64 - (static_cast<int>(b >> 52) - 1075) - (32 * words - 2);
  ASSERT_GE(right, 0);
  for (int i = 0; i < words; i++) {
    uint64_t v = 0;
    for (int k = 1; k >= 0; k--) {
      int at = right / 32 + i + k;
      v = (v << 32) | (at < count + 3 ? product[at] : 0u);
    }
    turns[i] = static_cast<uint32_t>(v >> (right % 32));
  }
}

struct Tally {
  long tried = 0;
  long declined = 0;
  long wrong_n = 0;
  long wrong_rh = 0;
  long wrong_rl = 0;
  double worst = 0;
};

// Compare the fast reduction with the exact one at x (pi/4 < x < 2^30): the
// four-part one below 2^20 and the wide one from there.
void Compare(double x, Tally * t) {
  double fh, fl, eh, el;
  t->tried++;
  int nf = x < 0x1p20 ? reduce_fast(x, &fh, &fl) : reduce_fast_wide(x, &fh, &fl);
  if (nf < 0) {
    t->declined++;
    return;
  }
  int ne = reduce(x, &eh, &el);
  if (nf != ne) {
    if (++t->wrong_n <= 3) ADD_FAILURE() << std::hexfloat << x << ": n " << nf << " vs " << ne;
    return;
  }
  if (fh != eh) {
    if (++t->wrong_rh <= 3) ADD_FAILURE() << std::hexfloat << x << ": rh " << fh << " vs " << eh;
    return;
  }
  // Within 2^-79 of the remainder, the bound the fast path is built on; the wide
  // one has 2^-86.
  double err = ReductionError(x, nf, fh, fl);
  t->worst = std::fmax(t->worst, err);
  if (err > (x < 0x1p20 ? 0x1p-79 : 0x1p-86)) {
    if (++t->wrong_rl <= 3) ADD_FAILURE() << std::hexfloat << x << ": rl " << fl << " vs " << el << ", error " << err;
  }
}

void Expect(const Tally & t, const char * what, double max_declined_fraction) {
  std::printf("  %s: %ld arguments, %ld declined, worst error 2^%.1f of the remainder\n", what, t.tried, t.declined,
      std::log2(t.worst));
  EXPECT_EQ(t.wrong_n, 0) << what;
  EXPECT_EQ(t.wrong_rh, 0) << what;
  EXPECT_EQ(t.wrong_rl, 0) << what;
  EXPECT_GT(t.tried, 0) << what;
  EXPECT_LE(static_cast<double>(t.declined), max_declined_fraction * static_cast<double>(t.tried))
      << what << ": the fast reduction declines too often to be the fast path";
}

}  // namespace

TEST(TrigReduce, UniformAgreesAndIsTaken) {
  Rng r;
  Tally t;
  for (int i = 0; i < 100000; i++) {
    double x = GMATH_PIO4 + r.unit() * (0x1p20 - GMATH_PIO4);
    if (x > GMATH_PIO4 && x < 0x1p20) Compare(x, &t);
  }
  Expect(t, "uniform in (pi/4, 2^20)", 1e-4);
}

TEST(TrigReduce, EveryBinadeAgreesAndIsTaken) {
  Rng r;
  Tally t;
  for (int i = 0; i < 100000; i++) {
    int e = static_cast<int>(r.next() % 21) - 1;  // 2^-1 .. 2^19
    double x = std::ldexp(1.0 + r.unit(), e);
    if (x > GMATH_PIO4 && x < 0x1p20) Compare(x, &t);
  }
  Expect(t, "every binade", 1e-4);
}

TEST(TrigReduce, NearMultiplesOfPiOver2Agree) {
  // The doubles around k*pi/2 and at offsets that put the remainder anywhere
  // from 2^-60 up; the declined ones are the ones under the 2^-55 floor and
  // the ones the quotient rounds the wrong way, and are few.
  Rng r;
  Tally t;
  for (int i = 0; i < 100000; i++) {
    double k = static_cast<double>(1 + r.next() % 667544);
    double x = k * 1.5707963267948966;  // within ulp(x) of k*pi/2
    double u = std::ldexp(1.0, std::ilogb(x) - 52);
    int sh = static_cast<int>(r.next() % 34);
    double off = static_cast<double>(static_cast<int64_t>(r.next() % 2001) - 1000) * u * std::ldexp(1.0, sh);
    x += off;
    if (x > GMATH_PIO4 && x < 0x1p20) Compare(x, &t);
  }
  Expect(t, "near k*pi/2", 0.2);
}

TEST(TrigReduce, TheLimitsAreExclusiveAndBothSidesAgree) {
  // Just below 2^20 the four-part path may run, from 2^20 the wide one; at
  // and above 2^30 only the exact one runs, and the dispatcher gives the same
  // quadrant whichever it is.
  for (double limit : {0x1p20, 0x1p30}) {
    double below = limit;
    for (int i = 0; i < 64; i++) {
      below = std::nextafter(below, 0.0);
      Tally t;
      Compare(below, &t);
      EXPECT_EQ(t.wrong_n + t.wrong_rh + t.wrong_rl, 0);
      double rh, rl, eh, el;
      int n = reduce_any(below, &rh, &rl);
      int ne = reduce(below, &eh, &el);
      EXPECT_EQ(n, ne);
      EXPECT_EQ(rh, eh);
      EXPECT_LE(std::fabs(rl - el), 0x1p-79 * std::fabs(eh));
    }
  }
  // 2^20 and above, until 2^30: the wide path, close to the exact one.
  double mid = 0x1p20;
  for (int i = 0; i < 64; i++) {
    double rh, rl, eh, el;
    int n = reduce_any(mid, &rh, &rl);
    int ne = reduce(mid, &eh, &el);
    EXPECT_EQ(n, ne);
    EXPECT_EQ(rh, eh);
    EXPECT_LE(std::fabs(rl - el), 0x1p-79 * std::fabs(eh));
    mid = std::nextafter(mid, 1e30);
  }
  double above = 0x1p30;
  for (int i = 0; i < 64; i++) {
    double rh, rl, eh, el;
    int n = reduce_any(above, &rh, &rl);
    int ne = reduce(above, &eh, &el);
    EXPECT_EQ(n, ne);
    EXPECT_EQ(rh, eh);
    EXPECT_EQ(rl, el);  // the exact reduction itself: identical, not close
    above = std::nextafter(above, 1e30);
  }
}

TEST(TrigReduce, WideUniformAgreesAndIsTaken) {
  Rng r;
  Tally t;
  for (int i = 0; i < 100000; i++) {
    double x = 0x1p20 + r.unit() * (0x1p30 - 0x1p20);
    if (x >= 0x1p20 && x < 0x1p30) Compare(x, &t);
  }
  Expect(t, "uniform in [2^20, 2^30)", 1e-4);
}

TEST(TrigReduce, WideEveryBinadeAgreesAndIsTaken) {
  Rng r;
  Tally t;
  for (int i = 0; i < 100000; i++) {
    int e = 20 + static_cast<int>(r.next() % 10);  // 2^20 .. 2^29
    double x = std::ldexp(1.0 + r.unit(), e);
    if (x >= 0x1p20 && x < 0x1p30) Compare(x, &t);
  }
  Expect(t, "wide, every binade", 1e-4);
}

TEST(TrigReduce, WideNearMultiplesOfPiOver2Agree) {
  // The doubles around k*pi/2 for k up to the top of the range (n < 2^29.35),
  // k*pi/2 formed from the double-double pi/2 so that it is within an ulp of
  // the true multiple: remainders of the size of ulp(x), 2^-23 down, and the
  // cancellation that goes with them.  (The worst cases, down to 2^-59, are in
  // the next test.)
  Rng r;
  Tally t;
  for (int i = 0; i < 100000; i++) {
    double k = static_cast<double>(667544 + r.next() % (683565275 - 667544));
    gmath_pair p = gmath_two_prod(k, GMATH_PIO2_HI);
    double x = p.hi + (p.lo + k * GMATH_PIO2_LO);
    double u = std::ldexp(1.0, std::ilogb(x) - 52);
    int sh = static_cast<int>(r.next() % 8);
    double off = static_cast<double>(static_cast<int64_t>(r.next() % 2001) - 1000) * u * std::ldexp(1.0, sh);
    x += off;
    if (x >= 0x1p20 && x < 0x1p30) Compare(x, &t);
  }
  Expect(t, "wide, near k*pi/2", 0.01);
}

TEST(TrigReduce, WideWorstCasesAboveTheFloorAgree) {
  // The doubles of [2^20, 2^30) closest to a multiple of pi/2 whose remainder
  // is still above the 2^-55 floor (2^-54.1 and up): the smallest remainders
  // the wide path takes, so the largest relative error it has.
  Tally t;
  for (double x : {0x1.9eb7148f354d6p+20, 0x1.9eb7148f354d6p+21, 0x1.9eb7148f354d6p+22,
                   0x1.b951f1572eba5p+28, 0x1.b951f1572eba5p+29}) {
    Compare(x, &t);
    Compare(std::nextafter(x, 0.0), &t);
    Compare(std::nextafter(x, 1e30), &t);
  }
  Expect(t, "wide, worst cases above the floor", 0.0);
}

TEST(TrigReduce, EdgesAgree) {
  // The doubles either side of pi/4 (the quotient is 0 or 1 there) and the
  // doubles at k*pi/2 for small k (remainders near 1e-16, above the floor).
  Tally t;
  double x = GMATH_PIO4;
  for (int i = 0; i < 200; i++) {
    x = std::nextafter(x, 2.0);
    Compare(x, &t);
  }
  Expect(t, "just above pi/4", 1.0);
  Tally u;
  for (double y : {1.5707963267948966, 3.141592653589793, 4.71238898038469, 6.283185307179586}) {
    Compare(y, &u);
    Compare(std::nextafter(y, 0.0), &u);
    Compare(std::nextafter(y, 10.0), &u);
  }
  Expect(u, "k*pi/2 for k = 1..4", 0.0);
}

TEST(TrigReduce, DeclinesUnderTheFloorAndTheExactReductionTakesOver) {
  // 0x1.6c6cbc45dc8dep+5 and its doublings are the doubles below 2^20 closest
  // to a multiple of pi/2 (remainders 2^-60.5, 2^-59.5, ...); the fast path
  // owes them to the exact reduction up to 2^-55.5, and takes the next two.
  const struct {
    double x;
    bool declined;
  } cases[] = {
      {0x1.6c6cbc45dc8dep+5, true}, {0x1.6c6cbc45dc8dep+6, true},
      {0x1.6c6cbc45dc8dep+7, true}, {0x1.6c6cbc45dc8dep+8, true},
      {0x1.6c6cbc45dc8dep+9, true}, {0x1.6c6cbc45dc8dep+10, true},
      {0x1.6c6cbc45dc8dep+11, false}, {0x1.6c6cbc45dc8dep+12, false},
  };
  for (const auto & c : cases) {
    double fh, fl, eh, el, ah, al;
    int nf = reduce_fast(c.x, &fh, &fl);
    EXPECT_EQ(nf < 0, c.declined) << std::hexfloat << c.x;
    int ne = reduce(c.x, &eh, &el);
    int na = reduce_any(c.x, &ah, &al);
    EXPECT_EQ(na, ne);
    EXPECT_EQ(ah, eh);
    if (c.declined) {
      EXPECT_EQ(al, el);  // the exact reduction itself
    } else {
      EXPECT_LE(std::fabs(al - el), 0x1p-79 * std::fabs(eh));
    }
  }
}

TEST(TrigReduce, WideDeclinesUnderTheFloorAndTheExactReductionTakesOver) {
  // 0x1.b951f1572eba5p+23 and its doublings are the doubles in [2^20, 2^30)
  // closest to a multiple of pi/2 (remainders 2^-59.03, 2^-58.03, ...); the
  // wide path owes the first five to the exact reduction (under 2^-55) and
  // takes the last two.
  const struct {
    double x;
    bool declined;
  } cases[] = {
      {0x1.b951f1572eba5p+23, true}, {0x1.b951f1572eba5p+24, true},
      {0x1.b951f1572eba5p+25, true}, {0x1.b951f1572eba5p+26, true},
      {0x1.b951f1572eba5p+27, true}, {0x1.b951f1572eba5p+28, false},
      {0x1.b951f1572eba5p+29, false},
  };
  for (const auto & c : cases) {
    double fh, fl, eh, el, ah, al;
    int nf = reduce_fast_wide(c.x, &fh, &fl);
    EXPECT_EQ(nf < 0, c.declined) << std::hexfloat << c.x;
    int ne = reduce(c.x, &eh, &el);
    int na = reduce_any(c.x, &ah, &al);
    EXPECT_EQ(na, ne);
    EXPECT_EQ(ah, eh);
    if (c.declined) {
      EXPECT_EQ(al, el);
    } else {
      EXPECT_LE(std::fabs(al - el), 0x1p-79 * std::fabs(eh));
    }
  }
}

TEST(TrigReduce, TheTurnsAreThoseOfTheWholeProduct) {
  // The window leaves out less than 2^53 units of its last word, and never adds.
  Rng r;
  auto check = [&](double x) {
    for (int words : {GMATH_TRIG_WINDOW, GMATH_TRIG_WINDOW_MP}) {
      uint32_t got[GMATH_TRIG_WINDOW_MP], want[GMATH_TRIG_WINDOW_MP];
      gmath_trig_turns(x, words, got);
      WholeTurns(x, words, want);
      uint64_t borrow = 0, low = 0, high = 0;
      for (int i = 0; i < words; i++) {
        uint64_t d = static_cast<uint64_t>(want[i]) - got[i] - borrow;
        borrow = (d >> 32) & 1u;
        (i < 2 ? low : high) |= i == 1 ? d << 32 : d & 0xffffffffu;
      }
      ASSERT_EQ(high, 0u) << std::hexfloat << x << ", " << words << " words";
      ASSERT_LE(low, uint64_t{1} << 53) << std::hexfloat << x << ", " << words << " words";
    }
  };
  for (int i = 0; i < 100000; i++) {
    check(std::ldexp(1.0 + r.unit(), i % 1024));
  }
  for (int k = -849; k < 174; k++) {
    check(std::ldexp(0x1.6ac5b262ca1ffp+849, k));
  }
  check(std::nextafter(GMATH_PIO4, 1.0));
  check(0x1.fffffffffffffp1023);
}

TEST(TrigReduce, TheExactReductionMeetsItsBound) {
  // Every exponent, at random and at the doubles closest to a multiple of pi/2 over the
  // whole format (tools/oracle/check_closest_multiple.py) with their doublings.
  Rng r;
  double worst = 0;
  auto check = [&](double x) {
    double rh, rl;
    int n = reduce(x, &rh, &rl);
    double err = ReductionError(x, n, rh, rl);
    worst = std::fmax(worst, err);
    EXPECT_LE(err, 0x1p-92) << std::hexfloat << x;
    EXPECT_LE(std::fabs(rh), GMATH_PIO4) << std::hexfloat << x;
  };
  for (int i = 0; i < 200000; i++) {
    double x = std::ldexp(1.0 + r.unit(), i % 1024);
    check(x);
  }
  for (int k = -3; k < 20; k++) {
    check(std::ldexp(0x1.6ac5b262ca1ffp+849, k));
    check(std::ldexp(0x1.6c6cbc45dc8dep+8, k));
  }
  double x = GMATH_PIO4;
  for (int i = 0; i < 200; i++) {
    x = std::nextafter(x, 2.0);
    check(x);
  }
  check(0x1.fffffffffffffp1023);
  std::printf("  exact reduction: worst error 2^%.1f of the remainder\n", std::log2(worst));
}

int main(int argc, char ** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
