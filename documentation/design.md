# Design

**Status:** `sin`, `cos`, `tan`, `atan2`, `exp`, `log`, `pow` and `hypot` are implemented (CAP-1), with the exact functions of `basic.h`, the decimal conversions of `decimal.h` and the arbitrary-precision integers of `bigint.h`.

Deterministic elementary functions that give the same bits on every host.

The dependency rules and the determinism gates that bind this library are in
the Makefile's header comment and in `tools/`: `check-fp-contract`,
`check-edges`, `check-libm` and `check-no-x87`, each shown to fail on a planted
violation by `make check-gates`.

## sin, cos and tan: correctly rounded

`gmath_sin`, `gmath_cos` and `gmath_tan` (`src/elementary/trig.c`) return the
double nearest to the exact value, ties to even, for every finite argument, up to
one step that is not proven in part of the range, as said under **Termination**.
Written from published algorithms and the oracle's results only; no library's
source was read.

**Two paths.** Ziv's strategy, as for the exponentials below: the fast path gives
a sum `h + l` of two doubles with a bound `E` on its error, and `gmath_cr_test`
says whether that decides the rounding. It does not for about one argument in
30,000 (`sin`, `cos`) or 17,000 (`tan`), and then the value is computed in 256
bits (`remaining_mp.h`) to a relative error below `2^-240`, and rounded.

**Termination.** `sin x`, `cos x` and `tan x` are transcendental for a double
`x != 0` (Lindemann), so never a double or a midpoint: only `x = 0` is exact, and some
precision decides every other argument. Which one, as a relative accuracy:

| Function | Range of `\|x\|` | Enough | By |
| --- | --- | --- | --- |
| `sin` | `2^-24` to 2.57 | `2^-127` | Lefèvre and Muller's exhaustive search (2001, cited below), table 8 |
| `cos` | `2^-25` to 1.57 | `2^-143` | the same, table 10 |
| `tan` | `2^-25` to 1.107 | `2^-133` | the same, table 12 |
| `sin` | from `2^10` | `2^-123` | the exhaustive search of Lefèvre, Ly and Zimmermann, "Computing hard-to-round cases of sin, cos, tan in double precision" (ARITH 2026), table V |
| `cos` | from `2^10` | `2^-121` | the same, table VI |
| `tan` | from `2^4` | `2^-116` | the same, table VIII |
| all three | from `2^-27` to the first rows | `2^-108` | exact rational arithmetic, `tools/oracle/check_tiny_breakpoints.py` |
| all three | below `2^-27` | none | the result is `x`, or 1 (**Tiny arguments**) |

In those ranges the correctness of every result rests on the error bounds below and
on those searches. What is left is `2.57 < |x| < 2^10` for `sin`, `1.57 < |x| < 2^10`
for `cos` and `1.107 < |x| < 2^4` for `tan`. The 2026 article says that the hard
cases are known there too, but prints no figure for that part, and we found
none elsewhere, so it is not proven here that `2^-240` decides every argument.
If the slow test failed there, the rounding of the approximation would be
returned: one of the two doubles around the value, with an error of at most
`0.5 + 2^-186` ulp. The caller is not told. If the bits of the values behave as random
ones, the chance that even one double is such an argument is about `2^-130` for `sin` and
`cos` and `2^-132` for `tan`.

**The closest approach to a multiple of pi/2** sizes both reductions. By
Lagrange's theorem the best `m` below `2^53` for `|m 2^q (2/pi) - k|` is a
denominator of a convergent of `2^q (2/pi)`, so one continued fraction per
exponent bounds every double (Kahan's method).
`tools/oracle/check_closest_multiple.py` does it in integers for all 1013 binades
from `2^11` up, and compares every multiple below that with the doubles around it: the closest double to a nonzero
multiple is `6381956970095103 * 2^797`, at `2^-60.89`, a fraction `2^-61.54` of `pi/2`.

**Reduction by Payne and Hanek's method** (1983). `x * 2/pi` is formed exactly
enough: the bits of `2/pi` whose products are multiples of 4 are left out, a window
of the bits below is multiplied by the 53-bit significand in 32-bit limbs with
64-bit products, and what follows the window changes the product by under
`2^(55 - 32 words)`. The window starts at the exact bit, not at a word, so that the
product is `x / 2 pi` less its whole turns, two rows of products are enough, and
nothing above it is formed. The fast path takes 7 words, an error of `2^-169` against
a fraction of at least `2^-61.6`. It adds half a quadrant, so that the top two bits
are the nearest quotient and the fraction less 1/2 has its sign, cuts 156 bits into
three doubles, each exact, and multiplies them by `pi/2` as a pair:

| Term, relative to `r`, for the smallest `r` | Error |
| --- | --- |
| window, and 156 bits of the fraction | `2^-94.4` |
| `pi/2` as a pair, the product of the low parts, left out, and the roundings of the low parts | `2^-93` |
| total | below `2^-92` |

The largest error found is `2^-95`, and `2^-79` is what the fast path needs.

Only integer arithmetic is used up to there: a 128-bit type is not available on
i686 and an integer to double conversion compiles to an x87 `fild` there, which
`check-no-x87` refuses, so 52 bits become a double as the significand of one between
1 and 2, or a scaling of it, less its leading 1.

**Fast reduction.** For `pi/4 < |x| < 2^20` the quotient is one multiplication
(`n = round(x * 2/pi)`, taken through the `2^52 + 2^51` trick) and the remainder is
`x - n*P1 - n*P2 - n*P3 - n*P4` with `pi/2 = P1 + P2 + P3 + P4`, `P1..P3` of 33 bits
and `P4` a double (Cody and Waite, 1980). Every product with `P1..P3` is exact
because `n` has at most 20 bits, `x - n*P1` is exact, and the sums are Knuth's
TwoSum. What remains is the rounding of `n*P4` (`2^-137`), the error of `P4` times
`n` (`2^-137.6`) and two roundings of the low part: below `2^-104 |r| + 2^-135`, so
below `2^-79 |r|` for `|r| >= 2^-55`. The fast reduction hands anything smaller to
Payne-Hanek, as it does a quotient the rounding put one off (`|r|` above the
double `pi/4`).

**Wide fast reduction.** For `2^20 <= |x| < 2^30` the same method with narrower
parts, because `n` now has up to 30 bits: `pi/2 = Q1 + ... + Q5 + Q6` with
`Q1..Q5` of 23 bits (so `n*Qk` is exact) and `Q6` a double. `x - n*Q1` and the
next subtraction are exact (the second because its result has at most 48 bits),
the following three sums are TwoSum, and the error is below
`2^-103 |r| + 2^-142`, which is `2^-86 |r|` at the same floor. Arguments from
`2^30` up, and any it declines, take Payne-Hanek.

**Fast path.** The reduced argument is `h + l`, `0 <= h <= pi/4`, and `h = a + b`
with `a = k/256` the nearest multiple, so `|b| <= 2^-9` and `b` is exact. Row `k` of a table
(8 KB, `src/elementary/trig_kernel_table.h`, from `tools/oracle/fit_kernel.py`)
holds `sin a` and `cos a` as pairs (Tang, 1991). With `(p, q) = (sin a, cos a)`, or
`(cos a, -sin a)` for the cosine, and `z = b^2`:

    p + q b + p (cos b - 1) + q (sin b - b) + l (q - p b)

`q b` is an exact pair and `p + q b` an exact sum; the two series are Taylor's, to
`b^6` and `b^7`, so their truncation is the Lagrange remainder and no fitted
coefficient is involved. Relative to the value, with `u = 2^-53`, in the worst row of
the sine (`k = 1`, where `p <= 2 |v|`):

| Term | Error |
| --- | --- |
| `p (cos b - 1)`: last sum and two products | `4 u z` |
| `q (sin b - b)` | `1.2 u z` |
| the sum of the two, and its sum into the low part | `2.4 u z` |
| `l (cos b - 1)`, left out | `0.5 u z` |
| truncation of the series | below `0.001 u z` |
| what does not shrink with `z`: the table (`2^-106`), the low products and sums | `2^-101` |
| the reduction | `2^-79` |

With `z <= 2^-18` that is `8.1 u z + 2^-79` for the sine; the cosine has `3.6 u z`. The bound
used is `E = 2^-49 z + 2^-78` of the value, twice that. The tangent is the quotient of
the two sums, or minus the reciprocal of it in odd quadrants, corrected by its exact
remainder: `12 u^2` for the division, `11.7 u z` for the sums, and at most `pi/2` times
the reduction's error; `E = 2^-48 z + 2^-77`. The largest error found against the
slow path is 0.15 of `E` for `sin` and `cos` and 0.08 for `tan`. The columns are
selected by arithmetic on the quadrant, not by a branch.

**Slow path.** The same Payne-Hanek product with 13 words of `2/pi`: the window
leaves out `2^-361`, `2^-299` of the smallest fraction. `2/pi` is a generated table of
1408 bits, all that the window takes for `DBL_MAX`; the constant `pi/2` has 256
(`tools/oracle/gen_cr_constants.py`). The remainder is within `2^-253.4` of itself. Then
the Taylor series of the sine or cosine, 28 terms after the first, with a
remainder below `2^-280` for `|r| <= pi/4`: below `2^-251` with every truncation,
and `2^-249.7` for the tangent, a quotient of the two. One tier is enough, since `2^-240`
leaves a hundred bits beyond the hardest argument known.

**Tiny arguments.** Below `2^-27`, `sin x` and `tan x` round to `x`, since
`|x|^3/6` and `0.34 |x|^3` are below `2^-55.5 |x|` and no midpoint is nearer than
`2^-54 |x|`; and `cos x` rounds to 1, since `x^2/2 < 2^-55` and the midpoint
below 1 is `2^-54` away. These raise inexact, and a subnormal sine or tangent
underflow; a zero keeps its sign and raises nothing.

**Special values.** An infinite or NaN argument gives the quiet NaN
`0x7ff8000000000000` on every target (the sign and payload of the NaN an IEEE
operation makes differs between x86 and the others, so it is fixed), and an
infinity raises invalid. The values are those of C99 Annex F and also those of ECMA-262
17th edition, clause 21.3, for `Math.sin`, `Math.cos` and `Math.tan`: both keep the
sign of a zero in the sine and tangent, give 1 for the cosine of either zero and NaN for an
infinity or a NaN. The two differ in nothing but the exceptions, which ECMAScript has no way
to see.

**Cost.** `|x| <= pi/4`: 7.8 ns (`sin`), 7.6 (`cos`) and 14 (`tan`), against 4.4, 4.8
and 6.6 for the table-driven kernel this replaced, which was not correctly rounded.
Up to `2^30`: 15 to 18 ns, and 24 to 26 for `tan`, against 12 to 15 and 15 to 16. Beyond,
where the eight-word reduction took 60 ns, and 80 for `tan`: 29 and 45. (`make bench`, GCC 14.2, a machine that was
not idle, the best of three runs; see **Speed**.) The slow path takes about 4
microseconds, and 11 for `tan`.

**Checks.** `testCorrect_rounding_trig` matches every MPFR corpus value bit for bit,
through the functions and through the slow path alone, and requires the slow test to
decide each one. The corpora hold the published hardest arguments with both signs, the
doubles closest to a multiple of `pi/2` in every binade, and small arguments next to a
midpoint. It holds the fast paths to half their bounds against the slow one, and the
slow one to `2^-237` in the addition theorem over exact sums up to `2^1000`, and to
`2^-238` of the value in `sin 2x = 2 sin x cos x`, `tan x = sin x / cos x` and
`sin^2 x + cos^2 x = 1` next to the multiples of `pi/2`. No identity can see a wrong
`pi`, so it checks all 1408 bits of `2/pi` and the 256 of `pi/2` against a `pi` it computes.
`test_trig_reduce.cpp` holds each reduction to its bound against the slow one,
`test_trig_kernel.cpp` each row of the table and of the sums to theirs, and `check-planted.py`
shows each of these tests failing on planted defects.

## exp, expm1, the logarithms and pow: correctly rounded

`gmath_exp`, `gmath_expm1`, `gmath_log`, `gmath_log1p`, `gmath_log2`,
`gmath_log10` and `gmath_pow` (`src/elementary/exp_log.c`) return the double
nearest to the exact value, ties to even. For `expm1`, `log10` and `pow` one step
of the argument is not proven, as said under **Termination** and **pow,
termination**. Written from
published algorithms and the oracle's results only: Ziv's strategy (Ziv, 1991)
over Tang's table-driven reductions (Tang, 1989 and 1990); no library's source
was read.

**Two paths.** The fast one computes the value as a sum `h + l` of two doubles
with a bound `E` on its error, and returns when `h + (l - E)` and `h + (l + E)`
are the same double: rounding is monotone, so that is the rounding of the exact
value (`cr_driver.h`). Otherwise the value is computed again in a 256-bit format
(`remaining_mp.h`), to a relative error below `2^-240` (`2^-238` for `pow`), and
rounded.

**Termination.** For the functions of one argument the exact cases are decided without the test, and nothing else
is a double or the midpoint of two:

- `exp x` and `expm1 x` for `x != 0`, `log x` for `x != 1` and `log1p x` for
  `x != 0` are transcendental (Lindemann).
- `log2 x = p/q` means `x^q = 2^p`, so the odd part of `x` is 1: only `x = 2^k`,
  which returns `k`.
- `log10 x = p/q`, in lowest terms, means `x^q = 2^p 5^p`. For `p < 0` the right
  side has a factor 5 in its denominator, which no power of a double has. For
  `p >= 0` the odd part of `x` is `5^(p/q)` and the rest `2^(p/q)`, so `q = 1`: only
  `x = 10^k`, a double for `k = 0..22`, which returns `k`.

So some precision suffices. Which one, as a relative accuracy:

| Function | Enough | By |
| --- | --- | --- |
| `exp` | `2^-158` (`2^-113` for `\|x\| >= 2^-30`) | Lefèvre and Muller's exhaustive search ("Worst cases for correct rounding of the elementary functions in double precision", 2001) |
| `log` | `2^-118` | the same |
| `log2` | `2^-109` | the same |
| `log1p`, `\|x\| > 2^-51` | `2^-156` | Brisebarre, Hanrot, Muller and Zimmermann, "Correctly-rounded evaluation of a function: why, how, and at what cost?" (2025), table 4 |
| `log1p`, `expm1`, `\|x\| <= 2^-51` | `2^-109` | exact rational arithmetic, `tools/oracle/check_tiny_breakpoints.py` |
| `expm1` elsewhere, `log10` | not proven | no published figure found |

The slow path has `2^-240`. For `exp`, `log`, `log2` and `log1p` the correctness of
every result therefore rests on the error bounds below and on those searches.

For `expm1` beyond `2^-51` and `log10` the 2025 article says that the hardest cases
are known, but it gives no figure for these two and we found none elsewhere. So
it is not proven here that `2^-240` decides every argument. What is certain is
that the slow test is made each time, and that if it failed the rounding of the
approximation would be returned: one of the two doubles around the value, with
an error of at most `0.5 + 2^-186` ulp. The caller is not told. If the bits of the
values behave as random ones, the chance that even one double is such an
argument is about `2^-120`. No corpus value is undecided, and the hardest found
by a random search of some `10^9` arguments are `2^-85` (`expm1`) and `2^-87` (`log10`)
from a midpoint.

**exp, fast path.** `x = n ln2/128 + r + rl`, where `x - n L1` is exact and
`r + rl` is the exact sum of it and `-fl(n L2)`, so the reduced argument is wrong
by under `2^-72`. `exp x = 2^k T exp(r + rl)`, `T = th + tl` the table's
`2^(j/128)` (within `2^-106`). `q = exp r - 1 - r` is the Taylor series to
degree 6, with a Lagrange remainder below `2^-71.8` and rounding below `2^-69`
(`|r| < 2^-8.5`, so `q < 2^-18`). `th r` and `th + th r` are exact (Dekker,
FastTwoSum), and each rounding among the low parts, which sum to under `2^-17`,
is below `2^-70`. Total below `2^-67` of the value; `E` is `2^-66` of it. A
subnormal result is added to the power of two whose ulp is the subnormal
spacing (scaled), so the same test rounds it once.

**exp, slow path.** `x = k ln2 + 8 s`, `|s| < 0.0434`, the Taylor series of
`exp s` to degree 32, squared three times; `ln 2` is a generated 256-bit constant
(`tools/oracle/gen_cr_constants.py`). Truncation errors of `ln 2` and `k ln2`
are below `2^-244`, the series and squarings below `2^-249`.

**expm1, fast path.** Below `2^-5`, `x + x^2/2 + c3`, with `x^2` an exact pair, the
first sum exact and `c3 = x^3 (1/6 + ... + x^7/10!)`: remainder below `2^-62 c3`,
rounding below `5.1 u c3`, and `u c3 + 2^-104 x` for the sums of low parts. `E` is
`2^-49 |c3| + 2^-99 |expm1 x|`. From `2^-5` on, the fast path of `exp` and an exact
subtraction of 1: its error `2^-67 exp x`, and one rounding of low parts, below
`2^-100` of the value since `exp x <= 32.6 |expm1 x|`. `E` is
`2^-66 exp x + 2^-99 |expm1 x|`. From `2^100` on the 1 is dropped. From -40 down the
result is -1.

**expm1, slow path.** Below 1/2 the Taylor series, 50 terms, in `x` itself:
relative error below `2^-252`. Otherwise the slow `exp x` less 1, which multiplies
the error by at most 2.55: below `2^-241`.

**log, fast path.** `x = 2^e m`, `m` in `[0.707, 1.414)`, cut into 128 rows. Row
`j` holds a 26-bit multiplier `c` near `1/m` and `t = -log c`, its high part a
multiple of `2^-41`. `z = c m - 1 = zh + zl` is exact (two exact products,
Sterbenz, TwoSum), `|zh| < 2^-7`, and `log x = e ln2 + t + log1p z`. The sum
`e ln2_hi + t_hi` is exact and, unless zero, larger than `|zh|`; `zh^2` is an
exact pair; `c3 = zh^3/3 - ... - zh^10/10` has a remainder below `2^-57 c3` and
rounding below `5 u c3`; `zl` enters as `zl (1 - zh (1 - zh))`. The other
roundings and the error of `ln 2` and `t_lo` are below `2^-78 |log x|`. `E` is
`2^-49 |c3| + 2^-76 |log x|`. The two rows that touch 1 have `c = 1`, `t = 0`,
so near 1 nothing cancels.

**log, slow path.** `log m = 2 atanh((m - 1)/(m + 1))`, the series to the 101st
power, plus `e ln2`: relative error below `2^-249`.

**log1p, fast path.** Below `2^-7`, the sum above with `z = x`, `e = 0` and `t = 0`, so
nothing cancels. Otherwise `1 + x = s + d` exactly, and `log1p x = log s + d/s` to
within `2^-107`; taking it in rounds below `2^-105`, and `|log s| > 2^-7.1`, so this
adds less than `2^-97` of the value. From `2^100` on the 1 is dropped.

**log1p, slow path.** The slow logarithm of the 256-bit `1 + x`, which is exact up
to `2^200` and truncated below `2^-255` beyond: relative error below `2^-249`.

**log2 and log10.** `log x` as a pair times `1/ln 2` or `1/ln 10` as a pair within
`2^-105` (`tools/oracle/fit_logbase.py`): the high product is exact and the others
round below `2^-104`. `E` is the scaled bound of `log x`, which has more than that to
spare. The slow path multiplies by a 256-bit reciprocal: below `2^-248`.

**pow, exact cases.** `x^y` is often a double or the midpoint of two, and no
precision decides those, so `gmath_cr_pow_exact` finds them in integers. Take
`x > 0`, `x != 1` and `y != 0`, and write `x = 2^E m`, `|y| = 2^F n` with `m`, `n`
odd, `q = 2^-F` if `F < 0`, else 1, and `N = |y| q`, an integer, odd if `q > 1`.
If `x^y` is rational, so is `R = x^|y|`, and `R^q = x^N`. The exponent of each
prime `p` agrees on the two sides, `q v_p(R) = N v_p(x)`, and `q` is a power of
two while `N` is odd (or `q = 1`), so `q` divides every `v_p(x)`: `q` divides `E`,
and `m = s^q` for an odd `s`. The converse is plain, with `R = 2^(N E/q) s^N`. So:

- `s = 1` (`x` a power of two, `q | E`): `x^y = 2^(+-N E/q)`, always exact in the
  format or below it;
- `s >= 3` and `y < 0`: the denominator has the factor `s^N`, so neither a double
  nor a midpoint;
- `s >= 3` and `y > 0`: the odd part of `x^y` is `s^N`, which has at most 54 bits
  in a double or a midpoint. That leaves `N <= 34` and, from `s^q < 2^53`,
  `q <= 32`.

This covers fractional `y` (`q > 1`), a subnormal `x` (`E` and `m` are taken from
the value) and every kind of midpoint: 54 bits between two normal doubles; an odd
multiple of `2^-1075` between two subnormals, which is `s = 1`, or `N = 5` or
`25` as `N` must divide 1075 and the odd part must be below `2^53`; and the
overflow threshold `2^970 (2^54 - 1)`, which is no perfect power, so only its
exact comparison matters. A negative `x` with an integer `y` is `|x|^y` with a
sign. The function takes one square root and halves `E` once per factor 2 of
`q`, multiplies `s^N` up to 54 bits, and the result is rounded once in integers.
It is asked before the slow path, and before the fast one where the result may be
subnormal, so that an exact subnormal raises no underflow.

**pow, fast path.** `w = y log x` as a pair, then the fast path of `exp`, whose
reduced argument takes in the low part. An error of `log x` is multiplied by
`|w|`, up to 746, so the logarithm carries more than above: `zh^3/3` and `zh^4/4`
are pairs too, and only `c5 = zh^5 (1/5 - ... + zh^6/11)` is a double. Relative to
`log x`, in the worst rows, the two that touch 1:

| Term | Error |
| --- | --- |
| remainder of the series | `2^-80.6` |
| rounding of `c5` | `2^-80.4` |
| two sums of low parts, each about `u c5` | `2^-82.3` |
| the pairs, `ln 2`, `t_lo` and the rest | below `2^-90` |
| total | below `2^-79.2` |

In the other rows `|zh| < 0.6 |log x|`, so `c5` counts less than a twentieth of
that, and what does not shrink with it is below `2^-83 |log x|`. The product is
exact but for its low part, `2^-104`: `w` is within `2^-79.1 |w|`. That much
relative error enters the result besides the `2^-67` of the exponential. `E` is
`2^-66 + 2^-78 |w|` of the value: at least twice what is proven, `2^-65.7` at the
largest `|w|`, so the fast test fails hardly more often there.

**pow, slow path.** The slow `log x`, within `2^-249`, times `y`: within `2^-239.4`
absolutely, as `|w| <= 750`. The slow `exp` adds `2^-243`. Together below
`2^-239`; the test uses `2^-238`.

**pow, near 1 and out of range.** Below `|w| = 2^-55` the result is 1, inexact:
half the distance to the next double is `2^-54`. `|y| < 2^-65` is always there,
since `|log x| < 2^9.6`, and `|y| >= 2^64` always overflows or underflows, since
`|log x| >= 2^-53` for `x != 1`. Between them neither the product nor its low part
leaves the range. A subnormal result is rounded once, as for `exp`.

**pow, termination.** What is proven: the exact cases and midpoints are those
above and are rounded exactly; the two error bounds; and so every result for
which either test succeeds is the correctly rounded one. What is not proven is
that `2^-238` decides every other pair. No exhaustive search covers a function
of two binary64 arguments, and none is claimed here. If the slow test failed, the
rounding of the approximation would be returned: one of the two doubles around the
value, with an error of at most `0.5 + 2^-184` ulp. The caller is not told.

An estimate, not a proof: fewer than `2^122` pairs have a result that is neither
exact, nor 1, nor out of range, and if the bits after the 54th behave as
random ones, each is undecided with a chance of `2^-184`. The chance that even
one such pair exists is then about `2^-62`. Random bits is an assumption that
structured arguments break, so the family known to be closest was worked out:
for `x = 1 - d`, `x^-x = 1 + d - d^3/2 + ...`, which for `d = 2^-53` is `2^-160`
from the midpoint `1 + 2^-53`. A slow path of 160 bits or fewer would fail
there; this one has 78 bits to spare. A search of 4.5 million structured pairs
near 1 found nothing closer, and of `5 10^9` random pairs the closest was
`2^-89` from a double or a midpoint.

**Tiny arguments.** Below `2^-54`, `expm1 x` and `log1p x` round to `x`: the difference
is below `2^-54.9 |x|`, and no midpoint is nearer than `2^-54 |x|`. They return the
input bits, with inexact, and underflow when the result is subnormal; a zero
keeps its sign and raises nothing.

**Cost.** The slow path is about a thousand times the fast one. The fast test
fails for about one argument in 2000 to 4096 (exp, expm1) and fewer (the
logarithms) over the range, and more often next to 0 (exp, expm1, log1p) and 1
(log, log2, log10), where many values really are next to a double or a midpoint.
For `pow` it fails for about one random pair in 5000, near the ends of the range as
well as in the middle.

**Special values** are C99 Annex F's, which are also those of ECMA-262 17th
edition, clause 21.3, for `Math.exp`, `expm1`, `log`, `log1p`, `log2` and `log10`; the
two do not differ for any of the six. Both keep the sign of a zero in `expm1` and
`log1p`, give -1 for `expm1(-inf)`, -infinity for `log1p(-1)` and for the other
logarithms of either zero, +0 for the logarithm of 1, and NaN below the domain.
Annex F adds the exceptions, which ECMAScript has no way to see, and ECMA-262
leaves every other value implementation-approximated.

`pow` follows C99 F.9.4.4, in the order the standard states the cases. ECMA-262
differs for `pow(1, NaN)` and `pow(+-1, +-inf)`, which are 1 here and NaN there; a
caller that needs those answers the arguments itself first. A finite negative `x`
uses `|x|` and the parity of `y`, from the bits of `y`, so a `y` past `2^53` is
right. The cases are all in the corpus (the specials crossed with the specials)
and in `test_elementary.cpp` row by row.

**Checks.** `testCorrect_rounding` matches every MPFR corpus value bit for bit,
through both paths separately, and requires the slow test to decide each one; the
corpora hold the published hardest arguments and the hardest a random search
found. It holds the fast paths to half their bounds against the slow ones. It
holds the slow ones to `2^-238` in identities over exact arguments:
`exp a exp b = exp(a + b)`, `(1 + expm1 a)(1 + expm1 b) = 1 + expm1(a + b)`,
`log a + log b = log(a b)` in the three bases, `log1p a + log1p b = log1p(a + b + a b)`,
and the exact logarithms of the powers of 2 and 10. It requires near-midpoint
arguments to take the slow path. For `pow` it also holds `y log x` to half its own
bound; compares the slow path with exact integer powers and in
`x^a x^b = x^(a + b)` and `m^(2y) = (m^2)^y`; requires `gmath_cr_pow_exact` to find
every exact case built from `s`, `N`, `q` and a power of two, and to refuse those
of 55 bits and more; and, over arguments that are exact cases or next to one,
checks each claim in independent integer arithmetic (`R^64 = x^(64 y)`) and
requires each value not claimed to be further than `2^-238` from every number of
54 bits. `check-planted` shows the tests failing on planted defects in each path
and in each arm of the classification.

## The exponential kernel of exp2, exp2f and expf

Written from published algorithms and the oracle's results only (Tang, 1989
and 1990; Muller, Elementary Functions, chapters 4 to 7); no library's source
was read. `src/elementary/explog.c`, with the tables and the polynomial generated
by `tools/oracle/fit_explog.py` (`explog_tables.h`). `x = n ln2/128 + r`,
`|r| <= ln2/256`, `exp x = 2^(n div 128) 2^((n mod 128)/128) exp r`, with a
degree 3 polynomial fitted to `2^-65` for `exp r - 1 - r`. The scale `2^k` is a
bit pattern. The float logarithms use the logarithm rows described for `log` above.

## asin, acos, atan and atan2: correctly rounded

`gmath_asin`, `gmath_acos`, `gmath_atan` and `gmath_atan2` (`src/elementary/atan2.c`)
return the double nearest to the exact value, ties to even, subnormal results
included. For `asin` that is proven for every argument. For the others one step is
not, in part of the range, as said under **Termination**. Written from published
algorithms and the oracle's results only; no library's source was read.

**One kernel, two paths.** Each function is the angle of a point `(X, Y)` with `Y >= 0`,
times the sign of the argument: `(1, |x|)` for `atan x`, `(sqrt(1 - x^2), |x|)` for
`asin x`, `(x, sqrt(1 - x^2))` for `acos x`. As above, the fast path gives a pair with a
bound on its error and `gmath_cr_test` says whether that decides the rounding; if not,
the value is computed in 256 bits (`remaining_mp.h`), to `2^-240` of itself.

