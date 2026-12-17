/*
 * The cross-target probe for the function corpora (CAP-1, AD-17, AD-22).
 *
 *   corpus-hash DIR
 *
 * Reads DIR/<fn>.corpus for sin, cos, tan, atan2, exp, log, pow, hypot, sqrt,
 * floor, ceil, trunc, round, rint, fabs, copysign, scalbn, frexp and ilogb (see
 * tools/oracle/gen_corpus.py, gen_corpus_elem.py and gen_corpus_exact.py), runs
 * gmath_<fn> over the inputs and prints one FNV-1a 64 hash over the little-endian
 * bytes of every result, in file order, the nineteen functions in that order, and
 * the number of results (math.trig.hash and math.trig.count: the name is the
 * first library's, kept so that the scripts that read it need not change), then
 * the same pair for each function alone (math.<fn>.hash, math.<fn>.count), so
 * that a mismatch says which function it is in.  frexp feeds its fraction and
 * then its exponent (as 64 bits, sign extended); ilogb and the integer argument of
 * scalbn are 64 bits, sign extended.  The same program is built for x86-64, i686
 * (SSE), arm64, big-endian and Windows by suite/tools/xarch/shape.sh and
 * suite/tools/xwin/shape.sh; every target must print the value committed in
 * tests/corpus/trig.hash.  `make check-corpus-hash` does that for the host.
 *
 * The variants.  The square root has two implementations, the target's
 * instruction and the portable method, and ldexp is scalbn under another
 * name.  They are run over the corpus as well (math.sqrt_portable.*,
 * math.sqrt_hardware.* and math.ldexp.*, outside the total) and must give the
 * hash of sqrt and of scalbn exactly: a difference is printed, and the exit status
 * is 1.  math.sqrt_hardware.available says whether the target has an instruction
 * (0: the "hardware" run was the portable function again).  AD-17: every variant
 * is bit-identical, and the gate runs all of them on every host.
 *
 * A corpus line is the argument bits (one for most, two for atan2 (y, x), pow (x,
 * y), hypot (x, y), copysign and scalbn), then the result: only the arguments are
 * used.
 *
 * -DGMATH_PLANT_BIT flips one bit of one result before it is hashed, which
 * the gates use to show that a differing result changes the hash.
 * -DGMATH_PLANT_VARIANT flips one bit of one result of the hardware square root
 * only, which the gates use to show that the variant check can fail.
 */
#include <ghoti.io/math/basic.h>
#include <ghoti.io/math/binary16.h>
#include <ghoti.io/math/decimal.h>
#include <ghoti.io/math/sum.h>
#include <ghoti.io/math/elementary.h>

#include <float.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../tests/corpus_hash.h"
#include "../tests/long_double_native.h"
#include "../tests/long_double_scale_native.h"
#include "../tests/long_double_nine_native.h"

static double double_of(uint64_t u) {
  double d;
  memcpy(&d, &u, sizeof d);
  return d;
}

/* How a corpus line is read and a result is hashed. */
enum kind {
  K_D_D,    /* double -> double */
  K_DD_D,   /* double, double -> double */
  K_DN_D,   /* double, int -> double */
  K_D_DN,   /* double -> double, int (frexp) */
  K_D_N,    /* double -> int (ilogb) */
  K_F_DN,   /* exactly widened Float -> Float fraction, int */
  K_F_N     /* exactly widened Float -> int */
};

typedef double (*fn1_t)(double);
typedef double (*fn2_t)(double, double);
typedef double (*fnn_t)(double, int);

static double frexp_fraction(double x, int * e) {
  return gmath_frexp(x, e);
}

static double lrint_widened(double x) {return (double)gmath_lrint(x);}
static double lrintf_widened(double x) {return (double)gmath_lrintf((float)x);}
static double llrint_widened(double x) {return (double)gmath_llrint(x);}
static double llrintf_widened(double x) {return (double)gmath_llrintf((float)x);}
static double nearbyintf_widened(double x){return (double)gmath_nearbyintf((float)x);}

/* Float corpus values are stored as exactly widened doubles. */
static double logbf_widened(double x) {return (double)gmath_logbf((float)x);}

static double ieee_remainderf_widened(double x,double y){return (double)gmath_remainderf((float)x,(float)y);}
static double ieee_remquo_value(double x,double y){return gmath_remquo(x,y,NULL);}
static double ieee_remquof_value(double x,double y){return (double)gmath_remquof((float)x,(float)y,NULL);}
static double ieee_remquo_quotient(double x,double y){int q=0;(void)gmath_remquo(x,y,&q);return q?(double)q:0.0;}
static double ieee_remquof_quotient(double x,double y){int q=0;(void)gmath_remquof((float)x,(float)y,&q);return q?(double)q:0.0;}
static double modf_fraction(double x) {return gmath_modf(x, NULL);}
static double modf_integral(double x) {double whole;(void)gmath_modf(x,&whole);return whole;}
static double modff_fraction(double x) {return (double)gmath_modff((float)x,NULL);}
static double modff_integral(double x) {float whole;(void)gmath_modff((float)x,&whole);return (double)whole;}

static double fdimf_widened(double x,double y) {return (double)gmath_fdimf((float)x,(float)y);}

static double nextafterf_widened(double x, double y) {
  return (double)gmath_nextafterf((float)x, (float)y);
}
static double scalbln_common(double x, int n) {return gmath_scalbln(x, (long)n);}
static double scalblnf_common(double x, int n) {return (double)gmath_scalblnf((float)x, (long)n);}

static double scalbnf_widened(double x, int n) {
  return (double)gmath_scalbnf((float)x, n);
}
static double ldexpf_widened(double x, int n) {
  return (double)gmath_ldexpf((float)x, n);
}

