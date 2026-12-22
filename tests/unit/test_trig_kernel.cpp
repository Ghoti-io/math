/**
 * @file
 *
 * The table-driven kernel of src/elementary/trig.c against an independent
 * double-double Taylor series.
 *
 * The corpus says the results are right at the inputs it holds; this says the table
 * is: every row, in every column, against a series evaluated here in double-double
 * (about 2^-100) from nothing but + - * /; that the row index is in range for
 * every argument the kernel can see; and that the kernel meets its error bound in
 * every row, at both ends and between.
 *
 * What it cannot see: a one-ulp change of a low column, 2^-107 of the value.
 *
 * trig.c is included here under other names for its three public functions
 * (the library's own are linked in as well) so that its static kernel and
 * table are reachable.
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

// A double-double, value hi + lo.  The operations are only as good as this
// test needs (about 2^-100 relative), built from the error-free
// transformations of trig.c.
struct DD {
  double hi;
  double lo;
};

DD Norm(double hi, double lo) {
  gmath_pair r = gmath_fast_two_sum(hi, lo);
  return {r.hi, r.lo};
}

DD Neg(DD a) { return {-a.hi, -a.lo}; }

DD Add(DD a, DD b) {
  gmath_pair s = gmath_two_sum(a.hi, b.hi);
  return Norm(s.hi, s.lo + (a.lo + b.lo));
}

DD Sub(DD a, DD b) { return Add(a, Neg(b)); }

DD Mul(DD a, DD b) {
  gmath_pair p = gmath_two_prod(a.hi, b.hi);
  return Norm(p.hi, p.lo + (a.hi * b.lo + a.lo * b.hi));
}

DD DivInt(DD a, double d) {
  double q1 = a.hi / d;
  gmath_pair p = gmath_two_prod(q1, d);
  double rem = ((a.hi - p.hi) - p.lo) + a.lo;
  return Norm(q1, rem / d);
}

// sin x and cos x for |x| < 1, by their Taylor series: the last term kept is
// below 1e-37.
void SinCos(DD x, DD * s, DD * c) {
  DD x2 = Mul(x, x);
  DD ts = x, tc = {1.0, 0.0};
  DD ss = x, cs = tc;
  for (int k = 1; k <= 16; k++) {
    ts = Neg(DivInt(Mul(ts, x2), (2.0 * k) * (2.0 * k + 1.0)));
    tc = Neg(DivInt(Mul(tc, x2), (2.0 * k - 1.0) * (2.0 * k)));
    ss = Add(ss, ts);
    cs = Add(cs, tc);
  }
  *s = ss;
  *c = cs;
}

struct Rng {
  uint64_t s = 0x2545f4914f6cdd1dull;
  uint64_t next() {
    s ^= s << 13;
    s ^= s >> 7;
    s ^= s << 17;
    return s;
  }
  double unit() { return static_cast<double>(next() >> 11) * 0x1p-53; }
};

// The a of row k, exactly.
double RowA(int k) { return k / 256.0; }

// The largest k a reduced argument can reach.
constexpr int kLastRow = 201;

// Row k of the table as a pointer into it.
int RowIndex(const double * row) {
  return static_cast<int>((row - &gmath_trig_rows[0][0]) / 4);
}

// |v - ref| / (z u |ref|) for the kernel's sine (cosine = 0) or cosine of h + l.
double KernelError(double h, double l, int cosine) {
  double b;
  const double * r = gmath_trig_front(h, &b);
  double z = b * b;
  gmath_pair v = cosine
      ? gmath_trig_sum(r[GMATH_TRIG_COS], r[GMATH_TRIG_COS + 1], -r[GMATH_TRIG_SIN], -r[GMATH_TRIG_SIN + 1], b, z, l)
      : gmath_trig_sum(r[GMATH_TRIG_SIN], r[GMATH_TRIG_SIN + 1], r[GMATH_TRIG_COS], r[GMATH_TRIG_COS + 1], b, z, l);
  DD s, c;
  SinCos(DD{h, l}, &s, &c);
  DD ref = cosine ? c : s;
  return std::fabs(Sub(DD{v.hi, v.lo}, ref).hi / ref.hi) / (z * 0x1p-53);
}

}  // namespace

TEST(TrigKernel, TableRowsMatchAnIndependentSeries) {
  for (int k = 0; k < GMATH_TRIG_ROWS; k++) {
    DD s, c;
    SinCos(DD{RowA(k), 0.0}, &s, &c);
    const double * r = gmath_trig_rows[k];
    SCOPED_TRACE(testing::Message() << "row " << k);
    // The high columns are the correctly rounded values, the low ones the rest of a
    // double-double, to 2^-100 of the value.
    EXPECT_EQ(r[GMATH_TRIG_SIN], s.hi);
    EXPECT_EQ(r[GMATH_TRIG_COS], c.hi);
    EXPECT_LE(std::fabs(r[GMATH_TRIG_SIN + 1] - s.lo), 0x1p-100 * std::fabs(s.hi));
    EXPECT_LE(std::fabs(r[GMATH_TRIG_COS + 1] - c.lo), 0x1p-100 * std::fabs(c.hi));
  }
}

TEST(TrigKernel, TwoRowsAreOneCacheLine) {
  EXPECT_EQ(sizeof gmath_trig_rows[0], 32u);
  EXPECT_EQ(reinterpret_cast<uintptr_t>(&gmath_trig_rows[0][0]) % 32, 0u);
}

TEST(TrigKernel, TheRowIndexIsInRangeForEveryReducedArgument) {
  double b;
  for (int k = 0; k <= kLastRow; k++) {
    // The grid point, and the last doubles on its side of the points halfway to its
    // neighbors.
    EXPECT_EQ(RowIndex(gmath_trig_front(RowA(k), &b)), k);
    EXPECT_EQ(b, 0.0);
    double above = std::nextafter(RowA(k) + 0x1p-9, 0.0);
    EXPECT_EQ(RowIndex(gmath_trig_front(above, &b)), k);
    EXPECT_EQ(b, above - RowA(k));
    if (k > 0) {
      double below = std::nextafter(RowA(k) - 0x1p-9, 1.0);
      EXPECT_EQ(RowIndex(gmath_trig_front(below, &b)), k);
      EXPECT_EQ(b, below - RowA(k));
    }
    // Halfway itself goes to either, exactly.
    double half = RowA(k) + 0x1p-9;
    int row = RowIndex(gmath_trig_front(half, &b));
    EXPECT_EQ(RowA(row) + b, half);
    EXPECT_EQ(std::fabs(b), 0x1p-9);
  }
  // The largest h the kernel sees is the double nearest pi/4 (test_trig_reduce.cpp).
  EXPECT_EQ(RowIndex(gmath_trig_front(GMATH_PIO4, &b)), kLastRow);
  EXPECT_EQ(RowIndex(gmath_trig_front(0x1p-61, &b)), 0);
  EXPECT_EQ(b, 0x1p-61);
  // The mask: an h that no reduction returns still reads a row of the table.
  for (double h : {1.0, 1.5, 2.0, 100.0, 0x1p20, 1e300, 0x1.fffffffffffffp1023}) {
    int idx = RowIndex(gmath_trig_front(h, &b));
    EXPECT_GE(idx, 0) << h;
    EXPECT_LT(idx, GMATH_TRIG_ROWS) << h;
  }
}

TEST(TrigKernel, EveryRowMeetsTheErrorBound) {
  // Both ends of every row, where z is largest, and points between, with and without
  // a tail l: 8.1 u z for the sine and 3.6 u z for the cosine, as derived above
  // gmath_trig_sum.  Below |b| = 2^-13 the terms that do not shrink with z, and this
  // test's own reference, count as well, and the point is left out.
  Rng r;
  double worst[2] = {0, 0};
  for (int k = 0; k <= kLastRow; k++) {
    for (int i = 0; i < 400; i++) {
      double t = i < 4 ? (i % 2 ? 1.0 : -1.0) : 2.0 * r.unit() - 1.0;
      double h = RowA(k) + t * std::nextafter(0x1p-9, 0.0);
      if (std::fabs(t) < 0x1p-4 || h <= 0.0 || h > GMATH_PIO4) {
        continue;
      }
      double l = i % 2 ? (r.unit() - 0.5) * 0x1p-52 * h : 0.0;
      worst[0] = std::fmax(worst[0], KernelError(h, l, 0));
      worst[1] = std::fmax(worst[1], KernelError(h, l, 1));
    }
  }
  std::printf("  worst error: sin %.2f u z, cos %.2f u z\n", worst[0], worst[1]);
  EXPECT_LE(worst[0], 8.1);
  EXPECT_LE(worst[1], 3.6);
}

int main(int argc, char ** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