**Termination.** An angle that is not 0 and has an algebraic tangent, sine or cosine is
transcendental (Lindemann). So `asin 0`, `acos 1`, `atan 0` and the zeros of `atan2` are the
only results that are doubles or midpoints, and some precision decides every other
argument. Which one, as a relative accuracy:

| Function | Range | Enough | By |
| --- | --- | --- | --- |
| `asin` | `2^-24 <= \|x\| <= 1` | `2^-126` | Lefèvre and Muller's exhaustive search (2001, cited below), table 9 |
| `atan` | `2^-25 <= \|x\| <= 2` | `2^-126` | the same, table 13 |
| `atan` | `\|x\| > 2.25 * 10^12` | `2^-101` | the same, section 6 |
| `acos` | `0.0001176 <= x < 1` | `2^-116` | the same, table 11 |
| `asin`, `atan` | from `2^-30` to the first rows | `2^-108` | exact rational arithmetic, `tools/oracle/check_tiny_breakpoints.py` |
| `asin`, `atan` | below `2^-30` | none | the result is `x` (**Tiny and huge arguments**) |
| `atan2` | `y/x` below `2^-55` in magnitude | none | exact integers (**Tiny quotients**) |

What is left, where it is not proven that `2^-240` decides every argument:

- `atan` for `2 < |x| < 2.25 * 10^12`;
- `acos` for `x < 0.0001176`, the negative arguments included;
- `atan2` everywhere else. It has two arguments, and no search covers it.

If the slow test failed there, the rounding of the approximation would be returned: one
of the two doubles around the value, with an error of at most `0.5 + 2^-186` ulp. The
caller is not told. If the bits of the values behave as random ones, the chance that even
one double is such an argument is about `2^-129` for `atan` and `2^-127` for `acos`, and that
even one pair is, `2^-74` for `atan2`.

**Fast path.** With `u` the smaller and `v` the larger coordinate, the angle is
`B + s atan(u/v)`, `(B, s)` being `(0, +)`, `(pi/2, -)`, `(pi, -)` or `(pi/2, +)` by the octant,
`B` a pair. `F` is the multiple of 1/64 nearest `u/v`, and

    atan(u/v) = atan F + atan T,   T = (u - F v)/(v + F u),   |T| < 2^-7

(Tang, 1991; Muller, chapter 11). The table (`atan2_table.h`, from
`tools/oracle/fit_atan2.py`) has `atan F` as a pair. Numerator, denominator and quotient
are pairs (Dekker, 1971), and `atan T` is Taylor's series to `T^9`, so no fitted
coefficient is involved. For `asin` and `acos` the root is a pair too: `1 - x^2` comes from
the exact square, and the correctly rounded root is corrected by its exact residual.
Nothing cancels where the angle is small, so the bound holds for `acos` next to 1.
With `u = 2^-53`, `R` the result:

| Term | Error |
| --- | --- |
| numerator | `8 u^2 R` |
| denominator | `13 u^2 \|T\|` |
| the quotient and its correction | `96 u^2 \|T\| + 38 u^2 R` |
| the square root, `asin` and `acos` only | `6.2 u^2 R` |
| table, `pi/2` and `pi` as pairs, sums of the low parts | `40 u^2 R` |
| series: products, the constant 1/3 and the last sum, `4.25 u` of `T^3/3`; the five sums before it, `5 u` of `T^3/3`; truncation, `2^-59.4 \|T\|^3` | `3.1 u \|T\|^3` |
| total | below `3.1 u \|T\|^3 + 2^-98.3 R` |

The bound used is `E = 8 u |T|^3 + 2^-97 R`, more than twice that. The largest error found
against the slow path is 0.22 of `E`. `E` is at most `2^-10` of the distance between
midpoints, where the quotient is next to 1/128, and at most `2^-17` of it where the result
is above 1/2: that is the chance that the test is undecided. It decided every
one of 20,000 arguments spread over the exponents, for each of the four.

**Slow path.** The coordinates are exact, but for the root, which is three steps of
Newton's iteration for `1/sqrt` from the double root (errors `2^-102`, `2^-204`, then the
format's) and is within `2^-253`. The angle is halved six times by adding the distance from
the origin to the larger coordinate, `t` of the half angle being `Y/(X + sqrt(X^2 + Y^2))`;
only positive numbers are added, so each halving costs `2^-252.4` at most. Then
`t < 2^-5.3`, and 24 terms of the series leave out less than `2^-262`. In all, with the
subtraction from `pi` or `pi/2`, which never cancels because the smaller coordinate is always
the numerator, the value is within `2^-249`; the bound used is `2^-240`.

**Tiny and huge arguments.** Below `2^-30`, `asin x` and `atan x` round to `x`: `x^2/6` and
`x^2/3` are below `2^-61`, and no midpoint is nearer than `2^-54 |x|`. Below `2^-60`, `acos x`
rounds to `pi/2`, and from `2^54` up `atan x` rounds to `+-pi/2`: the double nearest `pi/2` is
`2^-53.9` from it, and the midpoints are further than the argument can move the value.
These raise inexact, and a subnormal `asin` or `atan` underflow.

**Tiny quotients.** When the exponents of `u` and `v` differ by more than 55, `u/v < 2^-55`.
Next to `pi/2` and `pi` the result is the nearest constant. For `x > 0`, `|y| < x`, it is
`atan Q` for the exact quotient `Q`, and `0 < Q - atan Q < Q^3/3 < 2^-111.5 Q`. A quotient
of two 53-bit integers is either equal to a midpoint `M` of two doubles or further than
`2^-107 M` from it, so unless `Q = M`, `atan Q` lies on the same side of every midpoint as `Q`,
and one IEEE division of the scaled significands rounds it. (If `Q` is a double, `atan Q`
is just below it, much nearer to it than to the midpoint.) `Q = M` cannot happen
for a normal result: `M` has 54 significant bits, the last one set, and a divisor of 53
bits times `M` would have 54 or more. It does for subnormal ones, as in `atan2(3 * 2^-1074, 2)`.
There `atan Q` is below the midpoint and must round down where the division would round
to even, so the case is found in integers and the dividend lowered by one unit. The division
raises underflow and inexact; when it is exact they are raised apart, since the
arctangent never is.

**Special values** are those of C99 Annex F, sections F.9.1.1 to F.9.1.4. ECMA-262 17th
edition, clause 21.3, gives the same values for `Math.asin`, `Math.acos`, `Math.atan` and
`Math.atan2`: every zero, infinity and NaN argument, NaN outside `[-1, 1]`, and `acos 1 = +0`.
It calls the multiples of `pi/4` approximations; here they are correctly rounded. The two
differ in nothing but the exceptions, which ECMAScript has no way to see. A NaN result is
`0x7ff8000000000000`.

**Cost.** `asin` and `acos` take 34 to 39 ns, against about 500 for the series they
replace, which was not correctly rounded; `atan` and `atan2` 20 to 21, against 9 to 10 for the
one-ulp kernel before; `atan2` 105 against 90 where the arguments are subnormal and 5 against 4 for a tiny
quotient. (GCC 14.2, a machine that was not idle, the best of three runs, with about 3 ns
of loop.) The slow path takes about 12 microseconds.

**Checks.** `testCorrect_rounding_inverse` matches every MPFR corpus value bit for bit,
through the functions and through the slow path alone, and requires the slow test to
decide each one. The corpora hold the published hardest arguments, arguments next to a midpoint and next to
1, and for `atan2` quotients that are doubles or midpoints, every quadrant and the
extreme differences of exponent. It holds the fast paths to half their bounds against the
slow one, and the slow one to its bound through the sine and cosine of
`remaining_mp.h` numbers in `trig.c`, through `asin x + acos x = pi/2`, and through
`atan a + atan b = atan((a + b)/(1 - ab))` over exact arguments with Machin's formula, which
is what sees a wrong `pi`. `check-planted` shows these failing on planted defects in
each path and in each arm.

**The binary32 arctangents** read the first Taylor coefficients `G1 .. G4` of the same rows,
as described under their own headings below.

## sinh, cosh, tanh, asinh, acosh and atanh: correctly rounded

`gmath_sinh`, `gmath_cosh`, `gmath_tanh`, `gmath_asinh`, `gmath_acosh` and `gmath_atanh`
(`src/elementary/exp_log.c`, beside the exponential and the logarithm they are built on)
return the double nearest to the exact value, ties to even, subnormal results and the
overflow threshold included. For `sinh` and `asinh` that is proven for every argument; for
the others one step is not, in part of the range, as said under **Termination**. The
binary32 functions (`hyperbolic.c`, `inverse_hyperbolic.c`) are unchanged and within one
ulp. Written from published algorithms and the oracle's results only; no library's source
was read.

**Termination.** For an algebraic `x != 0`, `e^x` is transcendental (Lindemann); `sinh`,
`cosh` and `tanh` are algebraic functions of it that are not constant, and `asinh`, `acosh`
and `atanh` are logarithms of algebraic numbers other than 1. So `sinh 0`, `cosh 0`,
`tanh 0`, `asinh 0`, `acosh 1` and `atanh 0` are the only results that are doubles or
midpoints (`atanh(+-1)` is a pole), and some precision decides every other argument:

| Function | Range | Enough | By |
| --- | --- | --- | --- |
| `sinh` | `2^-25 <= \|x\| <= asinh(2^1024)` | `2^-126` | Lefèvre and Muller's exhaustive search (2001) |
| `cosh` | `1/64 <= \|x\| <= 32` | `2^-111` | the same |
| `asinh` | `sinh(2^-25) <= \|x\| < 2^1024` | `2^-126` | the same |
| `acosh` | `cosh(1/64) <= x <= cosh(32)`, about 1.000122 to `3.948 * 10^13` | `2^-117` | the same |
| `sinh`, `asinh` | from `2^-27` to `2^-25` | `2^-108` | exact rational arithmetic, `tools/oracle/check_tiny_breakpoints.py` |
| `cosh` | from `2^-27` to `2^-22` | `2^-109` | the same |
| `tanh`, `atanh` | from `2^-27` to `2^-21` | `2^-109` | the same |
| `cosh` | `\|x\| >= 40` | `2^-113.5` | the search for `exp`, below |
| `acosh` | `2^56 <= x < 2^1023` | `2^-118` | the search for `log`, below |
| all | below `2^-27`; `tanh` from 19.1 | none | the result is `x`, 1 or `+-1` (**Tiny and large arguments**) |

For large `x`, `cosh x = (e^x/2)(1 + e^-2x)`. The search for `exp` keeps `e^x` at least
`2^-113` of itself from every midpoint for `|x| >= 2^-30`, halving moves the midpoints with
the value, and from 40 on `e^-2x < 2^-115.4`: so `cosh x` stays `2^-113.5` from them up to
709.78. Beyond, `cosh x` and `sinh x` differ by `e^-x`, below `2^-2000` of the value, and
the table for `sinh` applies. Likewise `acosh x = log 2x - d` with `0 < d < 1/(4x^2)`; from
`2^56` on that is at most `2^-114`, and `log 2x >= 39.5`, so `d` is below `2^-119.3` of the
value. `2x` is a double as long as `x < 2^1023`, and the search for `log` keeps its logarithm
`2^-118` from every midpoint. (`asinh x = log 2x + d` with the same `d`, but the table for
`asinh` already covers every argument.)

What is left, where it is not proven that `2^-240` decides every argument:

- `cosh` for `2^-22 < |x| < 1/64` and `32 < |x| < 40`;
- `tanh` for `2^-21 < |x| < 19.1`;
- `acosh` for `1 < x < 1.000122`, `3.948 * 10^13 < x < 2^56` and `x >= 2^1023`;
- `atanh` for `2^-21 < |x| < 1`.

If the slow test failed there, the rounding of the approximation would be returned, with
an error of at most `0.5 + 2^-186` ulp, and the caller is not told. If the bits of the values
behave as random ones, the chance that even one argument of these ranges is such a one is
about `2^-129` for each function: some `2^57` arguments, each with a chance of about `2^-186`.

**Fast paths.** All in pairs of doubles (Dekker, 1971), with `u = 2^-53` and `v` the value;
each bound used is at least twice the error derived, and adds the `2^-100 |v|` that
`gmath_cr_test` asks for.

| Path | Error derived | Bound used |
| --- | --- | --- |
| `sinh`, `\|x\| < 1/2`: `x + x^3/6 + x^5/120 + c7`, `c7` a polynomial in `x^2` times `x^7` to `x^19/19!` | `13 u \|c7\| + 2^-100 \|v\|` | `2^-47 \|c7\| + 2^-98 \|v\|` |
| `cosh`, `\|x\| < 1/2`: `1 + x^2/2 + x^4/24 + c6` | `12 u \|c6\| + 2^-100 \|v\|` | `2^-47 \|c6\| + 2^-98 \|v\|` |
| `sinh`, `cosh` from 1/2: `(e^x -+ e^-x)/2`, `e^x = 2^k v` from `exp`'s fast path (within `2^-67`), `e^-x` its reciprocal; overflow-free, `e^-x` left out from `k = 60` | `2^-67 (v + t) + 2^-101 r`, below `2^-64.9` of `sinh` and `2^-67` of `cosh` | `2^-66 (v + t) + 2^-96 r` |
| `tanh`, `\|x\| < 1/2`: the quotient of the two series | `v (eS/S + eC)/2 + 2^-101 v` | `v (eS/S + eC) + 2^-99 v` |
| `tanh` from 1/2: `w/(w + 2)`, `w = e^2x - 1` from `expm1`'s fast path, within `ew/2` | `ew/(w + 2)^2 + 2^-101 v` | `2 ew/(w + 2)^2 + 2^-99 v` |
| `asinh`, `acosh`, `atanh` near 0 or 1: `log1p w` from `log1p`'s series for `w < 2^-7.05`, `w` within `2^-102` | `log1p`'s, plus `2^-102 \|v\|` | `log1p`'s, plus `2^-99 \|v\|` |
| the same elsewhere: `log s`, `s` a pair within `2^-101.5` | `log`'s, plus `2^-94.4 \|v\|` | `log`'s, plus `2^-92 \|v\|` |
| `asinh`, `acosh` from `2^26`: `log 2x +- 1/(4x^2)` (the term left out from `2^500`) | `log`'s, plus `2^-111.6 \|v\|` | `log`'s, plus `2^-99 \|v\|` |

The arguments: `asinh x = log1p(x + x^2/(1 + sqrt(1 + x^2)))` or `log(x + sqrt(1 + x^2))`;
`acosh x = log1p(t + sqrt(2t + t^2))` with `t = x - 1` exact, which keeps the relative
accuracy next to 1; `atanh x = log1p(2x/(1 - x))/2` with `1 - x` exact. The square root of a
pair is the correctly rounded root corrected by its residual (within `11 u^2`), shared with
`asin` and `acos` (`cr_sqrt.h`). Against the slow path, over 20,000 arguments spread over the
exponents for each function, the largest errors are 0.10 (`sinh`, `cosh`, `tanh`), 0.24
(`asinh`), 0.20 (`acosh`) and 0.23 (`atanh`) of the bound, and 2, 1, 0, 0, 0 and 1 of them were
left undecided.

**Slow paths**, in 256 bits (`remaining_mp.h`): `sinh` and `cosh` below 1/2 by their series to
the 53rd power, from 1/2 by `exp`'s slow path and its reciprocal, within `2^-241.7`; `tanh` as
the quotient of the series or as `(e^2x - 1)/(e^2x + 1)`, within `2^-241.6`; `asinh`, `acosh`
and `atanh` as `2 atanh s` for `|s| < 0.172` (the series of `log`'s slow path), or as
`log`'s slow path, with the 256-bit square root of `asin` and `acos`: within `2^-248.3`,
`2^-248.7` and `2^-248.9`. The bound used is `2^-240`.

**Tiny and large arguments.** Below `2^-27`, `sinh x` and `atanh x` are `x + d` and `tanh x`
and `asinh x` are `x - d` with `0 < d < x^3/3`, below `2^-54 |x|`, nearer than any midpoint:
the result is `x`, with inexact, and underflow if `x` is subnormal. `cosh x` is below
`1 + 2^-54.9`, short of the midpoint `1 + 2^-53`: the result is 1, with inexact. From 19.1
on, `1 - |tanh x| < 2 e^-2|x| <= 2^-54.1`, and the result is `+-1`. `sinh` and `cosh`
overflow from `0x1.633ce8fb9f87ep9` (about 710.475860073944) on, the least double whose value
is above `2^1024 (1 - 2^-54)`; that is about `log 2` above where `e^x` overflows, and `e^x/2`
is formed without overflow.

**Special values** are those of C99 Annex F, sections F.9.2.1 to F.9.2.6. ECMA-262 17th edition, clause 21.3, gives the same values for `Math.sinh`,
`Math.cosh`, `Math.tanh`, `Math.asinh`, `Math.acosh` and `Math.atanh`: every zero, infinity
and NaN argument, NaN for `acosh` below 1 and `atanh` beyond 1, and `+-Infinity` at
`atanh(+-1)`. The two differ in nothing but the exceptions, which ECMAScript has no way to
see. A NaN result is `0x7ff8000000000000`.

**Cost.** On a desktop x86-64 host, GCC 14.2, two million arguments per function spread
over the exponents, the old one-ulp code against this: `sinh` 363 against 14 ns, `cosh` 393
against 12, `tanh` 390 against 24, `asinh` 636 against 22, `acosh` 633 against 22, `atanh`
628 against 24 (a machine that was not idle; the old code evaluated long series in pairs).

**Checks.** `testCorrect_rounding_hyperbolic` matches every MPFR corpus value bit for bit,
through the functions and through the slow paths alone, and requires the fast test to refuse
the published hardest arguments that are next to a midpoint. The corpora hold those
arguments, arguments next to midpoints below `2^-21`, arguments next to 1 for `acosh` and
`atanh`, the overflow edge, large arguments and `tanh`'s saturation. It holds the fast paths
to half their bounds against the slow ones, and the slow ones to their bound through exact
identities: `cosh 2a` and `sinh 2a` from `sinh a` and `cosh a`, `sinh` and `cosh` of exact
sums by the addition theorem, `tanh` of exact sums and as `sinh/cosh`, `asinh` of the
multiprecision `sinh`, `acosh y` as `asinh sqrt(y^2 - 1)` and `cosh(acosh y) - 1` as `y - 1`,
`tanh` of `atanh`, and `atanh a + atanh b` as half the logarithm of an exact quotient. `check-planted` shows these
failing on planted defects in each path and in each arm, and `check-hyperbolic` and
`check-inverse-hyperbolic` on defects of each special value and exception.

## hypot: correctly rounded

`src/elementary/hypot.c`. `gmath_hypot` is correctly rounded: the double nearest to
`sqrt(x^2 + y^2)`, ties to even, for every pair, the subnormal results included (rounded
once), the same bits on every target, and the bits of `gmath_hypot_result` for the two values
(`testCorrect_rounding_roots` compares them over random pairs).

**Fast path.** With `a >= b > 0` scaled by `2^-600` or `2^600` when `a` is outside
`[2^-300, 2^300]` (so that the squares and their low parts are normal; the one rounding
that can overflow is the last multiplication back), `a^2 + b^2 = S` is formed as an exact
sum of products (`a = ah + al` with `ah` of 26 bits): `s1 + lead.lo` is `ah^2 + bh^2`
exactly, and the rest, `lower`, rounds by `2^-77 S` in each of three sums of terms below
`2^-24 S`. `s0 = gmath_sqrt(s1 + lower)` is within `1.6u` of `sqrt(S)` (`u = 2^-53`); `c`
is `s0` with 26 bits, so `c^2` is exact; `R = (s1 - c^2) + lower` is `S - c^2` within
`2^-75 S` (the difference is exact by Sterbenz); and `d = R/(c + s0)`, since
`sqrt(S) = c + R/(c + sqrt(S))` exactly. The error of `R` gives `2^-76 sqrt(S)`, the
denominator and the division `2^-76.5 sqrt(S)` on a `d` below `2^-25 sqrt(S)`: in all
`c + d` is within `2^-75.2 sqrt(S)`. The pair is not normalized, and `gmath_cr_test`'s
sums `d -+ e` round by up to `2^-78 c`, for about `2^-75.0`. The bound used is `2^-73`,
four times that. Over 200,000 random pairs spread over the exponents and their gaps, and
the corpus, the worst error is 0.107 of the bound; one random pair in 182,913 was left
undecided, about the one in `2^20` the bound predicts. A `d` of 0 returns `c` at once:
`c` has 26 bits and lies far from every midpoint, and the value is within the bound of it.

**Exact decision.** A pair the test does not decide, and every pair whose value is the
midpoint of two doubles (Pythagorean triples make such pairs: `sqrt(S)` has 54 bits),
takes the exact sum of the squares of `gmath_hypot_add` and its square root rounded once
in integers (`gmath_hypot_result`, below), which decides every pair, ties included. It
raises nothing itself; an infinite result raises overflow and inexact.

**Two subnormal legs** are integers `A >= B` in units of `2^-1074`, and so is the result to
be rounded to: `R` below `2^52.5`, whose bits are a subnormal number's or, from `2^52`, a
normal one's in the lowest binade, where the spacing is 1 too. `A` and `B` are taken as
the doubles they are (no floating-point operation acts on a subnormal number); the fast
path then gives the value within `2^-22.7` units, normalized and added to `2^52` it is
rounded at 1, and the test's sums round by `2^-52` at most; the bound used is `2^-21`
units. There are no ties, since `(k + 1/2)^2` is not an integer. A sum of squares that may
be a square (a square modulo 64, 63 and 11, as about one sum of two squares in 20 that is
not a square also is) takes the exact path so that an exact result raises nothing; an
exact one is returned with no flags, an inexact normal one with inexact and a subnormal
one with underflow and inexact.

**Exponent gap.** If `b < 2^-27 a` (the exponents differ by 28 or more), `S` exceeds `a^2`
by less than `2^-54 a^2` and `sqrt(S)` exceeds `a` by less than `2^-55 a`, nearer than any
midpoint: the result is `a`, with inexact. If `b` is zero the result is `a`, exact, with
no flags.

**Exceptions.** Overflow (with inexact) only when the result does not fit; underflow (with
inexact) only for an inexact subnormal result; inexact for every other inexact result. An
exact result raises nothing when it is subnormal or has at most 26 significant bits; a
longer exact result may raise inexact, as `pow`'s may (the fast path's arithmetic raises it
before the exact decision is reached, and lowering it again would read the caller's
flags).

**Special values** are those of C99 Annex F, section F.9.4.3. ECMA-262 17th edition,
clause 21.3.2.18, gives the same values for `Math.hypot` of two arguments: an infinity
beats a NaN, any other NaN gives NaN, and `hypot(+-0, +-0)` is `+0`. The two differ in
nothing but the exceptions, which ECMAScript has no way to see. A NaN result is
`0x7ff8000000000000`.

**Checks.** The corpus (18,793 pairs) holds the random population, Pythagorean triples with
exact results and with exact midpoint results (both parities of the even neighbor), their
neighbors by one ulp, all of them scaled into the subnormal range and next to overflow,
pairs next to midpoints built the same way, and exponent gaps on both sides of the cutoff.
`testCorrect_rounding_roots` requires every result bit for bit through the function, the
fast path and the exact path separately, holds the fast path to half its bound, decides
the ties exactly, and checks the exceptions against the result; `check-planted` shows it
failing on planted defects in each path and arm.

**Cost.** On a desktop x86-64 host, GCC 14.2, glibc 2.41, `-O2 -ffp-contract=off`, one
core pinned, the best of 300 repeats over 4,096 pairs (a machine that was not idle), ns per
call including the loop and an indirect call, the code this replaced (within 1 ulp, 0.75 for
a subnormal result), this, and the host's libm: legs of similar size 4.0, 5.6 and 5.3;
spread over the exponents 1.9, 2.5 and 3.8 (most pairs cross the exponent gap); two
subnormal legs 81, 26 and 108; legs near `1e300` 5.5, 7.5 and 6.3; Pythagorean triples 4.7,
4.9 and 3.1. The rounding test and the exact sum's place in the branch cost about 1.5 ns;
the integer subnormal path is three times faster than the old one.

## sqrt, the rounding functions and the exponent functions (story 4a)

AD-22 as amended on 2026-10-18 has `math` supply everything the shape family takes from `<math.h>`,
and `make check-libm` refuses every libm symbol in `math` itself and in the three shape libraries.
`src/elementary/sqrt_impl.h`, `sqrt.c`, `round.c`, `scale.c`; public in `basic.h`.

`gmath_sqrt` is correctly rounded under round-to-nearest, the numerical scope
stated in `basic.h`. Native and portable implementations agree in that scope;
arbitrary directed-mode agreement is not claimed. Two are provided and gated
against each other:

* **the instruction** (`sqrtsd` on x86-64 and on i686 with SSE math, `fsqrt` on aarch64, `sqdbr` on
  s390x, `fsqrt` on powerpc when the compiler says the optional instruction exists
  (`_ARCH_PPCSQ`), `fsqrtd` on sparc64, `fsqrt.d` on riscv with a double-precision FPU), through
  inline assembly. Not `__builtin_sqrt`: that is a call to libm unless the compiler is told
  `-fno-math-errno`, and often at `-O0` regardless, and a call is what the link gate refuses. The
  library builds with `-fno-math-errno` as well. The instruction's NaN has a sign and payload of its
  own choosing (x86 makes it negative), so a NaN result is replaced by the library's one quiet NaN.
* **the portable method**, in integer and double arithmetic only: the argument is scaled to `m` in
  `[1, 4)` by an even power of two (a subnormal first by `2^54`, exactly), `1/sqrt(m)` comes from the
  512-entry start that `hypot` used to own (`hypot_table.h`, within `2^-10`) and two Newton steps
  (`2^-38`), `c` is `m r` with 26 bits so that `c^2` and `R = m - c^2` are exact, and
  `y = c + R (r/2)(1 + (s0 - c) r/2)`, which is the root to within `0.5 ulp + 2^-61 y`. The
  correctly rounded root is then `y` or a neighbour, and an exact test of the residual
  `rho = m - y^2` (formed as `(m - p) - e` with `p + e = y^2` by Dekker's product, `y` split in two
  halves of 26 bits by rounding) chooses: `y` rounds up iff `rho > y u` and down iff `rho <= -y u`
  with `u = 2^-52`. No ties exist (the square of a midpoint has 107 bits and `m` has 53), and the `u^2/4`
  that the exact boundaries carry is below the granularity `2^-104` of `rho`, which is why one is a
  strict and the other a non-strict comparison. `testSqrt_internal` hands the correction an estimate
  that is one ulp wrong each way, since the estimate in practice only falls short and the round-down
  branch and the equality cases would otherwise never run.

`-DGMATH_SQRT_PORTABLE` builds the whole library, `hypot` included, on the portable method.
`gmath_sqrt_portable` and `gmath_sqrt_hardware` are forced entry points; `gmath_sqrt_has_hardware`
says whether the instruction exists. `corpus-hash` runs both over the corpus and exits 1 when they
differ, and `suite/tools/xarch/shape.sh` builds the probe with and without the flag on every target.

`floor`, `ceil`, `trunc`, `round` (half away from zero), `rint` (half to even; the rounding mode is
not read), `fabs`, `copysign`: on the bit pattern. With `e` the unbiased exponent and `0 <= e <= 51`
the low `52 - e` stored bits are the fraction, masked off or added to by integer operations; a
`floor` or `ceil` that must move by one adds `+-1.0` to an integer of magnitude below `2^52`, which is
exact. Zero results keep the sign Annex F gives them. `scalbn` (= `ldexp`) writes the exponent field,
and for a subnormal result shifts the integer significand with one round to nearest even, so there is
no double rounding; `frexp` and `ilogb` read it. Each has one correct answer, so the oracle for them
is the exact reference (`tools/oracle/gen_corpus_exact.py`: MPFR and exact rationals or integers,
which must agree), and the test requires equality to the bit. Later phases added `fmod`, `modf`, explicit integer `fma`, current-mode integer
conversion, extrema, cube roots, base-two functions and all tracked Float/Double
forms. AD-17 still forbids implicit contraction; explicit exact FMA does not
contract the existing kernels. See [libm-progress.md](libm-progress.md) and the
public headers for the current inventory and per-function contracts.

## Decimal conversion

