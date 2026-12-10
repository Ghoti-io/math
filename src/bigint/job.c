/*
 * SPDX-License-Identifier: LGPL-3.0-only
 *
 * Copyright (C) 2026 Corey Pennycuff
 *
 * This file is part of Ghoti.io Math.
 *
 * Ghoti.io Math is free software: you can redistribute it and/or modify it
 * under the terms of the GNU Lesser General Public License version 3 as
 * published by the Free Software Foundation.
 *
 * Ghoti.io Math is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
 * or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU Lesser General Public
 * License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

/**
 * @file
 *
 * The resumable arbitrary-precision operations: multiply, divide, power and
 * the digit conversions (bigint.h), each a state machine over the words of a
 * caller-owned GMATH_IntJob, advanced one quantum at a time.  The direct calls
 * are the same jobs stepped with an unlimited budget.
 *
 * Methods: the schoolbook product at and below GMI_KT limbs, Karatsuba's three
 * half-size products (1962) above, and from GMI_NTT limbs a number-theoretic
 * transform modulo three primes with the Chinese remainder theorem in Garner's
 * form; Knuth's Algorithm D (TAOCP vol. 2, 4.3.1) for division, and from
 * GMI_DIV limbs Newton's reciprocal (Brent and Zimmermann, Modern Computer
 * Arithmetic, 2010, Algorithm 3.5) with block quotients; left-to-right binary
 * exponentiation; for digits, Horner's rule and repeated short division, and
 * from GMI_FROM digits and GMI_TO limbs divide and conquer over the squares of
 * a power of the radix (MCA 1.7).  The design, the work measure and its bound,
 * and the measurements behind the thresholds are in documentation/design.md,
 * "Arbitrary-precision integers".
 *
 * The job holds no pointer.  A step receives the operands and buffers again,
 * as "spaces" (operand a, operand b, the result, the scratch, the remainder),
 * and every frame names its regions as a space and an offset.
 */

#include <ghoti.io/math/macros.h>

#include <ghoti.io/math/bigint.h>

#include "bigint_internal.h"

#include <string.h>

/* Schoolbook at and below this many limbs (both of a product's factors). */
#define GMI_KT 32u
/* The most limbs (or digits) one linear quantum passes over. */
#define GMI_CH 1024u

/*
 * Where the subquadratic methods take over, measured (design.md,
 * "Arbitrary-precision integers", gives the instrument and the figures):
 * GMI_NTT the smaller factor's limbs from which a product is a
 * number-theoretic transform rather than Karatsuba; GMI_DIV the divisor limbs
 * (those the quotient needs) from which a division goes by Newton's
 * reciprocal rather than Algorithm D, as does one by a divisor of GMI_DIVQ
 * limbs or more whose quotient needs at most a quarter of them; GMI_TO the
 * limbs from which writing digits divides by powers of the radix rather than
 * by one limb at a time;
 * GMI_FROM the digits from which reading multiplies halves by powers of the
 * radix rather than one chunk at a time.  GMI_RB is the reciprocal's base,
 * computed by Algorithm D, and GMI_TOLEAF and GMI_FROMLEAF are log2 of the
 * limbs of the conversions' smallest pieces.
 *
 * A test build defines GMATH_BIGINT_SMALL_THRESHOLDS to take every new method
 * at the smallest sizes it accepts, so that the whole corpus goes through it.
 */
#if defined(GMATH_BIGINT_TUNABLE)
/* tools/bench-bigint.c's build: the thresholds are variables it sets. */
extern uint64_t gmath_bigint_tune[8];
uint64_t gmath_bigint_tune[8] = {11000u, 1536u, 32u, 768u, 4u, 12000u, 4u, 512u};
#define GMI_NTT gmath_bigint_tune[0]
#define GMI_DIV gmath_bigint_tune[1]
#define GMI_RB gmath_bigint_tune[2]
#define GMI_TO gmath_bigint_tune[3]
#define GMI_TOLEAF gmath_bigint_tune[4]
#define GMI_FROM gmath_bigint_tune[5]
#define GMI_FROMLEAF gmath_bigint_tune[6]
#define GMI_DIVQ gmath_bigint_tune[7]
#elif defined(GMATH_BIGINT_SMALL_THRESHOLDS)
#define GMI_NTT 1u
#define GMI_DIV 2u
#define GMI_RB 2u
#define GMI_TO 2u
#define GMI_TOLEAF 1u
#define GMI_FROM 2u
#define GMI_FROMLEAF 1u
#define GMI_DIVQ 2u
#else
#define GMI_NTT 11000u
#define GMI_DIV 1536u
#define GMI_RB 32u
#define GMI_TO 768u
#define GMI_TOLEAF 4u
#define GMI_FROM 12000u
#define GMI_FROMLEAF 4u
#define GMI_DIVQ 512u
#endif

/* The job's words. */
#define J_MAGIC 0
#define J_STATE 1
#define J_MAXB 2
#define J_AN 3
#define J_ANEG 4
#define J_BN 5
#define J_BNEG 6
#define J_OUTN 7  /* result limbs (quotient for divide; characters for to_digits) */
#define J_OUT2N 8 /* remainder limbs */
#define J_SCRN 9  /* scratch limbs */
#define J_PH 10   /* the driver's phase */
#define J_SP 11   /* frames in use */
#define J_X0 12   /* 12..31: the driver's own words */
#define J_FRAMES 32
#define FW 16
#define MAXF ((GMATH_INT_JOB_WORDS - J_FRAMES) / FW)

#define MAGIC UINT64_C(0x474D4A4F42000000) /* "GMJOB" */
enum { K_MUL = 1, K_DIV, K_POW, K_FROM, K_TO };
enum { ST_RUN = 0, ST_DONE = 1, ST_FAILED = 2 };

/* A frame's words. */
#define F_KIND 0
#define F_PH 1
#define F_XS 2
#define F_XO 3
#define F_XA 4
#define F_YS 5
#define F_YO 6
#define F_YA 7
#define F_N 8
#define F_ZS 9
#define F_ZO 10
#define F_SO 11
#define F_I 12
#define F_C 13
#define F_P 14
#define F_PA 15
enum { FK_UNB = 1, FK_KARA, FK_NTT, FK_KDIV, FK_RECIP, FK_BDIV };

/* Spaces. */
enum { SA = 0, SB, SO, SS, SR, NSPACES };

typedef struct {
  uint64_t * w;
  GMATH_Limb * sp[NSPACES];
  uint64_t spn[NSPACES];
  const char * text;     /* from_digits */
  char * chars;          /* to_digits */
  GMATH_IntBuf * out;    /* the result, or the quotient */
  GMATH_IntBuf * out2;   /* the remainder */
  size_t * out_length;   /* to_digits */
  uint64_t spent;    /* in iterations; reported times 32 */
  uint64_t budget;   /* in iterations, rounded up */
} gctx;

/*
 * Every limb, digit and character a job touches goes through LIMB, TEXT,
 * CHARS, AT (a limb through a pointer from base) or a span helper below.  A
 * test build defines
 * GMATH_BIGINT_WORK_PROBE, and then each touch is counted in
 * gmath_bigint_probe_touched: a measure of the work done that does not come
 * from the job's own accounting, against which that accounting is checked.
 */
#ifdef GMATH_BIGINT_WORK_PROBE
extern uint64_t gmath_bigint_probe_touched;
uint64_t gmath_bigint_probe_touched;
static GMATH_Limb * probe_limb(GMATH_Limb * p) {
  gmath_bigint_probe_touched++;
  return p;
}
static const char * probe_text(const char * p) {
  gmath_bigint_probe_touched++;
  return p;
}
static char * probe_char(char * p) {
  gmath_bigint_probe_touched++;
  return p;
}
#define LIMB(c, s, o) (*probe_limb(&(c)->sp[(s)][(o)]))
#define TEXT(c, i) (*probe_text(&(c)->text[(i)]))
#define CHARS(c, i) (*probe_char(&(c)->chars[(i)]))
#define PROBE_SPAN(n) (gmath_bigint_probe_touched += (n))
#define AT(p, i) (*probe_limb(&(p)[(i)]))
#else
#define LIMB(c, s, o) ((c)->sp[(s)][(o)])
#define TEXT(c, i) ((c)->text[(i)])
#define CHARS(c, i) ((c)->chars[(i)])
#define PROBE_SPAN(n) ((void) 0)
#define AT(p, i) ((p)[(i)])
#endif

/* Limb o of space s, for a loop that then indexes it with AT. */
static GMATH_Limb * base(gctx * c, uint64_t s, uint64_t o) {
  return c->sp[s] + o;
}

/* Zero n limbs at p, n of them touched. */
static void zero_limbs(GMATH_Limb * p, uint64_t n) {
  memset(p, 0, (size_t) n * sizeof(GMATH_Limb));
  PROBE_SPAN(n);
}

static uint64_t min64(uint64_t x, uint64_t y) {
  return x < y ? x : y;
}

/* ------------------------------------------------------------------------ */
/* Scratch measures: these mirror the frames' layouts exactly                */
/* ------------------------------------------------------------------------ */

static uint64_t kara_scratch(uint64_t n) {
  uint64_t s = 0;
  while (n > GMI_KT) {
    uint64_t l = n - n / 2u;
    s += 4u * (l + 1u);
    n = l + 1u;
  }
  return s;
}

/*
 * The number-theoretic transform's longest length (its log, and the length
 * taken), its leaves, and the most butterflies one quantum of an inner pass
 * does.  The test build's are short, so that its products are cut into pieces
 * of Y as well as of X, and its transforms into passes and quanta of passes.
 */
#define NTT_LOG_MAX 27u
#ifdef GMATH_BIGINT_SMALL_THRESHOLDS
#define NTT_MAX (UINT64_C(1) << 7)
#define NTT_LEAF_LOG 3u
#define NTT_PASS 4u
#else
#define NTT_MAX (UINT64_C(1) << NTT_LOG_MAX)
#define NTT_LEAF_LOG 7u
#define NTT_PASS 512u
#endif

static uint64_t max64(uint64_t x, uint64_t y) {
  return x > y ? x : y;
}

/* A measure's sum, saturating: a saturated measure is refused by fits_size. */
static uint64_t sadd(uint64_t x, uint64_t y) {
  return x > UINT64_MAX - y ? UINT64_MAX : x + y;
}

static unsigned ceil_log2(uint64_t n) {
  unsigned k = 0;
  while ((UINT64_C(1) << k) < n) {
    k++;
  }
  return k;
}

/* log2 of the transform length for factors of xa and ya limbs, both at least 1. */
static unsigned ntt_log(uint64_t xa, uint64_t ya) {
  return ceil_log2(xa + ya - 1u);
}


/*
 * The limbs of Y one transform takes from a Y of ya limbs, X being xa >= ya:
 * all of it, unless the product is too long for one transform and Y is longer
 * than half of one, when Y is cut into pieces of half a transform, so that the
 * pieces of X that go with each are at least as long.
 */
static uint64_t ntt_ypiece(uint64_t xa, uint64_t ya) {
  if (ya <= NTT_MAX / 2u || xa + ya - 1u <= NTT_MAX) {
    return ya;
  }
  uint64_t k = ya / (NTT_MAX / 2u) + (ya % (NTT_MAX / 2u) != 0); /* the pieces, as even as can be */
  return ya / k + (ya % k != 0);
}

/* The limbs of Y the general product's next piece goes with (see unb_step). */
static uint64_t unb_ypiece(uint64_t xa, uint64_t ya) {
  return ya <= GMI_KT || ya < GMI_NTT ? ya : ntt_ypiece(xa, ya);
}

/* The most limbs of X one transform takes with a piece of Y of yb limbs (yb <= NTT_MAX). */
static uint64_t ntt_piece(uint64_t xa, uint64_t yb) {
  return min64(xa, NTT_MAX + 1u - yb);
}

/*
 * The scratch of a product of at most xa by ya limbs, whatever its factors trim
 * to: the measure is nondecreasing in both, which is what lets a frame push a
 * product its region's limbs bound without knowing their values.
 */
static uint64_t mul_scratch(uint64_t xa, uint64_t ya) {
  if (xa < ya) {
    uint64_t t = xa;
    xa = ya;
    ya = t;
  }
  uint64_t yk = min64(ya, GMI_NTT - 1u);
  uint64_t s = yk == 0 ? 0u : yk <= GMI_KT ? 2u * GMI_KT : 2u * yk + kara_scratch(yk);
  if (ya >= GMI_NTT) {
    /* A piece of X and its piece of Y are at most m limbs together, and m is
       nondecreasing in both; the transform's scratch is the residues of the
       three primes and one more transform. */
    uint64_t m = min64(sadd(xa, ya), NTT_MAX + 1u);
    s = max64(s, m + (UINT64_C(4) << ceil_log2(m - 1u)));
  }
  return s;
}

/* ------------------------------------------------------------------------ */
/* Frames                                                                    */
/* ------------------------------------------------------------------------ */

/* How many iterations the next linear quantum of a pass from i to end does. */
static uint64_t chunk(uint64_t i, uint64_t end) {
  return min64(GMI_CH, end - i);
}

/*
 * Copy n limbs from one region to another, a quantum at a time, the place in
 * *pi (zero before and after).  True when the copy is done.
 */
static bool copy_span(gctx * c, uint64_t ss, uint64_t so, uint64_t ds, uint64_t dofs, uint64_t n,
                      uint64_t * pi) {
  uint64_t i = *pi;
  uint64_t k = chunk(i, n);
  if (k > 0) {
    memcpy(&LIMB(c, ds, dofs + i), &LIMB(c, ss, so + i), k * sizeof(GMATH_Limb));
    PROBE_SPAN(2u * k);
  }
  c->spent += k;
  *pi = i + k;
  if (i + k == n) {
    *pi = 0;
    return true;
  }
  return false;
}

static uint64_t * top_frame(gctx * c) {
  return c->w + J_FRAMES + (c->w[J_SP] - 1u) * FW;
}

static bool region_ok(const gctx * c, uint64_t s, uint64_t o, uint64_t n) {
  if (s >= NSPACES) {
    return false;
  }
  /* An empty region reads nothing, wherever it starts. */
  return n == 0 || (o <= c->spn[s] && n <= c->spn[s] - o);
}

static GMATH_Result push(gctx * c, uint64_t kind, uint64_t xs, uint64_t xo, uint64_t xa,
                         uint64_t ys, uint64_t yo, uint64_t ya, uint64_t n, uint64_t zs,
                         uint64_t zo, uint64_t so) {
  uint64_t sp = c->w[J_SP];
  if (sp >= MAXF) {
    return GMATH_ERR_INTERNAL;
  }
  /* FK_UNB: any factors; FK_KARA: n limbs each; FK_NTT: a transform of 2^n. */
  uint64_t zn = kind == FK_KARA ? 2u * n : xa + ya;
  uint64_t sn = kind == FK_UNB    ? mul_scratch(xa, ya)
                : kind == FK_KARA ? kara_scratch(n)
                                  : UINT64_C(4) << n;
  bool ntt_bad = kind == FK_NTT && (n > NTT_LOG_MAX || xa == 0 || ya == 0 ||
                                    xa + ya - 1u > (UINT64_C(1) << n));
  if (ntt_bad || !region_ok(c, xs, xo, xa) || !region_ok(c, ys, yo, ya) || !region_ok(c, zs, zo, zn) ||
      !region_ok(c, SS, so, sn)) {
    return GMATH_ERR_INTERNAL;
  }
  if (kind == FK_UNB) {
    n = zn; /* the limbs of Z, which trimming the factors does not change */
  }
  uint64_t * f = c->w + J_FRAMES + sp * FW;
  memset(f, 0, FW * sizeof *f);
  f[F_KIND] = kind;
  f[F_XS] = xs;
  f[F_XO] = xo;
  f[F_XA] = xa;
  f[F_YS] = ys;
  f[F_YO] = yo;
  f[F_YA] = ya;
  f[F_N] = n;
  f[F_ZS] = zs;
  f[F_ZO] = zo;
  f[F_SO] = so;
  c->w[J_SP] = sp + 1u;
  return GMATH_OK;
}

static void pop(gctx * c) {
  c->w[J_SP]--;
}

/* Z[0 .. xa + ya) = X[0 .. xa) * Y[0 .. ya), Z already zero. */
static void schoolbook(gctx * c, uint64_t xs, uint64_t xo, uint64_t xa, uint64_t ys,
                       uint64_t yo, uint64_t ya, uint64_t zs, uint64_t zo) {
  for (uint64_t j = 0; j < ya; ++j) {
    uint64_t yj = LIMB(c, ys, yo + j);
    uint64_t carry = 0;
    for (uint64_t i = 0; i < xa; ++i) {
      uint64_t t = (uint64_t) LIMB(c, xs, xo + i) * yj + LIMB(c, zs, zo + i + j) + carry;
      LIMB(c, zs, zo + i + j) = (GMATH_Limb) t;
      carry = t >> 32;
    }
    LIMB(c, zs, zo + xa + j) = (GMATH_Limb) carry;
  }
}

/*
 * The general product: Z[0 .. zn) = X * Y, zn the xa + ya limbs it was pushed
 * with.  It first drops the factors' zero top limbs, so that a short value in
 * a long region costs what its own limbs do, and puts the longer first.  A
 * product one transform can take is then handed to it whole, straight into Z;
 * any other is cut into pieces of X (GMI_KT limbs when Y is that short or
 * shorter, as long as Y below GMI_NTT, as long as one transform allows above),
 * each multiplied into scratch and added into Z at its offset.  A Y longer
 * than half a transform, in a product too long for one, is itself cut into
 * even pieces of at most half a transform, each taken with every piece of X
 * in turn as a product of its own placed at the Y piece's offset (the frame's
 * Y, Z and limbs of Z are moved on to the next).  A piece's sum then carries
 * on into the product of the earlier pieces of Y, as far as it has to; never
 * past Z's end, since every partial sum is at most X Y.
 */
enum { U_TRIMX = 0, U_TRIMY, U_ZERO, U_PIECE, U_ADD };

