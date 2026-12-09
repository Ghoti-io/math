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
 * Methods: Karatsuba's three half-size products (1962) above GMI_KT limbs and
 * the schoolbook product at and below; Knuth's Algorithm D (TAOCP vol. 2,
 * 4.3.1) for division; left-to-right binary exponentiation; Horner's rule and
 * repeated short division for digits.  The design, the work measure and its
 * bound are in documentation/design.md, "Arbitrary-precision integers".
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
enum { FK_UNB = 1, FK_KARA = 2 };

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
 * CHARS or a span helper below.  A test build defines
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
#else
#define LIMB(c, s, o) ((c)->sp[(s)][(o)])
#define TEXT(c, i) ((c)->text[(i)])
#define CHARS(c, i) ((c)->chars[(i)])
#define PROBE_SPAN(n) ((void) 0)
#endif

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

static uint64_t unb_scratch(uint64_t ya) {
  if (ya <= GMI_KT) {
    return 2u * GMI_KT;
  }
  return 2u * ya + kara_scratch(ya);
}

/* ------------------------------------------------------------------------ */
/* Frames                                                                    */
/* ------------------------------------------------------------------------ */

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
  uint64_t zn = kind == FK_UNB ? xa + ya : 2u * n;
  uint64_t sn = kind == FK_UNB ? unb_scratch(ya) : kara_scratch(n);
  if (!region_ok(c, xs, xo, xa) || !region_ok(c, ys, yo, ya) || !region_ok(c, zs, zo, zn) ||
      !region_ok(c, SS, so, sn)) {
    return GMATH_ERR_INTERNAL;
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

/* How many iterations the next linear quantum of a pass from i to end does. */
static uint64_t chunk(uint64_t i, uint64_t end) {
  return min64(GMI_CH, end - i);
}

/*
 * The unbalanced product: Z[0 .. xa + ya) = X * Y with xa >= ya >= 1, cut into
 * pieces of X as long as Y (or GMI_KT when Y is shorter), each added at its
 * offset.  A piece's sum carries no further than its own end, because the
 * product of X's first pieces and Y fits below it.
 */
static GMATH_Result unb_step(gctx * c, uint64_t * f) {
  uint64_t xa = f[F_XA], ya = f[F_YA];
  uint64_t zs = f[F_ZS], zo = f[F_ZO], so = f[F_SO];
  uint64_t piece = ya <= GMI_KT ? GMI_KT : ya;
  switch (f[F_PH]) {
  case 0: { /* zero Z */
    uint64_t zn = xa + ya;
    uint64_t n = chunk(f[F_I], zn);
    zero_limbs(&LIMB(c, zs, zo + f[F_I]), n);
    f[F_I] += n;
    c->spent += n;
    if (f[F_I] == zn) {
      f[F_I] = 0;
      f[F_PH] = 1;
    }
    return GMATH_OK;
  }
  case 1: { /* the next piece */
    uint64_t off = f[F_P];
    if (off >= xa) {
      pop(c);
      return GMATH_OK;
    }
    uint64_t pa = min64(piece, xa - off);
    if (ya <= GMI_KT) {
      /* One quantum: the piece's product in scratch, then added to Z. */
      uint64_t tn = pa + ya;
      zero_limbs(&LIMB(c, SS, so), tn);
      schoolbook(c, f[F_XS], f[F_XO] + off, pa, f[F_YS], f[F_YO], ya, SS, so);
      uint64_t carry = 0;
      for (uint64_t i = 0; i < tn; ++i) {
        carry += (uint64_t) LIMB(c, zs, zo + off + i) + LIMB(c, SS, so + i);
        LIMB(c, zs, zo + off + i) = (GMATH_Limb) carry;
        carry >>= 32;
      }
      if (carry != 0) {
        return GMATH_ERR_INTERNAL;
      }
      c->spent += 2u * tn + pa * ya;
      f[F_P] = off + pa;
      return GMATH_OK;
    }
    f[F_PA] = pa;
    f[F_PH] = 2;
    return push(c, FK_KARA, f[F_XS], f[F_XO] + off, pa, f[F_YS], f[F_YO], ya, ya, SS, so,
                so + 2u * ya);
  }
  case 2: { /* add the piece's product, in scratch, into Z */
    uint64_t off = f[F_P], pa = f[F_PA];
    uint64_t tn = pa + ya;
    uint64_t n = chunk(f[F_I], tn);
    uint64_t carry = f[F_C];
    for (uint64_t i = f[F_I]; i < f[F_I] + n; ++i) {
      carry += (uint64_t) LIMB(c, zs, zo + off + i) + LIMB(c, SS, so + i);
      LIMB(c, zs, zo + off + i) = (GMATH_Limb) carry;
      carry >>= 32;
    }
    f[F_I] += n;
    f[F_C] = carry;
    c->spent += n;
    if (f[F_I] == tn) {
      if (carry != 0) {
        return GMATH_ERR_INTERNAL;
      }
      f[F_I] = 0;
      f[F_C] = 0;
      f[F_P] = off + pa;
      f[F_PH] = 1;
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

/* Push the product of two regions, the longer first, into Z (xa + ya limbs). */
static GMATH_Result push_mul(gctx * c, uint64_t xs, uint64_t xo, uint64_t xa, uint64_t ys,
                             uint64_t yo, uint64_t ya, uint64_t zs, uint64_t zo, uint64_t so) {
  if (xa < ya) {
    return push(c, FK_UNB, ys, yo, ya, xs, xo, xa, 0, zs, zo, so);
  }
  return push(c, FK_UNB, xs, xo, xa, ys, yo, ya, 0, zs, zo, so);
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
      uint64_t * f = top_frame(c);
      r = f[F_KIND] == FK_UNB ? unb_step(c, f) : kara_step(c, f);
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
  uint64_t i = c->w[J_COPY_I];
  uint64_t k = chunk(i, n);
  if (k > 0) {
    memcpy(&LIMB(c, ds, dofs + i), &LIMB(c, ss, so + i), k * sizeof(GMATH_Limb));
    PROBE_SPAN(2u * k);
  }
  c->spent += k;
  c->w[J_COPY_I] = i + k;
  if (i + k == n) {
    c->w[J_COPY_I] = 0;
    return true;
  }
  return false;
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
  uint64_t scr = unb_scratch(min64(a.count, b.count));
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
#define D_J (J_X0 + 2)
#define D_QHAT (J_X0 + 3)
#define D_I (J_X0 + 4)
#define D_C (J_X0 + 5)
#define D_B (J_X0 + 6)
#define D_RN (J_X0 + 7)
enum { D_LESS = 1, D_SHORT, D_NV, D_NU, D_EST, D_MS, D_AB, D_STORE, D_REM, D_TRIM, D_FIN };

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
    w[D_J] = an - bn;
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
  uint64_t uo = 0, vo = an + 1u; /* U and V in scratch */
  switch (w[J_PH]) {
  case D_LESS: /* |a| < |b| in limbs: the quotient is 0 and the remainder a */
    if (wr && !copy_pass(c, SA, 0, SR, 0, an)) {
      return GMATH_OK;
    }
    return div_finish(c, 0, wr ? an : 0u);
  case D_SHORT: { /* one-limb divisor */
    uint64_t d = LIMB(c, SB, 0);
    uint64_t k = chunk(w[D_I], an);
    uint64_t rem = w[D_C];
    for (uint64_t t = w[D_I]; t < w[D_I] + k; ++t) {
      uint64_t i = an - 1u - t;
      uint64_t cur = (rem << 32) | LIMB(c, SA, i);
      if (wq) {
        LIMB(c, SO, i) = (GMATH_Limb) (cur / d);
      }
      rem = cur % d;
    }
    w[D_I] += k;
    w[D_C] = rem;
    c->spent += k;
    if (w[D_I] < an) {
      return GMATH_OK;
    }
    if (wr) {
      LIMB(c, SR, 0) = (GMATH_Limb) rem;
    }
    return div_finish(c, an, rem != 0 ? 1u : 0u);
  }
  case D_NV:
  case D_NU: { /* V = b << sh, then U = a << sh (one limb longer) */
    bool isv = w[J_PH] == D_NV;
    uint64_t n = isv ? bn : an + 1u, src = isv ? SB : SA, srcn = isv ? bn : an;
    uint64_t dst = isv ? vo : uo;
    uint64_t k = chunk(w[D_I], n);
    for (uint64_t i = w[D_I]; i < w[D_I] + k; ++i) {
      uint64_t v = i < srcn ? (uint64_t) LIMB(c, src, i) << sh : 0u;
      if (sh != 0 && i > 0) {
        v |= (uint64_t) LIMB(c, src, i - 1u) >> (32u - sh);
      }
      LIMB(c, SS, dst + i) = (GMATH_Limb) v;
    }
    w[D_I] += k;
    c->spent += k;
    if (w[D_I] == n) {
      w[D_I] = 0;
      w[J_PH] = isv ? D_NU : D_EST;
    }
    return GMATH_OK;
  }
  case D_EST: { /* Knuth D3: estimate the quotient limb from the top limbs */
    uint64_t j = w[D_J];
    uint64_t u2 = LIMB(c, SS, uo + j + bn), u1 = LIMB(c, SS, uo + j + bn - 1u);
    uint64_t u0 = LIMB(c, SS, uo + j + bn - 2u);
    uint64_t v1 = LIMB(c, SS, vo + bn - 1u), v0 = LIMB(c, SS, vo + bn - 2u);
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
    w[D_QHAT] = qhat;
    w[D_I] = 0;
    w[D_C] = 0;
    w[D_B] = 0;
    w[J_PH] = D_MS;
    c->spent += 2u; /* five limbs read, at most three per iteration */
    return GMATH_OK;
  }
  case D_MS: { /* Knuth D4: U[j .. j + n] -= qhat * V */
    uint64_t j = w[D_J], qhat = w[D_QHAT];
    uint64_t k = chunk(w[D_I], bn + 1u);
    uint64_t mc = w[D_C], borrow = w[D_B];
    for (uint64_t i = w[D_I]; i < w[D_I] + k; ++i) {
      uint64_t sub;
      if (i < bn) {
        uint64_t p = qhat * LIMB(c, SS, vo + i) + mc;
        mc = p >> 32;
        sub = (uint32_t) p;
      } else {
        sub = mc;
      }
      uint64_t u = LIMB(c, SS, uo + j + i);
      uint64_t s = sub + borrow;
      LIMB(c, SS, uo + j + i) = (GMATH_Limb) (u - s);
      borrow = u < s;
    }
    w[D_I] += k;
    w[D_C] = mc;
    w[D_B] = borrow;
    c->spent += k;
    if (w[D_I] == bn + 1u) {
      w[D_I] = 0;
      w[D_C] = 0;
      if (borrow != 0) { /* D6: qhat was one too large; add V back */
        w[D_QHAT] = qhat - 1u;
        w[J_PH] = D_AB;
      } else {
        w[J_PH] = D_STORE;
      }
    }
    return GMATH_OK;
  }
  case D_AB: {
    uint64_t j = w[D_J];
    uint64_t k = chunk(w[D_I], bn + 1u);
    uint64_t carry = w[D_C];
    for (uint64_t i = w[D_I]; i < w[D_I] + k; ++i) {
      carry += (uint64_t) LIMB(c, SS, uo + j + i) + (i < bn ? LIMB(c, SS, vo + i) : 0u);
      LIMB(c, SS, uo + j + i) = (GMATH_Limb) carry;
      carry >>= 32;
    }
    w[D_I] += k;
    w[D_C] = carry;
    c->spent += k;
    if (w[D_I] == bn + 1u) { /* the carry out of the top cancels the borrow */
      w[D_I] = 0;
      w[D_C] = 0;
      w[J_PH] = D_STORE;
    }
    return GMATH_OK;
  }
  case D_STORE:
    if (wq) {
      LIMB(c, SO, w[D_J]) = (GMATH_Limb) w[D_QHAT];
    }
    if (w[D_J] == 0) {
      w[J_PH] = wr ? D_REM : D_FIN;
    } else {
      w[D_J]--;
      w[J_PH] = D_EST;
    }
    return GMATH_OK;
  case D_REM: { /* the remainder is U[0 .. n) >> sh */
    uint64_t k = chunk(w[D_I], bn);
    for (uint64_t i = w[D_I]; i < w[D_I] + k; ++i) {
      uint64_t v = LIMB(c, SS, uo + i) >> sh;
      if (sh != 0) {
        v |= ((uint64_t) LIMB(c, SS, uo + i + 1u) << (32u - sh)) & UINT32_MAX;
      }
      LIMB(c, SR, i) = (GMATH_Limb) v;
    }
    w[D_I] += k;
    c->spent += k;
    if (w[D_I] == bn) {
      w[D_RN] = bn;
      w[J_PH] = D_TRIM;
    }
    return GMATH_OK;
  }
  case D_TRIM: { /* the remainder can be much shorter than the divisor */
    uint64_t rn = w[D_RN], k = 0;
    while (rn > 0 && k < GMI_CH && LIMB(c, SR, rn - 1u) == 0) {
      rn--;
      k++;
    }
    w[D_RN] = rn;
    c->spent += k;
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
    uint64_t scr = 2u * rl + unb_scratch(rl);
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
enum { FD_SKIP = 1, FD_P2ZERO, FD_P2PACK, FD_CHUNK, FD_MULADD, FD_FIN };

GMATH_Result gmath_int_from_digits_begin(GMATH_IntJob * job, const char * digits, size_t length,
                                         unsigned radix, bool negative, uint64_t max_bits,
                                         size_t * out_limbs) {
  if (job == NULL || digits == NULL || length == 0 || radix < 2 || radix > 36 ||
      out_limbs == NULL || max_bits > GMATH_INT_BITS_MAX) {
    return GMATH_ERR_INVALID;
  }
  uint64_t * w = job->words;
  GMATH_Int none = {NULL, 0, false};
  job_init(w, K_FROM, max_bits, none, none);
  unsigned sh = gmi_pow2_shift(radix);
  uint64_t outn;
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
  }
  if (!fits_size(outn)) {
    w[J_STATE] = ST_FAILED;
    return GMATH_ERR_LIMIT;
  }
  w[J_OUTN] = outn;
  w[FD_RADIX] = radix;
  w[FD_NEG] = negative;
  w[FD_LEN] = length;
  w[FD_W] = sh;
  w[J_PH] = FD_SKIP;
  *out_limbs = (size_t) outn;
  return GMATH_OK;
}

GMATH_Result gmath_int_from_digits_size(const char * digits, size_t length, unsigned radix,
                                        uint64_t max_bits, size_t * out_limbs) {
  GMATH_IntJob job;
  return gmath_int_from_digits_begin(&job, digits, length, radix, false, max_bits, out_limbs);
}

static GMATH_Result from_driver(gctx * c) {
  uint64_t * w = c->w;
  uint64_t radix = w[FD_RADIX], len = w[FD_LEN], sh = w[FD_W];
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
    } else {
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
                                        GMATH_IntBuf * out, uint64_t budget_bits,
                                        uint64_t * spent_bits, bool * done) {
  gctx c;
  report(&(gctx){.spent = 0}, spent_bits);
  GMATH_Result r = step_ctx(&c, job, K_FROM, budget_bits, done);
  if (r != GMATH_OK) {
    return r;
  }
  uint64_t * w = c.w;
  GMATH_Int none = {NULL, 0, false};
  if (digits == NULL || length != w[FD_LEN] ||
      !gmi_buf_ok(out, (size_t) w[J_OUTN], none, none, NULL, 0) ||
      gmi_overlap(out->limbs, out->capacity * sizeof(GMATH_Limb), digits, length)) {
    return GMATH_ERR_INVALID;
  }
  c.sp[SO] = out->limbs;
  c.spn[SO] = w[J_OUTN];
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
                                   bool negative, uint64_t max_bits, GMATH_IntBuf * out) {
  GMATH_IntJob job;
  size_t on;
  GMATH_Result r = gmath_int_from_digits_begin(&job, digits, length, radix, negative, max_bits,
                                               &on);
  if (r != GMATH_OK) {
    return r;
  }
  bool done = false;
  r = gmath_int_from_digits_step(&job, digits, length, out, UINT64_MAX, NULL, &done);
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
enum { TD_ZERO = 1, TD_P2, TD_COPY, TD_DIV, TD_EMIT, TD_SIGN, TD_MOVE };

static const char digit_chars[] = "0123456789abcdefghijklmnopqrstuvwxyz";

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

static GMATH_Result to_driver(gctx * c) {
  uint64_t * w = c->w;
  uint64_t radix = w[TD_RADIX], an = w[J_AN];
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