/* These corpora contain only exact common signed32-range results. Full
 * native-width integer outputs are validated by the integer-rounding probe. */
static double lround_widened(double x) {return (double)gmath_lround(x);}
static double llround_widened(double x) {return (double)gmath_llround(x);}
static double lroundf_widened(double x) {return (double)gmath_lroundf((float)x);}
static double llroundf_widened(double x) {return (double)gmath_llroundf((float)x);}

static double cbrtf_widened(double x) {return (double)gmath_cbrtf((float)x);}
static double atanf_widened(double x) {
  return (double)gmath_atanf((float)x);
}

static double atan2f_widened(double y, double x) {
  return (double)gmath_atan2f((float)y, (float)x);
}

static double hypotf_widened(double x, double y) {
  return (double)gmath_hypotf((float)x, (float)y);
}

static double fmodf_widened(double x, double y) {
  return (double)gmath_fmodf((float)x, (float)y);
}

static double fminf_widened(double x, double y) {
  return (double)gmath_fminf((float)x, (float)y);
}

static double fmaxf_widened(double x, double y) {
  return (double)gmath_fmaxf((float)x, (float)y);
}

static double expf_widened(double x) {
  return (double)gmath_expf((float)x);
}

static double exp2f_widened(double x) {
  return (double)gmath_exp2f((float)x);
}

static double log10f_widened(double x) {
  return (double)gmath_log10f((float)x);
}

static double logf_widened(double x) {
  return (double)gmath_logf((float)x);
}

static double log2f_widened(double x) {
  return (double)gmath_log2f((float)x);
}

static double floorf_widened(double x) {
  return (double)gmath_floorf((float)x);
}

static double ceilf_widened(double x) {
  return (double)gmath_ceilf((float)x);
}

static double truncf_widened(double x) {
  return (double)gmath_truncf((float)x);
}

static double roundf_widened(double x) {
  return (double)gmath_roundf((float)x);
}

static double rintf_widened(double x) {
  return (double)gmath_rintf((float)x);
}

static double fabsf_widened(double x) {
  return (double)gmath_fabsf((float)x);
}

static double sqrtf_widened(double x) {
  return (double)gmath_sqrtf((float)x);
}

static double copysignf_widened(double x, double y) {
  return (double)gmath_copysignf((float)x, (float)y);
}

static double sinf_widened(double x) {
  return (double)gmath_sinf((float)x);
}

static double cosf_widened(double x) {
  return (double)gmath_cosf((float)x);
}

static double tanf_widened(double x) {
  return (double)gmath_tanf((float)x);
}