static GMATH_Result unb_step(gctx * c, uint64_t * f) {
  uint64_t xa = f[F_XA], ya = f[F_YA], zn = f[F_N];
  uint64_t zs = f[F_ZS], zo = f[F_ZO], so = f[F_SO];
  switch (f[F_PH]) {
  case U_TRIMX:
  case U_TRIMY: { /* drop zero top limbs, a quantum at a time */
    bool isx = f[F_PH] == U_TRIMX;
    uint64_t s = isx ? f[F_XS] : f[F_YS], o = isx ? f[F_XO] : f[F_YO];
    uint64_t n = isx ? xa : ya, k = 0;
    bool top = false;
    while (n > 0 && k < GMI_CH) {
      if (LIMB(c, s, o + n - 1u) != 0) {
        top = true;
        break;
      }
      n--;
      k++;
    }
    c->spent += k + 1u;
    f[isx ? F_XA : F_YA] = n;
    if (!top && n > 0) {
      return GMATH_OK;
    }
    if (isx) {
      f[F_PH] = U_TRIMY;
      return GMATH_OK;
    }
    xa = f[F_XA];
    if (xa < ya) { /* the longer first */
      for (unsigned t = 0; t < 3; ++t) {
        uint64_t v = f[F_XS + t];
        f[F_XS + t] = f[F_YS + t];
        f[F_YS + t] = v;
      }
      uint64_t v = xa;
      xa = ya;
      ya = v;
    }
    f[F_I] = 0;
    f[F_P] = 0;
    f[F_PH] = U_ZERO;
    if (ya == 0) {
      f[F_P] = xa; /* nothing to add: Z is zero */
      return GMATH_OK;
    }
    if (ya >= GMI_NTT && xa + ya - 1u <= NTT_MAX) {
      /* One transform, into Z; then the limbs above the product are zeroed. */
      f[F_I] = xa + ya;
      f[F_P] = xa;
      return push(c, FK_NTT, f[F_XS], f[F_XO], xa, f[F_YS], f[F_YO], ya, ntt_log(xa, ya), zs,
                  zo, so);
    }
    return GMATH_OK;
  }
  case U_ZERO: { /* zero Z from F_I */
    uint64_t n = chunk(f[F_I], zn);
    if (n > 0) {
      zero_limbs(&LIMB(c, zs, zo + f[F_I]), n);
    }
    f[F_I] += n;
    c->spent += n + 1u;
    if (f[F_I] == zn) {
      f[F_I] = 0;
      f[F_PH] = U_PIECE;
    }
    return GMATH_OK;
  }
  case U_PIECE: { /* the next piece */
    uint64_t off = f[F_P];
    if (off >= xa) {
      pop(c);
      return GMATH_OK;
    }
    if (ya <= GMI_KT) {
      /* One quantum: the piece's product in scratch, then added to Z. */
      uint64_t pa = min64(GMI_KT, xa - off);
      uint64_t tn = pa + ya;
      zero_limbs(&LIMB(c, SS, so), tn);
      schoolbook(c, f[F_XS], f[F_XO] + off, pa, f[F_YS], f[F_YO], ya, SS, so);
      uint64_t carry = 0;
      for (uint64_t i = 0; i < tn; ++i) {
        carry += (uint64_t) LIMB(c, zs, zo + off + i) + LIMB(c, SS, so + i);
        LIMB(c, zs, zo + off + i) = (GMATH_Limb) carry;
        carry >>= 32;
      }
      c->spent += 2u * tn + pa * ya;
      if (carry != 0) { /* into the product of earlier pieces of Y: U_ADD carries it */
        f[F_PA] = pa;
        f[F_I] = tn;
        f[F_C] = carry;
        f[F_PH] = U_ADD;
        return GMATH_OK;
      }
      f[F_P] = off + pa;
      return GMATH_OK;
    }
    f[F_PH] = U_ADD;
    if (ya < GMI_NTT) {
      uint64_t pa = min64(ya, xa - off);
      f[F_PA] = pa;
      return push(c, FK_KARA, f[F_XS], f[F_XO] + off, pa, f[F_YS], f[F_YO], ya, ya, SS, so,
                  so + 2u * ya);
    }
    uint64_t yb = ntt_ypiece(xa, ya), piece = ntt_piece(xa, yb);
    uint64_t pa = min64(piece, xa - off);
    f[F_PA] = pa;
    return push(c, FK_NTT, f[F_XS], f[F_XO] + off, pa, f[F_YS], f[F_YO], yb, ntt_log(pa, yb),
                SS, so, so + piece + yb);
  }
  case U_ADD: { /* add the piece's product, in scratch, into Z, and its carry */
    uint64_t off = f[F_P], pa = f[F_PA];
    uint64_t yb = unb_ypiece(xa, ya);
    uint64_t tn = pa + yb, end = zn - off;
    uint64_t i = f[F_I], carry = f[F_C];
    uint64_t n = chunk(i, i < tn ? tn : end);
    for (uint64_t e = i + n; i < e && (i < tn || carry != 0); ++i) {
      carry += (uint64_t) LIMB(c, zs, zo + off + i) + (i < tn ? LIMB(c, SS, so + i) : 0u);
      LIMB(c, zs, zo + off + i) = (GMATH_Limb) carry;
      carry >>= 32;
    }
    c->spent += i - f[F_I] + 1u;
    f[F_I] = i;
    f[F_C] = carry;
    if (i >= tn && carry != 0 && i == end) {
      return GMATH_ERR_INTERNAL;
    }
    if (i >= tn && carry == 0) {
      f[F_I] = 0;
      f[F_P] = off + pa;
      f[F_PH] = U_PIECE;
      if (f[F_P] >= xa && yb < ya) {
        /* X is done with this piece of Y: the next piece, as a product of its own at yb */
        f[F_P] = 0;
        f[F_YO] += yb;
        f[F_YA] = ya - yb;
        f[F_ZO] = zo + yb;
        f[F_N] = zn - yb;
      }
    }
    return GMATH_OK;
  }
  default:
    return GMATH_ERR_INTERNAL;
  }
}

/* Limb i of X's low half (h limbs, xa of X's limbs present), and of its high half. */
static uint64_t xlo(gctx * c, uint64_t s, uint64_t o, uint64_t xa, uint64_t h, uint64_t i) {
  return i < min64(xa, h) ? LIMB(c, s, o + i) : 0u;
}

static uint64_t xhi(gctx * c, uint64_t s, uint64_t o, uint64_t xa, uint64_t h, uint64_t i) {
  return xa > h && i < xa - h ? LIMB(c, s, o + h + i) : 0u;
}

/*
 * Karatsuba: Z[0 .. 2n) = X * Y, where X and Y are n limbs long of which only
 * the first xa (ya) are present and the rest read as zero.  With h = n/2 and
 * l = n - h: Z0 = X0 Y0 into Z's low 2h limbs, Z2 = X1 Y1 into its high 2l,
 * then M = (X0 + X1)(Y0 + Y1) - Z0 - Z2 added at limb h.  Scratch: SX (l + 1),
 * SY (l + 1), M (2l + 2), then the product's own scratch.
 */
static GMATH_Result kara_step(gctx * c, uint64_t * f) {
  uint64_t n = f[F_N], h = n / 2u, l = n - h;
  uint64_t xs = f[F_XS], xo = f[F_XO], xa = f[F_XA];
  uint64_t ys = f[F_YS], yo = f[F_YO], ya = f[F_YA];
  uint64_t zs = f[F_ZS], zo = f[F_ZO], so = f[F_SO];
  uint64_t sx = so, sy = so + l + 1u, mo = so + 2u * l + 2u, mn = 2u * l + 2u;
  switch (f[F_PH]) {
  case 0:
    if (xa == 0 || ya == 0) {
      f[F_PH] = 10;
      return GMATH_OK;
    }
    if (n <= GMI_KT) {
      zero_limbs(&LIMB(c, zs, zo), 2u * n);
      schoolbook(c, xs, xo, xa, ys, yo, ya, zs, zo);
      c->spent += 2u * n + xa * ya;
      pop(c);
      return GMATH_OK;
    }
    f[F_PH] = 1;
    return push(c, FK_KARA, xs, xo, min64(xa, h), ys, yo, min64(ya, h), h, zs, zo, so);
  case 1:
    f[F_PH] = 2;
    return push(c, FK_KARA, xs, xo + h, xa > h ? xa - h : 0u, ys, yo + h, ya > h ? ya - h : 0u,
                l, zs, zo + 2u * h, so);
  case 2:
  case 3: { /* SX = X0 + X1, then SY = Y0 + Y1 */
    bool isx = f[F_PH] == 2;
    uint64_t s = isx ? xs : ys, o = isx ? xo : yo, a = isx ? xa : ya, dst = isx ? sx : sy;
    uint64_t k = chunk(f[F_I], l + 1u);
    uint64_t carry = f[F_C];
    for (uint64_t i = f[F_I]; i < f[F_I] + k; ++i) {
      carry += xlo(c, s, o, a, h, i) + xhi(c, s, o, a, h, i);
      LIMB(c, SS, dst + i) = (GMATH_Limb) carry;
      carry >>= 32;
    }
    f[F_I] += k;
    f[F_C] = carry;
    c->spent += k;
    if (f[F_I] == l + 1u) {
      if (carry != 0) {
        return GMATH_ERR_INTERNAL;
      }
      f[F_I] = 0;
      f[F_C] = 0;
      f[F_PH] += 1u;
    }
    return GMATH_OK;
  }
  case 4:
    f[F_PH] = 5;
    return push(c, FK_KARA, SS, sx, l + 1u, SS, sy, l + 1u, l + 1u, SS, mo, so + 4u * l + 4u);
  case 5:
  case 6: { /* M -= Z0, then M -= Z2 */
    bool z0 = f[F_PH] == 5;
    uint64_t base = z0 ? zo : zo + 2u * h, len = z0 ? 2u * h : 2u * l;
    uint64_t k = chunk(f[F_I], mn);
    uint64_t borrow = f[F_C];
    for (uint64_t i = f[F_I]; i < f[F_I] + k; ++i) {
      uint64_t sub = (i < len ? (uint64_t) LIMB(c, zs, base + i) : 0u) + borrow;
      uint64_t m = LIMB(c, SS, mo + i);
      LIMB(c, SS, mo + i) = (GMATH_Limb) (m - sub);
      borrow = m < sub;
    }
    f[F_I] += k;
    f[F_C] = borrow;
    c->spent += k;
    if (f[F_I] == mn) {
      if (borrow != 0) {
        return GMATH_ERR_INTERNAL;
      }
      f[F_I] = 0;
      f[F_C] = 0;
      f[F_PH] += 1u;
    }
    return GMATH_OK;
  }
  case 7: { /* Z[h ..] += M */
    uint64_t len = 2u * n - h;
    uint64_t k = chunk(f[F_I], len);
    uint64_t carry = f[F_C];
    for (uint64_t i = f[F_I]; i < f[F_I] + k; ++i) {
      carry += (uint64_t) LIMB(c, zs, zo + h + i) + (i < mn ? LIMB(c, SS, mo + i) : 0u);
      LIMB(c, zs, zo + h + i) = (GMATH_Limb) carry;
      carry >>= 32;
    }
    f[F_I] += k;
    f[F_C] = carry;
    c->spent += k;
    if (f[F_I] == len) {
      if (carry != 0) {
        return GMATH_ERR_INTERNAL;
      }
      pop(c);
    }
    return GMATH_OK;
  }
  case 10: { /* a zero factor: Z = 0 */
    uint64_t k = chunk(f[F_I], 2u * n);
    zero_limbs(&LIMB(c, zs, zo + f[F_I]), k);
    f[F_I] += k;
    c->spent += k;
    if (f[F_I] == 2u * n) {
      pop(c);
    }
    return GMATH_OK;
  }
  default:
    return GMATH_ERR_INTERNAL;
  }
}

/* ------------------------------------------------------------------------ */
/* Number-theoretic transform                                                */
/* ------------------------------------------------------------------------ */

/*
 * A product of GMI_NTT limbs and more is the cyclic convolution of the two
 * limb sequences, taken modulo three primes p = c 2^k + 1 below 2^32 with
 * k >= 27, whose multiplicative groups hold a root of unity of order 2^27,
 * and put back together by the Chinese remainder theorem in Garner's form.
 * A coefficient is a sum of at most min(xa, ya) <= 2^26 products below 2^64
 * (a transform takes at most 2^27 coefficients, so the shorter factor has at
 * most 2^26 limbs), so below 2^90, and the primes' product is above 2^95, so
 * the three residues determine it.
 *
 * Residues live in limbs of scratch.  Arithmetic is Montgomery's (1985) with
 * R = 2^32: a twiddle is held as w R mod p, so that the reduction of a w R
 * leaves a w.  The forward transform is decimation in frequency (Gentleman
 * and Sande, 1966), which leaves its output in bit-reversed order; the inverse
 * is decimation in time, which takes that order back to the natural one, so
 * no permutation is done.  Both walk the recursion depth first, a block's pass
 * before (forward) or after (inverse) its halves, so that a block once small
 * enough for the cache stays there until it is finished.
 *
 * Each prime's table: p, p^-1 mod 2^32, R mod p, R^2 mod p, then the roots of
 * unity of order 2^s for s = 0 .. 27, w_s = g^((p - 1) / 2^s) for the
 * generator g in the comment, and their inverses, all in Montgomery form.
 * tools/gen_ntt_constants.py derives them and checks each root's order.
 */
typedef struct {
  uint32_t p, pinv, one, r2;
  uint32_t root[NTT_LOG_MAX + 1u], iroot[NTT_LOG_MAX + 1u];
} ntt_prime;

static const ntt_prime ntt_primes[3] = {
    /* p = 24 2^27 + 1, g = 5 */
    {UINT32_C(3221225473), UINT32_C(1073741825), UINT32_C(1073741823), UINT32_C(1789569709),
     {UINT32_C(1073741823), UINT32_C(2147483650), UINT32_C(795555010), UINT32_C(1846273549),
      UINT32_C(926152184), UINT32_C(2058241878), UINT32_C(1278397662), UINT32_C(1498017849),
      UINT32_C(1683641596), UINT32_C(1127946854), UINT32_C(1821285452), UINT32_C(589017350),
      UINT32_C(792031083), UINT32_C(1982330808), UINT32_C(1294360801), UINT32_C(1347107249),
      UINT32_C(3083279878), UINT32_C(1894454004), UINT32_C(336247062), UINT32_C(1465114070),
      UINT32_C(2429451014), UINT32_C(1549893962), UINT32_C(2198887058), UINT32_C(886075799),
      UINT32_C(1429348330), UINT32_C(2917170323), UINT32_C(743841207), UINT32_C(1841073670)},
     {UINT32_C(1073741823), UINT32_C(2147483650), UINT32_C(2425670463), UINT32_C(2403350145),
      UINT32_C(1159130538), UINT32_C(163346500), UINT32_C(2281375253), UINT32_C(1128121162),
      UINT32_C(380663472), UINT32_C(2101578875), UINT32_C(364136659), UINT32_C(2669317382),
      UINT32_C(1102687489), UINT32_C(3069205720), UINT32_C(1980220788), UINT32_C(2441566638),
      UINT32_C(570725332), UINT32_C(2839208666), UINT32_C(253585875), UINT32_C(1554250896),
      UINT32_C(249176579), UINT32_C(1130154618), UINT32_C(179372815), UINT32_C(2541672334),
      UINT32_C(571825122), UINT32_C(1866622538), UINT32_C(1494595105), UINT32_C(2468113878)},
    },
    /* p = 26 2^27 + 1, g = 3 */
    {UINT32_C(3489660929), UINT32_C(805306369), UINT32_C(805306367), UINT32_C(1961643719),
     {UINT32_C(805306367), UINT32_C(2684354562), UINT32_C(1759649835), UINT32_C(1655180167),
      UINT32_C(1357962908), UINT32_C(2542347680), UINT32_C(513644677), UINT32_C(1125958709),
      UINT32_C(551537028), UINT32_C(835617628), UINT32_C(441466041), UINT32_C(1191279598),
      UINT32_C(2789326555), UINT32_C(1123230383), UINT32_C(694903027), UINT32_C(2221312241),
      UINT32_C(2865753078), UINT32_C(952722319), UINT32_C(3399895489), UINT32_C(3092899851),
      UINT32_C(142642384), UINT32_C(3320300841), UINT32_C(1008054253), UINT32_C(208447630),
      UINT32_C(2239213578), UINT32_C(2116569482), UINT32_C(965589229), UINT32_C(2044038518)},
     {UINT32_C(805306367), UINT32_C(2684354562), UINT32_C(1730011094), UINT32_C(2932129615),
      UINT32_C(1256188472), UINT32_C(2368900109), UINT32_C(387056844), UINT32_C(1018657112),
      UINT32_C(3395090732), UINT32_C(3355151744), UINT32_C(1408800051), UINT32_C(22852042),
      UINT32_C(1016222143), UINT32_C(740404358), UINT32_C(1991832787), UINT32_C(1272083532),
      UINT32_C(651893299), UINT32_C(1540961418), UINT32_C(1162319067), UINT32_C(1912361927),
      UINT32_C(1067721948), UINT32_C(3222263006), UINT32_C(3381952337), UINT32_C(2262119350),
      UINT32_C(2276966282), UINT32_C(573660807), UINT32_C(2487188229), UINT32_C(2435366035)},
    },
    /* p = 29 2^27 + 1, g = 3 */
    {UINT32_C(3892314113), UINT32_C(402653185), UINT32_C(402653183), UINT32_C(1703176688),
     {UINT32_C(402653183), UINT32_C(3489660930), UINT32_C(995870086), UINT32_C(181025785),
      UINT32_C(1632924233), UINT32_C(1421199106), UINT32_C(2703966606), UINT32_C(2829623415),
      UINT32_C(2756721224), UINT32_C(207162395), UINT32_C(2089347718), UINT32_C(318545839),
      UINT32_C(120298479), UINT32_C(2391779397), UINT32_C(2580246149), UINT32_C(2026997851),
      UINT32_C(911327444), UINT32_C(2224658450), UINT32_C(2125028964), UINT32_C(3403834132),
      UINT32_C(3475771648), UINT32_C(685060779), UINT32_C(2446639558), UINT32_C(2285217813),
      UINT32_C(1805679831), UINT32_C(1251010075), UINT32_C(2024475621), UINT32_C(3892081150)},
     {UINT32_C(402653183), UINT32_C(3489660930), UINT32_C(2896444027), UINT32_C(117968685),
      UINT32_C(1628813952), UINT32_C(2444923648), UINT32_C(1937373451), UINT32_C(173023010),
      UINT32_C(3756864715), UINT32_C(2324006689), UINT32_C(1541960579), UINT32_C(2689996430),
      UINT32_C(3300506362), UINT32_C(1010686052), UINT32_C(205667019), UINT32_C(1883471828),
      UINT32_C(3290796008), UINT32_C(826604466), UINT32_C(45995859), UINT32_C(669338407),
      UINT32_C(1793086716), UINT32_C(3537953386), UINT32_C(2769384156), UINT32_C(2365166872),
      UINT32_C(8697617), UINT32_C(3073302834), UINT32_C(764282082), UINT32_C(3618916024)},
    },
};

/* Garner: p0^-1 mod p1, p0 mod p2 and (p0 p1)^-1 mod p2 in Montgomery form; p0 p1. */
#define NTT_C1 UINT32_C(3489660913)
#define NTT_C2A UINT32_C(1680035699)
#define NTT_C2 UINT32_C(2854363621)
#define NTT_P01 UINT64_C(11240984676627644417)

static uint32_t mredc(uint64_t t, const ntt_prime * pr) {
  /* m p agrees with t in the low 32 bits, so (t - m p) / R is exact and in (-p, p). */
  uint32_t m = (uint32_t) t * pr->pinv;
  uint32_t th = (uint32_t) (t >> 32), mh = (uint32_t) (((uint64_t) m * pr->p) >> 32);
  return th >= mh ? th - mh : th - mh + pr->p;
}

static uint32_t mmul(uint32_t a, uint32_t b, const ntt_prime * pr) {
  return mredc((uint64_t) a * b, pr);
}

static uint32_t madd(uint32_t a, uint32_t b, uint32_t p) {
  uint32_t t = p - b;
  return a >= t ? a - t : a + b;
}

static uint32_t msub(uint32_t a, uint32_t b, uint32_t p) {
  return a >= b ? a - b : a + (p - b);
}

/* x^e for x in Montgomery form; the result in Montgomery form. */
static uint32_t mpow(uint32_t x, uint64_t e, const ntt_prime * pr) {
  uint32_t r = pr->one;
  while (e != 0) {
    if (e & 1u) {
      r = mmul(r, x, pr);
    }
    x = mmul(x, x, pr);
    e >>= 1;
  }
  return r;
}

/* Butterfly j of a pass with half-length h, twiddle w. */
static void ntt_butterfly(GMATH_Limb * a, uint64_t j, uint64_t h, uint32_t w,
                          const ntt_prime * pr, bool inverse) {
  uint32_t p = pr->p;
  uint32_t u = AT(a, j), v = AT(a, j + h);
  if (inverse) {
    v = mmul(v, w, pr);
    AT(a, j) = madd(u, v, p);
    AT(a, j + h) = msub(u, v, p);
  } else {
    AT(a, j) = madd(u, v, p);
    AT(a, j + h) = mmul(msub(u, v, p), w, pr);
  }
}

/*
 * Butterflies j0 .. j1 of the pass over the block of 2^s residues at a.  The
 * twiddles step^j are kept as four chains, each advanced by step^4, so that
 * one butterfly's twiddle does not wait on the previous one's.
 */
static void ntt_pass(GMATH_Limb * a, unsigned s, uint64_t j0, uint64_t j1, const ntt_prime * pr,
                     bool inverse) {
  uint64_t h = UINT64_C(1) << (s - 1u);
  uint32_t step = inverse ? pr->iroot[s] : pr->root[s];
  uint32_t w = mpow(step, j0, pr);
  uint64_t j = j0;
  if (j1 - j0 >= 4u) {
    uint32_t step4 = mmul(step, step, pr);
    step4 = mmul(step4, step4, pr);
    uint32_t w1 = mmul(w, step, pr), w2 = mmul(w1, step, pr), w3 = mmul(w2, step, pr);
    for (; j1 - j >= 4u; j += 4u) {
      ntt_butterfly(a, j, h, w, pr, inverse);
      ntt_butterfly(a, j + 1u, h, w1, pr, inverse);
      ntt_butterfly(a, j + 2u, h, w2, pr, inverse);
      ntt_butterfly(a, j + 3u, h, w3, pr, inverse);
      w = mmul(w, step4, pr);
      w1 = mmul(w1, step4, pr);
      w2 = mmul(w2, step4, pr);
      w3 = mmul(w3, step4, pr);
    }
  }
  for (; j < j1; ++j) {
    ntt_butterfly(a, j, h, w, pr, inverse);
    w = mmul(w, step, pr);
  }
}