`gmath_decimal_parse`, `gmath_decimal_to_double` and `gmath_decimal_shortest` (`decimal.h`;
`src/decimal/`). A decimal is rounded to the nearest `double`, ties to even, and a `double` is
written as the shortest decimal that rounds back to it. Both are exact, so the oracle is exact
too, and the test requires equality. Both use integer arithmetic only, in a fixed-size integer
of 128 32-bit limbs (`bignum.h`). So nothing depends on the target, the compiler, the locale or
the rounding mode, nothing allocates, and no floating-point exception is raised. IEEE 754's
inexact, overflow and underflow (tininess before rounding) come back as flags. Written from the
definitions below and the oracle's results; no implementation's source was read. The method is
in the spirit of Clinger's (1990) exact fallback and of Steele and White's (1990) free-format
output: exact integer arithmetic, with no approximation to correct afterwards. In front of it,
a table of powers of ten answers nearly every number, and only when its answer is exact ("The
scaled tier" below).

**Reading.** The value is `D * 10^E` with `D` an integer, its leading and trailing zeros removed.

* *Long inputs.* Every double, and every midpoint between two consecutive doubles, has at most
  768 significant decimal digits. A midpoint is `(2M + 1) * 2^q` with `M < 2^53` and
  `q >= -1075`. For `q < 0` that is `(2M + 1) * 5^-q / 10^-q`, and `(2M + 1) * 5^1075` has at
  most `ceil(54 log10 2 + 1075 log10 5) = 768` digits. For `q >= 0` it is an integer below
  `2^1025`. So when more than 800 significant digits are given, the value lies strictly between
  its first 800 digits `P` and the next 800-digit decimal `P + 10^e`. No rounding boundary lies
  in that open interval: a boundary near the value starts at most one decimal place above the
  value's leading digit and ends at most 767 places below that, so it is a multiple of `10^e`.
  Every point in the interval therefore rounds alike, and `P` followed by the digit 5 stands for
  the value. An input of any length costs one pass over its digits and the work of 801 digits.
* *Range.* A leading digit at `10^309` or above is infinity, since the largest double plus half
  a unit is below `1.8 * 10^308`. One at `10^-325` or below is zero, since `10^-324` is below
  `2^-1075`, half the smallest subnormal. Both are decided from the exponent alone, by
  saturating arithmetic. The caller's exponent may be any `int64_t`, and the parser saturates
  its exponent at `2^61`, which no input shorter than `2^62` bytes can bring back into range.
* *The integer.* Otherwise `E` is in `[-1125, 308]`, and the value is `A / B` with
  `A = D * 10^max(E, 0)` and `B = 10^max(-E, 0)`. `B` has at most 3,738 bits. With `la` and `lb`
  the bit lengths, `k = 56 - la + lb` makes `q = floor(A * 2^k / B)` lie in `(2^55, 2^57)`.
  When `B` is 1, `q` is the top 57 bits of `A`. The dividend has at most `lb + 57` bits, so
  4,096 bits hold every operand. `q` and a flag for a nonzero remainder are rounded once: to 53
  bits when the leading bit's exponent `ue` is at least -1022, and to `ue + 1075` bits below
  that, so a subnormal is rounded once at its own precision. The 2 to 4 bits below the kept
  ones and the flag decide the rounding, ties to even. The rounded significand of a subnormal is
  its own encoding, so a carry into `2^52` is the smallest normal number with no special case.
  A carry out of a normal significand moves the exponent, and may overflow.
* *Divisions.* None when `B` is 1. Restoring binary long division otherwise, which is the
  general tier. The tests run every corpus input through both its own tier and the general one,
  require the same bits and flags, and require each tier to be taken more than a hundred times
  (AD-13).

**The scaled tier** (`scaled.h`). A 64-bit integer `n`, its top bit set, times `10^t`, from a table
of `10^t` cut to 128 bits for `-342 <= t <= 341`.

* *What the product says.* `10^t = (T + d) 2^b` with `T` the entry and `0 <= d < 1`, so
  `n * 10^t / 2^b = P + n d` with `P = n T` of 191 or 192 bits and `0 <= n d < 2^64`. Both
  conversions want the bits of this from bit `j` up, `129 <= j <= 191`, and how the rest compares
  with nothing and with one half. Adding less than `2^64` to `P` cannot change either unless the
  bits of `P` from 64 up to `j - 2` are all ones. Otherwise the answer is exact, and there is no
  error bound to carry further.
* *Where it cannot decide.* About one input in `2^62`, and the inputs that meet a boundary
  exactly. For `0 <= t <= 55`, `10^t` fits the entry and `d = 0`. For `t < 0` a boundary is met
  only if `5^-t` divides `n`, so `-t <= 27`; the product is then `(n / 5^-t) 2^(t - b)` with
  `t - b >= 129`, a multiple of `2^128`, so it is the next one above `P` and is known exactly
  (0.5 and 12.25). Anything else goes to the general tier.
* *Reading more than 19 digits.* The first 19 are an integer `N < 2^64`, and the value lies
  strictly between `N` and `N + 1` units of the 19th digit. Rounding is monotonic, so if both ends
  round to the same double with the same flags, so does the value. What is left is whether the
  value is itself a double, which decides the inexact flag. It is not when both ends have the
  same `q`, as every double is a multiple of `q`'s unit. Nor is it when the decimal has a
  different number of places from the double, since an odd multiple of `2^-k` has exactly `k`.
  Otherwise the general tier decides.
* *The table* is written by `tools/gen_decimal_pow10.py` from exact integers. `make
  check-decimal-table` proves the bounds of every entry and the formula for `b`. Products are
  made of 32-bit halves, so no 128-bit type is needed.

**Writing.** With `x = m * 2^e`, the decimals that round to `x` form the interval between the
midpoints next to `x`. Its ends are included when `m` is even (a tie goes to the even
neighbour, which is `x`) and excluded when `m` is odd. The interval is `x +- 2^(e-1)`, except
that below a power of two other than the smallest normal number the lower end is
`x - 2^(e-2)`, since the predecessor is in the binade below. So `x`, the upper end and the lower
end are `4m`, `4m + 2` and `4m - 2` (or `4m - 1`) times `2^(e-2)`.

* *One division each.* `L` is the power of ten of `x`'s leading digit, estimated from the
  binary exponent and confirmed by the quotient that follows. With `s = L - 16`, each of the
  three values is divided once, exactly, by `10^s`. That gives an integer of 17 digits and a
  flag for a nonzero remainder; for `x`, the remainder is also compared with one half.
* *The search.* For `n` from 17 down, the candidates with `n` significant digits are the
  integers `c` with `c * 10^(17-n)` inside the scaled interval. The bounds, and the candidate
  nearest `x` (half to even), are integer divisions of the three 17-digit integers by
  `10^(17-n)`, with the flags deciding the exact cases. A candidate of `n` digits
  is one of `n + 1` with a zero added, so the last `n` with a candidate is the shortest length. The nearest candidate inside the bounds is the answer, which clamping gives,
  since all the candidates lie on one side of a nearest integer that falls outside.
* *Seventeen digits suffice.* At `n = 17` the scaled interval is wider than one unit, so it
  holds an integer. Its width is `2^(e-1) * 2 / 10^s`, at least `2^-53 * x / 10^s > 2^-53 * 10^16 > 1.1`.
  Below a power of two it is three quarters of the unit in the last place, and there
  `ulp / x = 2^-52`, so the width is at least `0.75 * 2^-52 * 10^16 > 1.6`.
* *Two fast tiers*, each checked against the general tier on every corpus input and shown
  taken:
  * An integer below `2^53` is its own shortest spelling. Its interval is at most one unit
    wide, so any other decimal in it is at least as long, and a decimal with fewer significant
    digits, being a multiple of a higher power of ten, is at least one unit away.
  * Any other division is a product in the scaled tier, with `t = -s`.

**Gates.**
* *The corpus.* `tests/corpus/decimal_parse.corpus` and `decimal_shortest.corpus` are written by
  `tools/oracle/gen_corpus_decimal.py`, with three references that must agree. For reading:
  the exact rational value rounded by Python's correctly rounded integer division, MPFR, and
  CPython's `float()`. For writing: an exact interval search over rationals written there, and
  CPython's `repr()`.
* *Corpus inputs.* Midpoints, written exactly and as 801 to 900 digits just above and below
  them. Ties carried by a short and by a long fraction. The thresholds of overflow and
  underflow. Every power of two, and the neighbours of every power of ten. Integers past `2^54`,
  whose interval ends are even integers.
* *Cross-target hash.* Both functions are in the corpus hash, outside its total, so the
  cross-target scripts compare them.
* *Unit tests.* `testDecimal` checks the grammar's edges, the arguments refused, inputs of
  100,000 digits, digits cut between the 17th and the 25th next to a boundary, the inverse property over 200,000 random doubles, and the same results in
  every rounding mode with no exception raised.
* *Planted defects.* `make check-planted-decimal` plants 48 defects, in the truncation, the
  early decisions, the rounding, the scaled product, the grammar, the search and the integer operations, and requires
  each to fail. Its header says what is deliberately not planted, and why.

Not provided: hexadecimal floating point (an integer in any radix is, in "Non-decimal integer
text" below), the spelling of infinity and NaN, digit separators, and
any formatting of the digits (`1e23` against `1.0E+23` is the caller's). Digits to a given count
are in "Fixed-count decimal digits" below, and shortest digits in other radices in "Shortest
digits in any radix". A format stricter than
the shared grammar (JSON forbids `+1`, `.5` and `01`) checks its own rule.

## Arbitrary-precision integers

**Status:** built: every operation, its measure, and the jobs of multiply,
divide, power and digits, with the subquadratic methods for large operands,
and the corpus, limit and bounded-work gates below.

`bigint.h`; `src/bigint/`. Integers of any size the caller allows, with the
operations ECMAScript's BigInt needs (ECMA-262, the 2026 edition, 6.1.6.2 and
21.2): add, subtract, multiply, divide and remainder truncating toward zero,
power, negate, shifts with floor rounding, and, or, xor and not with
two's-complement meaning, comparison with another integer and with a `double`,
`asIntN` and `asUintN`, digits in radix 2 to 36 in both directions, and
conversion to and from `double`. The first caller is an engine that stores
each integer in an object of its own garbage-collected heap, and the interface
is shaped by what that needs. Nothing here was taken from another big-integer
library's source; the algorithms are the textbook ones named below.

### The representation: the caller's limbs

* **A limb is `GMATH_Limb`, an unsigned 32-bit integer, on every target.**
  `GMATH_LIMB_BITS` is 32. A product of two limbs fits `uint64_t`, which C17
  has everywhere, so no target needs a 128-bit type or an assembler fallback,
  and every target runs the same code on the same limbs. That is what makes
  the work figures below identical on 32-bit, 64-bit and big-endian targets
  without a conversion. The cost is speed on 64-bit hosts, where a 64-bit limb
  would do four times the work per multiply instruction; a caller that names
  the type rather than assuming its width can be rebuilt against a wider limb
  without a change of its own.
* **An integer is sign and magnitude**: `GMATH_Int` is a pointer to the
  limbs, least significant first, a count, and a sign. It is *canonical*: the
  most significant limb is not zero, zero has a count of 0, and zero is never
  negative. Every operand is checked for that in constant time (the top limb
  and the sign of zero), and a non-canonical one is refused with
  `GMATH_ERR_INVALID`; every result is written canonical. Sign and magnitude,
  not two's complement, because that is what the engine stores and what
  magnitude arithmetic wants; the bitwise operations convert on the fly.
* **The limbs are the caller's.** An operand is only read. A result is
  written into a `GMATH_IntBuf` the caller supplies, limbs and capacity, and
  the call writes the count and the sign into it on success. Nothing in this
  interface returns a pointer to memory the library owns, holds a pointer past
  the call that received it, or keeps any state between calls except in a
  job the caller owns (below). A result buffer must not overlap an operand or
  the scratch buffer; a call that is given overlapping buffers refuses them.

### Who allocates: measure, then fill

The library never allocates. Each operation has a `_size` call that reads the
operands' counts (and, where a bound needs it, their top limbs) and returns the
limbs the result needs and, for multiply, divide, power and digits in either
direction, the limbs of scratch the computation needs. The caller allocates
both and calls the operation itself. A buffer smaller than the measure is refused with
`GMATH_ERR_INVALID` before anything is written.

The reason is the heap the engine keeps its integers in. Its objects can move
at any allocation, so an allocation made from inside a call could move the very
operands the call is reading. With measure-then-fill the engine allocates
between calls, where a move is harmless because it passes fresh pointers to the
next call, and nothing moves during one, because the library calls nothing
back. It also leaves every byte on the caller's memory meter, where its own
limits and its own retry after a collection already apply.

A measure is an upper bound, not the exact size: the exact size of a sum, a
product or a shift is known only once it is computed, and the count written on
success says how many limbs were used. A power's result buffer is the size of
the limit (below) whenever the operands do not decide its size, and digits read
from text are measured from their count and the limit, not from the digits
themselves, so that the measure is constant work (leading zeros count toward
it).

### Two failures, two statuses

* **`GMATH_ERR_LIMIT`: the result is larger than the caller allows.** Every
  call that can grow a value takes `max_bits`, the most bits the result's
  magnitude may have, at most `GMATH_INT_BITS_MAX` (2^32). A result with more
  bits is refused with `GMATH_ERR_LIMIT`: by the measure, when the operands
  alone show it (a shift left by 2^40, a power whose smallest possible result
  is already too wide, digits too many for the limit), and otherwise by the
  operation, once the exact size is known. An operation that refuses has
  written no count and no sign; the limbs of its buffers are unspecified. The
  limit is the result's size, not a buffer's: `max_bits` is the engine's
  `bigint_bits`, and a refusal is its RangeError.
* **An allocation failure is never this library's.** Nothing here allocates,
  so `GMATH_ERR_OOM` is never returned; a failure to allocate what a measure
  asked for happens in the caller, between the measure and the fill, and is
  reported by the caller in its own terms (for the engine, an out-of-memory
  result or a retry after a collection). The two cannot be confused because
  they do not come from the same place.
* **`GMATH_ERR_INVALID`** is everything that is the caller's mistake: a
  non-canonical operand, a NULL that is required, a buffer below its measure,
  overlapping buffers, a radix outside 2 to 36, a character that is not a
  digit of the radix, a zero divisor, a negative exponent, a `double` that is
  not an integer, and a job used with operands other than the ones it began
  with. ECMAScript's RangeError for a zero divisor or a negative exponent is
  the engine's to raise; it checks the operand first (both are a constant-time
  test of the canonical form).

### Bounded work: jobs the caller drives

Multiply, divide, power and conversion to and from digits can take long enough
that the engine must be able to pause between pieces of them and run something
else, so each has a resumable form. A `GMATH_IntJob` is a caller-owned array of
64-bit words that holds the whole state of one operation, and **holds no
pointer**, so it can be copied, and can live inside a heap object that moves.
`_begin` measures, as `_size` does, and fills in the job; `_step` is then called
with the operands, the buffers and a budget, as many times as it takes. Each
call passes the operands and buffers again, at whatever address they now have;
their counts and signs must be the ones the job began with (that is checked)
and their limbs unchanged (that is the caller's promise). A step that finishes
writes the result and reports `done`; one that does not has written nothing
the caller may read.

**Work is counted in bits.** One unit of work is a bit of operand moved through
an inner loop: a pass over `k` limbs costs `32 k`, and a schoolbook product of
`x` limbs by `y` limbs costs `32 x y`. Because the limb width is the same on
every target and the algorithms are the same, an operation's work is the same
number everywhere, which is what lets the engine charge fuel for it and get the
same fuel on every target. The work is done in *quanta*: a schoolbook product
of at most 32 by 32 limbs with its zeroing and its addition, a pass over at
most 1,024 limbs of an addition, subtraction, copy, shift, short division or
digit conversion, or at most 512 butterflies of a transform (each charged as
two limbs, for the two residues it reads and writes). No quantum costs more
than `GMATH_INT_QUANTUM_BITS`, 36,864
bits. Every 32 bits charged touches at most three limbs or characters (a fixed
piece of work, such as Algorithm D's estimate of a quotient limb from five
limbs, is charged for what it touches), so the figure reported is a measure of
the memory traffic, and so of the time, not only a count the job keeps. A step does whole quanta and starts one only while what it has spent is
below the budget, so

    budget <= spent < budget + GMATH_INT_QUANTUM_BITS   (unless the job finished)
    spent  < budget + GMATH_INT_QUANTUM_BITS            (always)

and a step with a budget of at least 1 always makes progress. That bound is the
one the engine relies on: a 2^30-bit multiply given a budget of B bits returns
within B + 36,864 bits of work, however large its operands. The non-resumable
call (`gmath_int_mul` and the others) is the same job stepped with an unlimited
budget, so there is one implementation of each algorithm, not two. Every
operation without a resumable form is linear in its operands and does at most
`32 * (an + bn + 2)` bits of work, where `an` and `bn` are the operands' limb
counts.

The algorithms, all written as explicit state machines over the job's words
rather than as recursion, so that a step can stop anywhere between quanta:

* *Multiply*: Karatsuba's (1962) three half-size products above 32 limbs, the
  schoolbook product at and below. Unequal operands are cut into pieces the
  length of the shorter one, each multiplied as an equal pair (a last, shorter
  piece reads zeros past its end), and added at their offsets. From
  `GMI_NTT` limbs of the shorter factor, a product is a number-theoretic
  transform: the cyclic convolution of the two limb sequences modulo three
  primes `c 2^k + 1` below 2^32 (3,221,225,473, 3,489,660,929 and
  3,892,314,113, each with a root of unity of order 2^27), put back together
  by the Chinese remainder theorem in Garner's form. A coefficient is below
  2^90 and the primes' product above 2^95, so the residues decide it. The
  arithmetic is Montgomery's, the forward transform decimation in frequency
  (Gentleman and Sande, 1966) and the inverse decimation in time, so that no
  permutation is done, each walked depth first so that a block small enough
  for the cache stays there. A transform takes at most 2^27 limbs of product;
  a longer product is cut into pieces of X, and, when Y itself is longer than
  half a transform, into even pieces of Y too, each pair one transform, added
  at its offset with its carry taken as far as it goes. The tables are derived
  and checked (every root's order) by `tools/gen_ntt_constants.py`, which
  `make test` runs. The job's frames are its recursion stack; 30 frames hold
  any operand below 2^32 bits.
* *Divide*: Knuth's Algorithm D (TAOCP vol. 2, 4.3.1): the divisor normalized
  so its top bit is set, one quotient limb estimated from the top limbs and
  corrected at most twice, a multiply-and-subtract, and a rare add-back, each
  pass cut into quanta; a one-limb divisor is a short division. When the
  quotient needs `GMI_DIV` limbs of the divisor or more, or the divisor has
  `GMI_DIVQ` limbs or more and the quotient needs at most a quarter of them
  (Algorithm D then spends most of its time on the divisor's low limbs, which
  one product does faster), Newton's iteration for
  the reciprocal (Brent and Zimmermann, *Modern Computer Arithmetic*, 2010,
  Algorithm 3.5; Algorithm D at its base of `GMI_RB` limbs, at most four
  corrections at each level) of the divisor's top limbs that the quotient
  depends on, then the quotient a block at a time (a product by the reciprocal,
  a subtraction, at most four corrections), then the low limbs of the divisor
  subtracted once and an add-back if that went below zero. This takes the
  place of Burnikel and Ziegler's recursion, with the same purpose: the cost
  is a small number of products, so it follows the multiply.
* *Power*: left-to-right binary exponentiation, each square and product a
  multiply job nested in the power job, alternating between two scratch
  results. A magnitude never decreases along the way when the base is at least
  2, so the first intermediate wider than `max_bits` proves the result is and
  stops the job with `GMATH_ERR_LIMIT`. A base that is a single limb's power of
  two is a shift. 0, 1 and -1 never multiply.
* *Digits*: a radix that is a power of two is a bit-slicing pass in each
  direction. Any other radix reads by Horner's rule nine-or-so digits at a time
  (the most whose value fits a limb) and writes by repeated short division by
  the largest power of the radix that fits a limb, `M`. From `GMI_TO` limbs
  (writing) and `GMI_FROM` digits (reading) both go by divide and conquer over
  the squares `P_j = M^(2^j)` (MCA 1.7). Writing divides the value by the
  largest power, then each half by the next, down to pieces of
  `2^GMI_TOLEAF` limbs, each written by short division into its fixed number
  of digits; each `P_j` is normalized once and its reciprocal computed once,
  so a split is a block quotient as above. Reading turns pieces of
  `M^(2^GMI_FROMLEAF)` digits into limbs by Horner's rule, then joins pairs,
  the higher times `P_j` plus the lower, up to the whole. A text too long for
  `max_bits` is refused from its count of significant digits before any of
  that is done.

Every method is a job kind of its own, built from the same quanta, so the
bound above holds for each and the interface is the one the quadratic methods
had, except that reading digits now takes a scratch buffer as writing them
does.

**Thresholds.** Each was chosen by `tools/bench-bigint.c` (`make bench-bigint`),
which builds `src/bigint/job.c` with `GMATH_BIGINT_TUNABLE`, where the
thresholds are variables, and times each method against the one it replaces at
the same size on fixed pseudo-random operands: the least of five runs, each the
call repeated for at least 50 ms. It was run twice on a 32-thread x86-64 build
host shared with other work, in the gcc16 build image with the release flags;
the two runs differ by up to a third on some rows, so each threshold is the
least sampled size from which the new method was not slower in either run,
rounded up:

| Threshold | Default | What the runs showed |
|-----------|---------|----------------------|
| `GMI_NTT`, the shorter factor's limbs | 11,000 | balanced products: the transform is slower below about 10,000 limbs (its length is a power of two, so a product just past one costs twice one just below), never from 11,000 (0.88 there, 0.47 at 16,384); with one factor eight times the other it wins from 3,072 |
| `GMI_DIV`, divisor limbs the quotient needs | 1,536 | 2n by n: Newton 1.00 at 1,024, 0.89 to 0.92 at 1,280 to 1,536 in one run; 1.13 at 1,024 and 0.77 at 2,048 in the other |
| `GMI_DIVQ`, divisor limbs with a quotient of at most a quarter of them | 512 | Newton's short block quotient and one product for the divisor's low limbs beat Algorithm D's limb at a time for every quotient up to a quarter of a divisor of 512 limbs or more (0.62 to 0.93), and lose with divisors of 256 limbs or fewer |
| `GMI_RB`, the reciprocal's base | 32 | from 4 to 128 limbs the time of a 4,096 by 2,048 division moved by under 4%, inside the noise |
| `GMI_TO`, limbs | 768 | slower at 512 (1.07, since a value just over a power of two limbs gets a piece array of twice its size), never from 768 (0.65) |
| `GMI_TOLEAF`, log2 of a leaf's limbs | 4 | 1 to 7 within 5% |
| `GMI_FROM`, digits | 12,000 | slower at 9,600 in one run (1.15), never from 12,000 (0.97, 0.80 at 38,400) |
| `GMI_FROMLEAF`, log2 of a leaf's limbs | 4 | 1 to 7 within 3% |

The thresholds are high because the limbs are 32 bits and the transform's
arithmetic is portable C: a product of two 8,192-limb operands takes 2.8 ms by
transform and 4.3 ms by Karatsuba.

**Total time at the cap.** The same program, `bench-bigint large BITS`, times
the direct calls (one job stepped without a budget) on a pseudo-random value of
exactly BITS bits: writing it in decimal, reading that text back (checked equal),
and dividing it by a pseudo-random value of BITS/2 bits (checked by multiplying
back). On the same host, one thread, release flags, default thresholds:

| Bits | to_digits (decimal) | from_digits | divrem by BITS/2 | Total | Peak resident |
|------|---------------------|-------------|------------------|-------|---------------|
| 2^30 | 906 s | 331 s | 103 s | 1,340 s (22 min) | 3.1 GiB |
| 2^32 | 2,664 s | 774 s | 284 s | 3,722 s (62 min) | 10.7 GiB |

One run each, on a host running other jobs: a run of the same size an hour
earlier, before the transform's pass kept four twiddle chains and at the
earlier thresholds, took 735, 288 and 106 s (1,129 s), so the figures are good
to about a fifth. Quadratic methods would take days at 2^30 bits.

### Conversions with `double`

* *To `double`*: the nearest `double`, ties to even, with `GMATH_DECIMAL_`
  inexact and overflow flags; a magnitude at or above 2^1024 minus half a unit
  in the last place is infinity. A magnitude of more than 1,024 bits is decided
  without reading its low limbs, so the conversion reads at most 33 limbs.
* *From `double`*: exact; a NaN, an infinity or a value with a fraction is
  refused with `GMATH_ERR_INVALID` (ECMAScript's NumberToBigInt RangeError is
  the engine's to raise). -0 gives 0.
* *Compare with a `double`*: exact, by the mathematical values, with NaN
  unordered; -0 equals 0, and an infinity is beyond every integer. It is what
  IsLessThan and IsLooselyEqual need when one side is a BigInt.

### Digits

`gmath_int_from_digits` reads digits only: no sign, no prefix, no separator and
no space, which are each format's grammar and are checked by its caller (an
ECMAScript literal and `BigInt("0x...")` differ). Letters of either case are
digits from 10 up. `gmath_int_to_digits` writes lowercase digits with a leading
`-` for a negative value, which is what `BigInt.prototype.toString` writes.

### Gates

* *The oracle.* `tests/corpus/bigint.corpus` is written by
  `tools/oracle/gen_corpus_bigint.py` with Python's own integers, an
  implementation that shares nothing with this one: generated operands of
  every size from one limb to past the multiply threshold several times over,
  with zero, plus and minus one, every limb boundary and all-ones limbs mixed
  in, and the answer for every operation. The test requires the same limbs.
  `make check-bigint-corpus` regenerates the committed corpus and requires it
  byte-identical, then runs a sample drawn with a fresh seed. Division cases
  whose quotient estimate is too large (Algorithm D's add-back) are selected by
  simulating the estimate, so that rare step is taken 150 times.
  `tests/corpus/bigint-large.corpus` (`gen_corpus_bigint_large.py`, the same
  oracle and the same check) holds the operations whose method changes with
  size at sizes on both sides of each default threshold and well past it:
  products to 11,000 by 16,000 limbs, quotients of the threshold's length on
  both sides of it and short quotients of divisors on both sides of
  `GMI_DIVQ`, digits of values to 8,192 limbs and texts to 70,000 digits, in the
  radices whose chunk leaves the most and the fewest bits unused.
* *The subquadratic methods at every size.* `make check-bigint-subquadratic`
  builds the library with every threshold at its least, the transform capped
  at 2^7 limbs, its leaves at 2^3 and its quantum at 4 butterflies, so that
  both corpora go through the transform (cut into pieces of both factors),
  Newton's division and both divide-and-conquer conversions, in passes and
  quanta, and runs the bounded-work test under the probe. It must pass, and
  then fail on each of fourteen planted arithmetic defects (a butterfly's
  sign, a twiddle's index, the leaves' order, the length's scale, Garner's
  carry, a dropped top limb, a reciprocal's correction and its assembly, a
  block quotient's and a truncated quotient's correction, a split's shift, a
  leaf's leading zero, a reading leaf one digit short, a join of the wrong
  half), and through the probe only on each of eight passes whose work is
  under-reported. The tables of the transform are rederived by
  `tools/gen_ntt_constants.py --check` first.
* *A second oracle.* GMP, used once as a black box through its public calls,
  agreed with every product, quotient, remainder, power and conversion both
  ways at sizes from 1 to 300,000 limbs (it is not a dependency, and nothing
  of its source was read).
* *The limit.* Every operation at `max_bits` of 2^30 and one bit past it.
* *Bounded work.* Every job, stepped with budgets from 1 bit to many quanta,
  reports `spent` inside the bound on every step, reaches the result the
  unlimited call reaches, and a step of a multiply of two 2^29-bit operands is
  within the bound. Between steps every operand and buffer is moved to a new
  address and the old one overwritten, as a moving collector would, so a job
  that kept a pointer would fail.
* *A measure the job does not supply.* Built with `GMATH_BIGINT_WORK_PROBE`,
  the library counts every limb, digit and character a job touches, and each
  step must touch at most three per 32 bits it reports, plus 64.
  `make check-planted-bigint` runs the bound test that way and requires it to
  pass, then plants defects and requires it to fail on each: a quantum longer
  than stated (a linear pass, or the schoolbook threshold), a step that ignores
  its budget or stops short of it, and five passes whose work is
  under-reported. Those five keep the reported figure inside the bound, and
  each is also run without the probe, where it must pass, so it is the probe
  that sees them. The probe found one such defect when it was built: the
  quotient estimate was charged one iteration for five limbs read.

## Non-decimal integer text

**Status:** built, with the corpus gate below.

`gmath_radix_to_double` and `gmath_radix_parse` (`decimal.h`): the digits of a
non-negative integer in radix 2 to 36, rounded to the nearest `double`, ties
to even. They are what ECMAScript's binary, octal and hexadecimal literals and
`parseInt` need (ECMA-262, the 2026 edition, 12.9.3 and 19.2.5); that edition
lets `parseInt` approximate in a radix other than 2, 4, 8, 10, 16 and 32, and
this rounds correctly in every radix, so one answer holds everywhere.

The value is an integer, so it needs no division. It is read by Horner's rule
into a fixed integer of 34 limbs, and once it reaches 2^1024 it can only grow,
so it is infinity and the rest of the digits are only checked; an input of any
length costs one pass over its digits and at most 1,089 bits of arithmetic.
Below 2^1024 the top 54 bits and a flag for any nonzero bit below them are
rounded once, as decimal reading rounds, and a result that rounds up to 2^1024
is infinity. Inexact and overflow come back as the `GMATH_DECIMAL_` flags;
underflow cannot happen. Nothing reads the locale, allocates, or raises a
floating-point exception.

`gmath_radix_parse` reads the longest run of digits and stops at the first
character that is not one; the sign, a prefix such as `0x` and what may follow
are the caller's, and a minus sign is applied by negating the result, which is
exact.

### Gates

* *The oracle.* `tests/corpus/radix.corpus` is written by
  `tools/oracle/gen_corpus_radix.py`: each value is a Python integer, rounded
  there with integer arithmetic and checked against Python's own
  integer-to-float conversion, a second implementation. In every radix from 2
  to 36 it holds the midpoints between adjacent doubles across the exponent
  range, one below and one above each, ties with an odd and with an even
  significand, the largest double and the midpoint above it (infinity),
  midpoints near 2^1024 decided only by bit 0, leading zeros up to 3,000, and
  random digit strings; then a 100,000-digit infinity and 100,000 leading
  zeros. Every line is read by both functions, and the bits and flags must be
  the reference's.
* *Fresh sample.* `make check-radix-corpus` regenerates the committed corpus,
  requires it byte-identical, and runs a sample drawn with a fresh seed.

## Fixed-count decimal digits

**Status:** built, with the gates under "Number conversion gates" below.

`gmath_decimal_round_fraction` and `gmath_decimal_round_significant` (`decimal.h`,
`src/decimal/digits.c`): a `double`'s exact value rounded to a number of fraction digits (0 to
100) or of significant digits (1 to 101). They are what `toFixed`, `toExponential` and
`toPrecision` need (ECMA-262, the 2026 edition, 21.1.3).

* *Why 101.* `toExponential(100)` has one digit before the point and 100 after it.
* *Ties.* The caller chooses: to even, as IEEE 754 and C's `printf` round, or away from zero,
  which ECMAScript's "if there are two such n, pick the larger" means for a magnitude. The value
  rounded is the binary value, so a halfway case exists only where the `double` is exactly
  halfway: 2.5 is, 1.005 is not.
* *Method.* `m * 2^e` is the integer `m << e` for `e >= 0`, and `m * 5^-e / 10^-e` for `e < 0`.
  That integer has at most 2,547 bits, so it fits the fixed integer of `bignum.h`; its digits are
  the exact decimal expansion (at most 767 significant digits), and rounding is a rounding of
  that digit string. There is one path and nothing is approximated, so there is no fast tier to
  keep equal to a slow one.
* *Result.* `GMATH_DecimalDigits` holds digits and a power of ten in a fixed array of 409
  characters, the 309 integer digits of the largest `double` and 100 fraction digits, so no
  buffer is too small and nothing is allocated. `negative` is the sign bit even when the digits
  are zero; a format that writes a sign only when `x < 0` tests `x` itself.

## Shortest digits in any radix

**Status:** built, with the gates under "Number conversion gates" below.

`gmath_radix_shortest` (`decimal.h`, `src/decimal/radix_shortest.c`): `gmath_decimal_shortest`
in radix 2 to 36, for `Number.prototype.toString(radix)`.

* *The contract.* ECMA-262 (Number::toString) requires the fewest digits `s` with
  `s * radix^(n - k)` rounding to the value, leaves the last digit open, and recommends the
  closest such `s`, then the even one. The recommendation is followed, so there is one answer
  and radix 10 agrees with `gmath_decimal_shortest`.
* *Parity.* "Even" is a property of the integer `s`. In an odd radix that is the parity of the
  sum of the digits, not of the last one. The case is reachable: one half is exactly midway
  between two candidates of every length in radix 3.
* *Method.* Free-format digit generation (Steele and White 1990; Burger and Dybvig 1996) with
  exact integers: the value and the two midpoint distances over a common denominator, scaled by a
  power of the radix, one digit per step until the digits, or the digits with the last raised,
  lie inside the midpoints.
* *Length.* `k` digits separate neighbouring doubles once `radix^(k-1)` passes `2^53.42`, so 55
  holds every radix.
* *Other engines.* V8's strings in radices that are not powers of two often do not read back to
  the value (it computes them in floating point), so they are not a reference here.

## binary16

**Status:** built, with the gates under "Number conversion gates" below.

`gmath_binary16_from_double` and `gmath_binary16_to_double` (`binary16.h`,
`src/elementary/binary16.c`), for `Math.f16round`, `Float16Array` and `DataView`. Rounding is once,
from all 53 bits, ties to even: going through binary32 first rounds twice, and ECMA-262 gives
the value where that differs. Both directions are bit operations. No flags are returned, since no
caller asked which conversions were inexact. A NaN keeps its sign and leading payload bits and
becomes quiet, as IEEE 754's format conversion does.

## Number patterns

`number_format.h` is the one place a number pattern is applied, for every
library of the suite that formats a number for a reader. It is given all of the
data: a pattern as a list of tokens, the symbols, ten digit code points and the
grouping sizes. It parses no pattern syntax, so a locale data library parses
its own patterns once and hands the tokens over. It writes typed parts, the
types ECMA-402 names, because `formatToParts` needs them and a plain string is
their concatenation.

The applier does not round. A value arrives as decimal digits and a power of
ten, which is what a `double`'s shortest or fixed-count digits, a big integer's
digits and an exact decimal all already are.

A format is UTF-8 or UTF-16 and everything about it is counted in that code
unit, so a caller whose data and strings are UTF-16 (an ECMAScript engine, a
locale table) converts nothing and recounts no part offset.

CLDR's `superscriptingExponent` needs nothing here: it is the multiplication
sign, given as the exponent separator, and a renderer raises the parts typed as
exponent.

A big integer can have over a thousand million digits, so the writer is a
cursor: each call fills at most the caller's buffer, and its work is in
proportion to that. `gmath_number_format` is the same cursor run to the end.

`gmath_number_value_default` is ECMA-402's default rounding for a `double`.
ECMA-402 takes a Number through Number::toString, so it is the shortest decimal
that is rounded (to three fraction digits, ties away from zero), not the exact
binary value that `toFixed` rounds.

**Planned: digit options.** Rounding under minimum and maximum fraction and
significant digits, a rounding increment, the nine rounding modes, the rounding
priority and the exponent for scientific, engineering and compact notation will
be one function from a `GMATH_NumberValue` and an options structure to another
`GMATH_NumberValue` in a caller's buffer. It changes nothing in the applier.

## Exact summation

**Status:** built, with the gates under "Number conversion gates" below.

`GMATH_Sum`, `gmath_sum_init`, `gmath_sum_add` and `gmath_sum_result` (`sum.h`,
`src/elementary/sum.c`): the exactly rounded sum of a stream of doubles, for `Math.sumPrecise`.

* *The number held.* A fixed-point number whose bit 0 is 2^-1074, in 68 signed 64-bit words
  spaced 32 bits apart. Every finite `double` is added exactly, to three words. The width covers
  2^64 values of the largest magnitude, far past the 2^53 - 1 ECMAScript allows.
* *Carries.* Each addition changes a word by less than 2^32, so carries are propagated only
  every 2^30 additions, and again on a copy when a result is taken.
* *Rounding.* The magnitude's top 53 bits, the next bit and whether anything below is set, ties
  to even. A total below 2^-1021 is exact. A total that rounds to 2^1024 is an infinity; an
  intermediate total of any size is not.
* *Special values* are kept as flags, and follow `Math.sumPrecise`: see `sum.h`. An empty sum is
  -0.
* *Shape.* The accumulator is public so that a caller can place it without an allocation; it
  holds no pointer. Its members are the library's. All zero bytes is the empty sum.

## Exact hypotenuse of many values

`gmath_hypot_add` squares a value's 53-bit significand exactly and adds it to a
4,288-bit fixed-point number whose unit is 2^-2148, the square of the smallest
subnormal. So the square root of the number held, in units of 2^-1074, is the
result: below 2^53 the integer square root rounded to the nearest integer is
the `double`'s bit pattern, and above it the leading 107 or 108 bits give a
54-bit root whose last bit, with a sticky bit from the remainder and everything
dropped, rounds it once. Nothing is approximated, so there is no accuracy bound
to prove. The order of the values does not matter. `gmath_hypot` uses it as its
exact path, so the two give the same bits for two values.

## Number conversion gates

These cover the four sections above.

* *The oracle.* `tools/oracle/gen_corpus_numbers.py` writes `decimal_digits.corpus`,
  `radix_digits.corpus`, `sum.corpus` and `binary16.corpus` from exact rational arithmetic, and
  checks each there against a second implementation in Python's standard library (`decimal`,
  `%.*f` and `%.*e`; `repr` and `float(Fraction)`; `math.fsum`; `struct`'s `e` format). The tests
  require equality. `make check-number-corpus` requires the committed files byte-identical and
  runs a sample drawn with a fresh seed.
* *Exhaustive.* `testBinary16` widens all 65,536 binary16 values and rounds every midpoint
  between neighbours, and the doubles on each side of it, in both signs.
* *Locale and environment.* `make check-number-locale` compiles a comma-decimal locale and runs
  the corpora under it, and requires the same tests to fail when the locale is absent. The tests
  also run in all four rounding modes and require that no exception is raised.
* *Cross-target hash.* All four are in the corpus hash, outside its total.
* *Planted defects.* `make check-planted-numbers`.

## Exact binary remainder

`gmath_fmod` and `gmath_fmodf` use integer arithmetic on the IEEE significand
and exponent. For positive normalized operands `x = mx * 2^(ex-p)` and
`y = my * 2^(ey-p)`, with `p` fraction bits, the remainder in units of
`2^(ey-p)` is `(mx * 2^(ex-ey)) mod my`. Reducing before each bounded shift
keeps every intermediate in 64 bits: chunks are 11 bits for binary64 and 40
bits for binary32. The normalized initial significands differ by less than a
factor of two, so the initial reduction needs only a comparison/subtraction.
Small exponent gaps need one division. Power-of-two divisors use a mask, and
two subnormal inputs can be reduced directly in their common integer unit.

The nonzero result fits in the input format exactly: it is smaller than the
divisor and a multiple of the smaller input's binary unit. The final packing
therefore discards only zero bits. No floating-point arithmetic is needed on
the valid path, so rounding modes and underflow/inexact flags do not affect it.
Leading-bit counts use a compiler intrinsic where available, with an integer
loop fallback tested by `GMATH_REMAINDER_PORTABLE_BITS`. Neither function sets
`errno`. NaNs use the existing canonical policy; signaling NaNs in either
operand raise invalid, even when the other operand is a quiet NaN.

`tools/oracle/gen_corpus_remainder.py` independently computes the quotient and
remainder as unbounded rational numbers, then asserts exact representability.
It generates normal exponent sweeps, subnormal bit lengths, extreme exponent
gaps, exact multiples and their neighbors, special values, and seeded random
pairs. Binary32 corpus words are stored as exactly widened binary64 values;
raw float signaling-NaN and exception cases are tested separately. The corpus
hash probe reports both new functions outside the legacy aggregate.
The local `check-corpus-hash` gate checks those supplemental hashes. The suite's
existing cross-target scripts compare the legacy aggregate, so they do not yet
gate remainder results across architectures. Their integration is deferred
while other repositories have independent work in progress; no cross-target
remainder run is claimed here.

The remainder benchmark compares both formats over ordinary quotients, nearby
magnitudes, large exponent gaps, subnormal inputs, power-of-two divisors, and
dividends smaller than divisors. On the Core 7 150U host with GCC 14.2, glibc
2.41, `-O2`, one CPU pinned and best of 200 repeats, the initial measurement
puts ordinary double remainder at about 3 ns versus 2.3 ns for libm. Float
remainder with a 200-bit exponent gap takes about 10 ns versus 55 ns. The
1800-bit double gap remains slower, about 546 ns versus 341 ns. Performance
is input-dependent and broad speed superiority remains future work.

## Exact minimum and maximum

`gmath_fmin`, `gmath_fmax` and their float forms derive unsigned ordering keys
from each IEEE encoding: complement all active bits for a negative number,
or flip the sign bit for a positive one. The resulting keys order numbers
numerically and put -0 below +0. Masks select the original encoding, so normal
and subnormal results are exact without floating arithmetic or exceptions.
The first sign-dependent conditional version made GCC generate unpredictable
branches; explicit masks removed those branches from the numeric path.

The NaN policy follows the documented GNU libc fmin/fmax behavior:
https://sourceware.org/glibc/manual/2.41/html_node/Misc-FP-Arithmetic.html.
A single quiet NaN yields the other input; two quiet NaNs yield the library's
canonical NaN. Either signaling NaN yields that NaN and raises invalid. Signed
zero preference is fixed in both operand orders, a deterministic refinement
where host libm choices can differ. No function changes errno or rounding mode.

The independent corpus oracle compares finite values as rationals and handles
IEEE special values explicitly, with fixed-answer self-checks. Raw float NaNs
are tested separately so widening does not hide their signaling status.
Supplemental hashes leave all older results and the legacy aggregate unchanged.
As with remainder, suite cross-target enforcement of the supplemental hashes
is pending; local host checks are active.

On the same Core 7 150U host, GCC 14.2, glibc 2.41, `-O2`, one CPU pinned and
best of 200 repeats, all four numeric extrema calls measure about 2 ns including
indirect call/loop overhead, approximately matching host libm. These are scalar
call measurements, not application throughput or compiler-inlined comparisons.

## Binary and decimal logarithms

`gmath_log2` and `gmath_log10` are correctly rounded and described with `gmath_log`
above. A subnormal is normalized there by integer bits, not by a multiplication
by 2^52: Clang speculated that multiplication on huge normal inputs and raised a
spurious overflow. GCC and Clang are both checked for value and exception
behavior. This section is about `gmath_log2f`, within one float ulp.

`tools/oracle/fit_logbase.py` generates 1/ln(2) and 1/ln(10) as double-double
constants at 240 bits and checks them independently with MPFR to better than
2^-105 relative. Positive binary powers are detected before logarithm arithmetic
and return their exact exponent without inexact.

The first float version reused the full double kernel and was over five times
host log2f on common inputs. The final path uses the same table but takes
advantage of binary32's 24 significant bits: the product of m and the table's
26-bit multiplier fits exactly in double, and subtraction of 1 is exact. A
five-term log1p Taylor series has remainder bounded by
`|z|^6 / (6 * (1 - |z|))` for `|z|` below about 0.008. The rows touching 1 have
zero table logarithm, preserving relative accuracy near the singular zero
result. Other rows are separated from 1. The integer exponent is added in base
two, then the result is narrowed once to binary32. Correct rounding of every
float result is not a promise; the one-ulp target has substantial reserve.

A conservative combined binary32 budget uses `u = 2^-53`, `|z| < 0.008`,
`|table_log| < 0.36` and integer exponents of magnitude below 150. Product and
subtraction forming z are exact. Away from the two rows touching one, the
result's magnitude is at least 2^-8, so its float ulp is at least 2^-31.
The Taylor remainder times 1/ln(2), plus the deliberately generous roundoff
allowance `64*u*(150 + 0.36 + 0.008)`, is below 0.003 of that smallest ulp.
For the rows touching one with exponent zero, there is no table cancellation:
`|log(1+z)| >= |z|/(1+|z|)`, giving under 0.0001 float ulp from truncation and
roundoff. Nonzero exponents in those rows have results bounded away from zero.
Thus a conservative pre-round allowance of 0.01 ulp leaves room for the final
nearest float rounding within the 0.51 regression target. An independent
double-double atanh-series test checks every table row before float narrowing;
its measured pre-round maximum is about 0.000059 float ulp.

The MPFR600/mpmath640 oracle rounds rationals directly to the target precision
and stores signed error in target-format ulps. It tests binary powers and
neighbors, all table boundaries, values near 1, decimal powers, subnormals and
seeded random values. A separate seed with over 322,000 reference inputs across
the three functions measured maxima of approximately 0.5 ulp. Tests require the
two double functions to match bit for bit, and enforce a 0.51-ulp regression
margin for `log2f` in addition to the public one-ulp contract.

That larger sample is reproducible from the math directory (same build prefix
as the library):

```sh
python3 tools/oracle/oracle.py logbase --out build/linux/logbase-soak --seed 1793066501 --count 100000
GMATH_LOGBASE_CORPUS_DIR=build/linux/logbase-soak build/linux/release/apps/testLogbase --gtest_brief=1
```

It contains 109,919 inputs for each double function and 102,462 float inputs.
The `log2f` maximum was 0.499996 ulp at `0x1.e13a74p+50`: numerical evidence, not a
proof of correct rounding for all inputs.

Scalar-call timing on the Core 7 150U, GCC 14.2/glibc 2.41, `-O2`, one CPU
pinned and best of 200 repeats remains mixed: native log2f is about 1.6--1.8 times
libm on common inputs.
Binary powers are faster, and subnormal float log2 is much faster in this
measurement. Dedicated base tables/kernels remain a performance opportunity;
dependency coverage here must not be presented as a general speed win.

## Binary exponential

`gmath_exp2` reduces directly in base two: `n = round(128*x)`,
`d = x - n/128`, `k = floor(n/128)` and `j = n mod 128`. Both power-of-two
scalings and the subtraction are exact in the active range; for tiny values
whose n is zero, subtraction of zero is exact. The small residual d is
converted by split ln(2), then passed to the existing exp polynomial/table.
The reconstruction arithmetic is factored into `exp_reconstruct` without
changing the original exp/pow expression order or any existing result hash.

The exact binary reduction avoids amplifying a rounded ln(2) error over a
range spanning more than two thousand exponents. Its converted residual
stays within the existing fitted polynomial interval. The final table addition
dominates the normal rounding error; subnormal scaling adds a second rounding,
with an approximately 0.75-ulp budget. The public contract remains one ulp.
The tests use 0.52 normal and 0.76 subnormal regression margins.

Integer inputs are recognized from j=0 and d=0 and return packed exponent bits,
including subnormal powers. Tiny `|x|<=2^-54` returns `1+x`, which rounds to 1,
avoiding tiny residual products and spurious underflow. A magnitude test keeps
ordinary signed inputs away from the special-value ladder. Finite x>=1024
overflows; finite x<=-1075 rounds to zero. Input spacing near the upper limit
ensures every representable x<1024 has a finite result, even when k=1024.

Normal scaling is exact exponent-bit adjustment. For a subnormal result the
intermediate is first scaled exactly into the normal range, then multiplied
by 2^-1000. A guarded volatile operand keeps that tiny product on its actual
branch under optimizers that do not observe floating exceptions. Noninteger
binary-rational x has an inexact 2^x, so underflow/inexact is raised explicitly
even if the rounded intermediate happens to scale exactly. Integer powers
return before this branch and retain their no-exception contract. errno,
incoming exceptions and the rounding mode are preserved; accuracy assumes
the default IEEE round-to-nearest environment.

The independent MPFR600/mpmath640 corpus covers integer neighbors, table and
half-table grids, tiny/overflow/normal-subnormal limits, subnormal midpoints,
and multiple random input distributions. The larger run is reproducible:

```sh
python3 tools/oracle/oracle.py exp2 --out build/linux/exp2-soak --seed 1793069507 --count 100000
GMATH_EXP2_CORPUS_DIR=build/linux/exp2-soak build/linux/release/apps/testExp2 --gtest_brief=1
```

Across 111,631 inputs it measured normal error at most 0.505040 ulp at
`0x1.1b65c88ac143ap+3` and subnormal error at most 0.749648 ulp at
`-0x1.ff4e1f1239d69p+9`. These samples are not a proof of correct rounding.

On the same Core 7 150U/GCC14.2/glibc2.41 host, `-O2`, one core pinned and
best of 200 repeats, common [-10,10] scalar calls take about 2.7ns versus
1.7ns for libm. Wide [-1000,1000] inputs take 2.7ns versus 3.5ns, tiny inputs
1.5ns versus 1.7ns, and exact integer exponents 1.7ns versus 4.4ns. Boundary
and subnormal-result cases are approximately tied. These measurements include
indirect-call/loop overhead and do not establish an overall application win.

The timing configuration above can be reproduced from the math directory
(use the same installed dependency prefix as the regular build):

```sh
make CC=cc CXX=g++ PREFIX="$DEPENDENCY_PREFIX" build/linux/release/apps/tools/bench-exp2
cc --version
taskset -c 0 build/linux/release/apps/tools/bench-exp2 200
```

## Numerical certificate execution

The logf, log10f, hypotf and atan2f budget certificates use Python assertions as
checked mathematical obligations. Each rejects optimized execution explicitly
before importing numerical packages, so -O/-OO or PYTHONOPTIMIZE cannot remove
the obligations while leaving a successful certificate message.

`make check-budget-optimization` is part of the default test gates. It discovers
all budget scripts, requires the four established certificates to be present,
and checks four optimized invocations per script. An import sentinel rejects
any import before the guard; each invocation must exit 1 with empty stdout
and exactly its assertion-required diagnostic on stderr. These 16 negative
probes need no optional numerical dependencies. Subprocesses, including image
discovery and version checks, have a 60-second timeout.
Normal positive controls run separately in the version-pinned image with
PYTHONOPTIMIZE removed. If that image is unavailable, normal controls skip
explicitly; required-oracle mode fails. The instrument itself uses explicit
failures and remains effective when invoked under optimized Python. Runtime
sources, references and deterministic result hashes are unchanged. Calibration
rejects missing required scripts, late imports, prior output, missing guards,
wrong diagnostics and wrong statuses; fake engines verify both pin timeouts.

## Exact native integer rounding

`gmath_lround`, `gmath_lroundf`, `gmath_llround` and `gmath_llroundf` round to
native signed integer destinations, with ties away from zero independently
of the current mode. Valid calls perform integer operations only and raise
no new exceptions, including IX. NaNs of either class, infinities and rounded
results outside the destination range return the destination minimum and
raise invalid only. Mode, errno and incoming flags are preserved. The minimum
is also a valid result: clear FE_INVALID before calling and inspect afterward
to distinguish a new invalid result; a preexisting invalid flag cannot do so.
These deterministic error/errno rules are project contracts, not full POSIX
errno semantics. Nearest/ties-away follows [WG14 N3220, 7.12.9.7 and F.10.6.7](https://www.open-std.org/jtc1/sc22/wg14/www/docs/n3220.pdf).

The isolated integer kernel decodes binary64 sign/exponent/significand. Below
half rounds to zero; half through one rounds to one. Fractional magnitudes
use a right shift and an increment for discarded bits at least half; integral
magnitudes shift left. An early bound admits only exact negative 2^63 at that
endpoint and rejects larger magnitudes and nonfinite encodings. Below it the
unbiased exponent is at most 62, so left shifts are at most 10 and right
shifts stay in 1..52. The rounded unsigned magnitude is compared to MAX plus
the negative-sign allowance before any signed narrowing. Minimum results
are constructed directly, avoiding out-of-range signed casts or negation of
minimum. Native destination ranges are checked at compilation: signed32/64
long and signed64 long long. Float inputs below half become integer zero;
other finite inputs are normal and widen by integer field mapping. Raw
nonfinite payloads reach invalid dispatch without floating conversion.

The independent generator compares exact Fraction ties-away rounding with
pinned MPFR rint_round, then classifies both signed32 and signed64 ranges.
Fixed controls include half neighbors, post-round signed32 boundaries and
signed64 endpoint neighbors. Full raw datasets carry both width answers and
invalid classes; host unit tests select the actual destination. Common valid
signed32 subsets permit architecture-independent function hashes without
pretending native long boundary results are identical on ILP32 and LP64.
Separate expected native-width probe hashes come from the oracle outputs.
The probe checks every full-row public result under nearest and a selected
raw/boundary subset across modes/incoming flags. Complete-payload SHA256,
LF attributes, fresh metadata/population/path controls and output/checksum
negative controls protect that evidence. Atomic file publication checks
injected write/replace failures, previous contents/modes and temporary cleanup.

Compiler-width-gated mutation checks exercise native signed32 range equality
and sign allowance where long is 32 bits; LP64 runs explicitly skip those
observationally equivalent changes. Dedicated ILP32 emulated controls cover
the two defects. Full validation and measured performance are in the progress
log. Benchmark input/result/range checks precede timing; flag handling and
floating timestamp conversion stay outside timed calls. Ratios include
indirect-call, loop, checksum and timestamp overhead.

## Binary32 unary arctangent

`gmath_atanf(x)` specializes the exact positive abscissa one while sharing
the unchanged Float kernel/helpers with `gmath_atan2f(x,1.0f)`. Unary raw
dispatch removes unused operand/quadrant work; below one the old divide by
one was exact, while above one the same reciprocal and half-pi reflection
remain. Apply the sign to the double before Float narrowing to preserve
directed-mode results. Raw NaNs, signed zeros and constants retain the same
handling. No existing binary kernel, table or polynomial changes. The public nearest numerical
contract is one Float ULP; the inherited conservative bound is 0.501457908 ULP.
The test's 0.51-ULP ceiling is a tighter regression guard for this implementation,
not a general correct-rounding claim or a stronger public API requirement.

For magnitudes below 2^-30, the exact quotient is already a Float. The cubic
arctangent correction is too small to change nearest Float bits, so the result
is the original input in every mode. Every nonzero valid angle requires IX;
UF applies exactly to subnormal inputs, with minimum normal requiring IX only.
Infinities return signed nearest pi/2 with IX. Signaling NaNs canonicalize with
invalid; quiet NaNs canonicalize without invalid. Signed zeros remain exact.
Mode, errno and incoming flags are preserved. General directed accuracy is
not promised.

The dedicated corpus uses directed MPFR at 1,200 bits (escalating to 2,400) and independent
mpmath at 1,240 bits (escalating to 2,440) through the shared independent atan2 evaluator
with exact abscissa one. Direct MPFR unary atan controls check that identity.
The population covers every input binade, tiny/direct/table/reciprocal seams,
four stratified inverse-midpoint branches, the last sixteen output midpoint
cells below pi/2 and random raw words. At least 300 distinct inverse candidates
per branch and 40 near the endpoint are required. Complete-payload SHA256 and LF
attributes protect committed references. Atomic publication tests inject
first/middle/last failures and check destination/permission preservation and
temporary cleanup. Fresh selection verifies requested metadata, row count and
path with a disposable empty-directory counterfactual.

Result-only compatibility tools compare the specialized function to the old
binary path in accounted disjoint intervals. Native nearest scans cover all
signed finite encodings; sampled all-mode checks compare bits and complete
caller state separately. A result scan does not establish independent accuracy
or exhaustive exception equivalence. The final normal IX force is retained;
its deletion alone has no observed witness in tested inputs, even though
visible normal-path IX loss is detected by a separate mutation.

For a performance baseline preserving prior compiler context, compile
`src/elementary/atan2.c` from revision
`a606f32d9428e5d5b4f866a101f644f9374d7f21` using matching `LIB_CFLAGS` and
include flags. Use objcopy to rename its three public versioned symbols
(`gmath_atan2`, `gmath_atan2f`, `gmath_atanf`) to separate baseline names,
leaving local helpers, code and intra-module references intact. Link this
object beside the current archive with `tools/bench-atanf.c`, defining
`GMATH_ATANF_BASELINE` to the renamed unary symbol. The comparison probe accepts
the same symbol through `GMATH_ATANF_REFERENCE`. Without these macros, tools
use the old wrapper body/current binary kernel; benchmark output explicitly
identifies this different baseline. Inputs are checked before timing and
reused across exception states; flag queries occur before the start timestamp.

Validation and paired performance results are recorded in the progress log.
Benchmark clean/UF-IX states are set before each timed batch; the reported
ratios include indirect calls, loop and checksum work. They do not measure
per-call first-exception costs or establish an application speedup.

## Binary32 two-argument arctangent

`gmath_atan2f(y,x)` has a one-Float-ULP numerical contract under nearest
rounding. Any signaling NaN produces canonical NaN with invalid; other NaNs
canonicalize without invalid. Signed-zero angles are exact for zero y with
nonnegative x (including +0/+infinity), and for finite y with +infinity x.
All other axis, infinite and equal-magnitude angles return nearest Float
constants ±pi, ±pi/2, ±pi/4 or ±3pi/4 and require IX. Every other mathematically
nonzero angle requires IX, including tiny angles rounded to signed zero.
Tiny positive-x ratios use true nearest results in every mode, with UF only
when the rounded magnitude is zero/subnormal (tininess after rounding).
Other valid results are normal. errno, mode and incoming flags are preserved;
no finite valid input raises invalid, divide-by-zero or overflow. General
directed numerical/errno semantics remain outside this contract.

A dedicated short kernel shares the existing immutable arctangent table.
Integer widening preserves raw Float values without denormal conversions.
For q=min(abs(y),abs(x))/max(abs(y),abs(x)), direct double division gives q<=1
in every mode. Below 1/8, use the true odd Taylor series through q^9 with
coefficients -1/3, +1/5, -1/7 and +1/9. Above that threshold, select F=j/64
and evaluate atan(F)hi+lo plus G1*beta+...+G4*beta^4, beta=q-F, using four
existing Taylor coefficients. Reflection with pi/2 and pi and the ordinate's
sign reconstructs the quadrant. The established double kernel, fitted direct
polynomial and tables keep their existing expressions and results.

Under nearest rounding |beta|<=1/128. The omitted table tail is bounded by
R^5/(5*(1-R)); its maximum Float-ULP contribution is about 0.000787402 because
atan(1/8) has spacing 2^-27. The direct tail is at most q^11/11. Using
atan(q)>=q/(1+q^2) accounts for true-angle binade crossings and bounds its
Float-ULP contribution by 65/45056, about 0.001442649. A conservative 2^-16
Float-ULP allowance covers ordinary double rounding/constants/reflection.
Together with final Float rounding the bound is below 0.501457908 ULP,
within the 0.51 regression cap and one-ULP public contract. Directed modes
keep j<=64 and |beta|<=1/64; the existing table has 128 rows. General
intermediates remain normal doubles or exact zeros, and the returned angles
are normal Floats, so no incidental UF/OF can arise.

For positive finite x and ratio r=abs(y)/x<2^-30, atan(r) is strictly below r
by less than 2^-36 Float ULP. Normalized Float operands have at most 24
significant bits. A rational ratio that is not a Float midpoint is separated
from it by more than 2^-25 Float ULP; the same bound, or a conservative 2^-26,
holds near the subnormal grid. Division error is at most 2^-29 Float ULP.
Therefore the double quotient lies on a Float midpoint exactly when the
rational ratio does. Integer nearest packing chooses the lower magnitude at
those exact midpoint ties, preserving the true atan rounding. Quotients below
half the minimum subnormal become signed zero. This avoids changing tiny
result classes through ordinary double-to-Float tie-even narrowing.

Examples (y,x) include (1,0x40000000)->0 and
(3,0x40000000)->1 in raw Float words. Pair (0x00ffffff,0x40000000) rounds to
maximum subnormal 0x007fffff, requiring UF/IX; the quotient alone is the exact
midpoint below minimum normal. Pair (1,1.0f) returns minimum subnormal with
UF/IX although its stored signed-error word rounds to negative zero. The
loader independently certifies tiny targets and error directions, including
±0 error fields, and never infers mathematical exactness from a zero error word.

References use directed MPFR1200 atan2 and independent mpmath1240, escalating
precision when necessary. Special nonzero angles retain their actual signed
pi rounding errors. The committed population has 35,309 pairs; a larger
seed 1793115000/count100000 population has 229,222. All pass a conservative
closed-cell maximum of 0.50000003 ULP at the half-minimum-subnormal case.
That sampled bound does not establish correct rounding for the general kernel.
Complete-payload SHA256, LF attributes, atomic permission-preserving publication
and fresh seed/count/population/path guards protect reference integrity.
The source-linked certificate checks all 128 table rows, constants, numerical
bounds, mode-safe indices and 2,378 tiny pairs across four modes. Source and
independent table coefficient drift controls fail as intended.

```sh
python3 tools/oracle/oracle.py budget-atan2f
python3 tools/oracle/oracle.py atan2f --out build/linux/atan2f-soak --seed 1793115000 --count 100000
GMATH_ATAN2F_CORPUS_DIR=build/linux/atan2f-soak build/linux/release/apps/testAtan2f --gtest_brief=1
```

The 768-record raw hash 31f05aa5b9fb24ed covers nearest/no-incoming result
bits and normalized flags; 21,504 calls separately assert all-mode/incoming
state. Specials/equal magnitudes/tiny branches have fixed all-mode bits;
other directed results are checked for valid class, sign and quadrant.

Paired scalar timings on x86-64 Linux/GCC14.2/glibc2.41 use nearest/default
fenv, CPU0 affinity, 4,096 identical pairs and 200 alternating trials with
integer checksums. Median gmath/libm ratios are about 1.15 common, 0.81 table,
0.69 direct, 0.97 tiny, 1.14 subnormal inputs, 1.35 wide and 1.03 quadrant
sets. Some ranges are faster; common and wide ranges remain slower, so no
overall speed win is claimed. The release executable uses C17, -O2, strict
aliasing, -ffp-contract=off and -fno-math-errno with indirect Float calls.

```sh
make CC=cc CXX=g++ PREFIX="$DEPENDENCY_PREFIX" build/linux/release/apps/tools/bench-atan2f
taskset -c 0 build/linux/release/apps/tools/bench-atan2f 200
```

## Binary32 hypotenuse

`gmath_hypotf` returns correctly rounded nearest/ties-even bits independently
of the current rounding mode. Either signaling NaN yields canonical NaN with
invalid; otherwise infinity dominates quiet NaNs, and remaining quiet NaNs
canonicalize without invalid. Input signs are ignored. Zero pairs give +0;
one zero returns the other magnitude exactly. Exact finite hypotenuses raise
no new flags. Other finite results require IX, adding UF only for an inexact
rounded-subnormal result (tininess after rounding). Rounded overflow returns
infinity with OF/IX in every mode. errno, mode and incoming flags survive.
These deterministic bits do not implement directed libm numerical semantics.
The double hypot in the same file was left unchanged by this work; it has
since become correctly rounded (`hypot` above), which changed no Float result.

Each finite nonzero operand is normalized in integer bits to M*2^k with
2^23<=M<2^24. Sort a>=b and let d=ka-kb. For d>=13, the increment over a in
ULPs is strictly less than Mb^2/(2*Ma)*2^-26<1/4; return a with IX (and UF
if the rounded a is subnormal). For d<=12, form the exact integer
S=(Ma^2<<(2*d))+Mb^2 in a high32/low64 pair. It fits 96 bits without int128.
With L=bitlen(S), t=max(floor((L-1)/2)-23,-149-kb) is nonnegative and at most
23. T=floor(S/2^(2*t)) has fewer than 49 bits, and q=floor(sqrt(T)) is the
integer part of the Float significand/grid coordinate.

Round q by comparing 4*S with (2*q+1)^2*2^(2*t). For t=0 the comparison fits
in 64 bits. Otherwise compare S>>(2*t-2), which fits 50 bits, with (2*q+1)^2;
low sticky bits distinguish strict inequality from an exact midpoint. Midpoints
choose even q. Integer packing handles normal/subnormal carry and overflow;
S==rounded_q^2*2^(2*t) identifies exactly representable finite results.
No arithmetic narrowing can accidentally choose another mode's result or
raise an incorrect boundary exception.

Portable builds obtain q with 24 radix-four integer steps. Where native double
sqrt is available, integer T is constructed exactly as (2^52+T)-2^52 and its
root is floored from raw bits. A noninteger root is at least 2^-25 from an
integer boundary, compared with Double spacing at most 2^-29 below 2^24;
flooring therefore agrees in every mode. An exact Float result implies T is
a perfect square, so this estimate cannot spuriously raise IX for an exact case.

Native builds also admit an inexpensive approximation before the integer
fallback. Integer bit widening avoids denormal Float conversions; both operand
squares are exact normal doubles. One positive sum and native sqrt have
all-mode relative error below 4*2^-53, under eight Double ULPs across
binade boundaries. Reject a band
of 32 Double ULPs around every Float midpoint, then pack nearest bits from the
estimate in integers. Exact Float roots make every preceding operation exact.
An ignored Float narrowing inside the closed [FLT_MIN,FLT_MAX] range supplies
IX for exact-Double/non-Float roots without incidental UF/OF. Nearest normal
results straddling those mathematical boundaries force IX separately. Tiny
accepted results use independent raw-subnormal integer squares to decide UF;
overflow forces OF/IX. Any rejected midpoint-band result is necessarily inexact,
so prior approximation IX is appropriate before the exact fallback.

Important independently certified cases include subnormal (3,4)->5 without
flags, (1,1)->1 with UF/IX, (0x007fffff,0x00000fff)->minimum normal with IX
and no UF, and overflow midpoint (0x7f6eccf8,0x7eb8807f), which ties to infinity.
The finite tie (0x4b7fffff,0x46000000) rounds downward to even; another finite
tie rounds upward. Inputs (49990000,9999) have exact double hypotenuse
49990001 but inexact Float result 49990000, exercising the IX narrowing.

References compute the exact dyadic squared sum before directed MPFR sqrt and
independent mpmath checking. Rational Float target/error rounding and full
closed error cells remain independent of implementation helpers. The strict
pair loader independently certifies nearest targets by comparing exact squared
midpoints using test-only wide integers; flags use exact squared equality,
including inexact cases whose tiny stored error rounds to zero. Atomic
publication, complete-payload SHA256 and LF attributes protect committed data.
The committed sample has 35,910 pairs; seed 1793111000/count 100000 produces
229,568. Both have a conservative closed-cell upper bound 0.50000003 ULP at
an exact finite tie. This small excess over 0.5 encloses the stored error's
rounding cell; exact squared-midpoint checks still require the correct target
bit pattern, including tie parity. Tiny stored errors may round to zero while
the true result remains inexact; flags are certified from squared equality.

The source-linked certificate binds the reviewed numerical model explicitly,
without claiming formal C verification. It checks 96-bit bounds, radix-four
and native floor rules, the gap shortcut, 6,254 independent integer midpoint
cases, and native admission under all four modes. Complete native flag modeling
is compared with independent target classifications. Five real-input deletion
controls detect missing early overflow, rounded overflow, subnormal UF, normal
narrowing IX and boundary-forced IX. The last uses
(0x7e0420f5,0x7f7ddc25): its exact double norm is FLT_MAX plus a quarter Float
ULP, so the normal-range narrowing is deliberately skipped, yet IX is required.
The 792-record raw hash ac3f7ac6b25d308d covers nearest/no-incoming result bits
and normalized flags; 22,176 calls assert all-mode/incoming state separately.

```sh
python3 tools/oracle/oracle.py budget-hypotf
python3 tools/oracle/oracle.py hypotf --out build/linux/hypotf-soak --seed 1793111000 --count 100000
GMATH_HYPOTF_CORPUS_DIR=build/linux/hypotf-soak build/linux/release/apps/testHypotf --gtest_brief=1
```

Paired scalar timings on x86-64 Linux/GCC14.2/glibc2.41 use nearest/default
fenv, CPU0 affinity, 4,096 identical input pairs and 200 alternating trials
with integer checksums. Same-binary new/integer-baseline median ratios are
0.47 common, 1.08 wide-gap, 0.70 subnormal, 0.78 exact triples, 0.79 normal
seams and 0.82 overflow neighbors. The admission improves common inputs about
2.1 times but slightly regresses the wide-gap sample. New/host-libm medians
remain 3.03, 1.34, 4.21, 3.08, 3.63 and 1.57 respectively in those ranges;
there is no overall speed-win claim. The release executable uses C17, -O2,
strict aliasing, -ffp-contract=off and -fno-math-errno, with indirect float
calls. Portable targets and application/vector workloads need separate timing.

```sh
make CC=cc CXX=g++ PREFIX="$DEPENDENCY_PREFIX" build/linux/release/apps/tools/bench-hypotf
taskset -c 0 build/linux/release/apps/tools/bench-hypotf 200
```

To reproduce the same-binary integer-baseline comparison, build the release
target above, then construct a private copy with only the native admission call
removed. Its bounded native integer-root estimate remains enabled, matching the
baseline measured here. Compile both implementations into one executable:

```sh
python3 - <<'PYBENCH'
from pathlib import Path
import subprocess
stage = Path('build/linux/hypotf-comparison')
stage.mkdir(parents=True, exist_ok=True)
source = Path('src/elementary/hypot.c').read_text()
marker = '#ifdef GMATH_HW_SQRT\n  uint32_t hf_fast_result;\n'
assert source.count(marker) == 1
start = source.index(marker)
end = source.index('#endif\n', start) + len('#endif\n')
baseline = source[:start] + source[end:]
baseline = baseline.replace('double gmath_hypot(', 'double hypot_double_integer_baseline(')
baseline = baseline.replace('float gmath_hypotf(', 'float hypotf_integer_baseline(')
(stage / 'baseline.c').write_text(baseline)
bench = Path('tools/bench-hypotf.c').read_text()
bench = bench.replace('static double sample(int host) {',
    'extern float hypotf_integer_baseline(float, float);\nstatic double sample(int host) {')
bench = bench.replace('host ? hypotf : gmath_hypotf',
    'host ? hypotf_integer_baseline : gmath_hypotf')
bench = bench.replace('gmath/libm', 'gmath/integer').replace('libm ns', 'integer ns')
(stage / 'bench.c').write_text(bench)
flags = ['cc', '-std=c17', '-O2', '-ffp-contract=off', '-fno-math-errno',
         '-fstrict-aliasing', '-fPIC', '-fvisibility=hidden', '-DGMATH_BUILD',
         '-Iinclude', '-Ibuild/linux/release/generated', '-Isrc/elementary']
for src, name in [('src/elementary/hypot.c', 'current'), (str(stage / 'baseline.c'), 'baseline'),
                  ('src/elementary/hypot_n.c', 'sum')]:
    subprocess.run(flags + ['-c', src, '-o', str(stage / (name + '.o'))], check=True)
subprocess.run(flags + [str(stage / 'bench.c'), str(stage / 'current.o'),
    str(stage / 'baseline.o'), str(stage / 'sum.o'), '-lm', '-o', str(stage / 'bench')], check=True)
PYBENCH
taskset -c 0 build/linux/hypotf-comparison/bench 200
```

## Binary32 base-ten logarithm

`gmath_log10f` reuses the unchanged natural float kernel and multiplies its
double result by the existing nearest double reciprocal of ln(10), before one
float narrowing. Raw NaN/domain/zero/infinity handling follows logf. Exactly
representable decimal powers 10^n, n=0..10, return the exact float integer n
without new exceptions in every mode; input one returns explicit positive
zero. All other positive finite inputs return nonzero normal values and require
inexact only. errno, mode and incoming flags are preserved; directed numerical
accuracy and full libm errno compatibility are outside this contract.

These eleven inputs are the complete set of exact finite float logarithms.
If dyadic x has rational log10(x)=p/q in lowest terms, x^q=10^p. Comparing
5-adic valuations forces q=1 and p>=0. Hence x must be a nonnegative integer
power of ten. Its exact binary32 representation requires 5^n to fit in 24
significant bits: 5^10=9765625 fits, whereas 5^11=48828125 needs 26 bits.
Raw integer dispatch occurs before floating arithmetic and returns 0..10
exactly, avoiding spurious inexact. The float nearest 10^11, raw 0x51ba43b7,
is actually 99999997952; its result rounds to 11 but its true logarithm is
inexact, so it still requires IX. Neighbors of all exact powers also require IX.

The inherited natural-log relative bound E is below 1.000862e-11.
Directed MPFR600 checking bounds the stored reciprocal's relative error by
u=2^-53. One double multiplication gives total relative error at most
(1+E)*(1+u)^2-1, and final float rounding gives a conservative bound below
0.500168 ULP (approximately 0.500167920492), retaining the one-ULP contract
and 0.51 regression cap. Inexact for nonswitch inputs follows from the
unchanged natural kernel. All intermediate values are zero or normal doubles;
nonzero float results range roughly from -44.86 to 38.54 and stay normal.
`tools/oracle/check_log10f_budget.py` reproduces the constant/budget and exact
power checks separately from the direct reference generator.

Independent references use direct directed MPFR log10 and mpmath, rational
binary32 target/error rounding and full closed error cells. Exact decimal
powers are independently certified with zero reference error. Inverse-output
midpoint candidates use bounded directed powers of ten and finite-input
interval checks. Atomic permission-preserving publication, complete-payload
SHA256 and LF attributes protect committed references; fresh selection proves
both the actual requested path and reported population. The committed sample
has 19,888 rows; seed 1793108500/count 100000 gives 310,331. Conservative
closed-error-cell maxima are 0.49999504 ULP at 0x401e7ffe and 0.49999852 ULP
at 0x3f0c3f2b respectively. Fresh inverse-midpoint sampling spans 30 useful
output binades (-24..5) with both signs and separated mantissa strata.
Four seeds each supply 120 distinct finite inverse candidates, 60 on either
side of one, and pass the direct-reference accuracy check. Committed generation
keeps its original random stream and remains byte-identical.

The pinned-oracle gate runs the budget checker, which explicitly validates the
modeled helper coefficients/evaluation order, table geometry and final base
conversion before certifying its bound. Staged coefficient and order drift
are rejected. This narrow applicability guard is not formal C verification.
The same fresh metadata/population/path checker serves the ordinary oracle
gate and mutation runner; stale seed/count/fresh flags and equal-size fallback
are rejected. Without the optional image, budget/fresh regeneration skips are
explicit while committed payload and numerical/state checks still run.

```sh
python3 tools/oracle/oracle.py budget-log10f
python3 tools/oracle/oracle.py log10f --out build/linux/log10f-soak --seed 1793108500 --count 100000
GMATH_LOG10F_CORPUS_DIR=build/linux/log10f-soak build/linux/release/apps/testLog10f --gtest_brief=1
```

The raw hash 9f54f46c0e8df029 covers 778 nearest/no-incoming result and
normalized-flag records; 21,784 calls separately assert errno, mode, incoming
flags, exact decimal results and ordinary result classes over all modes.

Paired scalar timing on x86-64 Linux/GCC14.2/glibc2.41 uses nearest/default
fenv, affinity to logical CPU0, 4,096 identical
inputs and 200 alternating pairs with integer checksums. Median gmath/libm
ratios across two samples are about 1.10 common, 1.21–1.27 wide, 0.70 near
one, 0.93–1.00 subnormal arguments, 1.03–1.50 exact decimal powers and
1.18–1.24 near rounded 10^11. Ordinary calls remain slower; exact-power timing
varies substantially. These measurements establish no overall speed advantage.

The release executable uses C17, -O2, strict aliasing, -ffp-contract=off and
-fno-math-errno, with indirect float calls and an integer checksum. Reproduce
with a dependency prefix appropriate to the local installation:

```sh
make CC=cc CXX=g++ PREFIX="$DEPENDENCY_PREFIX" build/linux/release/apps/tools/bench-log10f
taskset -c 0 build/linux/release/apps/tools/bench-log10f 200
```

## Binary32 natural logarithm

`gmath_logf` uses the existing 128-row logarithm table with a dedicated
five-term log1p polynomial. No previous function, table entry or result changes.
Raw classification precedes widening: quiet NaNs canonicalize without invalid,
signaling NaNs raise invalid, both zeros return negative infinity with divide
by zero, and negative finite values/negative infinity return canonical NaN with
invalid. Positive infinity passes through. Input one returns explicit positive
zero without exceptions in every mode. Every other positive finite input has
a finite nonzero normal output and raises inexact only. errno, rounding mode
and incoming flags are preserved; numerical accuracy assumes nearest rounding.

Positive binary32 subnormals widen exactly to normal binary64 values. The
24-bit significand times a 26-bit reciprocal fits exactly in binary64; Sterbenz
subtraction gives exact z=m*c-1. Across all rows |z|<2^-7, and nonzero |z|>=2^-49.
Rows 74/75 have c=1 and zero log splits, so inputs [255/256,129/128) avoid
cancellation near one. Otherwise, for exponent e=0, |ln(x)|>=1/256; for e!=0,
|ln(x)|>1/4. Table and ln2 split errors are each below 2^-90, independently
checked using directed MPFR600 and mpmath640.

With R=2^-7, u=2^-53 and gamma(n)=n*u/(1-n*u), the omitted series tail is
T=R^6/(6*(1-R)); a conservative evaluation allowance is P=gamma(16)*R/(1-R).
Near one, relative error is bounded by R^5*(1+R)/(6*(1-R)) plus
gamma(16)*(1+R)/(1-R). Outside that region with e=0, the bound is
256*(T+P+gamma(8)+2^-90). For e!=0 it is
4*(T+P+150*gamma(8)+150*2^-90). Their maximum is below 2^-36.
One final float rounding therefore stays below 0.500168 ULP, within the
one-ULP public contract and 0.51 regression cap. The reproducible constant/
endpoint/budget checker is `tools/oracle/check_logf_budget.py`; it reads only
this library's tables, separately from the direct reference generator.

Inexact is unavoidable without a synthetic force: the stored 1/5 coefficient
is odd 3602879701896397/2^54. For nonzero non-power-of-two z its product needs
more than 53 bits; for power-of-two z, the subsequent addition to -1/4 must
round. If z=0, dyadic normalization requires m=c=1, hence x is a binary power.
Except for the early-returned one, multiplication or reconstruction with the
93-significant-bit ln2 split must round. Intermediates are zero or normal
doubles; outputs are normal floats, so underflow/overflow cannot occur.

The committed directed reference population has 19,120 rows, protected by a
complete-payload SHA256 and LF attributes. A larger seed 1793107000/count 100000
sample has 309,591 rows; its conservative closed-error-cell maximum is
0.49999999 ULP at raw input 0x3f7ffffe. Signed error cells include the full
rounding interval, including negative outputs. Generation certifies direct
rational float target/error rounding with directed MPFR and independent
mpmath, publishes atomically, and preserves destination permissions. Tests
check per-row state, every exponent, table/half seams, inverse-output midpoints,
all 277 binary-power arguments, and actual fresh-corpus selection.

```sh
python3 tools/oracle/oracle.py logf --out build/linux/logf-soak --seed 1793107000 --count 100000
GMATH_LOGF_CORPUS_DIR=build/linux/logf-soak build/linux/release/apps/testLogf --gtest_brief=1
```

The raw probe hashes 668 nearest/no-incoming result/normalized-flag records
(`ea80c434fab18eaa`), and asserts errno/mode/flags/result class over 18,704
all-mode/incoming-state calls. A separate native near-one scan checks 524,288
public calls across four modes. Directed numerical accuracy is not promised.

Paired scalar timings use nearest/default fenv, one logical CPU, 4,096
identical inputs and 200 alternating pairs with integer checksums. Median
gmath/libm ratios are about 1.76 for common, wide and near-one inputs, 1.75
for table seams, 0.09 for subnormal arguments and 0.64 for binary-power
arguments. Ordinary calls remain slower; no overall speed win is established.

## Binary32 natural exponential

`gmath_expf` reuses the existing natural-exp core and 128-row table. Raw float
classification precedes widening, including NaNs, so quiet/signaling status
is preserved. Both zeros return 1; infinities return positive infinity/zero
without exceptions. Quiet NaNs canonicalize without invalid; signaling NaNs
raise invalid. Unlike exp2f, no nonzero finite input is exceptionless.

Directed MPFR600 log intervals, independent mpmath640 and directed-exp endpoint
checks certify the adjacent binary32 input brackets:

| boundary | last input below | first input above |
|---|---|---|
| nearest overflow, ln(2^128-2^103) | 0x42b17217 | 0x42b17218 |
| nearest zero, -150 ln2 | 0xc2cff1b5 | 0xc2cff1b4 |
| normal/subnormal, -126 ln2 | 0xc2aeac50 | 0xc2aeac4f |

The rounded-normal midpoint ln(2^-126-2^-150) has the same adjacent-input
bracket as the mathematical normal boundary. Thus the gaps at those input
words are much larger than double approximation error, and mathematical versus
rounded result-class ambiguity does not affect float inputs here. Threshold
self-checks reject touching/crossing intervals, verify negative-log endpoint
reversal, and remain in the published reference generator. Classified finite
overflow/zero tails return infinity/zero in every mode with OF/IX or UF/IX;
other directed numerical accuracy is not promised.

For |x|<=2^-26, `1+(double)x` rounds to 1 nearest, safely inside the true exp
rounding cell on both sides of one. Nonzero x must round in either the double
addition or final float narrowing; zeros remain exact. Other active inputs use
the existing natural-exp core expression-for-expression. Its scaling exponent
k lies in [-150,128], so power-of-two scaling stays normal/exact in double.
The existing one-double-ULP allowance contributes less than 2^-29 float ULP;
one float narrowing keeps the result within the one-ULP public target. No old
double expression, table entry or committed result changes.

Mandatory inexact follows independently from the reduction. Its stored
INV128ln2 equals the odd integer 3248660424278399 divided by 2^44. Every nonzero
active binary32 x has dyadic valuation at most 6 (|x|<104). The exact product
cannot be integral: either the multiply rounds, or its exact noninteger result
must round when added to the magic constant, whose ULP is one throughout this
range. Inexact is therefore unavoidable before reconstruction. A tiny final
float result additionally forces UF/IX, preserving the contract even if an
approximation could narrow exactly. errno, mode and incoming flags survive.

Pinned references use direct rational binary32 target/error rounding and full
closed error cells, with atomic publication and a complete-payload checksum.
The committed population has 27,228 rows; seed 1793104000/count 100000 produces
317,759 rows. The conservative error-cell maximum is 0.50000003 ULP at raw
0xb3000000 (-2^-25), below the 0.51 regression cap. Coverage includes every
input exponent, certified limits, tiny edges, integer neighbors, natural
reduction table/half seams and inverse-output midpoints. Required family
representatives protect fresh samples independently of their row count.

```sh
python3 tools/oracle/oracle.py expf --out build/linux/expf-soak --seed 1793104000 --count 100000
GMATH_EXPF_CORPUS_DIR=build/linux/expf-soak build/linux/release/apps/testExpf --gtest_brief=1
```

The 49-record raw probe covers all modes and zero/each/all incoming flags.
Its hash `749a5c4e7723dd5a` deliberately covers nearest/no-incoming result bits
and normalized exception flags; errno and mode are asserted separately on every
call. A native exhaustive active-subnormal scan covers 2,180,453 inputs per
mode, or 8,721,812 public/cast checks. Every public call and matching double
cast raises UF/IX. No exact-cast witness exists in this native scan, so deleting
only the conservative force has no demonstrated mutation witness. Actual UF
suppression is tested; no synthetic helper-only case is claimed as public
coverage. Unit tests replay the same random inputs in every mode, assert state
at every corpus row and cutoff, and check nearest ordering at table/half seams.

Paired scalar timing on an x86-64/GCC14.2/glibc2.41 host uses one logical CPU,
default fenv/nearest, 4,096 identical inputs and 200 alternating pairs, with an
integer result checksum. Median gmath/libm ratios are about 2.01 common and
wide ranges, 1.12 near overflow, 1.04 subnormal results, 0.69 tiny inputs and
1.78 reduction landmarks. Normal calls remain slower; subnormal results are
near parity and tiny inputs are faster in this sample. These measurements
include call/loop/checksum overhead and establish no overall speed advantage.

```sh
make CC=cc CXX=g++ PREFIX="$DEPENDENCY_PREFIX" build/linux/release/apps/tools/bench-expf
taskset -c 0 build/linux/release/apps/tools/bench-expf 200
```

## Binary32 base-two exponential

`gmath_exp2f` reuses the existing 128-row double exponential table and polynomial,
with exact base-two reduction on the 1/128 grid. Classification uses raw float
words before widening: zeros give 1, infinities give positive infinity/zero,
NaNs give the canonical float quiet NaN and only signaling NaNs raise invalid.
The finite tails x>=128 and x<=-150 force overflow/inexact and underflow/inexact,
respectively. The latter is the nearest tie to zero. These classified return
values are fixed; directed numerical accuracy is not promised.

For |x|<=2^-26, `1+(double)x` rounds to 1 at the final float conversion. On the
negative side the true difference from 1 is less than 2^-26, safely below the
2^-25 half-spacing below1; the positive side has an even wider half-cell.
For nonzero x, either the double addition or float narrowing is inexact. This
path avoids tiny residual products while preserving exact zeros.

In the active range (-150,128), the table index and residual use the exact
1/128 reduction already described for exp2. Every integer exponent from -149
through 127 packs the exact float power directly, including subnormals, before
any narrowing. The preceding reduction arithmetic is exact for these inputs
in every mode. Other reconstructed values are scaled by a normal double power
of two (k in [-150,128]); this scaling is exact and cannot underflow/overflow
in double. One final narrowing provides float rounding. The double kernel's
one-ULP reserve contributes at most 2^-29 of a float ULP, including the float
subnormal grid. Binade-crossing intermediates round to the boundary, preserving
this margin. The nearest float input below 128 is sufficiently far below the
true overflow threshold to stay finite; below -126 the next float input is far
enough below the output's normal boundary to be tiny in every mode.

Noninteger binary-rational exponents have inexact powers. The evaluation also
necessarily signals inexact: if the nonzero residual's two ln2-split products
were exact, their sum could not fit 53 bits (the exact split sum has 93 normalized
significant bits). If the residual is zero but the table index is nonzero,
the table high/low sum has 103–112 significant bits over all 127 such rows.
Thus that sum rounds. Inexact subnormal outputs explicitly force underflow
as well, even if a rounded double approximation could narrow exactly. errno,
mode and incoming flags survive; noninteger normal outputs require inexact
without underflow. No old double expression, table entry or result hash changes.

Independent directed MPFR600 bounds certify direct rational binary32 target
and signed error words; mpmath640 agrees, with precision escalation rather
than uncertain boundary acceptance. Exact powers and tails use rational or
analytic certificates. The committed corpus has 26,220 rows, including all input
exponents, integer/tiny/range and table/half-table neighbors, plus inverse-output
midpoint witnesses. A larger seed 1793099800/count 100000 run has 316,779 rows.
The reference/error-word center maximum is 0.5 ULP at -150; the full closed error
cell yields a conservative measured bound 0.50000003 ULP, below the 0.51 regression
cap. Regenerate and run the larger sample with:

```sh
python3 tools/oracle/oracle.py exp2f --out build/linux/exp2f-soak --seed 1793099800 --count 100000
GMATH_EXP2F_CORPUS_DIR=build/linux/exp2f-soak build/linux/release/apps/testExp2f --gtest_brief=1
```

The complete committed reference payload has a mandatory SHA256 integrity gate,
including when the optional pinned image is absent. It protects result/error
columns separately from the 47-function implementation-output hashes. Checkout
attributes preserve these pinned bytes as LF. The generator publishes through
a same-directory temporary file and atomically replaces only after certification;
a planted mid-generation failure proves the old destination survives unchanged.
The loader checks exact integer rows, committed metadata, essential coverage,
format/provenance, counts, uniqueness and exact widened float representations.

The raw probe covers 320 deduplicated special/boundary/tiny and all 277 exact
integer-power inputs, all four modes and zero/each/all incoming flags. Its
nearest result/normalized-flags hash is `3f2e40512d03e766`. Directed numerical
bits remain outside the contract. A native exhaustive scan of 1,703,912
noninteger inputs in(-150,-126) per mode executes 6,815,648 public/cast checks:
all raise underflow/inexact, and no exact-narrowing witness was found. Therefore
force-only deletion sensitivity remains unverified; mutation testing suppresses
genuine observed underflow instead of claiming artificial coverage.

Paired scalar timing on an x86-64/GCC14.2/glibc2.41 host uses one logical CPU,
default fenv/nearest, 4,096 inputs and 200 alternating identical-input pairs.
An integer result checksum avoids timing subnormal-to-double conversion in the
measurement loop. Median gmath/libm ratios are about 1.99 common [-10,10], 1.98
wide [-125,127], 1.90 near overflow, 1.01 subnormal results, 0.78 tiny inputs and 1.17
exact integer powers. These include call/loop/checksum overhead: normal ranges
remain slower, subnormal results are near parity and tiny inputs are faster in
this sample. There is no overall performance-win claim.

```sh
make CC=cc CXX=g++ PREFIX="$DEPENDENCY_PREFIX" build/linux/release/apps/tools/bench-exp2f
taskset -c 0 build/linux/release/apps/tools/bench-exp2f 200
```

## Real cube root: correctly rounded

`gmath_cbrt` uses a seed and a second-order Newton correction derived directly
from the binomial series and cube identity, and decides the rounding exactly. Normalize |x|=m*2^e with 1<=m<2 entirely
in integer bits, including subnormals. Write e=3q+r with 0<=r<3; the normalized
problem is a=m*2^r in [1,8). Its root is in [1,2), so final scaling by 2^q is
exact and always normal (the smallest result is 2^-358). Restore the input sign
after this scaling. No floating operation acts on the original subnormal input.

For one of 64 midpoint values mj=1+(j+1/2)/64, let s=(m-mj)/mj. The
subtraction is exact, |s|<=1/128, and the reciprocal and cube-root midpoint
constants have independently agreed nearest binary64 values from MPFR and
mpmath. The seed is

```
y = cbrt(mj) * (1 + s*(1/3 + s*(-1/9 + s*5/81))) * 2^(r/3).
```

Let u=2^-53. The exact fourth derivative remainder is bounded by
(10/243)*(1-1/128)^(-4)*(1/128)^4, below 1.6e-10 relative. The midpoint subtraction
is exact. Reciprocal rounding and its multiplication perturb s by at most
3*u/128. Bounding each nested polynomial operation and coefficient rounding,
then the root/factor constants and two final products, by 16*u relative is a
conservative allowance. Together these leave the relative seed error
|delta|<2^-32, including all rounded operations.

The result is correctly rounded: the double nearest to the cube root, ties to
even, for every argument, the same bits on every target. Three steps decide it.

**Exact cubes.** Writing |x| = n 2^(3(q-18)) with n = (2^52 + fraction) 2^(r+2) an
integer below 2^57, the root is a double exactly when n = c^3. With n = 2^z o, o odd,
that needs 3 | z and o the cube of an odd c' < 2^18. Cubing permutes the odd residues
modulo a power of two, so the only candidate is o^(1/3) modulo 2^18: w = o^-1/3 starts
as o^5 (right modulo 2^6, since o^16 = 1 modulo 64), two Newton steps
w (4 - o w^3)/3 in 32-bit integers double its bits to 24, and c' = o w^2. The candidate
is cubed and compared. An exact cube, 2^(3q) included, returns its root with no
exception; every other argument raises inexact.

**Fast path.** A compensated square y*y and product (y*y)*y give the residual
rho = a - y^3 (a - high is exact by Sterbenz) within 3u^2 y^3 and u|rho|. With
D = z - y, |D| <= 2^-32 z, rho/(3y^2) = D + D^2/y + D^3/(3y^2); t, that quotient,
computed with one reciprocal, is within u^2 y + 5u|D|, and the root is returned as the
pair y + d, d = t - t^2/y (the second-order Newton term), whose truncation leaves
(5/3)D^3/y^2. In all the pair is within u^2 z + 6u|D| + 2^-95 z, below 2^-82.3 z. The pair
is not normalized; `gmath_cr_test`'s sums d -+ e then round by up to 2^-84 z, for
2^-81.9 z. The bound used is 2^-80 z, more than twice that. Over 200,000 random
arguments spread over the exponents the worst error is 0.060 of the bound, and none
was left undecided; the rate expected from the bound is about one argument in 2^27.

**Exact decision.** When the test does not decide, the root lies within the bound of the
midpoint between the lower candidate z = k 2^-52 and the double after it, and the
result is the upper one exactly when a > (T 2^-53)^3, T = 2k + 1. T is odd and has 54
bits, so T^3 is odd and has at least 160 significant bits, while a has 53: a and the
cube of a midpoint are never equal, so no cube root of a double is a tie, and the
comparison, exact in 256 bits (`remaining_mp.h`), decides every argument. The upper
candidate can be 2, for an a next to 8; the bits' carry into the exponent gives it.

Every working value is normalized and far from the exponent limits; the final scaling
by 2^q is exact and normal. Signed zeros and infinities return unchanged; NaNs
canonicalize and signaling NaNs raise invalid; no finite argument raises invalid,
divide-by-zero, overflow or underflow. errno, incoming flags and rounding mode remain
unchanged; correct rounding assumes round-to-nearest.

**Special values** are those of C99 Annex F, section F.9.4.1. ECMA-262 17th edition,
clause 21.3.2.9, gives the same values for `Math.cbrt`: every zero, infinity and NaN
argument returned as itself. The two differ in nothing but the exceptions, which
ECMAScript has no way to see. A NaN result is `0x7ff8000000000000`.

The reference generator independently rounds MPFR600 and mpmath640 values,
then certifies both the binary64 root and binary32 signed-error word using
exact rational cube comparisons at their neighboring rounding midpoints.
The true root ULP comes independently from floor(input_exponent/3). Ties use
even parity; exact cubes require zero error. Seed/factor roots also have exact
rounding-cell certificates, and the generated header must reproduce byte for
byte. A certificate disagreement fails generation rather than accepting an
uncertain answer.

The committed corpus has 21,391 inputs: the random population over the exponents,
subnormals and extremes, every exact cube c^3 2^(3q) of an odd c below 256 at several
exponents with its two neighbors, and the arguments whose roots lie nearest a midpoint
(found by a modular construction in the generator: a midpoint T 2^-53 whose cube is
within a small integer of a multiple of the argument grid). `testCbrt` and
`testCorrect_rounding_roots` require every result bit for bit, through the function and
through the fast path and the exact decision separately; the latter holds the fast path
to half its bound against the exact decision, requires the hardest corpus arguments to
reach the exact decision, and checks every exact cube of a double. A fresh sample with
another seed must match as well:

```sh
python3 tools/oracle/oracle.py cbrt --out build/linux/cbrt-certified-soak --seed 1793071801 --count 100000
GMATH_CBRT_CORPUS_DIR=build/linux/cbrt-certified-soak build/linux/release/apps/testCbrt --gtest_brief=1
```

**Cost.** On a desktop x86-64 host, GCC 14.2, glibc 2.41, `-O2 -ffp-contract=off`, one
core pinned, the best of 300 repeats over 4,096 arguments (a machine that was not idle),
ns per call including the loop and an indirect call: the one-ulp code this replaced, this,
and the host's libm.

| arguments | one-ulp | correctly rounded | libm |
| --- | --- | --- | --- |
| [1, 8] | 8.6 | 12.4 | 8.8 |
| spread over the exponents | 10.3 | 14.9 | 9.2 |
| subnormal | 29.3 | 17.7 | 58.1 |
| integer cubes `n^3`, `n <= 200` | 8.6 | 7.1 | 9.0 |
| `2^(3q)` | 2.0 | 2.0 | 9.2 |

The fast path's reciprocal and second-order term cost about four nanoseconds over the old
correction; exact cubes are now recognized before it. Reproduce the comparison with
libm with:

```sh
make CC=cc CXX=g++ PREFIX="$DEPENDENCY_PREFIX" build/linux/release/apps/tools/bench-cbrt
cc --version
taskset -c 0 build/linux/release/apps/tools/bench-cbrt 200
```

## Binary32 basic operations

`floatbasic.c` derives floor/ceil/trunc/round/rint from the binary32 encoding.
Magnitudes at least `2^23` are already integers. Below `1`, explicit comparisons
with `0`/`0.5` choose signed zero or signed one. In the remaining range, exponent e
identifies `23-e` fractional bits: removing them truncates exactly; incrementing
the remaining magnitude by its integer unit implements floor/ceil and the
halfway rules. Every possible resulting integer is exactly representable as a
float. No finite floating arithmetic is needed; even subnormal inputs are
handled as integer bits. `rintf` uses ties to even independently of host mode,
as the double API does; `roundf` uses ties away from zero.

`fabsf` clears the sign and `copysignf` copies only y's sign bit. A NaN x
returns the fixed float NaN `0x7fc00000`, raising invalid only for signaling x.
A NaN y, including a signaling one, contributes its sign without arithmetic or
an exception. These seven APIs raise no other exceptions and preserve errno,
incoming flags and mode.

`sqrtf` exactly widens its float input to the existing correctly rounded double
square root and narrows once. This does not suffer double rounding. Normalize
a positive input to a in [1,4), on a grid no finer than `2^-23`, with the root in
[1,2). A binary32 root midpoint z has odd numerator times `2^-24`, so z² has odd
numerator on the `2^-48` grid and cannot equal a. Hence |a-z²|>=2^-48; dividing
by sqrt(a)+z<4 gives |sqrt(a)-z|>2^-50. Double sqrt rounding contributes at
most `2^-53` in the normalized range, safely below that separation, so its result
and the true root lie on the same side of every float midpoint. Scaling is
exact; every positive finite float root is normal, from sqrt(2^-149) upward.
Float NaN inputs are classified before widening or entering the double NaN
path. This prevents the extra invalid observed for quiet float NaNs on SPARC64.
NaN results from negative arguments are explicitly packed into canonical float
bits after the double kernel, so cross-format NaN sign/payload conversion
cannot vary them.

Signed zeros and positive infinity survive; negative inputs give canonical NaN
with invalid. Other NaNs canonicalize, signaling NaNs raise invalid. Positive
finite calls may raise inexact even for exact roots because the portable double
kernel's intermediate arithmetic can be inexact; no overflow, underflow or
divide-by-zero occurs. Numerical accuracy assumes nearest; state preservation is
checked under all modes.

The eight committed corpora use exactly widened input/result words for the
existing hash probe. Fraction integer arithmetic and pinned MPFR rint modes
independently agree for rounding; sqrt results are rounded directly in MPFR24
and certified against exact rational squares of their binary32 rounding-cell
midpoints. Raw signaling float NaNs are unit cases because widening quiets
them. Tests also require exact metadata counts, unique inputs/pairs, valid
minimum-size overrides, raw special bits, each/all incoming flags and errno.

The committed sample contains 8,268 rows for each unary function and 8,324 for
copysignf (66,200 total). A larger exact-reference run covers 105,063 rows per
unary function and 105,119 copy pairs (840,560 total). Reproduce it from the
math directory with:

```sh
python3 tools/oracle/oracle.py floatbasic --out build/linux/floatbasic-soak --seed 1793073359 --count 100000
GMATH_FLOATBASIC_CORPUS_DIR=build/linux/floatbasic-soak build/linux/release/apps/testFloatbasic --gtest_brief=1
```

Fresh references also run against the forced portable sqrt control. Mutation
checks reject neighboring-ULP sqrt errors, rounding/tie/sign/NaN defects, state
changes, malformed corpus representations/metadata and corrupted or omitted
supplemental hashes. Five oracle plants exercise independent result checks
and the exact sqrt rounding-cell certificate.

`tools/probe-floatbasic-special.c` supplies a gtest-free raw-binary32 contract
probe for cross compilation. It uses caller-local memcpy construction so a
float-returning helper cannot quiet a signaling input in an ABI return
register. All modes and zero/each/all incoming flags are checked, with a
stable 450-record nearest/no-seed hash over result bits and normalized flags.
Only sqrt's permitted positive-finite inexact is omitted from that hash; all
other disallowed flags remain failures. Native and portable controls print
`38d1ec61ca148585`. Raw caller construction was also checked at both `-O0` and `-O2` on all six
emulated targets below, with no x87 input loads in the i686 `-O0` probe.

GCC14.2 cross builds under QEMU10.0.13 pass both default and forced-portable
raw probes on i686, AArch64, s390x, PowerPC64, PowerPC32 and SPARC64 Linux.
On those six emulated targets, all 43 committed per-function result hashes,
including prior supplemental functions, also match in both variants. These
are emulated probe executions, not full GoogleTest runs or physical-host tests.
The suite's automatic cross gate still compares only its legacy aggregate;
adding supplemental/raw checks to that pipeline remains separate integration.
A minimal raw-probe cross build from the math directory is:

```sh
make libver-gen PREFIX="$DEPENDENCY_PREFIX"
"$CROSS_CC" -std=c17 -O2 -ffp-contract=off -DGMATH_BUILD $TARGET_FLAGS \
  -Iinclude -Ibuild/linux/release/generated tools/probe-floatbasic-special.c \
  src/elementary/floatbasic.c -lm -o probe-floatbasic-special
"$EMULATOR" -L "$SYSROOT" ./probe-floatbasic-special
```

Use `-msse2 -mfpmath=sse` for i686 and add `-DGMATH_SQRT_PORTABLE` for its
portable control. The corresponding numeric hash executable is built from
`tools/corpus-hash.c` plus all elementary/decimal C sources; run it through
`tools/check-corpus-hash.sh` with a target-runner wrapper to enforce every
committed function entry. No suite or consumer source change is required to
run these math-only probes.

On the measured x86-64/GCC14.2/glibc2.41 host, 200 alternating pairs pinned
to one core put common floorf/ceilf around 1.2–1.3 times host libm and rintf
around 1.5 times; several small-input rounding paths remain slower. Sign
operations are approximately tied. sqrtf is approximately tied or modestly
faster for normal arguments and much faster for subnormal arguments in this
input set (paired ratio about 0.06). Expressing rintf's halfway choice through
bit predicates removed a data-dependent branch in this compiler and improved
its measured common-input ratio from about 3.0 to 1.5. These are scalar calls
with loop/call overhead and do not establish an overall speed advantage.
Reproduce the measurements with:

```sh
make CC=cc CXX=g++ PREFIX="$DEPENDENCY_PREFIX" build/linux/release/apps/tools/bench-floatbasic
cc --version
taskset -c 0 build/linux/release/apps/tools/bench-floatbasic 200
```

## Binary32 trigonometric functions

`floattrig.c` classifies raw float specials before widening, avoiding signaling
status changes and target-specific double NaN paths. Sine/tangent zeros return
the original bits; cosine zeros return 1. Infinity and signaling NaNs raise
invalid with canonical float NaN; quiet NaNs only canonicalize. Nonzero
subnormal sine/tangent arguments return x with explicit underflow/inexact;
cosine returns 1 without underflow. A tiny narrowed result also forces the
underflow/inexact pair even when an intermediate lands exactly on the float
grid. errno, incoming flags and rounding mode survive; accuracy assumes nearest.

For |x|<=1, sine uses the alternating Taylor polynomial through x^11 and cosine
through x^12, with every operation in double and one final float narrowing.
The coefficients are factorial reciprocals derived directly, not fitted or
borrowed coefficients. The exact-series absolute truncation bounds are
|x|^13/13! and |x|^14/14!. Since sin(x)/x>=5/6 and cos(x)>=1/2 in this range,
the relative bounds are 6/(5*13!) and 2/14!, respectively. x*x is exact for a
binary32 input widened to double, including the smallest normal float. Horner
coefficients and operations, final product/addition and the tangent division
fit a conservative 256u relative allowance (u=2^-53). More explicitly, the
sine correction has four multiply/add levels and coefficient absolute sum
below 0.176; its coefficient+Horner error is bounded by gamma(9)*0.176<2u,
where gamma(k)=k*u/(1-k*u). The x*z and correction products plus the final
addition leave sine below 8u relative error, using sin(x)/x>=5/6. Cosine's
five levels have coefficient absolute sum below 0.544, giving
gamma(11)*0.544<7u. Its last multiplication/addition contribute less than 2u
absolute; division by cos(x)>=1/2 keeps its relative error below 32u. Thus the
subtraction in 1+z*p has no dangerous cancellation. Propagating 8u and 32u
through their ratio and one rounded division is below 64u; 256u is a deliberately
looser common bound, also covering interaction with truncation. All intermediate
products remain normal double values or exact zeros.

Tangent is the ratio of these sine/cosine polynomials; its relative truncation
bound is (Bs+Bc)/(1-Bc), below 2.16e-10. A normal float ULP is greater than
2^-24 times the result magnitude, and the subnormal grid is coarser. Adding
256u and final nearest rounding gives an error below 0.505 float ulp for all
three small paths. If the pre-rounded approximation crosses a float binade
boundary, its error is much smaller than half the neighboring spacing and it
still rounds to that boundary, so the bound remains valid there.

For |x|>=2^30, a private integer reducer uses the 24-bit significand M and unbiased
exponent e (0..127). Its 128-row table stores
C[e]=floor((((2/pi)*2^(e-23)) mod 4)*2^80), in three 32-bit limbs.
The 82-bit coefficient includes two quotient bits. Three 64-bit products
recover the low 80 fraction bits and quadrant of M*C[e]. The omitted constant
contributes less than M*2^-80<2^-56 phase units. Rounding the quotient and
complementing a negative residual are integer operations; a possible quotient
choice across a half boundary still represents the same continuous trig value.
The table generator certifies exact rational floors using directed MPFR pi
bounds with reciprocal endpoints reversed, then independently checks mpmath.

Residual magnitudes below 2^-12 decline before floating arithmetic. Otherwise
the top 53 residual bits form a double by integer packing; multiplication by
the nearest pi/2 gives r with |r|<0.786. The phase truncation contributes less
than 2^-44 relative error at the guard. Packing, multiplication and the rounded
pi/2 constant contribute less than 4u more. Sine's logarithmic sensitivity is
at most 6/5 on this interval; cosine's absolute derivative is below 1 and its
value is above 1/2. These bounds cover either quotient representation near a
half boundary. No intermediate is near double underflow or overflow.

The existing Taylor expressions evaluate the reduced sine/cosine, or their
ratio/reciprocal for tangent, with quadrant and input signs applied by integer
bits. Here z=r*r is rounded, unlike the exact square of an original binary32
input. An expanded sine term accumulates at most 17 rounding factors; cosine
at most 19, including coefficient rounding, the square, Horner multiplications
and additions, and final correction. Taking gamma(32)=32u/(1-32u) covers each.
For R=0.786, absolute term sums are bounded by the geometric majorants
1/(1-R^2/6) and 1/(1-R^2/2); alternating lower bounds for sin(r)/r and cos(r)
are 1-R^2/6 and 1-R^2/2. Consequently relative polynomial errors are bounded by

- sine: R^12/[13!*(1-R^2/6)]+gamma(32)/(1-R^2/6)^2 <9.959e-12;
- cosine: R^14/[14!*(1-R^2/2)]+gamma(32)/(1-R^2/2)^2 <5.776e-13.

The reduced argument's relative error is below 5.729e-14. Both trig functions
are 1-Lipschitz; dividing their absolute perturbations by those same lower
bounds adds less than 6.387e-14 to sine and 6.516e-14 to cosine. Combining
multiplicatively gives relative bounds S and C. The larger of
(1+S)/(1-C) and (1+C)/(1-S), multiplied by 1+u for division, bounds both tangent
and reciprocal tangent. All estimates are below 1.067e-11<2^-36. The generator
checks these inequalities with exact rational arithmetic whenever the table
is regenerated, including a one-ULP reserve for the double functions.

A conservative rounding-cell gate takes a tentative normal float candidate,
constructs its exact adjacent midpoints in double (including binade boundaries),
and accepts only if the estimate is more than |estimate|*2^-34 from both.
The bound covers the reduced estimate error plus a reserve of one double ulp for the
double functions, which need half of it, with ample margin. Thus accepted results agree with the
previous double-path float rounding in nearest mode, including any previous
double-rounding choices. Near a midpoint or tiny phase the original double
function and final narrowing remain the fallback. The midpoint differences
are exact by Sterbenz; the midpoint sums are exact 25-bit significands.
Admitted outputs are normal floats, bounded away from zero and overflow;
tentative narrowing cannot introduce underflow/overflow or invalid exceptions.
Arguments below 2^30 retain the previous double path (or the small polynomial):
its moderate reduction is cheaper than this fixed-cost wide reduction.
All small-input expressions and committed result hashes remain unchanged.
Accuracy and bit agreement assume nearest mode; other modes retain the existing
state/exception contract. Native float overflow, if encountered by tangent's
fallback conversion, raises overflow/inexact.

Pinned MPFR directed lower/upper bounds certify both the binary32 result word
and signed-error word using direct rational nearest-even rounding. Independent
mpmath values must agree with the target/error words. Precision escalates from
600 to 1200/2400 bits rather than accepting uncertain rounding boundaries.
The true float ULP includes subnormal spacing and the error word's sign even
when its magnitude rounds to zero. Inputs cover every float exponent,
subnormal bit lengths, polynomial/reduction boundaries, neighbors of pi/2
multiples over the full range, small random arguments and inverse-generated
output midpoints. Raw signaling NaNs are tested separately because widening
would quiet them.

The committed float-trig population has 20,858 inputs per function (62,574
results). A larger reproducible run has 311,638 inputs per function, including
fixed witnesses from its earlier sample before witness pinning:

```sh
python3 tools/oracle/oracle.py floattrig --out build/linux/floattrig-soak-pinned --seed 1793093951 --count 100000
GMATH_FLOATTRIG_CORPUS_DIR=build/linux/floattrig-soak-pinned build/linux/release/apps/testFloattrig --gtest_brief=1
```

Measured maximum errors are about 0.502127 ulp for sine (raw input 0xbf7be41c),
0.500046 for cosine (0xbf7fee51), and 0.501626 for tangent (0xbf7707fe).
All six signed witnesses are fixed generator inputs. Tests retain a 0.51-ulp
regression bound and certify the entire error word's rounding cell against the
public one-ulp limit; the printed estimate alone is not used as proof. This
includes signed-zero error cells where subtraction from 1 would otherwise lose
a tiny uncertainty. Samples do not establish correct rounding.

The wide optimization also has a separate compatibility check against the
previous double path, distinct from the independent accuracy oracle. On a
native x86-64/GCC14.2 build, a broad-admission candidate exhaustively matched
all 2,147,483,646 signed finite binary32 inputs with |x|>1 for each of the three
functions. The final dispatch admits only the subset with |x|>=2^30 and uses
the old path for the rest. A deterministic million-input unit sample, fixed
public admission/tiny-phase/midpoint witnesses, and both signs of the threshold
run in the normal test suite. An optional expensive final-source exhaustive
unit run is available as:

```sh
GMATH_FLOATTRIG_EXHAUSTIVE=1 build/linux/release/apps/testFloattrig_reduce --gtest_filter=FloattrigReduce.PreservesWideResults
```

The separate wide probe compares 16,062 nearest result records and performs
449,736 state checks across all four rounding modes and zero, each and all
incoming flags. Its hash is `d421b27fcdee6bf0`. It covers all quadrants at every
wide exponent, threshold edges, actual tiny-phase/cell fallbacks and random
words. Numeric hashes, the old raw special hash and the new wide probe agree
on six emulated Linux architectures, with default and portable bit counting;
raw probes additionally pass at both -O0 and -O2. These checks cover sampled
cross-target values and state, not exhaustive cross-target execution.

A focused seam test checks monotonicity and derivative-bounded gaps around
both signs of 1. Raw probes include specials, subnormal edges, minimum normals
and neighbors of the polynomial/fallback boundary, with all modes and zero,
each and all incoming flags. Only nearest numerical accuracy is asserted;
other modes retain independent finite/nonzero/sign sanity and state checks.
Raw input construction uses caller-local memcpy, and reference arithmetic is
kept after the captured state snapshot. Numeric hashes and the 90-record raw
hash `cf4445bb45ccf775` match on native builds and QEMU i686, AArch64, s390x,
PowerPC64, PowerPC32 and SPARC64 Linux. Both default/portable builds pass; raw
probes run at both `-O0` and `-O2`. These are emulated probes, not full target test
suites or physical-host execution.

Tiny input underflow enforcement is mutation-tested. The generic final-result
underflow force currently has no known normal-input/cast-exact public witness
that would fail if the explicit force were removed. Directed sine of the
smallest normal does reach that branch, but its cast already raises the flags.
That branch's separate mutation sensitivity remains unverified; no artificial
helper-only test is represented as public-path coverage.

On the measured x86-64/GCC14.2/glibc2.41 host, 200 alternating same-input
pairs, pinned to one logical CPU with 4,096 inputs per range, compare the final
implementation directly against commit `226c322` in one executable. The old
three public names are renamed in a private translation unit; both versions
share the same unchanged double trig object and benchmark object. Build flags
are C17 -O2 -ffp-contract=off -fno-math-errno. The benchmark resets FE_DFL_ENV
before selecting nearest; a diagnostic confirms FTZ/DAZ remain clear.

| range | sine final/baseline | cosine | tangent |
|---|---:|---:|---:|
| signed [-1,1] | 1.06 | 0.98 | 1.00 |
| signed [-10,10] | 1.00 | 0.98 | 0.99 |
| moderate exponents | 1.00 | 0.98 | 0.99 |
| large exponents | 0.31 | 0.30 | 0.30 |
| subnormal inputs | 1.13 | 0.85 | 1.00 |

Ratios are paired medians, including loop/indirect-call overhead. Large inputs
improve about 3.2–3.3 times in this population. Tiny timing differences are
noisy: both versions' subnormal minima are about 2.7 ns despite their differing
median ratios. Small-angle sine retains some measured overhead. Testing the
adjacent binades gives final/baseline medians of 0.98/0.99/0.99 for exponent 29,
0.30/0.30/0.31 for exponent 30, and 0.29/0.28/0.31 for exponent 31. This supports
the activation threshold at 2^30, where the double reducer's cost increases.
A small-first dispatch avoids the extra wide-range comparison on |x|<=1;
its measured gain over the initial candidate is modest (0–3%).

In the exact large benchmark population, 3,773 of 4,096 inputs reach the new
reducer; it accepts 3,765/3,766/3,763 for sine/cosine/tangent. The remaining
8/7/10 eligible inputs retain the double fallback; 323 inputs are below the
activation threshold. Separate final/libm pairs measure large-range ratios of
2.34/2.35/1.74. The new reduction reduces the gap but remains slower than host
float libm there. Subnormal final/libm ratios are about 0.90/0.78/0.06 on this
run. These scalar observations establish no overall libm speed advantage;
application, vector and other-host performance remain unmeasured.

```sh
make CC=cc CXX=g++ PREFIX="$DEPENDENCY_PREFIX" build/linux/release/apps/tools/bench-floattrig
cc --version
taskset -c 0 build/linux/release/apps/tools/bench-floattrig 200
```

## Speed

`make bench` (`tools/bench-trig.c`, `tools/bench-elementary.c`): 4,096 arguments per
range, the best of 200 repeats, the host libm through a volatile pointer, one core
pinned, a warm-up first; each figure includes about 3 ns of loop and call
overhead, the same for both. Core 7 150U, GCC 16.2 in `ghoti-build:gcc16`, `-O2
-ffp-contract=off`, libm of that image, best of five runs; ratios mean something,
absolute figures move with the clock. `gmath` over libm (the story 4 specification has the ns):

| function | common ranges | worst-case range |
|---|---|---|
| `hypot` | 1.0 (similar magnitude), 1.05 | 1.2 (legs of independent size: the early exit is taken by chance); story 4 measured 1.15, 1.4 and 1.7 before `hypot` took the correctly rounded `gmath_sqrt`. These are the figures of the one-ulp `hypot`; the correctly rounded one is timed under `hypot` above |

The correctly rounded `sin`, `cos`, `tan`, `exp`, `log`, `pow` and `atan2` cost more. The same program with 100
repeats, on the same processor but with GCC 14.2 and the host's glibc, on a machine
that was not idle, two runs (three of 30 repeats for `sin`, `cos` and `tan`):

| function | common ranges | worst-case range |
|---|---|---|
| `sin`, `cos` | 2.1 to 2.5 up to `pi/4` (8 ns against 3.1 to 3.7), 1.8 to 2.8 to 100, 1.6 to 1.9 from there to `2^20`, 0.8 to 0.9 to `2^30` | 0.6 (above `2^30`, 28 to 31 ns) |
| `asin`, `acos` | 7 and 4 (34 to 39 ns against 5 and 8) | |
| `atan` | 4.3 up to 1 (21 ns against 5), 5 from there to 100 | |
| `atan2` | 1.1 to 1.4 (20 ns against 15 to 18), 0.5 (tiny quotients) | 1.15 (subnormal arguments) |
| `tan` | 3.5 up to `pi/4` (14 ns against 4), 2.3 to 100, 1.6 to `2^20`, 1.1 to `2^30` | 0.8 (above `2^30`, 45 ns) |
| `exp` | 1.6 to 3.1 (7.3 to 8.7 ns against 2.5 to 4.9) | 1.15 (subnormal results) |
| `log` | 3.1 to 3.5 (10 ns against 3) | 0.5 (subnormal argument) |
| `pow` | 2.4 to 3.4 (27 to 31 ns against 9 to 11) | 1.6 (results near overflow and underflow) |

**What the time of a call is.** A call of `exp`, `log` or `pow` is 150 to 450 instructions, near
what a processor looks ahead, so its longest chain of dependent operations costs more than their
number. The polynomials are therefore summed in pairs (Estrin's scheme), which leaves the error
bounds as they were, since the first coefficient, added last, still dominates. A caller that waits
for each result gains: `log` 20 rather than 25 ns, `exp` 21 rather than 24, `pow` 43 rather than 47
(GCC 16, x86-64). The sine, the tangent and `atan2` gain nothing from it and are left as they were.

**Exact products.** The product of two doubles as a pair (`gmath_two_prod`, `elem_common.h`) is a
fused multiply-add where the compiler's target has one, and Dekker's seventeen operations elsewhere.
In round to nearest the pair is unique, so the bits agree. In the directed modes, where results are
not promised in general, the split product is not exact and the fused one is; `gmath_cbrtf` does
keep its bits there, and so is built with split products everywhere. `make check-product` builds
both, compares them, and requires the committed corpus hash of each, and of `gmath_cbrtf` its pinned
results in all four modes; it has also been run under qemu for arm64 and s390x, which take
the fused one by default. On x86-64 a target that has it takes it everywhere, as
`-march=x86-64-v3` does; a default build cannot assume it, and chooses when it is loaded.

**The choice on x86-64** (`fused_choice.h`). In a default build `exp`, `log`, `pow` and `tan` are
compiled twice from the same source, the second time with the instruction (`exp_log_fused.c`,
`trig_fused.c`). A function that runs when the library is loaded asks the processor and sets a
flag, and each of the four begins with a test of it. Measured, with the test in it (GCC 16; calls
that overlap, and calls that each wait for the last):

| | overlapping | waiting |
|---|---|---|
| `pow` | 31.9 to 22.9 ns | 44.1 to 39.1 ns |
| `tan`, below pi/4 | 16.1 to 12.3 ns | 38.2 to 34.2 ns |
| `exp` | 11.6 to 10.1 ns | 20.4 to 20.3 ns |
| `log` | 11.1 to 9.9 ns | 22.8 to 22.0 ns |

A pointer to the function costs the same as the flag, within 0.3 ns, and was not taken: it would be
a writable pointer to code. The loader's own choice (`ifunc`) saves the test, and exists on ELF
systems only. `sin` and `cos` gain 10% to 16% when calls overlap and lose 3% to 7% when each waits,
so they are not chosen. The second copies add 46 kB. `make check-product` holds this build to the
committed hash, requires fused instructions in those two files and in no other, and spoils the
fused product alone: the hash is then wrong where the processor has the instruction, and right on
one that does not have it (`qemu-x86_64 -cpu Nehalem`, where that is installed), so each copy runs
where it should. The gates that plant a defect in one source file build it with
`GMATH_NO_FUSED_CHOICE`, since the other copy would hide the defect.

And the exact functions of story 4a (ns per call including about 1.5 ns of loop and call
overhead, best of seven runs of 100 repeats, one core pinned; `gmath` over libm; libm through a
volatile pointer, so that its `sqrt` is not an inline `sqrtsd` and its `floor` not an inline
`roundsd`):

| function | `gmath` over libm | note |
|---|---|---|
| `sqrt`, the instruction | 0.9 (1.8 ns against 2.0) | subnormal argument 0.99 (both pay the assist) |
| `sqrt`, the portable method | 3.7 (7 ns against 1.9) | the fallback for a target without a correctly rounding instruction (32-bit powerpc here); subnormal 1.65 |
| `floor`, `ceil` | 1.2 to 1.3 | libm's is `roundsd` (SSE4.1, an ifunc) |
| `trunc`, `fabs` | 1.0 to 1.1 | |
| `rint` | 1.3 | libm's is `roundsd` |
| `round` | 0.6 to 0.8 | libm's has no single instruction |
| `hypot` | 0.4 to 1.2, see above | |

The first version of `floor`, `ceil` and `rint` branched on whether a magnitude is below one and on
the sign, and measured 1.7 to 3.2 times libm because those branches are decided by the data and are
mispredicted half the time; they now select with masks and have no branch but the one for NaN and
for the integers beyond 2^52.

The host's libm may use fused multiply-adds, which this library may not, so `pow` and `hypot` cost
more flops here. Story 4 measured `hypot` with a hardware `sqrt` in place of its table and two Newton
steps at 1.1 against libm where its own square root measured 1.5; story 4a took the first.

And the decimal conversions, from `make bench`'s last program (`tools/bench-decimal.c`; ns per call
including loop and call overhead, 4,096 inputs, best of 200 repeats, one core pinned, the middle of
three runs that agree within 20%, the same image on a laptop's x86-64; glibc's `strtod` and
`snprintf("%.17g")` beside them, the second producing 17 digits rather than the shortest):

| inputs | `gmath_decimal_parse` | `strtod` | `gmath_decimal_shortest` | `%.17g` |
|---|---|---|---|---|
| integers below 10^6 | 34 | 26 | 13 | 145 |
| two-place decimals below 1000 | 39 | 47 | 66 | 227 |
| 17 digits, any exponent | 79 | 152 | 84 | 381 |
| 17 digits, below 2^-900 | 77 | 167 | 82 | 283 |
| 30 digits, any exponent | 198 | 197 | 89 | 380 |

The cost no longer depends on the exponent. Before the scaled tier the third row was 640 and 1,680
ns, and the fourth 1,530 and 1,050. The general tier still costs that, and what reaches it is a
decimal of more than 19 digits that is a double, or a midpoint, or next to one.

### Exact Float decomposition and scaling

`gmath_frexpf`, `gmath_ilogbf`, `gmath_scalbnf` and `gmath_ldexpf` operate
on IEEE binary32 integer fields. The implementation is derived from positional
binary arithmetic and the existing own-project Double contracts, without reading
another implementation. The Double module is unchanged.

For a nonzero finite magnitude, normalize its significand into bits 23..0.
A normal input uses biased exponent E in 1..254. A subnormal shifts left by
t in 1..23, using E=1-t. Consequently its exact value is
`sig * 2^(E-150)`. Fraction decomposition packs exponent 126 and returns E-126;
integer classification returns E-127. The normalizer uses a compiler leading
zero builtin only with a 32-bit unsigned int, otherwise a bounded shift loop.
`GMATH_FLOATSCALE_PORTABLE_BITS` forces the loop for validation.

Scaling clamps the requested exponent to [-512,512] before adding E: larger
requests necessarily overflow or round to zero, even at the opposite input
extreme. The sum ranges [-534,766], so extreme native int arguments cannot
overflow intermediate arithmetic. A sum>=255 returns signed infinity; a sum>=1
packs an exact normal. Otherwise shift by 1-sum. A shift>24 rounds to signedzero;
shifts 1..24 divide the 24-bit significand with an exact remainder and perform
nearest/ties-even rounding once. No discarded bits means no new flags. A
nonzero remainder requires IX; UF is added only if the rounded magnitude is
below minimum normal. In particular `(00ffffff,-1)` returns 00800000 with IX
only; `(00000001,-1)` returns zero and `(00000003,-1)` returns 00000002 with
UF/IX. The first case is a real flag-only witness for deleting the rounded-normal
IX operation, since no earlier floating arithmetic raises that flag.

The results are nearest/ties-even in every rounding mode, rather than full
directed libm semantics. Signed zero/infinity are preserved. NaNs canonicalize
and only signaling NaNs raise invalid in scaling/fraction decomposition.
`frexpf` writes exponent 0 for special values and permits NULL. `ilogbf` raises
invalid for zero, infinity and any NaN, returning the existing native-int
sentinels. Every call preserves errno, mode and incoming flags. The old Double
scaling module retains its existing before-round underflow behavior at the
rounded-minimum-normal boundary; the new Float family deliberately specifies
after-round tininess.

Independent references use exact Fraction arithmetic and pinned MPFR 24-bit
nearest arithmetic with subnormalization. Fixed boundaries protect both the
oracle and decoder. The raw corpus retains signaling NaNs; supplemental hash
corpora widen Float values exactly and exclude signaling NaNs that widening
would quiet. A separate integer/Double cell certificate in the unit loader
checks target bits, exact decomposition, flags and ties without consulting the
runtime implementation. The Double certificate remains normal and exactly
representable in every mode. Five complete-file SHA256 gates and LF attributes
protect reference bytes even when the optional oracle is unavailable.

The generator stages all five outputs before publication, preserves permissions,
and rolls back replaced files if publication throws. Failure of rollback keeps
recovery files. This is not crash-atomic publication of the entire set: complete
SHA256 checks reject an interrupted mixed generation. All five final replacement
failures are exercised with existing and absent destinations, in addition to
individual write/replace/cleanup/permission controls. Random population is
bounded at 50,000, producing fewer than 2.61 million raw rows, below the loader's
five-million-row limit; excess rows are rejected before allocation.

Reproduce with `make oracle-floatscale`, `make check-floatscale-oracle`,
`make check-floatscale-special`, `make check-planted-floatscale` and
`make bench-floatscale`. Fresh selections assert seed/count/population/path,
run all-mode unit values, and compare their own generated raw/state hashes.
The negative directory control uses a disposable empty directory, without
renaming caller evidence. Per-function hashes are supplemental, leaving the
legacy aggregate unchanged. Measurements and actual validation scope are
recorded in `libm-progress.md`.

### Exact adjacent representable values

`gmath_nextafter` and `gmath_nextafterf` implement binary64/binary32 adjacency
using integer encodings. Value and exception classes follow WG14
[N1570 sections 7.12.11.3 and F.10.8.3](https://www.open-std.org/jtc1/sc22/wg14/www/docs/n1570.pdf).
Canonical NaNs and preserved errno are explicit library policy. No other
implementation source was read or copied.

NaNs are classified before equality, examining both signaling bits. Equality
returns the destination's exact bits, including opposing zeros, without new
flags. Unequal zero starts at the signed minimum subnormal toward the target.
For nonzero ordered x, let S be the sign mask and a its unsigned magnitude.
Actual callers supply either a full binary64 word or a zero-extended binary32
word. The explicit magnitude mask S-1 is equivalent to the earlier ~S mask for
these callers and exposes the narrower binary32 width to the optimizer.
Same-sign operands move away from zero exactly when |x|<|y|; opposing signs
always move toward zero. Thus `outward = same_sign & (ax < ay)` is 0/1, and
`x = (x-1) + (outward<<1)` performs the adjacent raw step without a direction
branch. Zero/equality/NaN dispatch has already returned: x is nonzero, and an
outward step requires ax<ay<=infinity. Both intermediate and final arithmetic
fit without unsigned wrap. Infinity only moves inward; incrementing the largest
finite value reaches the same-sign infinity. This is equivalent to the original
signed-order keys while eliminating two key constructions. The existing
post-step result class and exception helper calls are unchanged.

Finite-to-infinity steps require OF/IX. Any unequal result below minimum normal,
including zero, requires UF/IX, even when the adjacent value is represented
exactly. Maximum-subnormal to minimum-normal adds no flags, while the reverse
step requires UF/IX. Other cases add none. The exception helpers are used only
for effects, with final values constructed as bits; results and flag classes
are independent of the caller's rounding direction. errno, mode and incoming
flags are preserved; full libm errno semantics are not promised. Earlier
functions and their documented exception contracts remain unchanged.

Reference generation derives the neighbor through exact Fraction spacing:
use the binade's ULP, halve it when stepping inward from an exact power of two,
and clamp to minimum-subnormal spacing. An exact-representability check guards
encoding. Independently, pinned MPFR adds a tiny perturbation under upward or
downward target-format rounding, with precision 53/24, bounded exponent range
and subnormalization. The perturbation 2^-1200 is smaller than the binary64
minimum spacing. Both signs are constructed before entering the restricted
context: constructing its negative inside that context can itself underflow.
Fixed zero/subnormal/normal-one/infinity/NaN controls protect these choices;
an actual restricted-unary-minus oracle fault is detected. MPFR and Fraction
agree on numerical targets; flag classes come from the stated contract.

The sweep includes edge significands in every exponent field, both signs,
both immediate destinations for finite inputs and distant directions, plus random pairs
and a raw special-value cross product. Raw Float references retain signaling
inputs; widened Float hash inputs exclude them. The unit loader certifies
adjacency/destination bounds through finite host comparisons and magnitude
distance, checking raw special classes first. Fresh widened payloads must
match their certified raw rows exactly, through independent integer IEEE
widening and the signaling-input exclusion rule. Both committed and fresh
raw/state hashes are exercised; all incoming five-flag subsets and zero/nonzero
errno seeds are requested on selected cases. Actual incoming flags are captured
because feraiseexcept can add implementation-dependent related flags.

Five complete-file SHA256 gates and LF attributes protect committed payloads.
The generator reuses the existing staged five-file publisher, with exception
rollback/permission controls exercised by the Float scaling gate. Publication
is not crash-atomic as a set; checksums reject interrupted mixed generations.
The standalone C probe also enforces provenance/function/schema, bounded
metadata/population, unique pairs, complete fields and legal flag masks. Its
byte-counted line reader rejects embedded NUL and oversized lines instead of
letting C string termination hide trailing input. Negative parser controls run
without relying on the checksum or output comparator.

Reproduce using `make oracle-adjacent`, `make check-adjacent-oracle`,
`make check-adjacent-special`, `make check-planted-adjacent` and
`make bench-adjacent`. The full wrapper's actual family-dispatch omission is
calibrated with a recording engine; this is a routing control, separate from
pinned numerical evidence. Validation and performance limits follow in
`libm-progress.md`.

### Adjacent-value compatibility and performance evidence

The direction optimization keeps every result and caller-state contract from
`6d469e66690c0ce879e0b48a5768d5f477965c85`. Independent case analysis covers
same-sign magnitudes, opposing signs, signed-zero targets and infinity; an
independent review also checked the mask-width and no-wrap bounds. The actual
prior public functions are separately compiled from that own-project revision
with the exact current library compiler invocation and flags. Only the two
public object symbols are renamed. Neither LTO nor a current-function wrapper
stands in for the prior implementation.

Optional actual-prior tools require `ADJACENT_REFERENCE_OBJECT` and its JSON
sidecar (by default the object path plus `.json`). `tools/adjacent_baseline.py`
checks the object digest, current library-argument digest and compiler driver
bytes/invocation digest, then emits an identity header. Tool results record the
caller-declared revision and those identities; this does not authenticate an
arbitrary object's source claim. The supplied source/helper are independently
checked against Git when constructing the controlled baseline. Including the
invoked driver name matters: clang and clang++ can be the same executable but
choose different behavior. The targets force relinking, including when an
alternate object and sidecar are older than a cached executable. Missing
configuration cannot silently reuse a cached comparison. Direct alias guards
reject comparing a function with itself.

The native comparison tool scans raw Float words against actual prior results.
Its fast mode combines the stride sample, explicit boundary neighborhoods,
seven target classes and four modes; overlapping strata are counted as
evaluations. Exhaustive mode partitions all 2^32 source patterns into 32 disjoint
step-one intervals and compares both infinity directions under nearest. This
is 8,589,934,592 paired results. Case analysis reduces other ordered targets to
the same inward/outward operation; separate finite-direction, equality, zero
and NaN-target controls remain necessary. A result-only scan is neither an
independent reference-accuracy proof nor exhaustive exception/mode testing.
The raw reference hook separately invokes both implementations from the same
requested mode/flags/errno state and checks each against the independent
committed targets. Logical record/hash counts remain unchanged; hook builds
make two physical calls per record.

The controller requires exact baseline/interval/step/target/mode/count metadata,
finite positive timeouts and bounded parallel jobs. It handles failures in
completion order and terminates/reaps only its tracked children. Cancellation
calibration uses ready/failure/release/completion markers instead of a short
elapsed-time performance threshold; a generous timeout only guards a hang.
Default calibration needs no baseline object or Git. Optional native controls
compile each tool against a real, deliberately wrong and directly aliased
reference, distinguishing real mismatches from accounting controls.

For a GNU/Linux reproduction, start in the math checkout, choose the same Make
settings as the current library build through `MATH_MAKE_ARGS`, then construct
the baseline without reading external implementation source:

```python
import json, os, shlex, subprocess, sys
from pathlib import Path
sys.path.insert(0, 'tools')
import adjacent_baseline as identity
settings = shlex.split(os.environ.get('MATH_MAKE_ARGS', ''))
revision = '6d469e66690c0ce879e0b48a5768d5f477965c85'
out = Path('build/adjacent-prior').resolve()
out.mkdir(parents=True, exist_ok=True)
for name in ('adjacent.c', 'elem_common.h'):
    blob = subprocess.check_output(
        ['git', 'show', revision + ':src/elementary/' + name])
    (out / name).write_bytes(blob)
def value(expression):
    return subprocess.check_output(['make', '-s'] + settings + [
        '--eval', '.PHONY: print-prior-value',
        '--eval', 'print-prior-value:; @echo ' + expression,
        'print-prior-value'], text=True).strip()
cc, flags = value('$(CC)'), value('$(LIB_CFLAGS) $(INCLUDE)')
obj = out / 'adjacent.o'
subprocess.run(shlex.split(cc) + shlex.split(flags) + [
    '-c', str(out / 'adjacent.c'), '-o', str(obj)], check=True)
rename = []
for line in subprocess.check_output(
        ['nm', '-g', '--defined-only', str(obj)], text=True).splitlines():
    symbol = line.split()[-1]
    for suffix in ('gmath_nextafter', 'gmath_nextafterf'):
        if symbol.endswith(suffix):
            rename += ['--redefine-sym', symbol +
                       '=gmath_adjacent_prior_' + suffix[6:]]
if len(rename) != 4:
    raise RuntimeError('unexpected baseline symbol layout')
subprocess.run(['objcopy'] + rename + [str(obj)], check=True)
metadata = dict(revision=revision, object_sha256=identity.digest_file(obj),
                flags_sha256=identity.flags_digest(flags),
                compiler_sha256=identity.compiler_digest(cc))
Path(str(obj) + '.json').write_text(json.dumps(metadata) + '\n')
```

With those same Make settings, pass
`ADJACENT_REFERENCE_OBJECT=build/adjacent-prior/adjacent.o` to
`make check-adjacent-compat`, `make check-adjacent-native-controls` or
`make bench-adjacent-prior`. Use the built `compare-adjacent` with
`tools/check-adjacent-compat.py --baseline-metadata ... --exhaustive --jobs 32`
for the optional nearest exhaustive scan. `make bench-adjacent` retains its
separately labeled host-libm baseline. Compiler/binutils baseline construction
and timings here were run on the native GNU/Linux builds; Windows remains
unvalidated. Actual numerical, state and timing scope is in `libm-progress.md`.

### Exact integral/fractional splitting

`gmath_modf` and `gmath_modff` implement the signed split in WG14 N1570
7.12.6.12/F.10.3.12. Both outputs retain the input sign, including zero.
Infinity stores itself and returns signed zero. NaNs produce the canonical
quiet NaN in both outputs; only signaling NaNs add invalid. All finite splits
are exact in every rounding mode and add no exceptions. errno, rounding mode
and incoming flags survive. A NULL integral pointer omits that output with the
same return/state behavior, an extension consistent with the decomposition
interfaces. An output object may also be the caller's input object, since the
input is passed by value.

Raw dispatch handles magnitudes below one, integral binades, infinities and
NaNs. For the remaining finite binades, clearing the low `p-e` significand bits
produces truncation `I`, where `p=52` for Double or `23` for Float and
`0<=e<p`. The shift is therefore in `1..p`, below the integer word width.
When those bits are zero, return the explicit input-signed zero. Otherwise,
`1<=|I|<=|x|<|I|+1<=2|I|`: Sterbenz subtraction `x-I` is exact in every mode.
Its nonzero magnitude is at least `2^-p` and less than one, so the arithmetic
has normal operands/result and raises no underflow or inexact. Subnormal inputs
never enter arithmetic. The implementation derives these steps directly from
the binary representation; it does not call other library rounding functions
or change the floating environment.

The independent generator decodes exact `Fraction` inputs, truncates toward
zero and subtracts rationally, then cross-checks both outputs with pinned MPFR
truncation/subtraction at precision 1200 and a wide exponent range. Each exact
output is checked for representability. Special-value bits and signaling flags
come from the explicit contract. Fixed controls include signed zero, negative
integers, subnormals, mixed fractions, infinity and signaling NaNs. Committed
references cover every binade, edge significands, mask endpoints, signed
specials and seeded raw inputs. The generic numeric probe additionally hashes
both outputs separately; Float signaling inputs are excluded from its widened
sets because narrowing a double could quiet them before the public call.
The standalone raw probe retains those inputs.

Seven mandatory complete-file SHA256 checks and LF checkout attributes protect
all raw/widened references and generated raw/state hashes even without the
optional oracle image. Publication reuses the exception-rollback set publisher:
individual replacements are atomic, but the set is not crash-atomic; interrupted
mixed generations fail checksums. Fresh validation verifies requested metadata,
counts, directory provenance and generated result/state hashes; an empty-directory
counterfactual uses a disposable directory and leaves caller evidence untouched.
Native negative controls cover both input widths, byte-counted embedded-NUL
rejection, checksum corruption, output accounting and directory selection.

`tests/fraction_split_probe.h` is shared by the unit tests and standalone C17
probe. Every row runs with four rounding modes, omitted/present output and two
errno seeds. A deterministic subset and all nonfinite rows request every one
of the 32 incoming flag subsets. Actual incoming flags are captured; some
hardware merges related flags, so this is not a claim of 32 distinct hardware
states. Raw/state hashes encode results and call order; flags, errno and mode
are separately asserted on every call. They are not hashes of hardware flag
encodings. Source/state mutation controls require the affected width's test
to fail and the other width's test to remain passing after successful builds.

The raw probe can be reproduced independently of external suite runners:

```sh
# Supply a target compiler and a runner wrapper (for example, an emulator
# configured with its target sysroot). Run from the math checkout after make
# has generated its public version header. Use the appropriate generated path.
"$TARGET_CC" -std=c17 -O2 -ffp-contract=off -DGMATH_BUILD \
  -Iinclude -Ibuild/linux/release/generated \
  tools/probe-fraction-split.c src/elementary/fraction_split.c -lm \
  -o build/probe-fraction-split-target
"$TARGET_RUNNER" build/probe-fraction-split-target > build/split-target.actual
sed 's/ from .*//' build/split-target.actual > build/split-target.normalized
cmp tests/corpus/fraction_split-special.hash build/split-target.normalized
```

Use SSE arithmetic flags on i686, and repeat at O0 and O2. The portable build
switches do not change this new module. These math-local probes were executed
separately; external suite runners and consumers remain unmigrated. Emulated
results do not substitute for physical hardware, Windows or application timing.

### Exact floating exponent values

`gmath_logb` and `gmath_logbf` implement the floating-valued binary exponent of
[N1570 7.12.6.11/F.10.3.11](https://www.open-std.org/jtc1/sc22/wg14/www/docs/n1570.pdf).
Finite nonzero inputs of either sign return `floor(log2(abs(x)))` exactly in
every rounding mode. Both zeros return negative infinity with divide-by-zero;
both infinities return positive infinity. NaNs produce the canonical quiet NaN,
invalid only for signaling inputs. No other new exceptions occur. errno,
rounding mode and incoming flags are preserved; libm's errno policy is not
promised. The existing integer-valued exponent/scaling functions are unchanged.

Normal magnitudes give stored exponent minus bias. A nonzero subnormal
significand `F` gives `floor(log2(F))-1074` for Double or `-149` for Float.
The leading-bit builtin is used only for nonzero words with a matching
unsigned-long-long width; `GMATH_LOGB_PORTABLE_BITS` forces a shift/count loop.
Output ranges `[-1074,1023]` and `[-149,127]` are exactly representable. Exponent
zero is constructed as raw positive zero: a PPC32 directed-mode probe exposed
negative zero from its software integer conversion, despite numerical exactness.
No floating arithmetic is performed on input values, including subnormals.

The implementation derives directly from these representation rules. Existing
project helpers/test conventions are reused. Other libm implementation source
was neither read nor copied for this work; MPFR and host libm supply independent
outputs and timing comparisons, not source templates. Standard algorithms and
representation identities are not claimed as novel inventions.

The reference generator decodes exact rational inputs from integer fields and
checks the defining exponent inequalities. Separately, MPFR converts the raw
IEEE value through a different path and uses `get_exp()-1` at precision 1200.
Special results/flags follow the explicit contract. Binade/edge strata and all
subnormal leading-bit transitions cover every possible finite exponent output;
this does not constitute an exhaustive raw-input execution. The widened Float
corpus excludes signaling inputs, while the standalone raw probe retains them.

Five complete-file SHA256 gates and LF checkout attributes protect raw/widened
references and generated result/order hashes. The existing set publisher rolls
back exceptions and preserves prior permissions; it is not crash-atomic. Fresh
checks reconstruct every widened row/exclusion with independent integer
widening and run the real generic hash checker against an overlay containing
only the two new fresh corpora. All other function references and the legacy
aggregate remain independently checked. Requested provenance, seed/count,
entry counts and directory selection are verified without renaming evidence.

The C17 probe and unit tests compare exact bits plus actual flags, errno and
rounding mode on each call. Every row covers all four modes and two errno seeds;
nonfinite and explicit finite boundary cases additionally request all 32 flag
subsets, with ordinal sampling elsewhere. Actual incoming flags are captured,
since hardware can merge requested subsets. Digests encode results/call order;
state comparisons occur before hashing and are not hashes of hardware flags.
A separate unit test checks restoration of a seeded caller environment after
success and after a late malformed row following executed calls. Injected
failure-only environment/errno restoration defects are detected. Source plants
run both the C++ tests and standalone C17 executable, including forced-loop
builds; shared defects must fail both formats. The C17 driver runs both formats
before combining their statuses.

For a standalone target check, run from the math checkout after generating the
public version header. Supply a compiler and a runner wrapper configured with
the target sysroot; select the appropriate generated header path:

```sh
"$TARGET_CC" -std=c17 -O2 -ffp-contract=off -DGMATH_BUILD \
  -Iinclude -Ibuild/linux/release/generated \
  tools/probe-exponent-value.c src/elementary/exponent_value.c -lm \
  -o build/probe-exponent-value-target
"$TARGET_RUNNER" build/probe-exponent-value-target > build/exponent-target.actual
sed 's/ from .*//' build/exponent-target.actual > build/exponent-target.normalized
cmp tests/corpus/exponent_value-special.hash build/exponent-target.normalized
```

Repeat at O0/O2 and with `-DGMATH_LOGB_PORTABLE_BITS`; use SSE arithmetic flags
on i686. These math-local probes were run separately from the external suite
runners, which remain unchanged. Emulation does not establish physical-host,
Windows, exhaustive state-space or application performance coverage.

#### Result-preserving Float exponent conversion

The optimized Float path returns subnormal exponents immediately: their range
`[-149,-127]` excludes zero, so this is the prior exact nonzero conversion.
For normal input, convert the exact integer exponent in `[-126,127]` and apply
`UINT32_C(0) - (uint32_t)(exponent != 0)` to the converted bits. Nonzero gives
`UINT32_MAX`, preserving every bit; zero gives zero, producing positive zero
even when directed software conversion supplied negative zero. Integer/memcpy
operations add no floating exceptions. Executing the formerly skipped zero
conversion is checked with actual emulated PPC32 bits, flags and caller state.
The entire Double source prefix and Float special dispatch remain unchanged.
No input floating arithmetic is added.

Earlier sign-bit-only and Double/Float variants were rejected after actual
public-tool measurements exposed subnormal regressions. The admitted scope is
Float normal/near-one improvement with the measured compiler/range tradeoffs
in `libm-progress.md`. The source mask does not guarantee branchless machine
code; current GCC14 Float code uses conditional integer movement. Code layout,
caller work and compiler transformations remain part of measured performance.
Unchanged Double calls serve as context controls, not optimization claims.

`tests/exponent_value_domain.h` independently encodes expected integer outputs
with unsigned bits. It executes all 2,098 Double and 277 Float finite output
exponents, through both signs of an exact-power input, four modes, all 32
requested incoming subsets and two errno seeds: 1,216,000 logical observations.
Actual raised flags are captured rather than assuming every requested subset
is a distinct hardware state. This enumerates the finite conversion domain,
not the raw input or complete state space. The raw reference probe separately
checks classification, neighboring inputs, NaNs/zeros/infinities and state.
Optional prior hooks reset state and check both implementations independently
against the committed targets; each logical observation makes two calls.
Domain and raw digests encode results/order, with state asserted separately.

`make check-exponent-domain-driver` calibrates exact metadata/count/hash/order,
process failure, stderr and timeout rejection, without Git or a prior object.
Recording-process controls are accounting tests, not numerical oracle evidence.
The optional native controls exercise independent per-format wrong values,
NaN-bit changes, aliases and bit-preserving flag/errno/mode defects. Prior timing
requires exact NaN bits; host timing permits differing payloads.

The optional `check-exponent-prior`, `check-exponent-native-controls` and
`bench-exponent-prior` targets require `EXPONENT_REFERENCE_OBJECT`, with metadata
at the object path plus `.json` unless overridden. Identity binds the declared
revision, actual object bytes, compiler-driver invocation and exact library
argument vector. It does not authenticate arbitrary source provenance. Each
optional tool is forcibly relinked, preventing stale configuration/object reuse.
The shared identity helper preserves its existing adjacent-family defaults.
Default gates do not require Git, a prior checkout or a baseline object.

For a native GNU/Linux reproduction, reuse the Python baseline-construction
recipe in the adjacent section above, with these substitutions:

- revision `fad5c17ae0e9ffe8fed3f6540aacca6f30ed8d6f`;
- output directory `build/exponent-prior`;
- source `exponent_value.c` plus unchanged `elem_common.h`;
- object `exponent_value.o`;
- symbol suffixes `gmath_logb`, `gmath_logbf`;
- renamed symbol prefix `gmath_exponent_prior_` instead of
  `gmath_adjacent_prior_`.

Use identical Make settings for baseline and current library, then pass
`EXPONENT_REFERENCE_OBJECT=build/exponent-prior/exponent_value.o` to those three
targets. `make bench-exponent-value` retains its separately labeled host-libm
comparison. Both use eight discarded paired warmups and 401 alternating pairs
of 4,096 identical inputs per format/range/state, integer timestamps, untimed
value/state controls, absolute medians and paired ratio p10/median/p90. The
finite-domain C17 comparison can be cross-compiled with the same optional
reference macros as the raw probe; allow unused private probe helpers when
compiling only that domain entry point. Cross-target baseline objects must be
compiled and identified in their own compiler context. Measured regressions
are reported alongside gains; no overall speed claim follows from these scalar
microbenchmarks. No external implementation source was consulted; own prior
revisions are controlled comparison baselines only.

### Native-long power-of-two scaling

`gmath_scalbln` and `gmath_scalblnf` supply the long-exponent forms of
[WG14 N1570 7.12.6.13/F.10.3.13](https://www.open-std.org/jtc1/sc22/wg14/www/docs/n1570.pdf).
They reuse the existing Double and Float scaling kernels, whose source remains
unchanged. Comparisons occur in signed `long`: Double saturates outside
`[-5000L,5000L]`, Float outside `[-512L,512L]`. Conversion to int happens only
inside those bounds, which fit even a standard minimum-width int. No negation,
absolute value, addition or narrowing touches LONG_MIN/MAX. This accepts every
native long exponent without wrapping.

For finite nonzero Double input, the existing unpacked biased exponent lies
in `[-51,2046]`. At +5000 the sum always exceeds the overflow boundary 2047;
at -5000 the subnormal right shift always exceeds 54, so nearest produces
signed zero. Float unpacking lies in `[-22,254]`; +512 always exceeds 255,
and -512 always shifts beyond 24. Larger exponent magnitudes have the same
result and exception classes as these saturated values. Zeros, infinities
and NaNs retain the old kernel's special dispatch. Integer comparisons add
no floating flags or errno changes, so the wrappers preserve caller state.

Finite exact results, including exact subnormals, add no flags. Every mode
uses nearest/ties-even result bits, with signed infinity/OF-IX on overflow
and signed zero/UF-IX on inexact underflow. Other inexact tiny results use
UF-IX. Double retains tininess before rounding: the tiny exact value from
`(0x1.fffffffffffffp-1022,-1L)` rounds to minimum normal with UF-IX.
Float retains tininess after rounding: `(0x1.fffffep-126f,-1L)` rounds to
minimum normal with IX only. NaNs canonicalize, invalid only for signaling
inputs. Signed zeros/infinities, errno, rounding mode and incoming flags are
preserved. Full directed numerical or libm errno semantics are not promised.

Independent references decode exact rationals and quantize the result on the
binary target grid using integer quotient/remainder ties-to-even. A separate
MPFR path decodes through the IEEE value with target precision/exponent range
and subnormalization. Its exponent argument is bounded independently at 8192:
even the smallest finite Double exponent -1074 plus 8192 overflows, while
1023-8192 is below half minimum subnormal; Float margins are larger. Thus no
huge rational power or unrepresentable MPFR exponent is constructed, without
reusing the production caps. New code derives from these mathematical bounds
and own-project kernels; no other libm implementation source was read/copied.

Raw corpora carry signed64 exponent words and retain signaling NaNs. A defined
signed-word decoder handles INT64_MIN, then eligibility is checked against
native LONG_MIN/MAX before any cast. Long32 executions skip only exponent
values that their public parameter cannot represent; long64 executions cover
them. Width-specific result/order hashes and exact counts/skipped counts bind
both cases. Common signed32 exponent subsets supply the generic portable
numerical hashes; widened Float inputs exclude signaling NaNs. Fresh checks
bind seed/count to the complete deterministic input-pair population, reconstruct
every widened row/exclusion independently with integer widening, check raw/state
hashes, and execute the real all-function checker with only these two corpora
overlaid. SHA256 checks cover all five complete committed payloads, with LF
checkout attributes even when the optional oracle is absent.

Every eligible raw row checks nearest and all four modes with two errno seeds.
Selected cases and all nonfinite inputs request all 32 incoming-flag subsets;
actual raised flags are captured when hardware merges requests. Per-call flags,
mode and errno are asserted before result/order hashing; hashes are not digests
of hardware flag encodings. The bounded byte-counted loader rejects embedded
NUL, malformed fields, bad provenance/counts, duplicates, unsorted pairs and
illegal result/flag classes. Tests check environment restoration after success
and after a late malformed row following real calls. Source plants must fail
in C++ and C17 only for the affected format; native-long64 premature-int casts
are explicitly equivalent/skipped on long32. Quiet-NaN payload, signaling-only
invalid loss and quiet-only invalid additions have isolated controls.

The existing five-file publisher stages a generation, preserves permissions,
and rolls back replacements on exceptions. It is not crash-atomic. The unchanged
publisher's prior failure/rollback controls still apply; no new crash-safety
claim is made. Actual numeric oracle faults are rejected before publication;
separate ignored seed/count faults publish correct values for the wrong input
selection and are rejected by the fresh complete-population check. Recording
engine controls exercise both real wrapper dispatch paths and missing-family
counterfactuals; these are accounting evidence, not numerical oracle evidence.

Reproduce with `make check-long-scale`, `make check-planted-long-scale`,
`make check-long-scale-oracle` and `make bench-long-scale`. The standalone
`tools/probe-long-scale.c` links the new wrapper plus unchanged scale.c and
float_scale.c; compile with the target's native long ABI, version header and
ordinary IEEE flags. Repeat O0/O2 and `GMATH_FLOATSCALE_PORTABLE_BITS` and use
SSE arithmetic flags on i686. Normalize its two output lines by stripping the
` from DIRECTORY` suffix, then compare the matching `.long32` or `.long64`
lines from `tests/corpus/long_scale-special.hash`. Emulation establishes probe
coverage, not physical-host/full cross-target GoogleTest or application timing.
Actual validation and benchmark scope is recorded in `libm-progress.md`.

### Float cube root: initial wrapper

The initial `gmath_cbrtf` path reuses the own-project Double cube-root kernel
and narrows once to Float. That kernel is now `fc_double` in `float_cbrt.c`,
operation for operation the one `gmath_cbrt` had before it was correctly rounded
(below 0.502 Double ULP under nearest); the Float function keeps it, and so keeps
its bits, which were compared over every binary32 input in nearest and over every
seventh in the three directed modes, results and flags. The seed-admission section below supersedes
its normal-input dispatch while preserving these contracts. Raw binary32 zero/infinity/NaN dispatch occurs before
widening, so signaling payloads are inspected without an accidental conversion.
Signed zeros/infinities preserve their bits; all NaNs become canonical positive
quiet NaN, invalid only for signaling inputs. The Double tables remain
byte-identical. No other libm implementation source was consulted.

For nonzero finite binary32 input, the real root lies strictly between
`2^-50` and `2^43` in magnitude. Widening is exact, every intermediate in the
existing normalized Double kernel is safe, and the final Float result is normal
and finite. Thus the wrapper adds no invalid, divide-by-zero, underflow or
overflow on finite input. Binary powers with exponent divisible by three enter
the Double kernel's exact raw-power path and narrow exactly in every mode.
Every other finite nonzero input explicitly forces IX using a discarded volatile
normal Double addition. This includes exact cubes such as 27 and 125, for
which the old Double contract permitted IX. The Float policy makes it
required, rather than promising exceptionless results for every exact cube.
The addition does not change errno, rounding mode or incoming flags.

The public accuracy target is one Float ULP under nearest. Within one Float
binade, Double's one-ULP error is at most `2^-29` of the Float spacing; nearest
narrowing adds at most half that Float spacing. If a Double approximation crosses
a Float binade boundary, both values are within a Double ULP of that boundary;
Float narrowing returns the boundary itself, with an error far below one Float
ULP. This establishes the public target without assuming general correct
rounding. Double rounding can select an adjacent Float result near a midpoint.
Directed numerical accuracy and full libm errno semantics are not promised.

References are independently computed by pinned MPFR and mpmath. Exact rational
cubes then certify both the nearest Float target and its signed Float error word:
the cube function is globally monotone, so cube comparisons locate the exact
input within each candidate's midpoint interval. Error-cell cube comparisons
certify the error's rounding as well. No runtime kernel/table contributes to
those reference values. The 0.51 ULP test cap is a tighter sampled implementation
regression guard, not a general correct-rounding claim. Complete SHA256 gates
and LF attributes protect both raw and widened payloads. Raw signaling inputs
are excluded only from generic widening; the raw probe retains them.

The shared C17/C++ loader bounds provenance/metadata/rows, rejects malformed
framing including NUL and missing final LF, enforces ordered unique raw inputs,
and checks numerical error plus actual flags/errno/mode. Every raw row runs four
modes and two errno seeds; selected/power/nonfinite rows request all 32 incoming
flag subsets, capturing the actual merged state. Nearest result/flag-class
hashes supplement accuracy checks; state is asserted before hashing and is not
represented as a hardware flag-bit digest. A separate nearest-only seam test
checks scaling invariance across all normal Float exponent fields and both
signs. Neither that test nor emulation establishes exhaustive accuracy/flags.

Reproduce with `make check-cbrtf`, `make check-planted-cbrtf`,
`make check-cbrtf-oracle` and `make bench-cbrtf`. Fresh references bind the full
requested input population, widened values and path; the C++ unit's printed
population/path is checked as well as the standalone probe. Oracle seeds can
be supplied through `GMATH_ORACLE_SEED` and are printed before dispatch. Missing
optional oracle engines still run committed integrity, numerical/state and unit
checks. Recording-engine dispatch controls are accounting evidence only. The
unchanged exception-rollback publisher is reused; it is not crash-atomic.
Numerical/benchmark evidence and pending platform/tool coverage are recorded in
`libm-progress.md`.

### Float cube-root seed admission

The Float path now attempts the identical cubic midpoint seed from its Double
kernel, then uses that kernel as a fallback. That kernel, the table and the
shared arithmetic helpers are unchanged. This is a performance
change: public accuracy, special values, exact-power exceptions and caller-state
contracts remain those in the preceding section.

For a normal input, write its exponent as `3q+r`, `r=0,1,2`. The normalized seed
uses the existing 64 midpoint reciprocal/root pairs, cubic Taylor polynomial
and cube-root-of-two factors. A performance-only 512-byte mask bypasses seed
work for possible exact dyadic cubes: odd roots 3 through 255 are cubed exactly,
normalized to 24 significant bits, then their top 12 fraction bits mark 126 of
4096 buckets. False positives select the old kernel safely. Subnormal inputs
keep their previous path. Exact normal binary powers return raw output bits.

The source-linked rational certificate uses all-mode Double relative operation
error `u=2^-52`, not nearest-only error-free-product assumptions. The exact
Taylor relative remainder is at most `10/(243*127^4)`; the computed rounding
allowance is below `128u`. Together these give seed relative error below
`2^-32`, hence absolute error below `B=2^-31` in the normalized domain.
Directed split high/low sums reconstruct exactly by Sterbenz. Conservative
square/product/cube reconstruction errors are below `2^-48`, `2^-46`, `2^-44`,
and the compensated residual error is below `2^-43`. With root error `d`,
the ideal correction is `d*(1+d/y+d^2/(3*y^2))`. Bounding the actual denominator,
division and final addition gives distance from seed to the **actual old
post-Newton Double result** below `4.65889105506e-10`, strictly below `2^-29`.

The gate requires normalized seed bits in `[1,2)` and low 28-bit residue
strictly between `0x00800000` and `0x0f800000`. These are repeating half-Float
cells: their endpoints include both representable values and nearest
midpoints. Rejecting a band of `2^23` Double words (`2^-29`) at either end
keeps seed and old result in the same cell for every rounding mode. Exact
power-of-two scaling changes only the exponent; applying the input sign to the
Double **before** Float narrowing preserves the corresponding negative cells.
An uncertain seed falls back. This preserves previous results; it does not
establish general correct rounding or add a directed-accuracy promise.

Normal-input quotients are between -42 and 42, and scaled roots stay normal
finite Floats. A dyadic ledger derives grids of `2^-106` for square lows, `2^-107`
for product lows and `2^-159` for residuals; nonzero correction magnitudes
are at least `2^-164`.
Normalized arithmetic and the explicit IX force stay below `2^110`; exact
widening of an original Float stays below `2^128`. Thus no fast-path operation
introduces invalid, divide-by-zero, underflow or overflow. The volatile
`2^100+1` force adds IX only in every mode; exact powers bypass it. The
certificate validates every table constant with rational midpoint/cube
inequalities, binds old source bytes, individual Float operation models and
the complete Float translation unit. These are applicability guards and a
mathematical model, not a formal C verifier.

On the measured GNU/Linux configurations, rebuild the actual own-project
baseline reproducibly with the same compiler
and library arguments in both commands:

```sh
make build-cbrtf-baseline BUILD_DIR=build/verify CBRTF_BASELINE_DIR=build/cbrtf-baseline
make check-cbrtf-prior check-cbrtf-boundaries BUILD_DIR=build/verify CBRTF_REFERENCE_OBJECT=build/cbrtf-baseline/prior.o
python3 tools/check-cbrtf-compat.py build/verify/apps/tools/compare-cbrtf --baseline-metadata build/cbrtf-baseline/prior.o.json --exhaustive --all-modes --jobs 2
```

The builder reads own revision `412417c7a0edc5b0066296e578400dd21d4685e4`, checks
its helper against the current bytes, compiles its public Float module and
renames only the public symbol. Compiler invocation, library arguments and
object digests identify the declared baseline; metadata cannot authenticate an
arbitrarily supplied object's source. Acceptance tools also require the stated
revision. Optional tools always relink so object/configuration changes cannot
reuse a stale comparison binary. No Git history is needed for default gates.
`make check-cbrtf-fast-budget` includes arithmetic/source counterfactuals;
`check-cbrtf-compat-driver` calibrates coverage, identity, failure, timeout and
child cleanup. `check-cbrtf-native-controls` requires an actual prior object.

Default C/C++ tests also pin ordered input/result hashes for all four modes:
nearest `4c22f58222507773`, down `e8c7ee4999e8a859`, up `d7f9294e89e70c3b`,
toward zero `b207e1dd250e9dc9`. These match the separately compiled prior
function over the complete committed corpus. They protect compatibility,
not independent directed accuracy. Fresh populations retain independent
nearest references and state checks without requiring the committed hashes.
The supplemental signed midpoint fixture `236e2a8e` independently certifies
nearest `361d6f3e` by pinned references and exact cube inequalities; its sixteen
mode/sign/entry-state calls are separate from corpus accounting. Optional hooks
repeat them against the actual prior function.

### Exact nearest-quotient remainder

`gmath_remainder` and `gmath_remainderf` compute the exact value `x-n*y`,
where `n` is nearest to the exact quotient, with even ties. `gmath_remquo`
and `gmath_remquof` return the same value and optionally store the signed
magnitude of `n` modulo 128. Seven quotient bits are an explicit library
choice. A zero remainder keeps the dividend sign. These operations require
no rounding even for subnormal results, and their bits do not depend on the
rounding mode. The public contract preserves errno and incoming flags;
valid calls add no flags. Canonical NaNs inspect both signaling operands;
without NaNs, infinite dividend or zero divisor requires invalid only.
The quotient is deterministically zero on NaN/domain results, zero dividends
and infinite divisors. NULL omits the quotient output as a project extension.

The mathematical operation follows [C11 draft sections 7.12.10.2–3 and
F.10.7.2–3](https://www.open-std.org/jtc1/sc22/wg14/www/docs/n1570.pdf).
[WG14 N2790](https://www.open-std.org/jtc1/sc22/wg14/www/docs/n2790.htm)
discusses the otherwise unspecified NaN quotient; this library chooses zero.
Full errno and long-double compatibility remain outside this interface.
No other math implementation source supplied the implementation.

The new module leaves the old fmod implementation unchanged. Normalize
nonzero magnitudes as `mx*2^(ex-p)` and `my*2^(ey-p)`, with `p=52` or 23.
For nonnegative exponent gap, retain the exact division invariant
`mx*2^processed = Q*my+r`, `0<=r<my`, while storing only `Q mod128`.
An initial integer divide handles `mx`; each subsequent chunk appends `s`
binary positions using integer quotient and modulus of `r<<s`. Choose
`s<=63-p`: since `r<my<2^(p+1)`, the shifted numerator fits uint64.
The quotient accumulator stays below `2^18` for Double or `2^47` for Float.
Even if the residual becomes zero, remaining quotient zero bits must still
be appended; seven or more erase the retained fragment. This is essential
for exact large binary quotients, not only inexact divisions.

Compare `2*r` with `my` after truncation. A greater residual, or equality
with odd retained quotient, increments the fragment modulo128 and replaces
`r` by `my-r`, reversing the remainder sign. Keeping seven bits preserves
full quotient parity. For gap -1, compare `mx` with `my`: at or below equality,
the nearest quotient is zero (including the even half tie). Above it, select
one and encode the reversed residual `2*my-mx` at exponent `ex`. Gaps below
-1 return x and quotient zero. Quotient sign always uses original operand
signs, independently of remainder sign reversal.

Every residual has at most `p+1` significant bits and lies on the original
minimum-subnormal lattice. Integer normalization and packing therefore discard
only zero bits; any subnormal right shift is at most `p`. No valid path uses
floating arithmetic. Signaling/domain exceptions use the established invalid
helper, then return raw canonical bits. The optional intrinsic normalization
requires a matching 64-bit unsigned-long-long width; the forced loop has the
same results. Finite exponent gaps are at most 2097/276, so chunk loops are
bounded even for maximum finite divided by minimum subnormal.

Independent references decode both inputs into arbitrary-size rational values,
select the full nearest-even quotient, then form and certify the exact residual.
The pinned generator separately calls MPFR remainder and remquo directly at
precision 53/24 with a wide exponent range; finite values and seven quotient
bits must agree. Raw signaling operands remain integer encodings; exception
classes derive from the explicit contract. Generic Float corpora exclude
signaling operands before widening. Mandatory complete-file SHA256 guards
protect all seven payloads; fresh checks reconstruct the entire ordered input
population, both generic result fields, exclusions and expected raw/state
hashes. The reused staged publisher rolls back exceptions, not process crashes.

The shared C17/C++ probe tests remainder, remquo with output, and remquo with
NULL separately. Every row has three nearest calls; selected pairs request
four modes, both errno seeds, mixed flags and all 32 incoming subsets. Actual
incoming flags are captured because requests may merge. State flags/errno/mode
are asserted inline; result/order hashes encode requested indices and outputs,
not hardware-specific flag bits. Host remquo implementations need guarantee
only three quotient bits; timing guards compare only those bits, while the
independent references verify all seven supplied by this API. Benchmark
checks do not replace exact numerical certificates.

Final validation uses 100316 Double/31008 Float raw pairs and all 78 numerical
sets, with all previous 72 sets and legacy aggregate unchanged. Native full
GCC14.2/GCC16.2 gates, Clang unit-only, eight focused ASan/UBSan tests and six
emulated-target numeric/raw default/portable profiles pass. Detailed accounting,
negative controls, fresh/larger samples and absolute paired timing envelopes
are retained in `libm-progress.md`. Valid arithmetic is exact without any new
flags; nevertheless Valgrind 3.24 fails three of eight selected tests because
invalid is absent in observed instrumentation. An independent volatile 0/0
reproducer establishes that missing flag. Zero Memcheck errors with early
corpus stops is partial memory coverage, not a passing Valgrind suite.

The public benchmark separately times quotient-output and NULL-output remquo.
The latter compares against host remainder, so no standard host API receives
an invalid NULL pointer. Two final runs per compiler cover 384 case records;
ordinary remainder and quotient-output ranges are faster on the measured host,
but Double wide-gap remquo remains about 4.1 times host. Fixed logical affinity,
static-call overhead and amortized initial exceptions limit generalization;
no workload/platform speed win is inferred. Consumers remain unmigrated.

The normalized initial quotient now uses compare/subtract: both significands
are at least 2^p and below 2^(p+1), so integer quotient is zero or one. The
replacement produces the exact former q/r with no unsigned underflow; all
subsequent reduction/packing and caller-state behavior is unchanged. Equality
is essential for the exact-zero sign, not merely quotient parity. All 78 sets
and legacy aggregate remain fixed. Full gates, actual-prior comparisons,
source/state controls and paired timing evidence are documented in
[Initial IEEE remainder division](ieee-remainder-performance.md). Ordinary
calls improve in the measured contexts, while some specials regress and
Double wide-gap remquo remains about 4.1 times host. No workload/platform or
general nonregression claim follows.


## Current-mode nearby-integer APIs

The nearby pair uses raw binary fields and exact integer rounding to support all
four standard current modes without introducing inexact. It deliberately does
not alias or change the deterministic old rint pair. Native GNU arithmetic-control
readers on the six emulated hardware targets preserve standard flags/controls;
explicit and other-port fenv queries may require a platform runtime. Coherent
nontrapping standard C controls are the compatibility boundary. Signed zero,
NaN/sNaN, special cases, query errno preservation and architectural test masks
are specified and independently checked.

[nearby-integer.md](nearby-integer.md) records the integer proof, independent
Fraction/MPFR targets, 80-set preservation, 24 raw profiles, fresh/larger evidence,
initial failed validation attempts and all 576 paired benchmark records as 288
case envelopes. Most new API timing ranges remain slower than host libm; the
ordinary paired medians span about 2.24–4.09 across recorded formats/contexts.
This is added standard coverage, without an overall performance claim. Consumer
migration, long-double/complex, broader errno/fenv and unrun platforms remain
separate. Earlier failed partial Valgrind scopes and force-only IX witness gaps
are unchanged.


## Exact current-mode integer conversion

The lrint/llrint family uses integer field decoding with an unchanged shared
mode reader, checking the rounded destination range before any new inexact.
Valid fractional inputs require IX-only; invalid NaN/infinity/out-of-range
conversion returns destination MIN with IV-only. Exact MIN is admitted without
undefined negation or premature narrowing. All previous runtime modules and
80 prior result sets remain unchanged; the four new portable subsets bring 84.

[current-integer-rounding.md](current-integer-rounding.md) records the proof,
independent Fraction/MPFR targets, width-aware raw and state evidence, native32
counterfactuals, failed partial Valgrind scope and complete performance limits.
The ordinary measured gap is large (roughly 6.9–13.9 times host across current
paths/contexts), so this phase is a verified portable coverage baseline and a
reference for separately proved native optimization, without an overall speed
claim. Source/state/corpus hashes and exact current-mode contracts must survive
any later optimization. No consumer migration or other-library edit occurs.

## Native current-mode integer conversion

The four current-mode integer-return APIs admit proved-valid normal x86 inputs
to legacy scalar SSE conversions, using current MXCSR direction without control
writes. All other cases retain the reviewed exact integer kernel. Signed32
uses |x|<2^30, signed64 uses |x|<2^63 with integral near-boundary inputs; zero,
subnormal, nonfinite and boundary cases stay in fallback. Explicit query and
portable configurations keep the kernel. No public contract or reference bytes
change. The old mode reader and every other runtime module remain unchanged.

The proof, exact own-project baseline construction, validation scope and all
176 timing envelope rows are in [current-integer-performance.md](current-integer-performance.md);
2,816 individual final records are retained beside it. Ordinary calls improve
about 4.5–9.6 times versus the separately compiled prior public implementation,
but still trail host libm. Some fallback paths regress within an explicitly
predeclared absolute allowance. No net workload or cross-platform win follows.

## Positive difference

The binary64/binary32 positive-difference pair uses raw dispatch and
exact two-limb arithmetic, with a proved distant-operand shortcut and one
nearest/even pack. See [positive-difference.md](positive-difference.md) for the
explicit special/exception contract, corrected predecessor-seam bound and
current evidence limits. Existing kernels and prior answer sets remain
unchanged; performance is a measured new-API baseline, not an overall speed win.

The positive-difference verification and all retained timing envelopes are in
[positive-difference.md](positive-difference.md). Finite outputs are exact
nearest/ties-even in every mode, with integer-derived flags and exact tiny
differences. Existing runtime modules and earlier result sets remain unchanged.

## Binary64 unary arctangent

A new raw-dispatched wrapper reuses the unchanged binary atan2 kernel only on
2^-30 <= |x| < 2^54, with proved-nearest tiny/large guards and explicit flags.
General nearest accuracy inherits the old measured one-ULP kernel contract,
not a newly proved global approximation bound. Literal seeded answers and
compact whole-file SHA anchors reconstruct the deterministic grid without a
container, preserving every per-input check. Verification and remaining limits
are in [unary-arctangent.md](unary-arctangent.md).

## Remaining fifteen Float/Double names

[Remaining fifteen](remaining-fifteen.md) records the isolated integer MP256
error/gamma kernels, raw Float power packing, 4224-bit exact fused multiply-add,
native long-double direction decoding and canonical tag-ignoring constructors.
The public gates authenticate complete populations, closed numerical cells,
all-mode caller state, native ABI behavior and fifteen appended result hashes;
previous runtime/helpers/tables, literal answers, 107 result sets and the legacy
aggregate remain unchanged. Accuracy claims are scoped per API in that document.


## Long-double integer arithmetic

Nine native APIs add exact conversions, single-format remainders and wide-grid
positive difference/FMA. The new product/sum grid reaches binary128 minsub
squared at 2^-32988. DD conversions and rounded arithmetic use exact component
sums and the variable representable population; its three exact remainder APIs
are explicitly unavailable. Existing runtime and reference populations remain
unchanged. See [long-double-integer-arithmetic.md](long-double-integer-arithmetic.md)
for numerical decisions, exception/state contracts and verification boundaries.