static const struct {
  const char * name; /* the reported name */
  const char * file; /* the corpus read */
  enum kind kind;
  int in_total;      /* a variant is checked against another function and left out of the total */
  const char * same_as;
  fn1_t f1;
  fn2_t f2;
  fnn_t fn;
} fns[] = {
  {"sin", "sin", K_D_D, 1, NULL, gmath_sin, NULL, NULL},
  {"cos", "cos", K_D_D, 1, NULL, gmath_cos, NULL, NULL},
  {"tan", "tan", K_D_D, 1, NULL, gmath_tan, NULL, NULL},
  {"atan2", "atan2", K_DD_D, 1, NULL, NULL, gmath_atan2, NULL},
  {"scalbln", "scalbln", K_DN_D, 0, NULL, NULL, NULL, scalbln_common},
  {"scalblnf", "scalblnf", K_DN_D, 0, NULL, NULL, NULL, scalblnf_common},
  {"logb", "logb", K_D_D, 0, NULL, gmath_logb, NULL, NULL},
  {"logbf", "logbf", K_D_D, 0, NULL, logbf_widened, NULL, NULL},
  {"modf_fraction", "modf_fraction", K_D_D, 0, NULL, modf_fraction, NULL, NULL},
  {"modf_integral", "modf_integral", K_D_D, 0, NULL, modf_integral, NULL, NULL},
  {"modff_fraction", "modff_fraction", K_D_D, 0, NULL, modff_fraction, NULL, NULL},
  {"modff_integral", "modff_integral", K_D_D, 0, NULL, modff_integral, NULL, NULL},
  {"fdim", "fdim", K_DD_D, 0, NULL, NULL, gmath_fdim, NULL},
  {"fdimf", "fdimf", K_DD_D, 0, NULL, NULL, fdimf_widened, NULL},
  {"nextafter", "nextafter", K_DD_D, 0, NULL, NULL, gmath_nextafter, NULL},
  {"nextafterf", "nextafterf", K_DD_D, 0, NULL, NULL, nextafterf_widened, NULL},
  {"scalbnf", "scalbnf", K_DN_D, 0, NULL, NULL, NULL, scalbnf_widened},
  {"ldexpf", "scalbnf", K_DN_D, 0, "scalbnf", NULL, NULL, ldexpf_widened},
  {"frexpf", "frexpf", K_F_DN, 0, NULL, NULL, NULL, NULL},
  {"ilogbf", "ilogbf", K_F_N, 0, NULL, NULL, NULL, NULL},
  {"lround", "lround", K_D_D, 0, NULL, lround_widened, NULL, NULL},
  {"llround", "lround", K_D_D, 0, NULL, llround_widened, NULL, NULL},
  {"lroundf", "lroundf", K_D_D, 0, NULL, lroundf_widened, NULL, NULL},
  {"llroundf", "lroundf", K_D_D, 0, NULL, llroundf_widened, NULL, NULL},
  {"atan", "atan", K_D_D, 0, NULL, gmath_atan, NULL, NULL},
  {"atanf", "atanf", K_D_D, 0, NULL, atanf_widened, NULL, NULL},
  {"cbrtf", "cbrtf", K_D_D, 0, NULL, cbrtf_widened, NULL, NULL},
  {"atan2f", "atan2f", K_DD_D, 0, NULL, NULL, atan2f_widened, NULL},
  {"exp", "exp", K_D_D, 1, NULL, gmath_exp, NULL, NULL},
  {"log", "log", K_D_D, 1, NULL, gmath_log, NULL, NULL},
  {"pow", "pow", K_DD_D, 1, NULL, NULL, gmath_pow, NULL},
  {"hypot", "hypot", K_DD_D, 1, NULL, NULL, gmath_hypot, NULL},
  {"hypotf", "hypotf", K_DD_D, 0, NULL, NULL, hypotf_widened, NULL},
  {"sqrt", "sqrt", K_D_D, 1, NULL, gmath_sqrt, NULL, NULL},
  {"floor", "floor", K_D_D, 1, NULL, gmath_floor, NULL, NULL},
  {"ceil", "ceil", K_D_D, 1, NULL, gmath_ceil, NULL, NULL},
  {"trunc", "trunc", K_D_D, 1, NULL, gmath_trunc, NULL, NULL},
  {"round", "round", K_D_D, 1, NULL, gmath_round, NULL, NULL},
  {"rint", "rint", K_D_D, 1, NULL, gmath_rint, NULL, NULL},
  {"fabs", "fabs", K_D_D, 1, NULL, gmath_fabs, NULL, NULL},
  {"copysign", "copysign", K_DD_D, 1, NULL, NULL, gmath_copysign, NULL},
  {"scalbn", "scalbn", K_DN_D, 1, NULL, NULL, NULL, gmath_scalbn},
  {"frexp", "frexp", K_D_DN, 1, NULL, NULL, NULL, NULL},
  {"ilogb", "ilogb", K_D_N, 1, NULL, NULL, NULL, NULL},
  /* the variants, over the corpus of the function they must equal */
  {"sqrt_portable", "sqrt", K_D_D, 0, "sqrt", gmath_sqrt_portable, NULL, NULL},
  {"sqrt_hardware", "sqrt", K_D_D, 0, "sqrt", gmath_sqrt_hardware, NULL, NULL},
  {"ldexp", "scalbn", K_DN_D, 0, "scalbn", NULL, NULL, gmath_ldexp},
  /* Supplemental functions preserve the legacy aggregate hash. */
  {"lrint", "lrint", K_D_D, 0, NULL, lrint_widened, NULL, NULL},
  {"lrintf", "lrintf", K_D_D, 0, NULL, lrintf_widened, NULL, NULL},
  {"llrint", "llrint", K_D_D, 0, NULL, llrint_widened, NULL, NULL},
  {"llrintf", "llrintf", K_D_D, 0, NULL, llrintf_widened, NULL, NULL},
  {"nearbyint", "nearbyint", K_D_D, 0, NULL, gmath_nearbyint, NULL, NULL},
  {"nearbyintf", "nearbyintf", K_D_D, 0, NULL, nearbyintf_widened, NULL, NULL},
  {"remainder", "remainder", K_DD_D, 0, NULL, NULL, gmath_remainder, NULL},
  {"remainderf", "remainderf", K_DD_D, 0, NULL, NULL, ieee_remainderf_widened, NULL},
  {"remquo", "remainder", K_DD_D, 0, NULL, NULL, ieee_remquo_value, NULL},
  {"remquof", "remainderf", K_DD_D, 0, NULL, NULL, ieee_remquof_value, NULL},
  {"remquo_quotient", "remainder_quotient", K_DD_D, 0, NULL, NULL, ieee_remquo_quotient, NULL},
  {"remquof_quotient", "remainderf_quotient", K_DD_D, 0, NULL, NULL, ieee_remquof_quotient, NULL},
  {"fmod", "fmod", K_DD_D, 0, NULL, NULL, gmath_fmod, NULL},
  {"fmodf", "fmodf", K_DD_D, 0, NULL, NULL, fmodf_widened, NULL},
  {"fmin", "fmin", K_DD_D, 0, NULL, NULL, gmath_fmin, NULL},
  {"fmax", "fmax", K_DD_D, 0, NULL, NULL, gmath_fmax, NULL},
  {"fminf", "fminf", K_DD_D, 0, NULL, NULL, fminf_widened, NULL},
  {"fmaxf", "fmaxf", K_DD_D, 0, NULL, NULL, fmaxf_widened, NULL},
  {"log2", "log2", K_D_D, 0, NULL, gmath_log2, NULL, NULL},
  {"log10", "log10", K_D_D, 0, NULL, gmath_log10, NULL, NULL},
  {"log2f", "log2f", K_D_D, 0, NULL, log2f_widened, NULL, NULL},
  {"exp2", "exp2", K_D_D, 0, NULL, gmath_exp2, NULL, NULL},
  {"exp2f", "exp2f", K_D_D, 0, NULL, exp2f_widened, NULL, NULL},
  {"expf", "expf", K_D_D, 0, NULL, expf_widened, NULL, NULL},
  {"logf", "logf", K_D_D, 0, NULL, logf_widened, NULL, NULL},
  {"log10f", "log10f", K_D_D, 0, NULL, log10f_widened, NULL, NULL},
  {"cbrt", "cbrt", K_D_D, 0, NULL, gmath_cbrt, NULL, NULL},
  {"floorf", "floorf", K_D_D, 0, NULL, floorf_widened, NULL, NULL},
  {"ceilf", "ceilf", K_D_D, 0, NULL, ceilf_widened, NULL, NULL},
  {"truncf", "truncf", K_D_D, 0, NULL, truncf_widened, NULL, NULL},
  {"roundf", "roundf", K_D_D, 0, NULL, roundf_widened, NULL, NULL},
  {"rintf", "rintf", K_D_D, 0, NULL, rintf_widened, NULL, NULL},
  {"fabsf", "fabsf", K_D_D, 0, NULL, fabsf_widened, NULL, NULL},
  {"sqrtf", "sqrtf", K_D_D, 0, NULL, sqrtf_widened, NULL, NULL},
  {"copysignf", "copysignf", K_DD_D, 0, NULL, NULL, copysignf_widened, NULL},
  {"sinf", "sinf", K_D_D, 0, NULL, sinf_widened, NULL, NULL},
  {"cosf", "cosf", K_D_D, 0, NULL, cosf_widened, NULL, NULL},
  {"tanf", "tanf", K_D_D, 0, NULL, tanf_widened, NULL, NULL},
};
#define NFNS ((int)(sizeof fns / sizeof fns[0]))