/* The whole transform of a block of 2^lg <= 2^NTT_LEAF_LOG residues. */
static void ntt_leaf(GMATH_Limb * a, unsigned lg, const ntt_prime * pr, bool inverse) {
  for (unsigned t = 1; t <= lg; ++t) {
    unsigned s = inverse ? t : lg + 1u - t;
    uint64_t h = UINT64_C(1) << (s - 1u);
    for (uint64_t b = 0; b < (UINT64_C(1) << lg); b += 2u * h) {
      ntt_pass(a + b, s, 0, h, pr, inverse);
    }
  }
}

/*
 * One quantum of the transform of the 2^lg residues at a: a whole leaf block,
 * or up to NTT_PASS butterflies of an inner block's pass.  The walk's place is
 * f[F_C], the depth, f[F_P], the block at that depth, and f[F_I], the
 * butterfly within its pass; the forward walk starts at the root (0, 0) and
 * the inverse at the first leaf (D, 0).  Returns true when the transform is
 * done.  A butterfly reads and writes two residues and costs two iterations.
 */
static bool ntt_quantum(gctx * c, uint64_t * f, GMATH_Limb * a, unsigned lg,
                        const ntt_prime * pr, bool inverse) {
  unsigned leaf = lg < NTT_LEAF_LOG ? lg : NTT_LEAF_LOG;
  uint64_t D = lg - leaf, d = f[F_C], i = f[F_P];
  unsigned s = (unsigned) (lg - d);
  GMATH_Limb * blk = a + (i << s);
  if (d == D) {
    ntt_leaf(blk, s, pr, inverse);
    c->spent += ((uint64_t) s << s) + 1u;
  } else {
    uint64_t h = UINT64_C(1) << (s - 1u);
    uint64_t j0 = f[F_I], j1 = min64(h, j0 + NTT_PASS);
    ntt_pass(blk, s, j0, j1, pr, inverse);
    c->spent += 2u * (j1 - j0);
    f[F_I] = j1;
    if (j1 < h) {
      return false;
    }
    f[F_I] = 0;
    if (!inverse) { /* the block's halves next */
      f[F_C] = d + 1u;
      f[F_P] = 2u * i;
      return false;
    }
  }
  /* The block (d, i) is finished. */
  if (!inverse) { /* only a leaf finishes here: climb past the right halves */
    while (d > 0 && (i & 1u) != 0) {
      d--;
      i >>= 1;
    }
    if (d == 0) {
      return true;
    }
    f[F_C] = d;
    f[F_P] = i + 1u;
    return false;
  }
  if (d == 0) {
    return true;
  }
  if ((i & 1u) == 0) { /* the right half's first leaf */
    f[F_C] = D;
    f[F_P] = (i + 1u) << (D - d);
  } else { /* both halves done: the parent's pass */
    f[F_C] = d - 1u;
    f[F_P] = i >> 1;
  }
  return false;
}

/*
 * Z[0 .. xa + ya) = X * Y by transform, 2^lg >= xa + ya - 1, xa and ya at
 * least 1.  Scratch: the three primes' residues of X, then Y's for the prime
 * in hand (not used for a square).  For each prime: X's residues, forward;
 * Y's, forward; the pointwise product; inverse.  Then Garner, limb by limb,
 * with the carry in F_C.  F_PA is the prime.
 */
enum { NP_LOADX = 0, NP_FWDX, NP_LOADY, NP_FWDY, NP_MUL, NP_INV, NP_CRT };

static GMATH_Result ntt_step(gctx * c, uint64_t * f) {
  uint64_t xa = f[F_XA], ya = f[F_YA], zn = xa + ya;
  unsigned lg = (unsigned) f[F_N];
  uint64_t N = UINT64_C(1) << lg, so = f[F_SO], k = f[F_PA];
  bool square = f[F_XS] == f[F_YS] && f[F_XO] == f[F_YO] && xa == ya;
  const ntt_prime * pr = &ntt_primes[k < 3u ? k : 0u];
  GMATH_Limb * rk = base(c, SS, so + (k < 3u ? k : 0u) * N);
  GMATH_Limb * t = base(c, SS, so + 3u * N);
  switch (f[F_PH]) {
  case NP_LOADX:
  case NP_LOADY: { /* residues of a factor, zero above it */
    bool isx = f[F_PH] == NP_LOADX;
    GMATH_Limb * src = base(c, isx ? f[F_XS] : f[F_YS], isx ? f[F_XO] : f[F_YO]);
    GMATH_Limb * dst = isx ? rk : t;
    uint64_t n = isx ? xa : ya;
    uint64_t j0 = f[F_I], j1 = j0 + chunk(j0, N);
    for (uint64_t j = j0; j < j1; ++j) {
      uint32_t v = j < n ? AT(src, j) : 0u;
      AT(dst, j) = v >= pr->p ? v - pr->p : v;
    }
    c->spent += j1 - j0;
    f[F_I] = j1;
    if (j1 == N) {
      f[F_I] = 0;
      f[F_C] = 0;
      f[F_P] = 0;
      f[F_PH] = isx ? NP_FWDX : NP_FWDY;
    }
    return GMATH_OK;
  }
  case NP_FWDX:
  case NP_FWDY: {
    bool isx = f[F_PH] == NP_FWDX;
    if (ntt_quantum(c, f, isx ? rk : t, lg, pr, false)) {
      f[F_PH] = isx && !square ? NP_LOADY : NP_MUL;
    }
    return GMATH_OK;
  }
  case NP_MUL: { /* a b R^-1, the R^-1 taken out with the length below */
    uint64_t j0 = f[F_I], j1 = j0 + chunk(j0, N);
    for (uint64_t j = j0; j < j1; ++j) {
      uint32_t x = AT(rk, j);
      AT(rk, j) = mmul(x, square ? x : AT(t, j), pr);
    }
    c->spent += j1 - j0;
    f[F_I] = j1;
    if (j1 == N) {
      f[F_I] = 0;
      f[F_C] = lg - (lg < NTT_LEAF_LOG ? lg : NTT_LEAF_LOG);
      f[F_P] = 0;
      f[F_PH] = NP_INV;
    }
    return GMATH_OK;
  }
  case NP_INV:
    if (ntt_quantum(c, f, rk, lg, pr, true)) {
      f[F_I] = 0;
      f[F_C] = 0;
      f[F_P] = 0;
      f[F_PA] = k + 1u;
      f[F_PH] = k + 1u < 3u ? NP_LOADX : NP_CRT;
    }
    return GMATH_OK;
  case NP_CRT: {
    const ntt_prime *p0 = &ntt_primes[0], *p1 = &ntt_primes[1], *p2 = &ntt_primes[2];
    /* Each residue times N^-1 R, which leaves the coefficient: N^-1 R^2 in Montgomery form. */
    uint32_t sc[3];
    for (unsigned q = 0; q < 3; ++q) {
      const ntt_prime * pq = &ntt_primes[q];
      uint32_t ninv = pq->p - (uint32_t) ((pq->p - 1u) >> lg);
      sc[q] = mmul(mmul(ninv, pq->r2, pq), pq->r2, pq);
    }
    GMATH_Limb *r0 = base(c, SS, so), *r1 = r0 + N, *r2 = r1 + N;
    GMATH_Limb * z = base(c, f[F_ZS], f[F_ZO]);
    uint64_t j0 = f[F_I], j1 = j0 + min64(NTT_PASS, zn - j0);
    uint64_t carry = f[F_C];
    for (uint64_t j = j0; j < j1; ++j) {
      uint32_t x0 = 0, x1 = 0, x2 = 0;
      if (j < N) {
        x0 = mmul(AT(r0, j), sc[0], p0);
        uint32_t a1 = mmul(AT(r1, j), sc[1], p1), a2 = mmul(AT(r2, j), sc[2], p2);
        x1 = mmul(msub(a1, x0, p1->p), NTT_C1, p1);
        uint32_t u = madd(x0, mmul(x1, NTT_C2A, p2), p2->p);
        x2 = mmul(msub(a2, u, p2->p), NTT_C2, p2);
      }
      /* coefficient = x0 + p0 x1 + p0 p1 x2, below 2^90; add it to the carry */
      uint64_t lo = x0 + (uint64_t) p0->p * x1;
      uint64_t m0 = (uint64_t) x2 * (uint32_t) NTT_P01;
      uint64_t m1 = (uint64_t) x2 * (uint32_t) (NTT_P01 >> 32) + (m0 >> 32);
      uint64_t s0 = (m0 & UINT32_MAX) + (lo & UINT32_MAX) + (carry & UINT32_MAX);
      uint64_t s1 = (m1 & UINT32_MAX) + (lo >> 32) + (carry >> 32) + (s0 >> 32);
      uint64_t s2 = (m1 >> 32) + (s1 >> 32);
      AT(z, j) = (GMATH_Limb) s0;
      carry = (s2 << 32) | (s1 & UINT32_MAX);
    }
    c->spent += 2u * (j1 - j0);
    f[F_I] = j1;
    f[F_C] = carry;
    if (j1 == zn) {
      if (carry != 0) {
        return GMATH_ERR_INTERNAL;
      }
      pop(c);
    }
    return GMATH_OK;
  }
  default:
    return GMATH_ERR_INTERNAL;
  }
}

/* Push the product of two regions, the longer first, into Z (xa + ya limbs). */
static GMATH_Result push_mul(gctx * c, uint64_t xs, uint64_t xo, uint64_t xa, uint64_t ys,
                             uint64_t yo, uint64_t ya, uint64_t zs, uint64_t zo, uint64_t so) {
  if (xa < ya) {
    return push(c, FK_UNB, ys, yo, ya, xs, xo, xa, 0, zs, zo, so);
  }
  return push(c, FK_UNB, xs, xo, xa, ys, yo, ya, 0, zs, zo, so);
}

/* A new frame of the kind, zeroed, or NULL when the stack is full. */
static uint64_t * push_frame(gctx * c, uint64_t kind) {
  uint64_t sp = c->w[J_SP];
  if (sp >= MAXF) {
    return NULL;
  }
  uint64_t * f = c->w + J_FRAMES + sp * FW;
  memset(f, 0, FW * sizeof *f);
  f[F_KIND] = kind;
  c->w[J_SP] = sp + 1u;
  return f;
}

/* ------------------------------------------------------------------------ */
/* Division by Algorithm D                                                   */
/* ------------------------------------------------------------------------ */

/*
 * Knuth's Algorithm D (TAOCP vol. 2, 4.3.1, steps D3 to D7) as a frame: U, of
 * ul limbs, is divided by V, of vn >= 2 limbs with its top bit set; U's top
 * limb is the extra one D1 provides, so the quotient has ul - vn limbs and is
 * below 2^(32 (ul - vn)).  The quotient goes to Q unless QS is NSPACES; the
 * remainder is left in U's low vn limbs and the limbs above it are zero.
 */
#define K_US 2
#define K_UO 3
#define K_UL 4
#define K_VS 5
#define K_VO 6
#define K_VN 7
#define K_QS 8
#define K_QO 9
#define K_J 10
#define K_QHAT 11
#define K_I 12
#define K_C 13
#define K_B 14
enum { KD_EST = 0, KD_MS, KD_AB, KD_STORE };

static GMATH_Result push_kdiv(gctx * c, uint64_t us, uint64_t uo, uint64_t ul, uint64_t vs,
                              uint64_t vo, uint64_t vn, uint64_t qs, uint64_t qo) {
  if (vn < 2 || ul <= vn || !region_ok(c, us, uo, ul) || !region_ok(c, vs, vo, vn) ||
      (qs != NSPACES && !region_ok(c, qs, qo, ul - vn))) {
    return GMATH_ERR_INTERNAL;
  }
  uint64_t * f = push_frame(c, FK_KDIV);
  if (f == NULL) {
    return GMATH_ERR_INTERNAL;
  }
  f[K_US] = us;
  f[K_UO] = uo;
  f[K_UL] = ul;
  f[K_VS] = vs;
  f[K_VO] = vo;
  f[K_VN] = vn;
  f[K_QS] = qs;
  f[K_QO] = qo;
  f[K_J] = ul - vn - 1u;
  f[F_PH] = KD_EST;
  return GMATH_OK;
}

static GMATH_Result kdiv_step(gctx * c, uint64_t * f) {
  uint64_t us = f[K_US], uo = f[K_UO], vs = f[K_VS], vo = f[K_VO], bn = f[K_VN];
  switch (f[F_PH]) {
  case KD_EST: { /* D3: estimate the quotient limb from the top limbs */
    uint64_t j = f[K_J];
    uint64_t u2 = LIMB(c, us, uo + j + bn), u1 = LIMB(c, us, uo + j + bn - 1u);
    uint64_t u0 = LIMB(c, us, uo + j + bn - 2u);
    uint64_t v1 = LIMB(c, vs, vo + bn - 1u), v0 = LIMB(c, vs, vo + bn - 2u);
    uint64_t num = (u2 << 32) | u1;
    uint64_t qhat = num / v1, rhat = num % v1;
    while (qhat > UINT32_MAX || qhat * v0 > ((rhat << 32) | u0)) {
      qhat--;
      rhat += v1;
      if (rhat > UINT32_MAX) {
        break;
      }
    }
    if (qhat > UINT32_MAX) {
      return GMATH_ERR_INTERNAL;
    }
    f[K_QHAT] = qhat;
    f[K_I] = 0;
    f[K_C] = 0;
    f[K_B] = 0;
    f[F_PH] = KD_MS;
    c->spent += 2u; /* five limbs read, at most three per iteration */
    return GMATH_OK;
  }
  case KD_MS: { /* D4: U[j .. j + n] -= qhat * V */
    uint64_t j = f[K_J], qhat = f[K_QHAT];
    uint64_t k = chunk(f[K_I], bn + 1u);
    uint64_t mc = f[K_C], borrow = f[K_B];
    for (uint64_t i = f[K_I]; i < f[K_I] + k; ++i) {
      uint64_t sub;
      if (i < bn) {
        uint64_t p = qhat * LIMB(c, vs, vo + i) + mc;
        mc = p >> 32;
        sub = (uint32_t) p;
      } else {
        sub = mc;
      }
      uint64_t u = LIMB(c, us, uo + j + i);
      uint64_t s = sub + borrow;
      LIMB(c, us, uo + j + i) = (GMATH_Limb) (u - s);
      borrow = u < s;
    }
    f[K_I] += k;
    f[K_C] = mc;
    f[K_B] = borrow;
    c->spent += k;
    if (f[K_I] == bn + 1u) {
      f[K_I] = 0;
      f[K_C] = 0;
      if (borrow != 0) { /* D6: qhat was one too large; add V back */
        f[K_QHAT] = qhat - 1u;
        f[F_PH] = KD_AB;
      } else {
        f[F_PH] = KD_STORE;
      }
    }
    return GMATH_OK;
  }
  case KD_AB: {
    uint64_t j = f[K_J];
    uint64_t k = chunk(f[K_I], bn + 1u);
    uint64_t carry = f[K_C];
    for (uint64_t i = f[K_I]; i < f[K_I] + k; ++i) {
      carry += (uint64_t) LIMB(c, us, uo + j + i) + (i < bn ? LIMB(c, vs, vo + i) : 0u);
      LIMB(c, us, uo + j + i) = (GMATH_Limb) carry;
      carry >>= 32;
    }
    f[K_I] += k;
    f[K_C] = carry;
    c->spent += k;
    if (f[K_I] == bn + 1u) { /* the carry out of the top cancels the borrow */
      f[K_I] = 0;
      f[K_C] = 0;
      f[F_PH] = KD_STORE;
    }
    return GMATH_OK;
  }
  case KD_STORE:
    if (f[K_QS] != NSPACES) {
      LIMB(c, f[K_QS], f[K_QO] + f[K_J]) = (GMATH_Limb) f[K_QHAT];
    }
    if (f[K_J] == 0) {
      pop(c);
    } else {
      f[K_J]--;
      f[F_PH] = KD_EST;
    }
    return GMATH_OK;
  default:
    return GMATH_ERR_INTERNAL;
  }
}

/* ------------------------------------------------------------------------ */
/* Newton's reciprocal                                                       */
/* ------------------------------------------------------------------------ */

/*
 * For V of n limbs with its top bit set, X of n + 1 limbs with
 * V X < 2^(64 n) <= V (X + 2): the approximate reciprocal of Brent and
 * Zimmermann (Modern Computer Arithmetic, 2010, Algorithm 3.5), its recursion
 * unrolled.  The precisions are n_0 = n, n_(i+1) = n_i - floor((n_i - 1) / 2),
 * down to the first at or below GMI_RB, whose reciprocal
 * floor((2^(64 h) - 1) / V_h) of V's top h limbs Algorithm D gives.  Each
 * level then takes X_h, of V's top h limbs, to X of its top n, l = n - h:
 *
 *   T = A X_h, A the top n limbs;  while T >= 2^(32 (n + h)): X_h -= 1, T -= A;
 *   T = 2^(32 (n + h)) - T, below 2A, so of n + 1 limbs;
 *   U = floor(T / 2^(32 l)) X_h;  X = X_h 2^(32 l) + floor(U / 2^(32 (2h - l))).
 *
 * The correction loop runs at most four times (A X_h exceeds 2^(32 (n + h))
 * by less than 2^(32 n + 1) and A is at least 2^(32 n - 1)); more is reported
 * as an internal error, as is a T or an X wider than the bounds above.
 *
 * Scratch: two X buffers of n + 1 limbs, T of 2n + 1, U of n + 4 (2h + 2), then
 * the products' scratch.
 */
#define R_VS 2
#define R_VO 3
#define R_N 4
#define R_XS 5
#define R_XO 6
#define R_SO 7
#define R_LV 8  /* the level in hand, counted from n's: n_LV */
#define R_I 9
#define R_C 10
#define R_CNT 11
enum { RP_BASE = 0, RP_BASEDIV, RP_MUL1, RP_TEST, RP_DEC, RP_SUBA, RP_NEG, RP_CHK, RP_MUL2,
       RP_ASM, RP_OUT };

/* n_i, and the number of levels above the base. */
static uint64_t recip_size(uint64_t n, uint64_t i) {
  while (i-- > 0) {
    n -= (n - 1u) / 2u;
  }
  return n;
}

static uint64_t recip_levels(uint64_t n) {
  uint64_t k = 0;
  while (n > GMI_RB) {
    n -= (n - 1u) / 2u;
    k++;
  }
  return k;
}

static uint64_t recip_scratch(uint64_t n) {
  return sadd(2u * (n + 1u) + (2u * n + 1u) + (n + 4u), mul_scratch(n, n));
}

static GMATH_Result push_recip(gctx * c, uint64_t vs, uint64_t vo, uint64_t n, uint64_t xs,
                               uint64_t xo, uint64_t so) {
  if (n < 2 || !region_ok(c, vs, vo, n) || !region_ok(c, xs, xo, n + 1u) ||
      !region_ok(c, SS, so, recip_scratch(n))) {
    return GMATH_ERR_INTERNAL;
  }
  uint64_t * f = push_frame(c, FK_RECIP);
  if (f == NULL) {
    return GMATH_ERR_INTERNAL;
  }
  f[R_VS] = vs;
  f[R_VO] = vo;
  f[R_N] = n;
  f[R_XS] = xs;
  f[R_XO] = xo;
  f[R_SO] = so;
  f[R_LV] = recip_levels(n);
  f[F_PH] = RP_BASE;
  return GMATH_OK;
}