/*
 * The decimal conversions, each over its own corpus and outside the total:
 * gmath_decimal_parse hashed as the result's bits, the flags and the bytes
 * consumed; gmath_decimal_shortest as the sign, the digits and the exponent.
 * A line is at most a few thousand bytes (a text of more than 800 digits).
 */
static char decimal_line[1 << 16];

static int hash_decimal(const char * dir, const char * fn, int parse, uint64_t * h, unsigned long * c) {
  char path[4096];
  if (snprintf(path, sizeof path, "%s/%s.corpus", dir, fn) >= (int)sizeof path) {
    fprintf(stderr, "corpus-hash: path too long\n");
    return 2;
  }
  FILE * fp = fopen(path, "r");
  if (!fp) {
    fprintf(stderr, "corpus-hash: cannot open %s\n", path);
    return 2;
  }
  *h = GMATH_FNV_BASIS;
  *c = 0;
  while (fgets(decimal_line, sizeof decimal_line, fp)) {
    size_t len = strlen(decimal_line);
    if (len == sizeof decimal_line - 1 && decimal_line[len - 1] != '\n') {
      fprintf(stderr, "corpus-hash: a line of %s is too long\n", path);
      fclose(fp);
      return 2;
    }
    if (decimal_line[0] == '#' || decimal_line[0] == '\n' || decimal_line[0] == '\r') {
      continue;
    }
    char * space = strchr(decimal_line, ' ');
    if (!space) {
      fprintf(stderr, "corpus-hash: bad line in %s\n", path);
      fclose(fp);
      return 2;
    }
    if (parse) {
      double d = 0;
      size_t consumed = 0;
      unsigned flags = 0;
      if (gmath_decimal_parse(decimal_line, (size_t)(space - decimal_line), &d, &consumed, &flags) != GMATH_OK) {
        d = double_of(0x7ff8dead00000000ull); /* a refusal hashes as itself */
      }
      *h = gmath_fnv_double(*h, d);
      *h = gmath_fnv_u64(*h, flags);
      *h = gmath_fnv_u64(*h, (uint64_t)consumed);
    } else {
      uint64_t u = 0;
      if (sscanf(decimal_line, "%" SCNx64, &u) != 1) {
        fprintf(stderr, "corpus-hash: bad line in %s\n", path);
        fclose(fp);
        return 2;
      }
      GMATH_Decimal dec;
      if (gmath_decimal_shortest(double_of(u), &dec) != GMATH_OK) {
        *h = gmath_fnv_u64(*h, 0xdeadull);
      } else {
        *h = gmath_fnv_u64(*h, dec.negative ? 1u : 0u);
        for (size_t i = 0; i < dec.length; i++) {
          *h = gmath_fnv_u64(*h, (uint64_t)(unsigned char)dec.digits[i]);
        }
        *h = gmath_fnv_u64(*h, (uint64_t)(int64_t)dec.exponent);
      }
    }
    (*c)++;
  }
  fclose(fp);
  return 0;
}

/*
 * The fixed-count decimal digits, the shortest radix digits, the exact sum and
 * the binary16 conversion, each over its own corpus and outside the total: a
 * digit result hashed as its sign, digits and exponent, a sum as its bits, a
 * binary16 conversion as the two bytes and the bits widening them gives.
 */
static uint64_t hash_digits(uint64_t h, int negative, const char * digits, size_t length, int exponent) {
  h = gmath_fnv_u64(h, negative ? 1u : 0u);
  for (size_t i = 0; i < length; i++) {
    h = gmath_fnv_u64(h, (uint64_t)(unsigned char)digits[i]);
  }
  return gmath_fnv_u64(h, (uint64_t)(int64_t)exponent);
}

static int hash_numbers(const char * dir) {
  static const char * const names[4] = {"decimal_digits", "radix_digits", "sum", "binary16"};
  for (int k = 0; k < 4; k++) {
    char path[4096];
    if (snprintf(path, sizeof path, "%s/%s.corpus", dir, names[k]) >= (int)sizeof path) {
      fprintf(stderr, "corpus-hash: path too long\n");
      return 2;
    }
    FILE * fp = fopen(path, "r");
    if (!fp) {
      fprintf(stderr, "corpus-hash: cannot open %s\n", path);
      return 2;
    }
    uint64_t h = GMATH_FNV_BASIS;
    unsigned long c = 0;
    int bad = 0;
    while (!bad && fgets(decimal_line, sizeof decimal_line, fp)) {
      size_t len = strlen(decimal_line);
      if (len == 0 || decimal_line[len - 1] != '\n') {
        bad = 1;
        break;
      }
      if (k == 0) {
        char mode = 0;
        unsigned count = 0;
        int tie = 0;
        uint64_t u = 0;
        GMATH_DecimalDigits d;
        if (sscanf(decimal_line, "%c %u %d %" SCNx64, &mode, &count, &tie, &u) != 4) {
          bad = 1;
          break;
        }
        GMATH_Result r = mode == 'f'
            ? gmath_decimal_round_fraction(double_of(u), count, (GMATH_DecimalTie)tie, &d)
            : gmath_decimal_round_significant(double_of(u), count, (GMATH_DecimalTie)tie, &d);
        h = r == GMATH_OK ? hash_digits(h, d.negative, d.digits, d.length, d.exponent) : gmath_fnv_u64(h, 0xdeadull);
      } else if (k == 1) {
        unsigned radix = 0;
        uint64_t u = 0;
        GMATH_RadixDigits d;
        if (sscanf(decimal_line, "%u %" SCNx64, &radix, &u) != 2) {
          bad = 1;
          break;
        }
        h = gmath_radix_shortest(double_of(u), radix, &d) == GMATH_OK
            ? hash_digits(h, d.negative, d.digits, d.length, d.exponent) : gmath_fnv_u64(h, 0xdeadull);
      } else if (k == 2) {
        GMATH_Sum sum;
        double out = 0;
        gmath_sum_init(&sum);
        const char * at = strchr(decimal_line, ' '); /* the first word is the reference's result */
        while (at) {
          gmath_sum_add(&sum, double_of((uint64_t)strtoull(at + 1, NULL, 16)));
          at = strchr(at + 1, ' ');
        }
        gmath_sum_result(&sum, &out);
        h = gmath_fnv_double(h, out);
      } else {
        uint16_t half = gmath_binary16_from_double(double_of((uint64_t)strtoull(decimal_line, NULL, 16)));
        h = gmath_fnv_u64(h, half);
        h = gmath_fnv_double(h, gmath_binary16_to_double(half));
      }
      c++;
    }
    fclose(fp);
    if (bad) {
      fprintf(stderr, "corpus-hash: bad line in %s\n", path);
      return 2;
    }
    printf("math.%s.hash  %016" PRIx64 "\n", names[k], h);
    printf("math.%s.count  %lu\n", names[k], c);
  }
  return 0;
}

/* Keep standalone cross probes independent of platform fenv runtimes and
 * extra test headers. Numerical/state verification uses the separate family
 * unit; this client hashes all four public results from the shared raw corpus.
 */
static int hash_inverse_trig(const char *directory) {
  char path[4096],line[512];
  if (snprintf(path,sizeof path,"%s/inverse-trig.corpus",directory)>=(int)sizeof path) return 1;
  FILE *file=fopen(path,"rb");
  if (!file) {fprintf(stderr,"corpus-hash: cannot open %s\n",path);return 1;}
  uint64_t hashes[4]={UINT64_C(14695981039346656037),UINT64_C(14695981039346656037),
                     UINT64_C(14695981039346656037),UINT64_C(14695981039346656037)};
  unsigned long counts[4]={0,0,0,0};unsigned rows=0;
  if (!fgets(line,sizeof line,file)||strncmp(line,"# inverse-trig-v1 seed=",23)||
      !fgets(line,sizeof line,file)||strncmp(line,"# width input ",14)) {fclose(file);return 1;}
  while (fgets(line,sizeof line,file)) {
    gmath_inverse_row row;
    if (++rows>100000||gmath_parse_inverse_row(line,&row)) {fclose(file);return 1;}
    unsigned width=row.width;uint64_t word=row.input;
    for (unsigned cosine=0;cosine<2;++cosine) {
      unsigned index=(width==64?0:2)+cosine;double y;
      if (width==64) y=cosine?gmath_acos(double_of(word)):gmath_asin(double_of(word));
      else {
        uint32_t raw=(uint32_t)word;float x;memcpy(&x,&raw,sizeof x);
        y=(double)(cosine?gmath_acosf(x):gmath_asinf(x));
      }
      hashes[index]=gmath_fnv_double(hashes[index],y);++counts[index];
    }
  }
  int status=ferror(file)||!counts[0]||!counts[2];fclose(file);
  if (!status) {
    const char *names[]={"asin","acos","asinf","acosf"};
    for (unsigned i=0;i<4;++i) printf("math.%s.hash %016" PRIx64 "\nmath.%s.count %lu\n",names[i],hashes[i],names[i],counts[i]);
  }
  return status;
}

static int hash_log1p_expm1(const char *directory) {
  char path[4096],line[512];
  if (snprintf(path,sizeof path,"%s/log1p-expm1.corpus",directory)>=(int)sizeof path) return 1;
  FILE *file=fopen(path,"rb");
  if (!file) {fprintf(stderr,"corpus-hash: cannot open %s\n",path);return 1;}
  uint64_t hashes[4]={UINT64_C(14695981039346656037),UINT64_C(14695981039346656037),
                     UINT64_C(14695981039346656037),UINT64_C(14695981039346656037)};
  unsigned long counts[4]={0,0,0,0};unsigned rows=0;
  if (!fgets(line,sizeof line,file)||strncmp(line,"# log1p-expm1-v1 seed=",22)||
      !fgets(line,sizeof line,file)||strncmp(line,"# width input ",14)) {fclose(file);return 1;}
  while (fgets(line,sizeof line,file)) {
    gmath_inverse_row row;
    if (++rows>100000||gmath_parse_inverse_row(line,&row)) {fclose(file);return 1;}
    unsigned width=row.width;uint64_t word=row.input;
    for (unsigned cosine=0;cosine<2;++cosine) {
      unsigned index=(width==64?0:2)+cosine;double y;
      if (width==64) y=cosine?gmath_expm1(double_of(word)):gmath_log1p(double_of(word));
      else {
        uint32_t raw=(uint32_t)word;float x;memcpy(&x,&raw,sizeof x);
        y=(double)(cosine?gmath_expm1f(x):gmath_log1pf(x));
      }
      hashes[index]=gmath_fnv_double(hashes[index],y);++counts[index];
    }
  }
  int status=ferror(file)||!counts[0]||!counts[2];fclose(file);
  if (!status) {
    const char *names[]={"log1p","expm1","log1pf","expm1f"};
    for (unsigned i=0;i<4;++i) printf("math.%s.hash %016" PRIx64 "\nmath.%s.count %lu\n",names[i],hashes[i],names[i],counts[i]);
  }
  return status;
}