static GMATH_Result recip_step(gctx * c, uint64_t * f) {
  uint64_t N = f[R_N], vs = f[R_VS], vo = f[R_VO], so = f[R_SO], lv = f[R_LV];
  /* The buffer level lv's X is in, and the other; T; U; the products' scratch. */
  uint64_t xin = so + (lv & 1u) * (N + 1u), xout = so + ((lv & 1u) ^ 1u) * (N + 1u);
  uint64_t to = so + 2u * (N + 1u), uo = to + 2u * N + 1u, mo = uo + N + 4u;
  uint64_t n = recip_size(N, lv), h = n; /* in the base phases, n is the base's h */
  if (f[F_PH] != RP_BASE && f[F_PH] != RP_BASEDIV && f[F_PH] != RP_OUT) {
    n = recip_size(N, lv - 1u); /* a level step: from X_h of h limbs to X of n */
  }
  uint64_t l = n - h;
  switch (f[F_PH]) {
  case RP_BASE: { /* T = 2^(64 h) - 1, with Algorithm D's extra limb on top */
    uint64_t tn = 2u * h + 1u;
    uint64_t k = chunk(f[R_I], tn);
    for (uint64_t i = f[R_I]; i < f[R_I] + k; ++i) {
      LIMB(c, SS, to + i) = i < 2u * h ? UINT32_MAX : 0u;
    }
    f[R_I] += k;
    c->spent += k;
    if (f[R_I] == tn) {
      f[R_I] = 0;
      f[F_PH] = RP_BASEDIV;
      return push_kdiv(c, SS, to, tn, vs, vo + N - h, h, SS, xin);
    }
    return GMATH_OK;
  }
  case RP_BASEDIV: /* the base's X is in xin; up a level, or out */
    if (lv == 0) {
      f[F_PH] = RP_OUT;
      return GMATH_OK;
    }
    f[F_PH] = RP_MUL1;
    return GMATH_OK;
  case RP_MUL1: /* T = A X_h, n + h + 1 limbs */
    f[F_PH] = RP_TEST;
    f[R_CNT] = 0;
    return push_mul(c, vs, vo + N - n, n, SS, xin, h + 1u, SS, to, mo);
  case RP_TEST: /* T >= 2^(32 (n + h)) exactly when its top limb is not zero */
    c->spent += 1u;
    if (LIMB(c, SS, to + n + h) == 0) {
      f[F_PH] = RP_NEG;
      return GMATH_OK;
    }
    if (++f[R_CNT] > 4u) {
      return GMATH_ERR_INTERNAL;
    }
    f[F_PH] = RP_DEC;
    return GMATH_OK;
  case RP_DEC: { /* X_h -= 1 */
    uint64_t k = 0, i = f[R_I];
    bool borrow = true;
    while (borrow && i < h + 1u && k < GMI_CH) {
      GMATH_Limb v = LIMB(c, SS, xin + i);
      LIMB(c, SS, xin + i) = v - 1u;
      borrow = v == 0;
      i++;
      k++;
    }
    c->spent += k + 1u;
    if (borrow && i == h + 1u) {
      return GMATH_ERR_INTERNAL; /* X_h was zero */
    }
    f[R_I] = borrow ? i : 0u;
    if (!borrow) {
      f[R_C] = 0;
      f[F_PH] = RP_SUBA;
    }
    return GMATH_OK;
  }
  case RP_SUBA: { /* T -= A */
    uint64_t tn = n + h + 1u;
    uint64_t k = chunk(f[R_I], tn);
    uint64_t borrow = f[R_C];
    for (uint64_t i = f[R_I]; i < f[R_I] + k; ++i) {
      uint64_t s = (i < n ? (uint64_t) LIMB(c, vs, vo + N - n + i) : 0u) + borrow;
      uint64_t t = LIMB(c, SS, to + i);
      LIMB(c, SS, to + i) = (GMATH_Limb) (t - s);
      borrow = t < s;
    }
    f[R_I] += k;
    f[R_C] = borrow;
    c->spent += k;
    if (f[R_I] == tn) {
      if (borrow != 0) {
        return GMATH_ERR_INTERNAL;
      }
      f[R_I] = 0;
      f[R_C] = 0;
      f[F_PH] = RP_TEST;
    }
    return GMATH_OK;
  }
  case RP_NEG: { /* T = 2^(32 (n + h)) - T over n + h limbs; T is not zero */
    uint64_t tn = n + h;
    uint64_t k = chunk(f[R_I], tn);
    uint64_t carry = f[R_I] == 0 ? 1u : f[R_C];
    for (uint64_t i = f[R_I]; i < f[R_I] + k; ++i) {
      carry += (uint64_t) (GMATH_Limb) ~LIMB(c, SS, to + i);
      LIMB(c, SS, to + i) = (GMATH_Limb) carry;
      carry >>= 32;
    }
    f[R_I] += k;
    f[R_C] = carry;
    c->spent += k;
    if (f[R_I] == tn) {
      f[R_I] = n + 1u;
      f[R_C] = 0;
      f[F_PH] = RP_CHK;
    }
    return GMATH_OK;
  }
  case RP_CHK: { /* T below 2A < 2^(32 n + 1): limbs n + 1 .. n + h are zero */
    uint64_t tn = n + h;
    uint64_t k = chunk(f[R_I], tn);
    for (uint64_t i = f[R_I]; i < f[R_I] + k; ++i) {
      if (LIMB(c, SS, to + i) != 0) {
        return GMATH_ERR_INTERNAL;
      }
    }
    f[R_I] += k;
    c->spent += k + 1u;
    if (f[R_I] == tn) {
      f[R_I] = 0;
      f[F_PH] = RP_MUL2;
    }
    return GMATH_OK;
  }
  case RP_MUL2: /* U = floor(T / 2^(32 l)) X_h: h + 1 limbs each */
    f[F_PH] = RP_ASM;
    return push_mul(c, SS, to + l, h + 1u, SS, xin, h + 1u, SS, uo, mo);
  case RP_ASM: { /* X = X_h 2^(32 l) + floor(U / 2^(32 (2h - l))), n + 1 limbs */
    uint64_t k = chunk(f[R_I], n + 1u);
    uint64_t carry = f[R_C];
    for (uint64_t i = f[R_I]; i < f[R_I] + k; ++i) {
      if (i < l) {
        LIMB(c, SS, xout + i) = LIMB(c, SS, uo + 2u * h - l + i);
      } else {
        uint64_t m = i - l;
        carry += (uint64_t) LIMB(c, SS, xin + m) + (m < 2u ? LIMB(c, SS, uo + 2u * h + m) : 0u);
        LIMB(c, SS, xout + i) = (GMATH_Limb) carry;
        carry >>= 32;
      }
    }
    f[R_I] += k;
    f[R_C] = carry;
    c->spent += k;
    if (f[R_I] == n + 1u) {
      if (carry != 0) {
        return GMATH_ERR_INTERNAL;
      }
      f[R_I] = 0;
      f[R_C] = 0;
      f[R_LV] = lv - 1u;
      f[F_PH] = lv - 1u == 0 ? RP_OUT : RP_MUL1;
    }
    return GMATH_OK;
  }
  case RP_OUT: /* level 0's X, in xin, to its destination */
    if (!copy_span(c, SS, xin, f[R_XS], f[R_XO], N + 1u, &f[R_I])) {
      return GMATH_OK;
    }
    pop(c);
    return GMATH_OK;
  default:
    return GMATH_ERR_INTERNAL;
  }
}

/* ------------------------------------------------------------------------ */
/* A block of quotient by the reciprocal                                     */
/* ------------------------------------------------------------------------ */

/*
 * The window A = U[0 .. t + w), w <= t, with A < 2^(32 w) V, V of t limbs with
 * its top bit set and X its reciprocal as above, is replaced by its remainder
 * A mod V (in U's low t limbs, zero above), and its quotient, of w limbs, goes
 * to Q unless QS is NSPACES.  With A1 = floor(A / 2^(32 t)):
 *
 *   Q' = floor(A1 X / 2^(32 t)),  R = A - Q' V,  while R >= V: R -= V, Q' += 1.
 *
 * Q' is at most the quotient and short of it by at most four, since
 * X >= 2^(64 t) / V - 2 and A1 < 2^(32 t) give
 * A / V - A1 X / 2^(32 t) < 4; more corrections are reported as an internal
 * error, as is an R wider than t + 1 limbs.
 *
 * Scratch: A1 X (w + t + 1 limbs, Q' at its limb t), Q' V (w + t), then the
 * products' scratch.
 */
#define B_US 2
#define B_UO 3
#define B_W 4
#define B_VS 5
#define B_VO 6
#define B_T 7
#define B_XS 8
#define B_XO 9
#define B_QS 10
#define B_QO 11
#define B_I 12
#define B_C 13
#define B_SO 14
#define B_CNT 15
enum { BP_MUL1 = 0, BP_MUL2, BP_SUB, BP_CHK, BP_CMP, BP_ADJ, BP_INC, BP_STORE };

static uint64_t bdiv_scratch(uint64_t t, uint64_t w) {
  return sadd(2u * (w + t) + 1u, mul_scratch(t + 1u, w));
}

static GMATH_Result push_bdiv(gctx * c, uint64_t us, uint64_t uo, uint64_t w, uint64_t vs,
                              uint64_t vo, uint64_t t, uint64_t xs, uint64_t xo, uint64_t qs,
                              uint64_t qo, uint64_t so) {
  if (w == 0 || w > t || !region_ok(c, us, uo, t + w) || !region_ok(c, vs, vo, t) ||
      !region_ok(c, xs, xo, t + 1u) || (qs != NSPACES && !region_ok(c, qs, qo, w)) ||
      !region_ok(c, SS, so, bdiv_scratch(t, w))) {
    return GMATH_ERR_INTERNAL;
  }
  uint64_t * f = push_frame(c, FK_BDIV);
  if (f == NULL) {
    return GMATH_ERR_INTERNAL;
  }
  f[B_US] = us;
  f[B_UO] = uo;
  f[B_W] = w;
  f[B_VS] = vs;
  f[B_VO] = vo;
  f[B_T] = t;
  f[B_XS] = xs;
  f[B_XO] = xo;
  f[B_QS] = qs;
  f[B_QO] = qo;
  f[B_SO] = so;
  f[F_PH] = BP_MUL1;
  return GMATH_OK;
}

static GMATH_Result bdiv_step(gctx * c, uint64_t * f) {
  uint64_t us = f[B_US], uo = f[B_UO], w = f[B_W], vs = f[B_VS], vo = f[B_VO], t = f[B_T];
  uint64_t so = f[B_SO], p1 = so, p2 = so + w + t + 1u, mo = so + 2u * (w + t) + 1u;
  uint64_t qo = p1 + t; /* Q' */
  switch (f[F_PH]) {
  case BP_MUL1:
    f[F_PH] = BP_MUL2;
    return push_mul(c, us, uo + t, w, f[B_XS], f[B_XO], t + 1u, SS, p1, mo);
  case BP_MUL2:
    /* Q' is at most the quotient, below 2^(32 w): its limb w is zero. */
    c->spent += 1u;
    if (LIMB(c, SS, qo + w) != 0) {
      return GMATH_ERR_INTERNAL;
    }
    f[F_PH] = BP_SUB;
    return push_mul(c, SS, qo, w, vs, vo, t, SS, p2, mo);
  case BP_SUB: { /* A -= Q' V, over t + w limbs */
    uint64_t n = t + w;
    uint64_t k = chunk(f[B_I], n);
    uint64_t borrow = f[B_C];
    for (uint64_t i = f[B_I]; i < f[B_I] + k; ++i) {
      uint64_t s = (uint64_t) LIMB(c, SS, p2 + i) + borrow;
      uint64_t a = LIMB(c, us, uo + i);
      LIMB(c, us, uo + i) = (GMATH_Limb) (a - s);
      borrow = a < s;
    }
    f[B_I] += k;
    f[B_C] = borrow;
    c->spent += k;
    if (f[B_I] == n) {
      if (borrow != 0) {
        return GMATH_ERR_INTERNAL;
      }
      f[B_I] = t + 1u;
      f[B_C] = 0;
      f[F_PH] = BP_CHK;
    }
    return GMATH_OK;
  }
  case BP_CHK: { /* R < 5V: limbs t + 1 .. t + w are zero */
    uint64_t n = t + w;
    uint64_t k = chunk(f[B_I], n);
    for (uint64_t i = f[B_I]; i < f[B_I] + k; ++i) {
      if (LIMB(c, us, uo + i) != 0) {
        return GMATH_ERR_INTERNAL;
      }
    }
    f[B_I] += k;
    c->spent += k + 1u;
    if (f[B_I] == n) {
      f[B_I] = 0;
      f[F_PH] = BP_CMP;
    }
    return GMATH_OK;
  }
  case BP_CMP: { /* R >= V? from the top; R's limb t first */
    uint64_t i = f[B_I];
    if (i == 0) {
      c->spent += 1u;
      if (LIMB(c, us, uo + t) != 0) {
        f[F_PH] = BP_ADJ;
        return GMATH_OK;
      }
      f[B_I] = 1;
      return GMATH_OK;
    }
    uint64_t k = 0;
    while (i <= t && k < GMI_CH) {
      GMATH_Limb r = LIMB(c, us, uo + t - i), v = LIMB(c, vs, vo + t - i);
      if (r != v) {
        c->spent += k + 1u;
        f[B_I] = 0;
        f[F_PH] = r > v ? BP_ADJ : BP_STORE;
        return GMATH_OK;
      }
      i++;
      k++;
    }
    c->spent += k + 1u;
    f[B_I] = i;
    if (i > t) { /* R == V */
      f[B_I] = 0;
      f[F_PH] = BP_ADJ;
    }
    return GMATH_OK;
  }
  case BP_ADJ: { /* R -= V over t + 1 limbs */
    if (f[B_I] == 0 && ++f[B_CNT] > 4u) {
      return GMATH_ERR_INTERNAL;
    }
    uint64_t n = t + 1u;
    uint64_t k = chunk(f[B_I], n);
    uint64_t borrow = f[B_C];
    for (uint64_t i = f[B_I]; i < f[B_I] + k; ++i) {
      uint64_t s = (i < t ? (uint64_t) LIMB(c, vs, vo + i) : 0u) + borrow;
      uint64_t a = LIMB(c, us, uo + i);
      LIMB(c, us, uo + i) = (GMATH_Limb) (a - s);
      borrow = a < s;
    }
    f[B_I] += k;
    f[B_C] = borrow;
    c->spent += k;
    if (f[B_I] == n) {
      if (borrow != 0) {
        return GMATH_ERR_INTERNAL;
      }
      f[B_I] = 0;
      f[B_C] = 0;
      f[F_PH] = BP_INC;
    }
    return GMATH_OK;
  }
  case BP_INC: { /* Q' += 1 */
    uint64_t k = 0, i = f[B_I];
    bool carry = true;
    while (carry && i < w && k < GMI_CH) {
      GMATH_Limb v = LIMB(c, SS, qo + i) + 1u;
      LIMB(c, SS, qo + i) = v;
      carry = v == 0;
      i++;
      k++;
    }
    c->spent += k + 1u;
    if (carry && i == w) {
      return GMATH_ERR_INTERNAL; /* the quotient would not fit w limbs */
    }
    f[B_I] = carry ? i : 0u;
    if (!carry) {
      f[F_PH] = BP_CMP;
    }
    return GMATH_OK;
  }
  case BP_STORE:
    if (f[B_QS] != NSPACES && !copy_span(c, SS, qo, f[B_QS], f[B_QO], w, &f[B_I])) {
      return GMATH_OK;
    }
    pop(c);
    return GMATH_OK;
  default:
    return GMATH_ERR_INTERNAL;
  }
}

/* ------------------------------------------------------------------------ */
/* Common job plumbing                                                       */
/* ------------------------------------------------------------------------ */

static void job_init(uint64_t * w, unsigned kind, uint64_t max_bits, GMATH_Int a,
                     GMATH_Int b) {
  memset(w, 0, GMATH_INT_JOB_WORDS * sizeof *w);
  w[J_MAGIC] = MAGIC | kind;
  w[J_STATE] = ST_RUN;
  w[J_MAXB] = max_bits;
  w[J_AN] = a.count;
  w[J_ANEG] = a.negative;
  w[J_BN] = b.count;
  w[J_BNEG] = b.negative;
}

/* A context for begin: each space is as large as its measure says. */
static void begin_ctx(gctx * c, uint64_t * w) {
  memset(c, 0, sizeof *c);
  c->w = w;
  c->spn[SA] = w[J_AN];
  c->spn[SB] = w[J_BN];
  c->spn[SO] = w[J_OUTN];
  c->spn[SS] = w[J_SCRN];
  c->spn[SR] = w[J_OUT2N];
}

static bool fits_size(uint64_t n) {
  return n <= SIZE_MAX / sizeof(GMATH_Limb);
}

static GMATH_Result driver_step(gctx * c);
static GMATH_Result frame_step(gctx * c, uint64_t * f);

/*
 * Run quanta until the job finishes or the budget is spent.  Zero-cost actions
 * (a push, a pop, a phase change) are bounded by the frame depth between any
 * two charged quanta.
 */
static GMATH_Result run(gctx * c, bool * finished) {
  for (;;) {
    if (c->w[J_STATE] == ST_DONE) {
      *finished = true;
      return GMATH_OK;
    }
    if (c->spent >= c->budget) {
      *finished = false;
      return GMATH_OK;
    }
    GMATH_Result r;
    if (c->w[J_SP] > 0) {
      r = frame_step(c, top_frame(c));
    } else {
      r = driver_step(c);
    }
    if (r != GMATH_OK) {
      c->w[J_STATE] = ST_FAILED;
      return r;
    }
  }
}

/* Prepare a step's context; operands and buffers are checked by the caller. */
static GMATH_Result step_ctx(gctx * c, GMATH_IntJob * job, unsigned kind, uint64_t budget_bits,
                             bool * done) {
  if (job == NULL || done == NULL || budget_bits == 0 ||
      job->words[J_MAGIC] != (MAGIC | kind) || job->words[J_STATE] != ST_RUN) {
    return GMATH_ERR_INVALID;
  }
  memset(c, 0, sizeof *c);
  c->w = job->words;
  c->budget = budget_bits / 32u + (budget_bits % 32u != 0);
  return GMATH_OK;
}

static bool same_operand(GMATH_Int x, uint64_t n, uint64_t neg) {
  return gmi_canonical(x) && x.count == n && (uint64_t) x.negative == neg;
}

static bool scratch_ok(const GMATH_Limb * s, size_t cap, uint64_t need) {
  return cap >= need && (cap == 0 || s != NULL);
}

static void report(const gctx * c, uint64_t * spent_bits) {
  if (spent_bits != NULL) {
    *spent_bits = c->spent > UINT64_MAX / 32u ? UINT64_MAX : c->spent * 32u;
  }
}

static GMATH_Result limit(gctx * c) {
  (void) c;
  return GMATH_ERR_LIMIT;
}

/* Copy n limbs from one region to another, a quantum at a time; I is in J_X0 + 11. */
#define J_COPY_I (J_X0 + 11)
static bool copy_pass(gctx * c, uint64_t ss, uint64_t so, uint64_t ds, uint64_t dofs,
                      uint64_t n) {
  return copy_span(c, ss, so, ds, dofs, n, &c->w[J_COPY_I]);
}

/* ------------------------------------------------------------------------ */
/* Multiply                                                                  */
/* ------------------------------------------------------------------------ */

enum { MUL_RUN = 0, MUL_ZERO = 1 };

GMATH_Result gmath_int_mul_begin(GMATH_IntJob * job, GMATH_Int a, GMATH_Int b, uint64_t max_bits,
                                 size_t * out_limbs, size_t * scratch_limbs) {
  if (job == NULL || !gmi_canonical(a) || !gmi_canonical(b) || out_limbs == NULL ||
      scratch_limbs == NULL || max_bits > GMATH_INT_BITS_MAX) {
    return GMATH_ERR_INVALID;
  }
  uint64_t * w = job->words;
  job_init(w, K_MUL, max_bits, a, b);
  if (a.count == 0 || b.count == 0) {
    w[J_PH] = MUL_ZERO;
    *out_limbs = 0;
    *scratch_limbs = 0;
    return GMATH_OK;
  }
  uint64_t ab = gmi_bits(a.limbs, a.count), bb = gmi_bits(b.limbs, b.count);
  if (ab > max_bits || bb > max_bits || ab + bb - 1u > max_bits) {
    w[J_STATE] = ST_FAILED;
    return GMATH_ERR_LIMIT;
  }
  uint64_t outn = (uint64_t) a.count + b.count;
  uint64_t scr = mul_scratch(a.count, b.count);
  if (!fits_size(outn) || !fits_size(scr)) {
    w[J_STATE] = ST_FAILED;
    return GMATH_ERR_LIMIT;
  }
  w[J_OUTN] = outn;
  w[J_SCRN] = scr;
  w[J_PH] = MUL_RUN;
  gctx c;
  begin_ctx(&c, w);
  GMATH_Result r = push_mul(&c, SA, 0, a.count, SB, 0, b.count, SO, 0, 0);
  if (r != GMATH_OK) {
    w[J_STATE] = ST_FAILED;
    return r;
  }
  *out_limbs = (size_t) outn;
  *scratch_limbs = (size_t) scr;
  return GMATH_OK;
}