static int hash_hyperbolic(const char *directory) {
  char path[4096],line[512];
  if (snprintf(path,sizeof path,"%s/hyperbolic.corpus",directory)>=(int)sizeof path) return 1;
  FILE *file=fopen(path,"rb");
  if (!file) {fprintf(stderr,"corpus-hash: cannot open %s\n",path);return 1;}
  uint64_t hashes[6];for(unsigned i=0;i<6;++i)hashes[i]=UINT64_C(14695981039346656037);
  unsigned long counts[6]={0,0,0,0,0,0};unsigned rows=0;
  if (!fgets(line,sizeof line,file)||strncmp(line,"# hyperbolic-v1 seed=",20)||
      !fgets(line,sizeof line,file)||strncmp(line,"# width input ",14)) {fclose(file);return 1;}
  while (fgets(line,sizeof line,file)) {
    gmath_hyperbolic_row row;
    if (++rows>100000||gmath_parse_hyperbolic_row(line,&row)) {fclose(file);return 1;}
    unsigned width=row.width;uint64_t word=row.input;
    for (unsigned cosine=0;cosine<3;++cosine) {
      unsigned index=(width==64?0:3)+cosine;double y;
      if (width==64) y=cosine==0?gmath_sinh(double_of(word)):cosine==1?gmath_cosh(double_of(word)):gmath_tanh(double_of(word));
      else {
        uint32_t raw=(uint32_t)word;float x;memcpy(&x,&raw,sizeof x);
        y=(double)(cosine==0?gmath_sinhf(x):cosine==1?gmath_coshf(x):gmath_tanhf(x));
      }
      hashes[index]=gmath_fnv_double(hashes[index],y);++counts[index];
    }
  }
  int status=ferror(file)||!counts[0]||!counts[3];fclose(file);
  if (!status) {
    const char *names[]={"sinh","cosh","tanh","sinhf","coshf","tanhf"};
    for (unsigned i=0;i<6;++i) printf("math.%s.hash %016" PRIx64 "\nmath.%s.count %lu\n",names[i],hashes[i],names[i],counts[i]);
  }
  return status;
}

static int hash_inverse_hyperbolic(const char *directory) {
  char path[4096],line[512];
  if (snprintf(path,sizeof path,"%s/inverse-hyperbolic.corpus",directory)>=(int)sizeof path) return 1;
  FILE *file=fopen(path,"rb");
  if (!file) {fprintf(stderr,"corpus-hash: cannot open %s\n",path);return 1;}
  uint64_t hashes[6];for(unsigned i=0;i<6;++i)hashes[i]=UINT64_C(14695981039346656037);
  unsigned long counts[6]={0,0,0,0,0,0};unsigned rows=0;
  if (!fgets(line,sizeof line,file)||strncmp(line,"# inverse-hyperbolic-v1 seed=",sizeof("# inverse-hyperbolic-v1 seed=")-1)||
      !fgets(line,sizeof line,file)||strncmp(line,"# width input ",14)) {fclose(file);return 1;}
  while (fgets(line,sizeof line,file)) {
    gmath_hyperbolic_row row;
    if (++rows>100000||gmath_parse_hyperbolic_row(line,&row)) {fclose(file);return 1;}
    unsigned width=row.width;uint64_t word=row.input;
    for (unsigned cosine=0;cosine<3;++cosine) {
      unsigned index=(width==64?0:3)+cosine;double y;
      if (width==64) y=cosine==0?gmath_asinh(double_of(word)):cosine==1?gmath_acosh(double_of(word)):gmath_atanh(double_of(word));
      else {
        uint32_t raw=(uint32_t)word;float x;memcpy(&x,&raw,sizeof x);
        y=(double)(cosine==0?gmath_asinhf(x):cosine==1?gmath_acoshf(x):gmath_atanhf(x));
      }
      hashes[index]=gmath_fnv_double(hashes[index],y);++counts[index];
    }
  }
  int status=ferror(file)||!counts[0]||!counts[3];fclose(file);
  if (!status) {
    const char *names[]={"asinh","acosh","atanh","asinhf","acoshf","atanhf"};
    for (unsigned i=0;i<6;++i) printf("math.%s.hash %016" PRIx64 "\nmath.%s.count %lu\n",names[i],hashes[i],names[i],counts[i]);
  }
  return status;
}


/* Numeric-only final fifteen overlay. FMA canonical-nearest rows alone are
 * hashed; directed modes and caller state belong to the focused public gate.
 * Keep this copied-client path free of new headers and platform fenv calls. */
static const char * const rh_names[15] = {"erf", "erfc", "tgamma", "lgamma",
    "erff", "erfcf", "tgammaf", "lgammaf", "powf", "fma", "fmaf", "nexttoward",
    "nexttowardf", "nan", "nanf"};