GMATH_Result gmath_int_mul_size(GMATH_Int a, GMATH_Int b, uint64_t max_bits, size_t * out_limbs,
                                size_t * scratch_limbs) {
  GMATH_IntJob job;
  return gmath_int_mul_begin(&job, a, b, max_bits, out_limbs, scratch_limbs);
}

/* Write the result in SO: `count` limbs, trimmed, checked against the limit. */
static GMATH_Result finish_out(gctx * c, uint64_t count, bool negative) {
  while (count > 0 && LIMB(c, SO, count - 1u) == 0) {
    count--;
  }
  if (gmi_bits(c->sp[SO], (size_t) count) > c->w[J_MAXB]) {
    return limit(c);
  }
  c->out->count = (size_t) count;
  c->out->negative = count > 0 && negative;
  c->w[J_STATE] = ST_DONE;
  return GMATH_OK;
}


static GMATH_Result mul_driver(gctx * c) {
  uint64_t * w = c->w;
  if (w[J_PH] == MUL_ZERO) {
    c->out->count = 0;
    c->out->negative = false;
    w[J_STATE] = ST_DONE;
    return GMATH_OK;
  }
  /* The product of canonical factors has at most one zero top limb. */
  return finish_out(c, w[J_OUTN], w[J_ANEG] != w[J_BNEG]);
}

GMATH_Result gmath_int_mul_step(GMATH_IntJob * job, GMATH_Int a, GMATH_Int b, GMATH_IntBuf * out,
                                GMATH_Limb * scratch, size_t scratch_capacity,
                                uint64_t budget_bits, uint64_t * spent_bits, bool * done) {
  gctx c;
  report(&(gctx){.spent = 0}, spent_bits);
  GMATH_Result r = step_ctx(&c, job, K_MUL, budget_bits, done);
  if (r != GMATH_OK) {
    return r;
  }
  uint64_t * w = c.w;
  if (!same_operand(a, w[J_AN], w[J_ANEG]) || !same_operand(b, w[J_BN], w[J_BNEG]) ||
      !scratch_ok(scratch, scratch_capacity, w[J_SCRN]) ||
      !gmi_buf_ok(out, (size_t) w[J_OUTN], a, b, scratch, scratch_capacity) ||
      gmi_overlap(scratch, scratch_capacity * sizeof(GMATH_Limb), a.limbs,
                  a.count * sizeof(GMATH_Limb)) ||
      gmi_overlap(scratch, scratch_capacity * sizeof(GMATH_Limb), b.limbs,
                  b.count * sizeof(GMATH_Limb))) {
    return GMATH_ERR_INVALID;
  }
  c.sp[SA] = (GMATH_Limb *) a.limbs;
  c.spn[SA] = a.count;
  c.sp[SB] = (GMATH_Limb *) b.limbs;
  c.spn[SB] = b.count;
  c.sp[SO] = out->limbs;
  c.spn[SO] = w[J_OUTN];
  c.sp[SS] = scratch;
  c.spn[SS] = w[J_SCRN];
  c.out = out;
  bool fin = false;
  r = run(&c, &fin);
  report(&c, spent_bits);
  if (r == GMATH_OK) {
    *done = fin;
  }
  return r;
}

GMATH_Result gmath_int_mul(GMATH_Int a, GMATH_Int b, uint64_t max_bits, GMATH_IntBuf * out,
                           GMATH_Limb * scratch, size_t scratch_capacity) {
  GMATH_IntJob job;
  size_t on, sn;
  GMATH_Result r = gmath_int_mul_begin(&job, a, b, max_bits, &on, &sn);
  if (r != GMATH_OK) {
    return r;
  }
  bool done = false;
  r = gmath_int_mul_step(&job, a, b, out, scratch, scratch_capacity, UINT64_MAX, NULL, &done);
  return r == GMATH_OK && !done ? GMATH_ERR_INTERNAL : r;
}

/* ------------------------------------------------------------------------ */
/* Divide                                                                    */
/* ------------------------------------------------------------------------ */

#define D_WANT (J_X0 + 0) /* bit 0: quotient, bit 1: remainder */
#define D_SH (J_X0 + 1)
#define D_J (J_X0 + 2) /* Newton: the quotient limbs not yet found */
#define D_T (J_X0 + 3) /* Newton: the divisor limbs the quotient needs */
#define D_I (J_X0 + 4)
#define D_C (J_X0 + 5)
#define D_B (J_X0 + 6)
#define D_RN (J_X0 + 7)
#define D_NEWTON (J_X0 + 8)
enum { D_LESS = 1, D_SHORT, D_NV, D_NU, D_KD, D_RECIP, D_BLOCK, D_FIXMUL, D_FIXSUB, D_FIXADD,
       D_FIXDEC, D_QCHK, D_QCOPY, D_REM, D_TRIM, D_FIN };

/*
 * Newton's division of U = a 2^sh (one zero limb above a's) by V = b 2^sh,
 * k = an - bn + 1 quotient limbs.  Only V's top t = min(bn, k + 2) limbs V' are
 * needed for the quotient: with s = bn - t and U' = floor(U / 2^(32 s)), the
 * quotient q' of U' by V' is the true quotient or one more, since
 * U' / (V' (V' + 1)) < 4 / 2^64 when t >= k + 2.  q' (k + 1 limbs, its top limb
 * for the zero above U) is found a block of t limbs at a time from the top
 * with V''s reciprocal, each block leaving its remainder in U, so that U's low
 * bn limbs end up holding U - q' V + q' V_lo, V_lo = V mod 2^(32 s); subtracting
 * q' V_lo then leaves the remainder, or the remainder less V when q' was one
 * too large, which adding V back and taking one from q' corrects.
 *
 * Scratch: U (an + 2 limbs), V (bn), q' (k + 1), X (t + 1), then the larger of
 * the reciprocal's, a block's, and q' V_lo (k + 1 + s limbs) with its product.
 */
static uint64_t newton_div_scratch(uint64_t an, uint64_t bn, uint64_t * t_out) {
  uint64_t k = an - bn + 1u, t = min64(bn, k + 2u), s = bn - t;
  *t_out = t;
  uint64_t work = max64(recip_scratch(t), bdiv_scratch(t, t));
  if (s > 0) {
    work = max64(work, sadd(k + 1u + s, mul_scratch(k + 1u, s)));
  }
  return sadd((an + 2u) + bn + (k + 1u) + (t + 1u), work);
}

GMATH_Result gmath_int_divrem_begin(GMATH_IntJob * job, GMATH_Int a, GMATH_Int b,
                                    bool want_quotient, bool want_remainder,
                                    size_t * quotient_limbs, size_t * remainder_limbs,
                                    size_t * scratch_limbs) {
  if (job == NULL || !gmi_canonical(a) || !gmi_canonical(b) || b.count == 0 ||
      (!want_quotient && !want_remainder) || quotient_limbs == NULL ||
      remainder_limbs == NULL || scratch_limbs == NULL) {
    return GMATH_ERR_INVALID;
  }
  if (!fits_size((uint64_t) a.count + 1u + b.count)) {
    return GMATH_ERR_INVALID;
  }
  uint64_t * w = job->words;
  job_init(w, K_DIV, GMATH_INT_BITS_MAX, a, b);
  uint64_t an = a.count, bn = b.count;
  uint64_t qn = an >= bn ? an - bn + 1u : 0u;
  uint64_t sn = (an < bn || bn == 1) ? 0u : an + 1u + bn;
  if (an >= bn && bn >= 2) {
    uint64_t t;
    uint64_t nsn = newton_div_scratch(an, bn, &t);
    /* Algorithm D below GMI_DIV limbs of the divisor that the quotient needs,
       unless the divisor is long and the quotient short (see GMI_DIVQ). */
    if ((t >= GMI_DIV || (bn >= GMI_DIVQ && 4u * t <= bn)) && fits_size(nsn)) {
      sn = nsn;
      w[D_NEWTON] = 1;
      w[D_T] = t;
    }
  }
  w[J_OUTN] = want_quotient ? qn : 0u;
  w[J_OUT2N] = want_remainder ? bn : 0u;
  w[J_SCRN] = sn;
  w[D_WANT] = (want_quotient ? 1u : 0u) | (want_remainder ? 2u : 0u);
  if (an < bn) {
    w[J_PH] = D_LESS;
  } else if (bn == 1) {
    w[J_PH] = D_SHORT;
  } else {
    w[J_PH] = D_NV;
    w[D_SH] = gmi_clz(b.limbs[bn - 1u]);
  }
  *quotient_limbs = (size_t) w[J_OUTN];
  *remainder_limbs = (size_t) w[J_OUT2N];
  *scratch_limbs = (size_t) sn;
  return GMATH_OK;
}

GMATH_Result gmath_int_divrem_size(GMATH_Int a, GMATH_Int b, size_t * quotient_limbs,
                                   size_t * remainder_limbs, size_t * scratch_limbs) {
  GMATH_IntJob job;
  return gmath_int_divrem_begin(&job, a, b, true, true, quotient_limbs, remainder_limbs,
                                scratch_limbs);
}

static GMATH_Result div_finish(gctx * c, uint64_t qcount, uint64_t rcount) {
  uint64_t * w = c->w;
  bool qneg = w[J_ANEG] != w[J_BNEG];
  if (w[D_WANT] & 1u) {
    while (qcount > 0 && LIMB(c, SO, qcount - 1u) == 0) {
      qcount--;
    }
    c->out->count = (size_t) qcount;
    c->out->negative = qcount > 0 && qneg;
  }
  if (w[D_WANT] & 2u) {
    c->out2->count = (size_t) rcount;
    c->out2->negative = rcount > 0 && w[J_ANEG] != 0;
  }
  w[J_STATE] = ST_DONE;
  return GMATH_OK;
}

static GMATH_Result div_driver(gctx * c) {
  uint64_t * w = c->w;
  uint64_t an = w[J_AN], bn = w[J_BN], sh = w[D_SH];
  bool wq = (w[D_WANT] & 1u) != 0, wr = (w[D_WANT] & 2u) != 0;
  bool newton = w[D_NEWTON] != 0;
  uint64_t k = an >= bn ? an - bn + 1u : 0u, t = w[D_T], s = bn - t;
  uint64_t un = newton ? an + 2u : an + 1u;
  /* U, V, then Newton's q', X and work area, in scratch */
  uint64_t uo = 0, vo = un, qo = vo + bn, xo = qo + k + 1u, wo = xo + t + 1u;
  switch (w[J_PH]) {
  case D_LESS: /* |a| < |b| in limbs: the quotient is 0 and the remainder a */
    if (wr && !copy_pass(c, SA, 0, SR, 0, an)) {
      return GMATH_OK;
    }
    return div_finish(c, 0, wr ? an : 0u);
  case D_SHORT: { /* one-limb divisor */
    uint64_t d = LIMB(c, SB, 0);
    uint64_t n = chunk(w[D_I], an);
    uint64_t rem = w[D_C];
    for (uint64_t q = w[D_I]; q < w[D_I] + n; ++q) {
      uint64_t i = an - 1u - q;
      uint64_t cur = (rem << 32) | LIMB(c, SA, i);
      if (wq) {
        LIMB(c, SO, i) = (GMATH_Limb) (cur / d);
      }
      rem = cur % d;
    }
    w[D_I] += n;
    w[D_C] = rem;
    c->spent += n;
    if (w[D_I] < an) {
      return GMATH_OK;
    }
    if (wr) {
      LIMB(c, SR, 0) = (GMATH_Limb) rem;
    }
    return div_finish(c, an, rem != 0 ? 1u : 0u);
  }
  case D_NV:
  case D_NU: { /* V = b << sh, then U = a << sh (one or two limbs longer) */
    bool isv = w[J_PH] == D_NV;
    uint64_t n = isv ? bn : un, src = isv ? SB : SA, srcn = isv ? bn : an;
    uint64_t dst = isv ? vo : uo;
    uint64_t m = chunk(w[D_I], n);
    for (uint64_t i = w[D_I]; i < w[D_I] + m; ++i) {
      uint64_t v = i < srcn ? (uint64_t) LIMB(c, src, i) << sh : 0u;
      if (sh != 0 && i > 0 && i - 1u < srcn) {
        v |= (uint64_t) LIMB(c, src, i - 1u) >> (32u - sh);
      }
      LIMB(c, SS, dst + i) = (GMATH_Limb) v;
    }
    w[D_I] += m;
    c->spent += m;
    if (w[D_I] == n) {
      w[D_I] = 0;
      w[J_PH] = isv ? D_NU : newton ? D_RECIP : D_KD;
    }
    return GMATH_OK;
  }
  case D_KD: /* Algorithm D, the quotient straight to the result */
    w[J_PH] = wr ? D_REM : D_FIN;
    return push_kdiv(c, SS, uo, un, SS, vo, bn, wq ? SO : NSPACES, 0);
  case D_RECIP: /* X, the reciprocal of V' */
    w[J_PH] = D_BLOCK;
    w[D_J] = k + 1u;
    return push_recip(c, SS, vo + s, t, SS, xo, wo);
  case D_BLOCK: { /* the next block of q', from the top */
    uint64_t p = w[D_J];
    if (p == 0) {
      w[J_PH] = s > 0 ? D_FIXMUL : D_QCHK;
      return GMATH_OK;
    }
    uint64_t bw = min64(t, p);
    p -= bw;
    w[D_J] = p;
    return push_bdiv(c, SS, uo + s + p, bw, SS, vo + s, t, SS, xo, SS, qo + p, wo);
  }
  case D_FIXMUL: /* q' V_lo, k + 1 + s limbs */
    w[J_PH] = D_FIXSUB;
    w[D_I] = 0;
    w[D_B] = 0;
    return push_mul(c, SS, qo, k + 1u, SS, vo, s, SS, wo, wo + k + 1u + s);
  case D_FIXSUB: { /* U[0 .. bn) -= q' V_lo */
    uint64_t pn = k + 1u + s;
    uint64_t m = chunk(w[D_I], bn);
    uint64_t borrow = w[D_B];
    for (uint64_t i = w[D_I]; i < w[D_I] + m; ++i) {
      uint64_t sub = (i < pn ? (uint64_t) LIMB(c, SS, wo + i) : 0u) + borrow;
      uint64_t u = LIMB(c, SS, uo + i);
      LIMB(c, SS, uo + i) = (GMATH_Limb) (u - sub);
      borrow = u < sub;
    }
    w[D_I] += m;
    w[D_B] = borrow;
    c->spent += m;
    if (w[D_I] == bn) {
      w[D_I] = 0;
      w[D_C] = 0;
      w[J_PH] = borrow != 0 ? D_FIXADD : D_QCHK;
    }
    return GMATH_OK;
  }
  case D_FIXADD: { /* q' was one too large: U[0 .. bn) += V, which carries out once */
    uint64_t m = chunk(w[D_I], bn);
    uint64_t carry = w[D_C];
    for (uint64_t i = w[D_I]; i < w[D_I] + m; ++i) {
      carry += (uint64_t) LIMB(c, SS, uo + i) + LIMB(c, SS, vo + i);
      LIMB(c, SS, uo + i) = (GMATH_Limb) carry;
      carry >>= 32;
    }
    w[D_I] += m;
    w[D_C] = carry;
    c->spent += m;
    if (w[D_I] == bn) {
      if (carry != 1) {
        return GMATH_ERR_INTERNAL;
      }
      w[D_I] = 0;
      w[D_C] = 0;
      w[J_PH] = D_FIXDEC;
    }
    return GMATH_OK;
  }
  case D_FIXDEC: { /* q' -= 1 */
    uint64_t m = 0, i = w[D_I];
    bool borrow = true;
    while (borrow && i < k + 1u && m < GMI_CH) {
      GMATH_Limb v = LIMB(c, SS, qo + i);
      LIMB(c, SS, qo + i) = v - 1u;
      borrow = v == 0;
      i++;
      m++;
    }
    c->spent += m + 1u;
    if (borrow && i == k + 1u) {
      return GMATH_ERR_INTERNAL; /* q' was zero */
    }
    w[D_I] = borrow ? i : 0u;
    if (!borrow) {
      w[J_PH] = D_QCHK;
    }
    return GMATH_OK;
  }
  case D_QCHK: /* the quotient is below 2^(32 k): q''s top limb is zero */
    c->spent += 1u;
    if (LIMB(c, SS, qo + k) != 0) {
      return GMATH_ERR_INTERNAL;
    }
    w[J_PH] = wq ? D_QCOPY : wr ? D_REM : D_FIN;
    return GMATH_OK;
  case D_QCOPY:
    if (!copy_pass(c, SS, qo, SO, 0, k)) {
      return GMATH_OK;
    }
    w[J_PH] = wr ? D_REM : D_FIN;
    return GMATH_OK;
  case D_REM: { /* the remainder is U[0 .. n) >> sh; U[n] is zero */
    uint64_t m = chunk(w[D_I], bn);
    for (uint64_t i = w[D_I]; i < w[D_I] + m; ++i) {
      uint64_t v = LIMB(c, SS, uo + i) >> sh;
      if (sh != 0) {
        v |= ((uint64_t) LIMB(c, SS, uo + i + 1u) << (32u - sh)) & UINT32_MAX;
      }
      LIMB(c, SR, i) = (GMATH_Limb) v;
    }
    w[D_I] += m;
    c->spent += m;
    if (w[D_I] == bn) {
      w[D_RN] = bn;
      w[J_PH] = D_TRIM;
    }
    return GMATH_OK;
  }
  case D_TRIM: { /* the remainder can be much shorter than the divisor */
    uint64_t rn = w[D_RN], m = 0;
    while (rn > 0 && m < GMI_CH && LIMB(c, SR, rn - 1u) == 0) {
      rn--;
      m++;
    }
    w[D_RN] = rn;
    c->spent += m;
    if (rn == 0 || LIMB(c, SR, rn - 1u) != 0) {
      w[J_PH] = D_FIN;
    }
    return GMATH_OK;
  }
  case D_FIN:
    return div_finish(c, an - bn + 1u, wr ? w[D_RN] : 0u);
  default:
    return GMATH_ERR_INTERNAL;
  }
}

GMATH_Result gmath_int_divrem_step(GMATH_IntJob * job, GMATH_Int a, GMATH_Int b,
                                   GMATH_IntBuf * quotient, GMATH_IntBuf * remainder,
                                   GMATH_Limb * scratch, size_t scratch_capacity,
                                   uint64_t budget_bits, uint64_t * spent_bits, bool * done) {
  gctx c;
  report(&(gctx){.spent = 0}, spent_bits);
  GMATH_Result r = step_ctx(&c, job, K_DIV, budget_bits, done);
  if (r != GMATH_OK) {
    return r;
  }
  uint64_t * w = c.w;
  bool wq = (w[D_WANT] & 1u) != 0, wr = (w[D_WANT] & 2u) != 0;
  size_t sb = scratch_capacity * sizeof(GMATH_Limb);
  if (!same_operand(a, w[J_AN], w[J_ANEG]) || !same_operand(b, w[J_BN], w[J_BNEG]) ||
      !scratch_ok(scratch, scratch_capacity, w[J_SCRN]) || wq != (quotient != NULL) ||
      wr != (remainder != NULL) ||
      (wq && !gmi_buf_ok(quotient, (size_t) w[J_OUTN], a, b, scratch, scratch_capacity)) ||
      (wr && !gmi_buf_ok(remainder, (size_t) w[J_OUT2N], a, b, scratch, scratch_capacity)) ||
      (wq && wr &&
       gmi_overlap(quotient->limbs, quotient->capacity * sizeof(GMATH_Limb), remainder->limbs,
                   remainder->capacity * sizeof(GMATH_Limb))) ||
      gmi_overlap(scratch, sb, a.limbs, a.count * sizeof(GMATH_Limb)) ||
      gmi_overlap(scratch, sb, b.limbs, b.count * sizeof(GMATH_Limb))) {
    return GMATH_ERR_INVALID;
  }
  c.sp[SA] = (GMATH_Limb *) a.limbs;
  c.spn[SA] = a.count;
  c.sp[SB] = (GMATH_Limb *) b.limbs;
  c.spn[SB] = b.count;
  c.sp[SO] = wq ? quotient->limbs : NULL;
  c.spn[SO] = w[J_OUTN];
  c.sp[SR] = wr ? remainder->limbs : NULL;
  c.spn[SR] = w[J_OUT2N];
  c.sp[SS] = scratch;
  c.spn[SS] = w[J_SCRN];
  c.out = quotient;
  c.out2 = remainder;
  bool fin = false;
  r = run(&c, &fin);
  report(&c, spent_bits);
  if (r == GMATH_OK) {
    *done = fin;
  }
  return r;
}

GMATH_Result gmath_int_divrem(GMATH_Int a, GMATH_Int b, GMATH_IntBuf * quotient,
                              GMATH_IntBuf * remainder, GMATH_Limb * scratch,
                              size_t scratch_capacity) {
  GMATH_IntJob job;
  size_t qn, rn, sn;
  GMATH_Result r = gmath_int_divrem_begin(&job, a, b, quotient != NULL, remainder != NULL, &qn,
                                          &rn, &sn);
  if (r != GMATH_OK) {
    return r;
  }
  bool done = false;
  r = gmath_int_divrem_step(&job, a, b, quotient, remainder, scratch, scratch_capacity,
                            UINT64_MAX, NULL, &done);
  return r == GMATH_OK && !done ? GMATH_ERR_INTERNAL : r;
}

/* ------------------------------------------------------------------------ */
/* Power                                                                     */
/* ------------------------------------------------------------------------ */

#define P_E (J_X0 + 0)
#define P_LEFT (J_X0 + 1) /* exponent bits still to apply */
#define P_CUR (J_X0 + 2)  /* which scratch result holds r */
#define P_RN (J_X0 + 3)
#define P_RL (J_X0 + 4)
#define P_NEG (J_X0 + 5)
#define P_KB (J_X0 + 6) /* the power of two, for a power-of-two base */
#define P_VAL (J_X0 + 7)
#define P_I (J_X0 + 8)
enum { P_CONST = 1, P_SHIFT, P_INIT, P_SQ, P_SQ_DONE, P_MA, P_MA_DONE, P_NEXT, P_OUT };

GMATH_Result gmath_int_pow_begin(GMATH_IntJob * job, GMATH_Int a, GMATH_Int e, uint64_t max_bits,
                                 size_t * out_limbs, size_t * scratch_limbs) {
  if (job == NULL || !gmi_canonical(a) || !gmi_canonical(e) || e.negative ||
      out_limbs == NULL || scratch_limbs == NULL || max_bits > GMATH_INT_BITS_MAX) {
    return GMATH_ERR_INVALID;
  }
  uint64_t * w = job->words;
  GMATH_Int none = {NULL, 0, false};
  job_init(w, K_POW, max_bits, a, none);
  bool odd = e.count > 0 && (e.limbs[0] & 1u) != 0;
  *scratch_limbs = 0;
  if (e.count == 0 || a.count == 0 || (a.count == 1 && a.limbs[0] == 1u)) {
    /* x ** 0 = 1 (0 ** 0 included), 0 ** e = 0, (+-1) ** e = +-1 */
    w[J_PH] = P_CONST;
    w[P_VAL] = (e.count == 0 || a.count == 1) ? 1u : 0u;
    w[P_NEG] = e.count > 0 && a.negative && odd;
    w[J_OUTN] = w[P_VAL];
    *out_limbs = (size_t) w[P_VAL];
    return GMATH_OK;
  }
  uint64_t ab = gmi_bits(a.limbs, a.count);
  if (ab > max_bits || e.count > 2) {
    w[J_STATE] = ST_FAILED;
    return GMATH_ERR_LIMIT;
  }
  uint64_t ev = e.limbs[0] | (e.count > 1 ? (uint64_t) e.limbs[1] << 32 : 0u);
  /* |a| >= 2, so the power has at least (ab - 1) * e + 1 bits. */
  if (ev > max_bits || (ab - 1u) * ev + 1u > max_bits) {
    w[J_STATE] = ST_FAILED;
    return GMATH_ERR_LIMIT;
  }
  w[P_E] = ev;
  w[P_NEG] = a.negative && odd;
  if (a.count == 1 && (a.limbs[0] & (a.limbs[0] - 1u)) == 0) {
    /* (2^k) ** e = 2^(k e), at most max_bits - 1 as checked above */
    w[P_KB] = (ab - 1u) * ev;
    w[J_OUTN] = gmi_limbs_for(w[P_KB] + 1u);
    w[J_PH] = P_SHIFT;
  } else {
    uint64_t up = ab > UINT64_MAX / ev ? UINT64_MAX : ab * ev;
    uint64_t rl = gmi_limbs_for(min64(max_bits + 1u, up)) + 1u;
    uint64_t scr = sadd(2u * rl, mul_scratch(rl, rl));
    w[J_OUTN] = gmi_limbs_for(min64(max_bits, up));
    if (!fits_size(scr) || !fits_size(w[J_OUTN])) {
      w[J_STATE] = ST_FAILED;
      return GMATH_ERR_LIMIT;
    }
    w[P_RL] = rl;
    w[J_SCRN] = scr;
    w[J_PH] = P_INIT;
    uint64_t left = 0;
    for (uint64_t v = ev; v > 1; v >>= 1) {
      left++;
    }
    w[P_LEFT] = left;
  }
  if (!fits_size(w[J_OUTN])) {
    w[J_STATE] = ST_FAILED;
    return GMATH_ERR_LIMIT;
  }
  *out_limbs = (size_t) w[J_OUTN];
  *scratch_limbs = (size_t) w[J_SCRN];
  return GMATH_OK;
}

GMATH_Result gmath_int_pow_size(GMATH_Int a, GMATH_Int e, uint64_t max_bits, size_t * out_limbs,
                                size_t * scratch_limbs) {
  GMATH_IntJob job;
  return gmath_int_pow_begin(&job, a, e, max_bits, out_limbs, scratch_limbs);
}

/* The bits of the current intermediate r in scratch. */
static uint64_t pow_rbits(gctx * c) {
  uint64_t off = c->w[P_CUR] * c->w[P_RL];
  return gmi_bits(&LIMB(c, SS, off), (size_t) c->w[P_RN]);
}

/* r's count after a product of `n` limbs into the other buffer: at most one zero on top. */
static void pow_swap(gctx * c, uint64_t n) {
  uint64_t * w = c->w;
  w[P_CUR] ^= 1u;
  uint64_t off = w[P_CUR] * w[P_RL];
  while (n > 0 && LIMB(c, SS, off + n - 1u) == 0) {
    n--;
  }
  w[P_RN] = n;
}

static GMATH_Result pow_driver(gctx * c) {
  uint64_t * w = c->w;
  uint64_t rl = w[P_RL], maxb = w[J_MAXB], an = w[J_AN];
  switch (w[J_PH]) {
  case P_CONST:
    if (w[P_VAL] != 0) {
      LIMB(c, SO, 0) = 1u;
    }
    return finish_out(c, w[P_VAL], w[P_NEG] != 0);
  case P_SHIFT: { /* zero the result, then set bit kb */
    uint64_t n = w[J_OUTN];
    uint64_t k = chunk(w[P_I], n);
    zero_limbs(&LIMB(c, SO, w[P_I]), k);
    w[P_I] += k;
    c->spent += k;
    if (w[P_I] < n) {
      return GMATH_OK;
    }
    LIMB(c, SO, w[P_KB] / 32u) = UINT32_C(1) << (w[P_KB] % 32u);
    return finish_out(c, n, w[P_NEG] != 0);
  }
  case P_INIT: /* r = |a| */
    if (!copy_pass(c, SA, 0, SS, 0, an)) {
      return GMATH_OK;
    }
    w[P_CUR] = 0;
    w[P_RN] = an;
    w[J_PH] = w[P_LEFT] == 0 ? P_OUT : P_SQ;
    return GMATH_OK;
  case P_SQ: {
    /* r^2 has at least 2 bits(r) - 1 bits, and the power is at least r^2. */
    uint64_t rb = pow_rbits(c);
    if (2u * rb - 1u > maxb) {
      return limit(c);
    }
    uint64_t cur = w[P_CUR] * rl, other = (w[P_CUR] ^ 1u) * rl, rn = w[P_RN];
    w[J_PH] = P_SQ_DONE;
    return push_mul(c, SS, cur, rn, SS, cur, rn, SS, other, 2u * rl);
  }
  case P_SQ_DONE:
    pow_swap(c, 2u * w[P_RN]);
    w[J_PH] = ((w[P_E] >> (w[P_LEFT] - 1u)) & 1u) ? P_MA : P_NEXT;
    return GMATH_OK;
  case P_MA: {
    uint64_t rb = pow_rbits(c);
    uint64_t abits = gmi_bits(c->sp[SA], (size_t) an);
    if (rb + abits - 1u > maxb) {
      return limit(c);
    }
    uint64_t cur = w[P_CUR] * rl, other = (w[P_CUR] ^ 1u) * rl;
    w[J_PH] = P_MA_DONE;
    return push_mul(c, SS, cur, w[P_RN], SA, 0, an, SS, other, 2u * rl);
  }
  case P_MA_DONE:
    pow_swap(c, w[P_RN] + an);
    w[J_PH] = P_NEXT;
    return GMATH_OK;
  case P_NEXT:
    w[P_LEFT]--;
    w[J_PH] = w[P_LEFT] == 0 ? P_OUT : P_SQ;
    return GMATH_OK;
  case P_OUT:
    if (pow_rbits(c) > maxb) {
      return limit(c);
    }
    if (w[P_RN] > w[J_OUTN]) {
      return GMATH_ERR_INTERNAL;
    }
    if (!copy_pass(c, SS, w[P_CUR] * rl, SO, 0, w[P_RN])) {
      return GMATH_OK;
    }
    return finish_out(c, w[P_RN], w[P_NEG] != 0);
  default:
    return GMATH_ERR_INTERNAL;
  }
}

GMATH_Result gmath_int_pow_step(GMATH_IntJob * job, GMATH_Int a, GMATH_IntBuf * out,
                                GMATH_Limb * scratch, size_t scratch_capacity,
                                uint64_t budget_bits, uint64_t * spent_bits, bool * done) {
  gctx c;
  report(&(gctx){.spent = 0}, spent_bits);
  GMATH_Result r = step_ctx(&c, job, K_POW, budget_bits, done);
  if (r != GMATH_OK) {
    return r;
  }
  uint64_t * w = c.w;
  GMATH_Int none = {NULL, 0, false};
  if (!same_operand(a, w[J_AN], w[J_ANEG]) ||
      !scratch_ok(scratch, scratch_capacity, w[J_SCRN]) ||
      !gmi_buf_ok(out, (size_t) w[J_OUTN], a, none, scratch, scratch_capacity) ||
      gmi_overlap(scratch, scratch_capacity * sizeof(GMATH_Limb), a.limbs,
                  a.count * sizeof(GMATH_Limb))) {
    return GMATH_ERR_INVALID;
  }
  c.sp[SA] = (GMATH_Limb *) a.limbs;
  c.spn[SA] = a.count;
  c.sp[SO] = out->limbs;
  c.spn[SO] = w[J_OUTN];
  c.sp[SS] = scratch;
  c.spn[SS] = w[J_SCRN];
  c.out = out;
  bool fin = false;
  r = run(&c, &fin);
  report(&c, spent_bits);
  if (r == GMATH_OK) {
    *done = fin;
  }
  return r;
}

GMATH_Result gmath_int_pow(GMATH_Int a, GMATH_Int e, uint64_t max_bits, GMATH_IntBuf * out,
                           GMATH_Limb * scratch, size_t scratch_capacity) {
  GMATH_IntJob job;
  size_t on, sn;
  GMATH_Result r = gmath_int_pow_begin(&job, a, e, max_bits, &on, &sn);
  if (r != GMATH_OK) {
    return r;
  }
  bool done = false;
  r = gmath_int_pow_step(&job, a, out, scratch, scratch_capacity, UINT64_MAX, NULL, &done);
  return r == GMATH_OK && !done ? GMATH_ERR_INTERNAL : r;
}

/* ------------------------------------------------------------------------ */
/* Digits to an integer                                                      */
/* ------------------------------------------------------------------------ */

#define FD_RADIX (J_X0 + 0)
#define FD_NEG (J_X0 + 1)
#define FD_LEN (J_X0 + 2)
#define FD_POS (J_X0 + 3)
#define FD_XN (J_X0 + 4)
#define FD_MULT (J_X0 + 5)
#define FD_KK (J_X0 + 6) /* digits in the next chunk */
#define FD_I (J_X0 + 7)
#define FD_C (J_X0 + 8)
#define FD_W (J_X0 + 9)  /* log2 of a power-of-two radix */
#define FD_L (J_X0 + 10) /* limbs of a power-of-two reading */
#define FD_K (J_X0 + 12) /* digits per full chunk */
#define FD_LL (J_X0 + 13)  /* divide and conquer: 2^LL limbs at the top */
#define FD_LV (J_X0 + 14)  /* the level or power in hand */
#define FD_PC (J_X0 + 15)  /* the leaf or pair in hand */
#define FD_END (J_X0 + 16) /* the leaf's last digit, plus one */
#define FD_M (J_X0 + 17)   /* radix^k */
enum { FD_SKIP = 1, FD_P2ZERO, FD_P2PACK, FD_CHUNK, FD_MULADD, FD_FIN, FD_DZERO, FD_DPINIT,
       FD_DPSQ, FD_DLEAF, FD_DCHUNK, FD_DMULADD, FD_DSCAN, FD_DMUL, FD_DADD, FD_DNEXT, FD_DTRIM,
       FD_DOUT };

/*
 * Divide and conquer (GMI_FROM digits and more, radix not a power of two):
 * with M = radix^k and P_j = M^(2^j), the d significant digits are cut, from
 * the least significant, into leaves of k 2^b digits (b = GMI_FROMLEAF, the
 * first leaf shorter), each read by Horner's rule into its 2^b limbs; then
 * level by level each pair of pieces of level j, below P_j in 2^j limbs, is
 * replaced by hi P_j + lo, below P_(j+1) in the 2^(j+1) limbs the pair held,
 * up to the one piece of level L, 2^(L - b) >= the leaves.  A hi that is zero
 * leaves the pair as it is.
 *
 * A reading too wide for max_bits is refused before any of this, from the
 * count of significant digits: radix^(d - 1) >= M^floor((d - 1) / k)
 * >= 2^((bits(M) - 1) floor((d - 1) / k)).  So the scratch, measured from the
 * length, need only cover the digits that test passes.
 *
 * Scratch: the pieces (2^L), the powers (2^L - 1), a product (2^L), then the
 * products' scratch.
 */
static uint64_t from_levels(uint64_t d, uint64_t k) {
  uint64_t leaf = k << GMI_FROMLEAF, leaves = d / leaf + (d % leaf != 0);
  return GMI_FROMLEAF + ceil_log2(leaves);
}

static uint64_t from_scratch(uint64_t L) {
  uint64_t top = UINT64_C(1) << L;
  return sadd(3u * top, mul_scratch(top / 2u, top / 2u));
}

/* Whether d significant digits are refused at once as wider than max_bits. */
static bool from_too_wide(uint64_t d, uint64_t k, uint64_t mbits, uint64_t max_bits) {
  uint64_t q = (d - 1u) / k;
  return q != 0 && (mbits - 1u) >= (max_bits + q - 1u) / q;
}

GMATH_Result gmath_int_from_digits_begin(GMATH_IntJob * job, const char * digits, size_t length,
                                         unsigned radix, bool negative, uint64_t max_bits,
                                         size_t * out_limbs, size_t * scratch_limbs) {
  if (job == NULL || digits == NULL || length == 0 || radix < 2 || radix > 36 ||
      out_limbs == NULL || scratch_limbs == NULL || max_bits > GMATH_INT_BITS_MAX) {
    return GMATH_ERR_INVALID;
  }
  uint64_t * w = job->words;
  GMATH_Int none = {NULL, 0, false};
  job_init(w, K_FROM, max_bits, none, none);
  unsigned sh = gmi_pow2_shift(radix);
  uint64_t outn, scr = 0;
  if (sh != 0) {
    uint64_t bound = (uint64_t) length > UINT64_MAX / sh ? UINT64_MAX : (uint64_t) length * sh;
    outn = gmi_limbs_for(min64(bound, max_bits));
  } else {
    uint32_t power;
    unsigned k = gmi_chunk_digits(radix, &power);
    /* A value below radix^length <= (radix^k)^ceil(length/k) < 2^(32 ceil(length/k)). */
    uint64_t bylen = (uint64_t) length / k + ((uint64_t) length % k != 0);
    /* While below 2^max_bits, x * radix^k + c has at most one limb more. */
    outn = min64(bylen, gmi_limbs_for(max_bits) + 1u);
    w[FD_K] = k;
    w[FD_M] = power;
    /* The most significant digits from_too_wide passes: floor((d - 1) / k) <= q. */
    uint64_t mb1 = 31u - gmi_clz(power);
    uint64_t q = max_bits / mb1 + (max_bits % mb1 != 0);
    uint64_t dlim = min64(length, k * q);
    if (dlim >= GMI_FROM) {
      uint64_t L = from_levels(dlim, k);
      if (L <= NTT_LOG_MAX + 1u && fits_size(from_scratch(L))) {
        scr = from_scratch(L);
      }
    }
  }
  if (!fits_size(outn)) {
    w[J_STATE] = ST_FAILED;
    return GMATH_ERR_LIMIT;
  }
  w[J_OUTN] = outn;
  w[J_SCRN] = scr;
  w[FD_RADIX] = radix;
  w[FD_NEG] = negative;
  w[FD_LEN] = length;
  w[FD_W] = sh;
  w[J_PH] = FD_SKIP;
  *out_limbs = (size_t) outn;
  *scratch_limbs = (size_t) scr;
  return GMATH_OK;
}

GMATH_Result gmath_int_from_digits_size(const char * digits, size_t length, unsigned radix,
                                        uint64_t max_bits, size_t * out_limbs,
                                        size_t * scratch_limbs) {
  GMATH_IntJob job;
  return gmath_int_from_digits_begin(&job, digits, length, radix, false, max_bits, out_limbs,
                                     scratch_limbs);
}