static uint64_t rh_bits(double x) {
  uint64_t u;
  memcpy(&u, &x, 8);
  return u;
}
static double rh_double(uint64_t u) {
  double x;
  memcpy(&x, &u, 8);
  return x;
}
static float rh_float(uint64_t u) {
  uint32_t b = (uint32_t)u;
  float x;
  memcpy(&x, &b, 4);
  return x;
}
static uint64_t rh_fbits(float x) {
  uint32_t u;
  memcpy(&u, &x, 4);
  return u;
}
/* Exact binary64 object expansion; no floating conversion may quiet sNaNs. */
static void rh_direction_bytes(unsigned char *bytes,size_t size,uint64_t y){
 memset(bytes,0,size);
#if LDBL_MANT_DIG == 53 && LDBL_MAX_EXP == 1024
 memcpy(bytes,&y,8);
#elif LDBL_MANT_DIG == 106 && LDBL_MAX_EXP == 1024
 memcpy(bytes,&y,8);
#elif (LDBL_MANT_DIG == 64 || LDBL_MANT_DIG == 113) && LDBL_MAX_EXP == 16384
 uint64_t fraction=y&UINT64_C(0x000fffffffffffff),m=fraction;unsigned field=(unsigned)((y>>52)&2047);int exponent=0;
 if(field&&field!=2047){m|=UINT64_C(0x0010000000000000);exponent=(int)field-1023;}
 else if(!field&&m){unsigned top=0;uint64_t t=m;while(t>>1){t>>=1;++top;}unsigned shift=52-top;m<<=shift;exponent=-1022-(int)shift;}
 unsigned native_exp=field==2047?32767:m?(unsigned)(exponent+16383):0;
#if LDBL_MANT_DIG == 64
 uint64_t mant=field==2047?(fraction|UINT64_C(0x0010000000000000))<<11:m<<11;uint16_t se=(uint16_t)((y>>48)&UINT64_C(0x8000));se|=(uint16_t)native_exp;
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
 memcpy(bytes,&se,2);memcpy(bytes+size-8,&mant,8);
#else
 memcpy(bytes,&mant,8);memcpy(bytes+8,&se,2);
#endif
#else
 uint64_t f=field==2047?fraction:m&UINT64_C(0x000fffffffffffff);uint64_t hi=(y&UINT64_C(0x8000000000000000))|((uint64_t)native_exp<<48)|(f>>4),lo=f<<60;
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
 memcpy(bytes,&hi,8);memcpy(bytes+8,&lo,8);
#else
 memcpy(bytes,&lo,8);memcpy(bytes+8,&hi,8);
#endif
#endif
#else
#error Unsupported native long double representation in raw test caller
#endif
}

static uint64_t rh_call(unsigned fn, uint64_t x, uint64_t y, uint64_t z) {
  double dx = rh_double(x), dy = rh_double(y), dz = rh_double(z);
  float fx = rh_float(x), fy = rh_float(y), fz = rh_float(z);
  switch (fn) {
  case 0:
    return rh_bits(gmath_erf(dx));
  case 1:
    return rh_bits(gmath_erfc(dx));
  case 2:
    return rh_bits(gmath_tgamma(dx));
  case 3:
    return rh_bits(gmath_lgamma(dx));
  case 4:
    return rh_fbits(gmath_erff(fx));
  case 5:
    return rh_fbits(gmath_erfcf(fx));
  case 6:
    return rh_fbits(gmath_tgammaf(fx));
  case 7:
    return rh_fbits(gmath_lgammaf(fx));
  case 8:
    return rh_fbits(gmath_powf(fx, fy));
  case 9:
    return rh_bits(gmath_fma(dx, dy, dz));
  case 10:
    return rh_fbits(gmath_fmaf(fx, fy, fz));
  /* Raw source double NaNs must retain signaling classification while widening
   * a direction. Construct native representation rather than floating convert.
   */
  case 11:
  case 12: {
    long double direction;
    unsigned char bytes[sizeof direction];
    rh_direction_bytes(bytes,sizeof bytes,y);
    memcpy(&direction,bytes,sizeof direction);
    return fn == 11 ? rh_bits(gmath_nexttoward(dx, direction))
                    : rh_fbits(gmath_nexttowardf(fx, direction));
  }
  case 13:
  case 14: {
    const char * tags[] = {NULL, "", "payload", (const char *)(uintptr_t)1};
    return fn == 13 ? rh_bits(gmath_nan(tags[x % 4]))
                    : rh_fbits(gmath_nanf(tags[x % 4]));
  }
  }
  return 0;
}

static int hash_remaining(const char *directory){
 char path[4096],line[1024];if(snprintf(path,sizeof path,"%s/remaining-fifteen.corpus",directory)>=(int)sizeof path)return 1;
 FILE *file=fopen(path,"rb");if(!file)return 1;
 uint64_t hashes[15];unsigned long counts[15]={0};for(unsigned i=0;i<15;++i)hashes[i]=GMATH_FNV_BASIS;
 int status=0;if(!fgets(line,sizeof line,file)||gmath_parse_remaining_header(line)||!fgets(line,sizeof line,file)||strcmp(line,"# name width mode x y z target required allowed residual-low residual-high; residual scale=2^30 ULP\n")){fclose(file);return 1;}
 unsigned rows=0;while(fgets(line,sizeof line,file)){
  gmath_remaining_row row;if(++rows>100000||gmath_parse_remaining_row(line,&row)){status=1;break;}
  if(row.mode)continue;
  uint64_t result=rh_call(row.fn,row.x,row.y,row.z);
  hashes[row.fn]=gmath_fnv_u64(hashes[row.fn],result);++counts[row.fn];
 }
 if(ferror(file)||!feof(file))status=1;
 fclose(file);
 for(unsigned i=0;i<15;++i){if(!counts[i])status=1;printf("math.%s.hash  %016" PRIx64 "\nmath.%s.count  %lu\n",rh_names[i],hashes[i],rh_names[i],counts[i]);}
 return status;
}