/* The divide-and-conquer phases; see above. */
static GMATH_Result from_dc(gctx * c) {
  uint64_t * w = c->w;
  uint64_t radix = w[FD_RADIX], len = w[FD_LEN], L = w[FD_LL], k = w[FD_K];
  uint64_t top = UINT64_C(1) << L, b = GMI_FROMLEAF, leaf = UINT64_C(1) << b;
  uint64_t ao = 0, po = top, to = 2u * top, mo = 3u * top;
  uint64_t lv = w[FD_LV], t = UINT64_C(1) << lv;
  switch (w[J_PH]) {
  case FD_DZERO: {
    uint64_t n = chunk(w[FD_I], top);
    zero_limbs(&LIMB(c, SS, ao + w[FD_I]), n);
    w[FD_I] += n;
    c->spent += n;
    if (w[FD_I] == top) {
      w[FD_I] = 0;
      w[J_PH] = FD_DPINIT;
    }
    return GMATH_OK;
  }
  case FD_DPINIT: /* P_0 = M */
    LIMB(c, SS, po) = (GMATH_Limb) w[FD_M];
    c->spent += 1u;
    w[FD_LV] = 0;
    w[J_PH] = FD_DPSQ;
    return GMATH_OK;
  case FD_DPSQ: /* P_(j+1) = P_j^2 up to P_(L-1) */
    if (lv + 1u < L) {
      w[FD_LV] = lv + 1u;
      return push_mul(c, SS, po + t - 1u, t, SS, po + t - 1u, t, SS, po + 2u * t - 1u, mo);
    }
    w[FD_PC] = 0;
    w[FD_END] = len;
    w[J_PH] = FD_DLEAF;
    return GMATH_OK;
  case FD_DLEAF: { /* leaf PC: the digits from max(first, end - k 2^b) to end */
    uint64_t first = w[FD_POS], end = w[FD_END];
    if (end == first) {
      w[FD_LV] = b;
      w[FD_PC] = 0;
      w[FD_I] = 0;
      w[J_PH] = FD_DSCAN;
      return GMATH_OK;
    }
    uint64_t n = min64(end - first, k << b);
    uint64_t k0 = n % k;
    w[FD_I] = end - n; /* the next digit */
    w[FD_KK] = k0 == 0 ? k : k0;
    w[FD_XN] = 0;
    w[J_PH] = FD_DCHUNK;
    return GMATH_OK;
  }
  case FD_DCHUNK: { /* Horner: the next chunk's value and radix^kk */
    uint64_t pos = w[FD_I], kk = w[FD_KK];
    uint64_t cv = 0, mult = 1;
    for (uint64_t i = 0; i < kk; ++i) {
      unsigned v = gmi_digit((unsigned char) TEXT(c, pos + i));
      if (v >= radix) {
        return GMATH_ERR_INVALID;
      }
      cv = cv * radix + v;
      mult *= radix;
    }
    c->spent += kk;
    w[FD_MULT] = mult;
    w[FD_C] = cv;
    w[J_PH] = FD_DMULADD;
    return GMATH_OK;
  }
  case FD_DMULADD: { /* leaf = leaf * radix^kk + chunk; the leaf is at most 2^b limbs */
    uint64_t xn = w[FD_XN], mult = w[FD_MULT], lo = ao + w[FD_PC] * leaf;
    uint64_t carry = w[FD_C];
    for (uint64_t i = 0; i < xn; ++i) {
      uint64_t v = (uint64_t) LIMB(c, SS, lo + i) * mult + carry;
      LIMB(c, SS, lo + i) = (GMATH_Limb) v;
      carry = v >> 32;
    }
    c->spent += xn + 1u;
    if (carry != 0) {
      if (xn == leaf) {
        return GMATH_ERR_INTERNAL;
      }
      LIMB(c, SS, lo + xn) = (GMATH_Limb) carry;
      w[FD_XN] = xn + 1u;
    }
    w[FD_I] += w[FD_KK];
    w[FD_KK] = k;
    if (w[FD_I] < w[FD_END]) {
      w[J_PH] = FD_DCHUNK;
      return GMATH_OK;
    }
    /* The leaf is done; the next, more significant, ends where it began. */
    w[FD_END] -= min64(w[FD_END] - w[FD_POS], k << b);
    w[FD_PC]++;
    w[J_PH] = FD_DLEAF;
    return GMATH_OK;
  }
  case FD_DSCAN: { /* pair PC of level lv: hi zero leaves the pair as it is */
    if (lv == L) {
      w[FD_I] = top;
      w[J_PH] = FD_DTRIM;
      return GMATH_OK;
    }
    uint64_t hi = ao + (2u * w[FD_PC] + 1u) * t;
    uint64_t n = chunk(w[FD_I], t), q = 0;
    while (q < n && LIMB(c, SS, hi + t - 1u - w[FD_I] - q) == 0) {
      q++;
    }
    c->spent += q + 1u;
    if (q < n) {
      w[FD_I] = 0;
      w[J_PH] = FD_DMUL;
      return GMATH_OK;
    }
    w[FD_I] += n;
    if (w[FD_I] == t) {
      w[J_PH] = FD_DNEXT;
    }
    return GMATH_OK;
  }
  case FD_DMUL: /* T = hi P_j */
    w[J_PH] = FD_DADD;
    w[FD_C] = 0;
    return push_mul(c, SS, ao + (2u * w[FD_PC] + 1u) * t, t, SS, po + t - 1u, t, SS, to, mo);
  case FD_DADD: { /* the pair = T + lo, below P_(j+1) */
    uint64_t lo = ao + 2u * w[FD_PC] * t;
    uint64_t n = chunk(w[FD_I], 2u * t);
    uint64_t carry = w[FD_C];
    for (uint64_t i = w[FD_I]; i < w[FD_I] + n; ++i) {
      carry += (uint64_t) LIMB(c, SS, to + i) + (i < t ? LIMB(c, SS, lo + i) : 0u);
      LIMB(c, SS, lo + i) = (GMATH_Limb) carry;
      carry >>= 32;
    }
    w[FD_I] += n;
    w[FD_C] = carry;
    c->spent += n;
    if (w[FD_I] == 2u * t) {
      if (carry != 0) {
        return GMATH_ERR_INTERNAL;
      }
      w[FD_C] = 0;
      w[J_PH] = FD_DNEXT;
    }
    return GMATH_OK;
  }
  case FD_DNEXT:
    w[FD_I] = 0;
    w[J_PH] = FD_DSCAN;
    if (++w[FD_PC] < (top >> (lv + 1u))) {
      return GMATH_OK;
    }
    w[FD_PC] = 0;
    w[FD_LV] = lv + 1u;
    return GMATH_OK;
  case FD_DTRIM: { /* the value's limbs, FD_I counting down */
    uint64_t n = w[FD_I], q = 0;
    while (n > 0 && q < GMI_CH && LIMB(c, SS, ao + n - 1u) == 0) {
      n--;
      q++;
    }
    c->spent += q + 1u;
    w[FD_I] = n;
    if (n > 0 && q == GMI_CH) {
      return GMATH_OK;
    }
    if (gmi_bits(&LIMB(c, SS, ao), (size_t) n) > w[J_MAXB]) {
      return limit(c);
    }
    if (n > w[J_OUTN]) {
      return GMATH_ERR_INTERNAL;
    }
    w[FD_XN] = n;
    w[J_PH] = FD_DOUT;
    return GMATH_OK;
  }
  case FD_DOUT:
    if (!copy_pass(c, SS, ao, SO, 0, w[FD_XN])) {
      return GMATH_OK;
    }
    return finish_out(c, w[FD_XN], w[FD_NEG] != 0);
  default:
    return GMATH_ERR_INTERNAL;
  }
}

static GMATH_Result from_driver(gctx * c) {
  uint64_t * w = c->w;
  uint64_t radix = w[FD_RADIX], len = w[FD_LEN], sh = w[FD_W];
  if (w[J_PH] >= FD_DZERO) {
    return from_dc(c);
  }
  switch (w[J_PH]) {
  case FD_SKIP: { /* leading zeros */
    uint64_t pos = w[FD_POS], k = chunk(pos, len), n = 0;
    while (n < k && TEXT(c, pos + n) == '0') {
      n++;
    }
    w[FD_POS] = pos + n;
    c->spent += n;
    if (n == k && pos + n < len) {
      return GMATH_OK;
    }
    pos += n;
    if (pos == len) {
      w[FD_XN] = 0;
      w[J_PH] = FD_FIN;
      return GMATH_OK;
    }
    uint64_t d = len - pos;
    unsigned v = gmi_digit((unsigned char) TEXT(c, pos));
    if (v >= radix) {
      return GMATH_ERR_INVALID;
    }
    if (sh != 0) {
      uint64_t vb = 0;
      for (unsigned t = v; t != 0; t >>= 1) {
        vb++;
      }
      /* d - 1 below 2^62 here, since d is a size_t and sh at most 5. */
      if (d - 1u > w[J_MAXB] / sh || (d - 1u) * sh + vb > w[J_MAXB]) {
        return limit(c);
      }
      w[FD_L] = gmi_limbs_for((d - 1u) * sh + vb);
      w[FD_I] = 0;
      w[J_PH] = FD_P2ZERO;
    } else if (d >= GMI_FROM &&
               from_too_wide(d, w[FD_K], 32u - gmi_clz((uint32_t) w[FD_M]), w[J_MAXB])) {
      return limit(c);
    }
    if (sh == 0 && d >= GMI_FROM && from_scratch(from_levels(d, w[FD_K])) <= w[J_SCRN]) {
      /* (begin measured for every d that passes the test above, when it could) */
      w[FD_LL] = from_levels(d, w[FD_K]);
      w[FD_I] = 0;
      w[J_PH] = FD_DZERO;
    } else if (sh == 0) {
      uint64_t k0 = d % w[FD_K];
      w[FD_KK] = k0 == 0 ? w[FD_K] : k0;
      w[FD_XN] = 0;
      w[J_PH] = FD_CHUNK;
    }
    return GMATH_OK;
  }
  case FD_P2ZERO: {
    uint64_t n = w[FD_L], k = chunk(w[FD_I], n);
    zero_limbs(&LIMB(c, SO, w[FD_I]), k);
    w[FD_I] += k;
    c->spent += k;
    if (w[FD_I] == n) {
      w[FD_I] = 0;
      w[J_PH] = FD_P2PACK;
    }
    return GMATH_OK;
  }
  case FD_P2PACK: { /* digits from the least significant, sh bits each */
    uint64_t d = len - w[FD_POS], L = w[FD_L];
    uint64_t k = chunk(w[FD_I], d);
    for (uint64_t t = w[FD_I]; t < w[FD_I] + k; ++t) {
      unsigned v = gmi_digit((unsigned char) TEXT(c, len - 1u - t));
      if (v >= radix) {
        return GMATH_ERR_INVALID;
      }
      uint64_t bit = t * sh, q = bit / 32u;
      unsigned s = (unsigned) (bit % 32u);
      LIMB(c, SO, q) |= (GMATH_Limb) ((uint64_t) v << s);
      if (s + sh > 32u && q + 1u < L) {
        LIMB(c, SO, q + 1u) |= (GMATH_Limb) (v >> (32u - s));
      }
    }
    w[FD_I] += k;
    c->spent += k;
    if (w[FD_I] == d) {
      w[FD_XN] = L;
      w[J_PH] = FD_FIN;
    }
    return GMATH_OK;
  }
  case FD_CHUNK: { /* Horner: the next chunk's value and radix^kk */
    uint64_t pos = w[FD_POS], kk = w[FD_KK];
    uint64_t cv = 0, mult = 1;
    for (uint64_t i = 0; i < kk; ++i) {
      unsigned v = gmi_digit((unsigned char) TEXT(c, pos + i));
      if (v >= radix) {
        return GMATH_ERR_INVALID;
      }
      cv = cv * radix + v;
      mult *= radix;
    }
    c->spent += kk;
    w[FD_MULT] = mult;
    w[FD_C] = cv;
    w[FD_I] = 0;
    w[J_PH] = FD_MULADD;
    return GMATH_OK;
  }
  case FD_MULADD: { /* x = x * radix^kk + chunk */
    uint64_t xn = w[FD_XN], mult = w[FD_MULT];
    uint64_t k = chunk(w[FD_I], xn);
    uint64_t carry = w[FD_C];
    for (uint64_t i = w[FD_I]; i < w[FD_I] + k; ++i) {
      uint64_t t = (uint64_t) LIMB(c, SO, i) * mult + carry;
      LIMB(c, SO, i) = (GMATH_Limb) t;
      carry = t >> 32;
    }
    w[FD_I] += k;
    w[FD_C] = carry;
    c->spent += k;
    if (w[FD_I] < xn) {
      return GMATH_OK;
    }
    if (carry != 0) {
      if (xn >= w[J_OUTN]) {
        return limit(c);
      }
      LIMB(c, SO, xn) = (GMATH_Limb) carry;
      xn++;
      w[FD_XN] = xn;
    }
    /* The value only grows from here, so too wide now is too wide at the end. */
    if (gmi_bits(c->sp[SO], (size_t) xn) > w[J_MAXB]) {
      return limit(c);
    }
    w[FD_POS] += w[FD_KK];
    w[FD_KK] = w[FD_K];
    w[J_PH] = w[FD_POS] == len ? FD_FIN : FD_CHUNK;
    return GMATH_OK;
  }
  case FD_FIN:
    return finish_out(c, w[FD_XN], w[FD_NEG] != 0);
  default:
    return GMATH_ERR_INTERNAL;
  }
}

GMATH_Result gmath_int_from_digits_step(GMATH_IntJob * job, const char * digits, size_t length,
                                        GMATH_IntBuf * out, GMATH_Limb * scratch,
                                        size_t scratch_capacity, uint64_t budget_bits,
                                        uint64_t * spent_bits, bool * done) {
  gctx c;
  report(&(gctx){.spent = 0}, spent_bits);
  GMATH_Result r = step_ctx(&c, job, K_FROM, budget_bits, done);
  if (r != GMATH_OK) {
    return r;
  }
  uint64_t * w = c.w;
  GMATH_Int none = {NULL, 0, false};
  size_t sb = scratch_capacity * sizeof(GMATH_Limb);
  if (digits == NULL || length != w[FD_LEN] ||
      !scratch_ok(scratch, scratch_capacity, w[J_SCRN]) ||
      !gmi_buf_ok(out, (size_t) w[J_OUTN], none, none, scratch, scratch_capacity) ||
      gmi_overlap(out->limbs, out->capacity * sizeof(GMATH_Limb), digits, length) ||
      gmi_overlap(scratch, sb, digits, length)) {
    return GMATH_ERR_INVALID;
  }
  c.sp[SO] = out->limbs;
  c.spn[SO] = w[J_OUTN];
  c.sp[SS] = scratch;
  c.spn[SS] = w[J_SCRN];
  c.text = digits;
  c.out = out;
  bool fin = false;
  r = run(&c, &fin);
  report(&c, spent_bits);
  if (r == GMATH_OK) {
    *done = fin;
  }
  return r;
}

GMATH_Result gmath_int_from_digits(const char * digits, size_t length, unsigned radix,
                                   bool negative, uint64_t max_bits, GMATH_IntBuf * out,
                                   GMATH_Limb * scratch, size_t scratch_capacity) {
  GMATH_IntJob job;
  size_t on, sn;
  GMATH_Result r = gmath_int_from_digits_begin(&job, digits, length, radix, negative, max_bits,
                                               &on, &sn);
  if (r != GMATH_OK) {
    return r;
  }
  bool done = false;
  r = gmath_int_from_digits_step(&job, digits, length, out, scratch, scratch_capacity, UINT64_MAX,
                                 NULL, &done);
  return r == GMATH_OK && !done ? GMATH_ERR_INTERNAL : r;
}

/* ------------------------------------------------------------------------ */
/* An integer to digits                                                      */
/* ------------------------------------------------------------------------ */

#define TD_RADIX (J_X0 + 0)
#define TD_NEG (J_X0 + 1)
#define TD_CHARS (J_X0 + 2)
#define TD_POS (J_X0 + 3)
#define TD_XN (J_X0 + 4)
#define TD_M (J_X0 + 5)
#define TD_K (J_X0 + 6)
#define TD_I (J_X0 + 7)
#define TD_C (J_X0 + 8)
#define TD_W (J_X0 + 9)
#define TD_D (J_X0 + 10)
#define TD_L (J_X0 + 12)  /* divide and conquer: 2^L limbs at the top */
#define TD_LV (J_X0 + 13) /* the level or power in hand */
#define TD_PC (J_X0 + 14) /* the piece or leaf in hand */
#define TD_ST (J_X0 + 15) /* a digit has been written */
#define TD_R (J_X0 + 16)  /* the leaf's round */
#define TD_SH (J_X0 + 17) /* the level's normalizing shift */
enum { TD_ZERO = 1, TD_P2, TD_COPY, TD_DIV, TD_EMIT, TD_SIGN, TD_MOVE, TD_AZERO, TD_ACOPY,
       TD_PINIT, TD_PSQ, TD_PTOP, TD_PNORM, TD_PRECIP, TD_PNEXT, TD_SSCAN, TD_SSHIFT, TD_SDIV,
       TD_SREM, TD_SNEXT, TD_LSCAN, TD_LDIV, TD_LEMIT, TD_LSTRIP, TD_LMOVE, TD_LNEXT };

static const char digit_chars[] = "0123456789abcdefghijklmnopqrstuvwxyz";

/*
 * Divide and conquer (above GMI_TO limbs, radix not a power of two): with
 * M = radix^k the largest power in a limb and P_j = M^(2^j), which has at most
 * 2^j limbs, |a| < P_L for the least L with 2^L (bits(M) - 1) >= bits(a).  A
 * piece of level j + 1, below P_(j+1) = P_j^2 in 2^(j+1) limbs, is split by
 * P_j into quotient and remainder, each below P_j, written over its upper and
 * lower halves; from level L down to GMI_TOLEAF the array of pieces is then
 * the number in radix P_b, and each leaf gives exactly k 2^b digits, by
 * repeated division by M, except that the leading zeros of the first leaf
 * that is not zero are dropped (and leaves above it, all zero, write nothing).
 * The division by P_j is by V_j = P_j 2^S_j, its top bit set in 2^j limbs,
 * with its reciprocal, so each level's reciprocal is found once.
 *
 * Scratch: the pieces (2^L), the powers (P_j at 2^j - 1, 2^L - 1 in all), the
 * reciprocals of levels GMI_TOLEAF and above (2^j + 1 each), the shifts (L),
 * a split's dividend (2^L), then the larger of a split's, a reciprocal's and a
 * power's scratch.
 */
typedef struct {
  uint64_t L, ao, po, xo, so, wo, mo, total;
} to_layout;

static uint64_t to_rec_offset(uint64_t j) { /* the reciprocals below level j */
  uint64_t o = 0;
  for (uint64_t i = GMI_TOLEAF; i < j; ++i) {
    o += (UINT64_C(1) << i) + 1u;
  }
  return o;
}

static bool to_plan(uint64_t abits, uint64_t mbits, to_layout * p) {
  uint64_t L = 0;
  while (L <= NTT_LOG_MAX + 1u && (UINT64_C(1) << L) * (mbits - 1u) < abits) {
    L++;
  }
  if (L <= GMI_TOLEAF || L > NTT_LOG_MAX + 1u) {
    return false;
  }
  uint64_t top = UINT64_C(1) << L, t = top / 2u;
  p->L = L;
  p->ao = 0;
  p->po = top;
  p->xo = p->po + top;
  p->so = p->xo + to_rec_offset(L);
  p->wo = p->so + L;
  p->mo = p->wo + top;
  uint64_t m = max64(max64(bdiv_scratch(t, t), recip_scratch(t)), mul_scratch(t / 2u, t / 2u));
  p->total = sadd(p->mo, m);
  return fits_size(p->total);
}

GMATH_Result gmath_int_to_digits_begin(GMATH_IntJob * job, GMATH_Int a, unsigned radix,
                                       size_t * out_chars, size_t * scratch_limbs) {
  if (job == NULL || !gmi_canonical(a) || radix < 2 || radix > 36 || out_chars == NULL ||
      scratch_limbs == NULL) {
    return GMATH_ERR_INVALID;
  }
  uint64_t * w = job->words;
  GMATH_Int none = {NULL, 0, false};
  job_init(w, K_TO, GMATH_INT_BITS_MAX, a, none);
  w[TD_RADIX] = radix;
  w[TD_NEG] = a.negative;
  unsigned sh = gmi_pow2_shift(radix);
  uint64_t chars, scr = 0;
  if (a.count == 0) {
    chars = 1;
    w[J_PH] = TD_ZERO;
  } else if (sh != 0) {
    uint64_t ab = gmi_bits(a.limbs, a.count);
    w[TD_W] = sh;
    w[TD_D] = ab / sh + (ab % sh != 0);
    chars = w[TD_D] + a.negative;
    w[J_PH] = TD_P2;
  } else {
    uint32_t power;
    unsigned k = gmi_chunk_digits(radix, &power);
    /* |a| < 2^(32 an) < radix^((k + 1) an), since radix^(k+1) > 2^32. */
    if (a.count > (SIZE_MAX - 1u) / (k + 1u)) {
      return GMATH_ERR_INVALID;
    }
    chars = (uint64_t) (k + 1u) * a.count + a.negative;
    scr = a.count;
    w[TD_K] = k;
    w[TD_M] = power;
    w[J_PH] = TD_COPY;
    to_layout p;
    if (a.count >= GMI_TO &&
        to_plan(gmi_bits(a.limbs, a.count), 32u - gmi_clz(power), &p)) {
      scr = p.total;
      w[TD_L] = p.L;
      w[J_PH] = TD_AZERO;
    }
  }
  w[TD_CHARS] = chars;
  w[J_SCRN] = scr;
  *out_chars = (size_t) chars;
  *scratch_limbs = (size_t) scr;
  return GMATH_OK;
}

GMATH_Result gmath_int_to_digits_size(GMATH_Int a, unsigned radix, size_t * out_chars,
                                      size_t * scratch_limbs) {
  GMATH_IntJob job;
  return gmath_int_to_digits_begin(&job, a, radix, out_chars, scratch_limbs);
}

static GMATH_Result to_finish(gctx * c, uint64_t length) {
  *c->out_length = (size_t) length;
  c->w[J_STATE] = ST_DONE;
  return GMATH_OK;
}

/* Shift-copy: dst[0 .. n) = (src[0 .. sn) 2^sh) mod 2^(32 n), sh to the left. */
static void shl_limbs(gctx * c, uint64_t ss, uint64_t so, uint64_t sn, uint64_t ds, uint64_t dofs,
                      uint64_t sh, uint64_t i0, uint64_t i1) {
  uint64_t ls = sh / 32u;
  unsigned bs = (unsigned) (sh % 32u);
  for (uint64_t i = i0; i < i1; ++i) {
    uint64_t v = 0;
    if (i >= ls && i - ls < sn) {
      v = (uint64_t) LIMB(c, ss, so + i - ls) << bs;
    }
    if (bs != 0 && i >= ls + 1u && i - ls - 1u < sn) {
      v |= (uint64_t) LIMB(c, ss, so + i - ls - 1u) >> (32u - bs);
    }
    LIMB(c, ds, dofs + i) = (GMATH_Limb) v;
  }
}

/* The divide-and-conquer phases; see above. */
static GMATH_Result to_dc(gctx * c) {
  uint64_t * w = c->w;
  uint64_t radix = w[TD_RADIX], an = w[J_AN], L = w[TD_L], K = w[TD_K];
  uint64_t top = UINT64_C(1) << L, b = GMI_TOLEAF;
  uint64_t ao = 0, po = top, xo = po + top, so = xo + to_rec_offset(L), wo = so + L,
           mo = wo + top;
  uint64_t lv = w[TD_LV], t = UINT64_C(1) << lv;
  switch (w[J_PH]) {
  case TD_AZERO: { /* the pieces: |a|, zero above */
    uint64_t n = chunk(w[TD_I], top - an);
    zero_limbs(&LIMB(c, SS, ao + an + w[TD_I]), n);
    w[TD_I] += n;
    c->spent += n + 1u;
    if (w[TD_I] == top - an) {
      w[TD_I] = 0;
      w[J_PH] = TD_ACOPY;
    }
    return GMATH_OK;
  }
  case TD_ACOPY:
    if (!copy_pass(c, SA, 0, SS, ao, an)) {
      return GMATH_OK;
    }
    w[J_PH] = TD_PINIT;
    return GMATH_OK;
  case TD_PINIT: /* P_0 = M */
    LIMB(c, SS, po) = (GMATH_Limb) w[TD_M];
    c->spent += 1u;
    w[TD_LV] = 0;
    w[J_PH] = TD_PSQ;
    return GMATH_OK;
  case TD_PSQ: /* P_(j+1) = P_j^2, while a higher level needs it */
    w[J_PH] = TD_PTOP;
    if (lv + 1u < L) {
      return push_mul(c, SS, po + t - 1u, t, SS, po + t - 1u, t, SS, po + 2u * t - 1u, mo);
    }
    return GMATH_OK;
  case TD_PTOP: { /* P_j's top limb that is not zero, for its shift */
    if (lv < b) {
      w[J_PH] = TD_PNEXT;
      return GMATH_OK;
    }
    uint64_t n = t - w[TD_I], k = 0;
    while (n > 0 && k < GMI_CH && LIMB(c, SS, po + t - 1u + n - 1u) == 0) {
      n--;
      k++;
    }
    c->spent += k + 1u;
    if (n == 0) {
      return GMATH_ERR_INTERNAL;
    }
    if (k == GMI_CH) {
      w[TD_I] = t - n;
      return GMATH_OK;
    }
    uint64_t bits = gmi_bits(&LIMB(c, SS, po + t - 1u), (size_t) n);
    w[TD_SH] = 32u * t - bits;
    LIMB(c, SS, so + lv) = (GMATH_Limb) w[TD_SH];
    w[TD_I] = t; /* the shift goes from the top down, in place */
    w[J_PH] = TD_PNORM;
    return GMATH_OK;
  }
  case TD_PNORM: { /* V_j = P_j 2^S in place, top limb first */
    uint64_t i1 = w[TD_I], n = min64(GMI_CH, i1), i0 = i1 - n;
    uint64_t sh = w[TD_SH], ls = sh / 32u;
    unsigned bs = (unsigned) (sh % 32u);
    uint64_t base_o = po + t - 1u;
    for (uint64_t i = i1; i-- > i0;) {
      uint64_t v = 0;
      if (i >= ls) {
        v = (uint64_t) LIMB(c, SS, base_o + i - ls) << bs;
      }
      if (bs != 0 && i >= ls + 1u) {
        v |= (uint64_t) LIMB(c, SS, base_o + i - ls - 1u) >> (32u - bs);
      }
      LIMB(c, SS, base_o + i) = (GMATH_Limb) v;
    }
    w[TD_I] = i0;
    c->spent += n + 1u;
    if (i0 == 0) {
      w[J_PH] = TD_PRECIP;
    }
    return GMATH_OK;
  }
  case TD_PRECIP:
    w[J_PH] = TD_PNEXT;
    return push_recip(c, SS, po + t - 1u, t, SS, xo + to_rec_offset(lv), mo);
  case TD_PNEXT:
    if (lv + 1u < L) {
      w[TD_LV] = lv + 1u;
      w[J_PH] = TD_PSQ;
      return GMATH_OK;
    }
    /* Split from the top level: pieces of level L - 1 + 1 by V_(L-1). */
    w[TD_PC] = 0;
    w[TD_I] = 0;
    w[J_PH] = TD_SSCAN;
    return GMATH_OK;
  case TD_SSCAN: { /* piece PC of level lv + 1 (2t limbs): zero? then its halves are too */
    uint64_t po2 = ao + w[TD_PC] * 2u * t;
    uint64_t n = chunk(w[TD_I], 2u * t), k = 0;
    while (k < n && LIMB(c, SS, po2 + 2u * t - 1u - w[TD_I] - k) == 0) {
      k++;
    }
    c->spent += k + 1u;
    if (k < n) {
      w[TD_I] = 0;
      w[TD_SH] = LIMB(c, SS, so + lv);
      w[J_PH] = TD_SSHIFT;
      return GMATH_OK;
    }
    w[TD_I] += n;
    if (w[TD_I] == 2u * t) {
      w[J_PH] = TD_SNEXT;
    }
    return GMATH_OK;
  }
  case TD_SSHIFT: { /* the dividend: the piece times 2^S, below 2^(64 t) */
    uint64_t i0 = w[TD_I], n = chunk(i0, 2u * t);
    shl_limbs(c, SS, ao + w[TD_PC] * 2u * t, 2u * t, SS, wo, w[TD_SH], i0, i0 + n);
    w[TD_I] += n;
    c->spent += n;
    if (w[TD_I] == 2u * t) {
      w[TD_I] = 0;
      w[J_PH] = TD_SDIV;
    }
    return GMATH_OK;
  }
  case TD_SDIV: /* quotient over the piece's upper half; remainder left in the dividend */
    w[J_PH] = TD_SREM;
    return push_bdiv(c, SS, wo, t, SS, po + t - 1u, t, SS, xo + to_rec_offset(lv), SS,
                     ao + w[TD_PC] * 2u * t + t, mo);
  case TD_SREM: { /* the remainder, shifted back, over the lower half */
    uint64_t sh = w[TD_SH], ls = sh / 32u;
    unsigned bs = (unsigned) (sh % 32u);
    uint64_t lo = ao + w[TD_PC] * 2u * t;
    uint64_t i0 = w[TD_I], n = chunk(i0, t);
    for (uint64_t i = i0; i < i0 + n; ++i) {
      uint64_t v = (uint64_t) LIMB(c, SS, wo + i + ls) >> bs;
      if (bs != 0) {
        v |= ((uint64_t) LIMB(c, SS, wo + i + ls + 1u) << (32u - bs)) & UINT32_MAX;
      }
      LIMB(c, SS, lo + i) = (GMATH_Limb) v;
    }
    w[TD_I] += n;
    c->spent += n;
    if (w[TD_I] == t) {
      w[TD_I] = 0;
      w[J_PH] = TD_SNEXT;
    }
    return GMATH_OK;
  }
  case TD_SNEXT:
    w[TD_I] = 0;
    w[J_PH] = TD_SSCAN;
    if (++w[TD_PC] < (top >> (lv + 1u))) {
      return GMATH_OK;
    }
    w[TD_PC] = 0;
    if (lv > b) {
      w[TD_LV] = lv - 1u;
      return GMATH_OK;
    }
    /* The leaves, from the most significant. */
    w[TD_PC] = top >> b;
    w[TD_POS] = w[TD_NEG];
    if (w[TD_NEG]) {
      CHARS(c, 0) = '-';
      c->spent += 1u;
    }
    w[J_PH] = TD_LNEXT;
    return GMATH_OK;
  case TD_LNEXT:
    if (w[TD_PC] == 0) {
      return to_finish(c, w[TD_POS]);
    }
    w[TD_PC]--;
    w[TD_I] = 0;
    w[TD_R] = 0;
    w[J_PH] = w[TD_ST] ? TD_LDIV : TD_LSCAN;
    return GMATH_OK;
  case TD_LSCAN: { /* before the first digit, a zero leaf writes nothing */
    uint64_t n = UINT64_C(1) << b, k = 0;
    uint64_t lo = ao + w[TD_PC] * n;
    while (k < n && LIMB(c, SS, lo + k) == 0) {
      k++;
    }
    c->spent += k + 1u;
    w[J_PH] = k < n ? TD_LDIV : TD_LNEXT;
    return GMATH_OK;
  }
  case TD_LDIV: { /* the leaf = the leaf / M from the top, its remainder the next k digits */
    uint64_t n = UINT64_C(1) << b, m = w[TD_M];
    uint64_t lo = ao + w[TD_PC] * n;
    uint64_t rem = 0;
    for (uint64_t q = 0; q < n; ++q) {
      uint64_t i = n - 1u - q;
      uint64_t cur = (rem << 32) | LIMB(c, SS, lo + i);
      LIMB(c, SS, lo + i) = (GMATH_Limb) (cur / m);
      rem = cur % m;
    }
    c->spent += n;
    w[TD_C] = rem;
    w[J_PH] = TD_LEMIT;
    return GMATH_OK;
  }
  case TD_LEMIT: { /* k digits, the round's, written backward into the leaf's place */
    uint64_t rem = w[TD_C];
    uint64_t end = w[TD_POS] + (K << b) - w[TD_R] * K;
    for (uint64_t q = 0; q < K; ++q) {
      CHARS(c, end - 1u - q) = digit_chars[rem % radix];
      rem /= radix;
    }
    c->spent += K;
    if (++w[TD_R] < (UINT64_C(1) << b)) {
      w[J_PH] = TD_LDIV;
      return GMATH_OK;
    }
    if (w[TD_ST]) {
      w[TD_POS] += K << b;
      w[J_PH] = TD_LNEXT;
      return GMATH_OK;
    }
    w[TD_I] = 0;
    w[J_PH] = TD_LSTRIP;
    return GMATH_OK;
  }
  case TD_LSTRIP: { /* the first leaf's leading zeros: count them */
    uint64_t pos = w[TD_POS], n = K << b, k = 0, i = w[TD_I];
    while (i < n && k < GMI_CH && CHARS(c, pos + i) == '0') {
      i++;
      k++;
    }
    c->spent += k + 1u;
    if (i < n && k == GMI_CH) {
      w[TD_I] = i;
      return GMATH_OK;
    }
    if (i == n) {
      return GMATH_ERR_INTERNAL; /* the leaf was not zero */
    }
    w[TD_C] = i; /* the zeros */
    w[TD_I] = 0;
    w[J_PH] = TD_LMOVE;
    return GMATH_OK;
  }
  case TD_LMOVE: { /* and move its digits down over them */
    uint64_t pos = w[TD_POS], z = w[TD_C], len = (K << b) - z;
    uint64_t k = chunk(w[TD_I], len);
    if (k > 0 && z > 0) {
      memmove(c->chars + pos + w[TD_I], c->chars + pos + z + w[TD_I], (size_t) k);
      PROBE_SPAN(2u * k);
    }
    w[TD_I] += k;
    c->spent += k + 1u;
    if (w[TD_I] < len) {
      return GMATH_OK;
    }
    w[TD_POS] = pos + len;
    w[TD_ST] = 1;
    w[J_PH] = TD_LNEXT;
    return GMATH_OK;
  }
  default:
    return GMATH_ERR_INTERNAL;
  }
}

static GMATH_Result to_driver(gctx * c) {
  uint64_t * w = c->w;
  uint64_t radix = w[TD_RADIX], an = w[J_AN];
  if (w[J_PH] >= TD_AZERO) {
    return to_dc(c);
  }
  switch (w[J_PH]) {
  case TD_ZERO:
    CHARS(c, 0) = '0';
    return to_finish(c, 1);
  case TD_P2: { /* sh bits per digit, from the least significant */
    uint64_t D = w[TD_D], sh = w[TD_W], neg = w[TD_NEG];
    uint64_t k = chunk(w[TD_I], D);
    for (uint64_t t = w[TD_I]; t < w[TD_I] + k; ++t) {
      uint64_t bit = t * sh, q = bit / 32u;
      unsigned s = (unsigned) (bit % 32u);
      uint64_t v = (uint64_t) LIMB(c, SA, q) >> s;
      if (s + sh > 32u && q + 1u < an) {
        v |= (uint64_t) LIMB(c, SA, q + 1u) << (32u - s);
      }
      CHARS(c, neg + D - 1u - t) = digit_chars[v & ((1u << sh) - 1u)];
    }
    w[TD_I] += k;
    c->spent += k;
    if (w[TD_I] < D) {
      return GMATH_OK;
    }
    if (neg) {
      CHARS(c, 0) = '-';
    }
    return to_finish(c, D + neg);
  }
  case TD_COPY:
    if (!copy_pass(c, SA, 0, SS, 0, an)) {
      return GMATH_OK;
    }
    w[TD_XN] = an;
    w[TD_POS] = w[TD_CHARS];
    w[TD_I] = 0;
    w[TD_C] = 0;
    w[J_PH] = TD_DIV;
    return GMATH_OK;
  case TD_DIV: { /* x = x / radix^k from the top; the remainder is the next k digits */
    uint64_t xn = w[TD_XN], m = w[TD_M];
    uint64_t k = chunk(w[TD_I], xn);
    uint64_t rem = w[TD_C];
    for (uint64_t t = w[TD_I]; t < w[TD_I] + k; ++t) {
      uint64_t i = xn - 1u - t;
      uint64_t cur = (rem << 32) | LIMB(c, SS, i);
      LIMB(c, SS, i) = (GMATH_Limb) (cur / m);
      rem = cur % m;
    }
    w[TD_I] += k;
    w[TD_C] = rem;
    c->spent += k;
    if (w[TD_I] < xn) {
      return GMATH_OK;
    }
    if (LIMB(c, SS, xn - 1u) == 0) { /* a one-limb divisor shortens x by at most one */
      w[TD_XN] = xn - 1u;
    }
    w[J_PH] = TD_EMIT;
    return GMATH_OK;
  }
  case TD_EMIT: {
    uint64_t rem = w[TD_C], pos = w[TD_POS], n = 0;
    bool last = w[TD_XN] == 0;
    do {
      if (pos == 0) {
        return GMATH_ERR_INTERNAL;
      }
      CHARS(c, --pos) = digit_chars[rem % radix];
      rem /= radix;
      n++;
    } while (last ? rem != 0 : n < w[TD_K]);
    w[TD_POS] = pos;
    c->spent += n;
    w[TD_I] = 0;
    w[TD_C] = 0;
    w[J_PH] = last ? TD_SIGN : TD_DIV;
    return GMATH_OK;
  }
  case TD_SIGN:
    if (w[TD_NEG]) {
      if (w[TD_POS] == 0) {
        return GMATH_ERR_INTERNAL;
      }
      CHARS(c, --w[TD_POS]) = '-';
    }
    w[TD_I] = 0;
    w[J_PH] = TD_MOVE;
    return GMATH_OK;
  case TD_MOVE: { /* the text was written at the end; move it to the start */
    uint64_t pos = w[TD_POS], len = w[TD_CHARS] - pos;
    uint64_t k = chunk(w[TD_I], len);
    if (k > 0 && pos > 0) {
      memmove(c->chars + w[TD_I], c->chars + pos + w[TD_I], (size_t) k);
      PROBE_SPAN(2u * k);
    }
    w[TD_I] += k;
    c->spent += k;
    if (w[TD_I] < len) {
      return GMATH_OK;
    }
    return to_finish(c, len);
  }
  default:
    return GMATH_ERR_INTERNAL;
  }
}

GMATH_Result gmath_int_to_digits_step(GMATH_IntJob * job, GMATH_Int a, char * chars,
                                      size_t capacity, size_t * out_length,
                                      GMATH_Limb * scratch, size_t scratch_capacity,
                                      uint64_t budget_bits, uint64_t * spent_bits,
                                      bool * done) {
  gctx c;
  report(&(gctx){.spent = 0}, spent_bits);
  GMATH_Result r = step_ctx(&c, job, K_TO, budget_bits, done);
  if (r != GMATH_OK) {
    return r;
  }
  uint64_t * w = c.w;
  size_t sb = scratch_capacity * sizeof(GMATH_Limb);
  if (!same_operand(a, w[J_AN], w[J_ANEG]) || chars == NULL || out_length == NULL ||
      capacity < w[TD_CHARS] || !scratch_ok(scratch, scratch_capacity, w[J_SCRN]) ||
      gmi_overlap(chars, capacity, a.limbs, a.count * sizeof(GMATH_Limb)) ||
      gmi_overlap(chars, capacity, scratch, sb) ||
      gmi_overlap(scratch, sb, a.limbs, a.count * sizeof(GMATH_Limb))) {
    return GMATH_ERR_INVALID;
  }
  c.sp[SA] = (GMATH_Limb *) a.limbs;
  c.spn[SA] = a.count;
  c.sp[SS] = scratch;
  c.spn[SS] = w[J_SCRN];
  c.chars = chars;
  c.out_length = out_length;
  bool fin = false;
  r = run(&c, &fin);
  report(&c, spent_bits);
  if (r == GMATH_OK) {
    *done = fin;
  }
  return r;
}

GMATH_Result gmath_int_to_digits(GMATH_Int a, unsigned radix, char * chars, size_t capacity,
                                 size_t * out_length, GMATH_Limb * scratch,
                                 size_t scratch_capacity) {
  GMATH_IntJob job;
  size_t cn, sn;
  GMATH_Result r = gmath_int_to_digits_begin(&job, a, radix, &cn, &sn);
  if (r != GMATH_OK) {
    return r;
  }
  bool done = false;
  r = gmath_int_to_digits_step(&job, a, chars, capacity, out_length, scratch, scratch_capacity,
                               UINT64_MAX, NULL, &done);
  return r == GMATH_OK && !done ? GMATH_ERR_INTERNAL : r;
}

/* ------------------------------------------------------------------------ */

static GMATH_Result frame_step(gctx * c, uint64_t * f) {
  switch (f[F_KIND]) {
  case FK_UNB: return unb_step(c, f);
  case FK_KARA: return kara_step(c, f);
  case FK_NTT: return ntt_step(c, f);
  case FK_KDIV: return kdiv_step(c, f);
  case FK_RECIP: return recip_step(c, f);
  case FK_BDIV: return bdiv_step(c, f);
  default: return GMATH_ERR_INTERNAL;
  }
}

static GMATH_Result driver_step(gctx * c) {
  switch (c->w[J_MAGIC] & 0xFFu) {
  case K_MUL: return mul_driver(c);
  case K_DIV: return div_driver(c);
  case K_POW: return pow_driver(c);
  case K_FROM: return from_driver(c);
  case K_TO: return to_driver(c);
  default: return GMATH_ERR_INTERNAL;
  }
}