int main(int argc, char ** argv) {
  if (argc != 2) {
    fprintf(stderr, "usage: corpus-hash DIR\n");
    return 2;
  }
  uint64_t hash = GMATH_FNV_BASIS;
  unsigned long count = 0;
  uint64_t fhash[NFNS];
  unsigned long fcount[NFNS];
  for (int f = 0; f < NFNS; f++) {
    char path[4096];
    char line[512];
    fhash[f] = GMATH_FNV_BASIS;
    fcount[f] = 0;
    if (snprintf(path, sizeof path, "%s/%s.corpus", argv[1], fns[f].file) >= (int)sizeof path) {
      fprintf(stderr, "corpus-hash: path too long\n");
      return 2;
    }
    FILE * fp = fopen(path, "r");
    if (!fp) {
      fprintf(stderr, "corpus-hash: cannot open %s\n", path);
      return 2;
    }
    while (fgets(line, sizeof line, fp)) {
      if (line[0] == '#' || line[0] == '\n' || line[0] == '\r') {
        continue;
      }
      uint64_t a = 0, b = 0;
      int want = (fns[f].kind == K_DD_D || fns[f].kind == K_DN_D) ? 2 : 1;
      int got = want == 1 ? sscanf(line, "%" SCNx64, &a) : sscanf(line, "%" SCNx64 " %" SCNx64, &a, &b);
      if (got != want) {
        fprintf(stderr, "corpus-hash: bad line in %s: %s", path, line);
        fclose(fp);
        return 2;
      }
      double x = double_of(a);
      double y = 0.0;
      int n = 0;
      uint64_t extra = 0; /* a second word to hash after the result: frexp's exponent, ilogb's value */
      int has_double = 1;
      switch (fns[f].kind) {
        case K_D_D:
          y = fns[f].f1(x);
          break;
        case K_DD_D:
          y = fns[f].f2(x, double_of(b));
          break;
        case K_DN_D:
          y = fns[f].fn(x, (int)(int64_t)b);
          break;
        case K_D_DN:
          y = frexp_fraction(x, &n);
          extra = (uint64_t)(int64_t)n;
          break;
        case K_F_DN:
          y = (double)gmath_frexpf((float)x, &n);
          extra = (uint64_t)(int64_t)n;
          break;
        case K_F_N:
          has_double = 0;
          extra = (uint64_t)(int64_t)gmath_ilogbf((float)x);
          break;
        case K_D_N:
          has_double = 0;
          extra = (uint64_t)(int64_t)gmath_ilogb(x);
          break;
      }
#ifdef GMATH_PLANT_BIT
      if (count == 1234 && fns[f].in_total) {
        uint64_t u;
        memcpy(&u, &y, sizeof u);
        u ^= 1u;
        y = double_of(u);
      }
#endif
#ifdef GMATH_PLANT_VARIANT
      if (fcount[f] == 100 && strcmp(fns[f].name, "sqrt_hardware") == 0) {
        uint64_t u;
        memcpy(&u, &y, sizeof u);
        u ^= 1u;
        y = double_of(u);
      }
#endif
      if (has_double) {
        fhash[f] = gmath_fnv_double(fhash[f], y);
      }
      if (fns[f].kind == K_D_DN || fns[f].kind == K_D_N ||
          fns[f].kind == K_F_DN || fns[f].kind == K_F_N) {
        fhash[f] = gmath_fnv_u64(fhash[f], extra);
      }
      if (fns[f].in_total) {
        if (has_double) {
          hash = gmath_fnv_double(hash, y);
        }
        if (fns[f].kind == K_D_DN || fns[f].kind == K_D_N ||
          fns[f].kind == K_F_DN || fns[f].kind == K_F_N) {
          hash = gmath_fnv_u64(hash, extra);
        }
        count++;
      }
      fcount[f]++;
    }
    fclose(fp);
  }
  printf("math.trig.hash  %016" PRIx64 "\n", hash);
  printf("math.trig.count  %lu\n", count);
  for (int f = 0; f < NFNS; f++) {
    printf("math.%s.hash  %016" PRIx64 "\n", fns[f].name, fhash[f]);
    printf("math.%s.count  %lu\n", fns[f].name, fcount[f]);
  }
  {
    static const char * const decimal_fns[2] = {"decimal_parse", "decimal_shortest"};
    for (int k = 0; k < 2; k++) {
      uint64_t h = 0;
      unsigned long c = 0;
      int rc = hash_decimal(argv[1], decimal_fns[k], k == 0, &h, &c);
      if (rc != 0) {
        return rc;
      }
      printf("math.%s.hash  %016" PRIx64 "\n", decimal_fns[k], h);
      printf("math.%s.count  %lu\n", decimal_fns[k], c);
    }
  }
  printf("math.sqrt_hardware.available  %d\n", gmath_sqrt_has_hardware());
  int status = 0;
  for (int f = 0; f < NFNS; f++) {
    if (fns[f].same_as == NULL) {
      continue;
    }
    for (int g = 0; g < NFNS; g++) {
      if (strcmp(fns[g].name, fns[f].same_as) == 0 && (fhash[f] != fhash[g] || fcount[f] != fcount[g])) {
        fprintf(stderr, "corpus-hash: the variant %s gives %016" PRIx64 " where %s gives %016" PRIx64 "\n",
          fns[f].name, fhash[f], fns[g].name, fhash[g]);
        printf("math.variants.mismatch  %s\n", fns[f].name);
        status = 1;
      }
    }
  }
  if (hash_numbers(argv[1])) status = 1;
  if (hash_inverse_trig(argv[1])) status = 1;
  if (hash_log1p_expm1(argv[1])) status = 1;
  if (hash_hyperbolic(argv[1])) status = 1;
  if (hash_inverse_hyperbolic(argv[1])) status = 1;
  if (hash_remaining(argv[1])) status = 1;
  if (ldn_corpus(argv[1],0)) status = 1;
  if (ldsc_corpus(argv[1],0)) status = 1;
  if (ld9_corpus(argv[1],0)) status = 1;
  return status;
}
