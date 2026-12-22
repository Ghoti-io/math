# Ghoti.io Math

Deterministic elementary functions under their documented IEEE environment.
Ordinary elementary accuracy and native/portable square-root agreement assume
round-to-nearest; mode-aware APIs state their separate contracts. It is part of the
[Ghoti.io suite](https://github.com/Ghoti-io/suite).

## What is implemented

`gmath_sqrtl`, `gmath_cbrtl`, `gmath_hypotl`, the long-double exponential and
logarithm forms, and `gmath_powl` retain native precision in all four supported
layouts. Roots are correctly rounded nearest; transcendental results have a
certified one-local-ULP envelope, independently of caller rounding controls.
These kernels require 2 MiB of usable thread stack. See
[the numerical contracts and evidence](documentation/long-double.md#roots-exponentials-logarithms-and-power).

`gmath_ldexpl`, `gmath_scalbnl`, `gmath_scalblnl`, `gmath_nextafterl` and
`gmath_nexttowardl` preserve native binary64/extended80/binary128/IBM DD
precision. Scaling rounds once nearest/ties-even; adjacency follows the actual
representable population, including variable DD spacing. See
[long-double-scaling.md](documentation/long-double-scaling.md) for flags,
integer proofs, ABI checks and evidence.

`gmath_asinh`, `gmath_acosh`, `gmath_atanh` and their Float forms have raw
domain/pole and caller-state contracts; the Double functions are correctly
rounded, the Float ones share compensated logarithms and square-root corrections. See [inverse-hyperbolic.md](documentation/inverse-hyperbolic.md).

`gmath_sinh`, `gmath_cosh`, `gmath_tanh` and their Float forms have explicit
special-value/state contracts; the Double functions are correctly rounded, the
Float ones share compensated exponential reduction with cancellation-safe local
formulas. See [hyperbolic.md](documentation/hyperbolic.md).

`gmath_log1p`, `gmath_expm1` and their Float forms retain near-zero corrections
without cancellation. The Double functions are correctly rounded; the Float ones
share independently derived compensated series and a nearest one-result-ULP
contract. All have explicit raw special/state behavior. See
[log1p-expm1.md](documentation/log1p-expm1.md).

`gmath_asin`, `gmath_acos`, `gmath_asinf` and `gmath_acosf` complete the
inverse circular family alongside atan/atan2. The double functions are correctly
rounded; the float ones share series and half-angle reduction and a one-result-ULP
nearest target. All have explicit raw special-value/state contracts. See [inverse-sine-cosine.md](documentation/inverse-sine-cosine.md).

`gmath_remainder`, `gmath_remainderf`, `gmath_remquo` and `gmath_remquof`
supply exact nearest-quotient remainders, including subnormals, in every mode.
Quotient ties go to even; remquo also provides seven signed quotient bits.
Valid calls add no flags. NaNs/domain errors, optional NULL quotient output
and preserved caller state have explicit contracts in `basic.h`.

`gmath_cbrtf(float)` supplies the Float cube root with a guarded cubic seed
and a Double fallback of its own (the Double kernel `gmath_cbrt` had before it
was correctly rounded, so the Float bits did not change): one Float ULP under nearest, canonical raw
NaNs, exact signed
zeros/infinities and exact binary powers with exponents divisible by three.
Every other finite nonzero input requires inexact, including other exact cubes.
General correct rounding and directed numerical accuracy are not promised.


`gmath_sin`, `gmath_cos`, `gmath_tan`, `gmath_exp`, `gmath_expm1`, `gmath_log`, `gmath_log1p`,
`gmath_log2`, `gmath_log10`, `gmath_pow`, `gmath_asin`, `gmath_acos`, `gmath_atan`, `gmath_atan2`,
`gmath_sinh`, `gmath_cosh`, `gmath_tanh`, `gmath_asinh`, `gmath_acosh`, `gmath_atanh`, `gmath_cbrt`
and `gmath_hypot` on `double` (`ghoti.io/math/elementary.h`) are correctly rounded: the double nearest
to the exact value, ties to even (`documentation/design.md` says what that rests on, and
which step is not proven for `expm1`, `log10`, `pow` and `atan2`, and for `sin`, `cos`, `tan`,
`acos`, `atan`, `cosh`, `tanh`, `acosh` and `atanh` in part of their range; for `cbrt` and
`hypot` every argument is decided), the subnormal results included. All give the same bits on every target, using
IEEE operations in a fixed order and integer arithmetic, with the special values and exceptions
of C99 Annex F.

The basic functions have explicit deterministic contracts (`ghoti.io/math/basic.h`), so that a
shape library takes nothing from libm: `gmath_sqrt` (correctly rounded under nearest: the target's instruction
where it rounds correctly, a portable method with the same bits elsewhere, both gated),
`gmath_floor`, `gmath_ceil`, `gmath_trunc`, `gmath_round` (half away from zero), `gmath_rint`
(half to even, whatever the rounding mode), `gmath_fabs`, `gmath_copysign`, `gmath_scalbn`,
`gmath_ldexp`, `gmath_frexp` and `gmath_ilogb`. Existing elementary algorithms never fuse operations. The explicit
`gmath_fma`/`gmath_fmaf` APIs compute an exact product-plus-sum in integers and
round once; they do not enable contraction in those algorithms.
`make check-libm` refuses every libm symbol, in this library and in the shape libraries.

`gmath_scalbln(double, long)` and `gmath_scalblnf(float, long)` extend the
existing scaling kernels to the full native-long exponent range without
wrapping or narrowing first. Both preserve caller state and use nearest/ties-even
bits in every mode. Double retains tininess before rounding; Float retains
tininess after rounding, as documented in `basic.h` and `documentation/design.md`.


* `sin`, `cos`, `tan`: the argument is reduced exactly (Cody-Waite below 2^30 where that is
  provably good enough, Payne-Hanek otherwise), so a huge argument near a multiple of pi/2 is as
  accurate as any other. An 8 KB table of sines and cosines and short Taylor series give the value
  with a proven error bound; a rounding test and a 256-bit evaluation follow, as for `exp`.
* `exp` and `log`: Tang's table-driven reductions in double with a proven error bound and a
  rounding test, and a 256-bit evaluation for the few arguments the test cannot decide
  (`documentation/design.md`).
* `pow`: `exp(y log x)` in the same way, with the logarithm as a double-double accurate to 2^-79.
  Results that are doubles, or midpoints of two, are recognized and rounded in integers.
* `asin`, `acos`, `atan` and `atan2`: the angle of a point, one kernel for the four: the octant
  reflection added in a double-double to a table-driven arctangent of the quotient, with a proven
  error bound, a rounding test and a 256-bit evaluation, as for `exp`. An `atan2` whose quotient
  is tiny is decided from the exact quotient.
* `hypot`: the squares as exact sums, the correctly rounded `gmath_sqrt` of their sum and one
  correction from the exact residual, with a proven error bound and a rounding test, so there is
  no host `sqrt`, and no spurious overflow or underflow. The pairs the test cannot decide, and
  every pair whose value is a midpoint, are rounded in integers from the exact sum of the squares
  (`gmath_hypot_n`'s).
* `cbrt`: a cubic seed at one of 64 midpoints and a second-order Newton correction from a
  compensated cube residual, with a proven error bound and a rounding test; exact cubes are
  recognized in integers, and an argument the test cannot decide is compared exactly with the
  cube of the midpoint in doubt, which it never equals.
* `sqrt`: see `documentation/design.md`; the portable method is Newton's iteration from a table
  start, the estimate of Markstein's with an exact residual, and a last exact test of the residual
  that makes the rounding right.

`make bench` times all of them against the host libm, per argument range.

Exact binary remainder is available as `gmath_fmod(double, double)` and
`gmath_fmodf(float, float)` in `basic.h`. Both keep the dividend's sign,
including zero, and compute subnormal results without rounding or raising an
exception. Infinite dividends and zero divisors raise invalid; NaNs are
canonicalized, and a signaling NaN in either argument raises invalid. Neither
function changes `errno` or depends on the rounding mode. These are the first
remainder additions toward broader libm coverage.

`gmath_fmin`, `gmath_fmax`, `gmath_fminf` and `gmath_fmaxf` select exact input
values, with negative zero preferred for minimum and positive zero for maximum.
A single quiet NaN returns the other number; two quiet NaNs return the canonical
NaN; a signaling NaN in either argument raises invalid and returns the canonical
NaN. These functions preserve `errno` and the rounding mode. Additional Float APIs and the current verification limits are recorded in
`documentation/libm-progress.md`.

`gmath_log2`, `gmath_log10` and `gmath_log2f` add binary/decimal logarithms,
under round-to-nearest: the two on `double` correctly rounded, `gmath_log2f` within
one ulp. Binary powers have exact `log2`/`log2f` results, and powers of ten exact
`log10` results, without inexact. The float path uses an exact table product and a
short series in double. Zeros raise divide-by-zero and return -infinity; negative
values raise invalid; NaNs use the canonical policy. Other positive finite values
raise inexact.

`gmath_exp2` computes 2^x with exact reduction by multiples of 1/128 and the
existing exponential table. All integer exponents from -1074 through 1023
return exact binary powers without exceptions. Normal and subnormal results
have a one-ulp contract under round-to-nearest; finite overflow and inexact
underflow raise the corresponding IEEE exceptions. Signed zeros both return
1, infinities return infinity or zero without exceptions, and NaNs are canonical.

`gmath_cbrt` computes the real cube root for either sign, correctly rounded
under round-to-nearest. It normalizes even subnormal arguments with integer bits,
uses a midpoint binomial seed and a compensated cube-residual Newton correction,
decides the rounding exactly where its error bound cannot, and scales the normal
result exactly. Signed zeros and infinities preserve their bits; NaNs are
canonical. Finite arguments cannot overflow or underflow. Exact cubes are exact
without exceptions; every other finite nonzero argument raises inexact. errno,
incoming exception flags and the rounding mode are preserved.

Binary32 basic operations now include `gmath_sqrtf`, `gmath_floorf`,
`gmath_ceilf`, `gmath_truncf`, `gmath_roundf`, `gmath_rintf`, `gmath_fabsf` and
`gmath_copysignf`. Rounding and sign operations use integer bits, with no
inexact exception, canonical float NaNs and signed-zero rules matching the
double APIs. `rintf` deliberately chooses ties to even in every host mode.
The square root is correctly rounded under nearest: exact widening to the
double kernel followed by float narrowing is safe by the midpoint-square
spacing proof. Positive finite roots are normal; inexact is allowed, including
on exact positive roots when the portable kernel is used. errno, incoming
exceptions and the host mode are preserved.

Binary32 trigonometry includes `gmath_sinf`, `gmath_cosf` and `gmath_tanf`,
with a one-ulp target under nearest rounding. Small angles use bounded Taylor
series; larger angles reuse the full double argument reduction and narrow once.
NaNs are canonical float values, infinities raise invalid, and nonzero
subnormal sine/tangent inputs raise underflow/inexact while returning the input.
Cosine of zero or a subnormal is 1 without underflow. errno, existing exception
flags and mode are preserved. Small-angle performance is competitive on the
measured host; the large-argument fallback remains substantially slower than
native float libm and needs a dedicated reduction for improved performance.

And exact conversion between decimal and `double` (`ghoti.io/math/decimal.h`):
* `gmath_decimal_parse` reads the decimal grammar CSS, SVG and `strtod` share.
* `gmath_decimal_to_double` takes digits and a power of ten.
* Both round correctly, ties to even, for an input of any length, and return IEEE 754's inexact,
  overflow and underflow as flags.
* `gmath_decimal_shortest` gives the fewest digits that read back to the same `double`, the
  nearest when there is a choice.
* `gmath_radix_to_double` and `gmath_radix_parse` round an integer written in any radix from
  2 to 36 (binary, octal and hexadecimal literals, `parseInt`) the same way.
* `gmath_decimal_round_fraction` and `gmath_decimal_round_significant` round a `double`'s exact
  value to 0 to 100 fraction digits or 1 to 101 significant digits, ties to even or away from
  zero (`toFixed`, `toExponential`, `toPrecision`).
* `gmath_radix_shortest` gives the shortest digits in any radix from 2 to 36.
* None of them reads the locale or the rounding mode, allocates, or raises an exception, so the
  same text gives the same bits everywhere. See `documentation/design.md`, "Decimal conversion".

`ghoti.io/math/binary16.h` converts between `double` and IEEE 754 binary16, rounding once.
`ghoti.io/math/sum.h` gives the exactly rounded sum of any number of values fed one at a time,
in a fixed-size accumulator the caller owns (`Math.sumPrecise`). Both are integer arithmetic.

Arbitrary-precision integers (`ghoti.io/math/bigint.h`), with what ECMAScript's BigInt needs:
add, subtract, multiply, divide and remainder (truncating), power, negate, shifts (floor),
and/or/xor/not in two's complement, comparison with an integer or a `double`, `asIntN`,
`asUintN`, digits in radix 2 to 36 both ways, and conversion to and from `double`.
* An integer is sign and magnitude in 32-bit limbs the caller owns (`GMATH_Int`), and a
  result is written into the caller's buffer (`GMATH_IntBuf`). Nothing allocates: each
  operation has a `_size` call, the caller allocates what it says, then calls the operation.
* A result wider than the caller's `max_bits` is `GMATH_ERR_LIMIT`; the library never
  returns an allocation failure, because it never allocates.
* Multiply (Karatsuba above 32 limbs, a number-theoretic transform for the largest), divide
  (Knuth's Algorithm D, Newton's reciprocal for long quotients), power and the digit
  conversions (divide and conquer for long values) are also jobs (`GMATH_IntJob`, which
  holds no pointer) that the caller steps with a budget of work in bits; a step overruns
  its budget by less than 36,864 bits. Printing a 2^30-bit value in decimal, reading it
  back and dividing it by a 2^29-bit value take about 22 minutes together on one core
  (about an hour at the 2^32-bit cap), where quadratic methods would take days.
* Checked against Python's integers over generated operands of every size and shape. See
  `documentation/design.md`, "Arbitrary-precision integers".

Also `gmath_version_string()`, `gmath_version_number()` and `gmath_result_string()`, and the gates every
library in the shape family runs in `make test`.

### How the accuracy is checked

Some large mixed grids use compact storage. Literal seeded answers remain in
`nearbyint-seeded.corpus` (2000 words),
`currentint64-seeded.corpus` (2000 words),
`fdim64-seeded.corpus` (6000 pairs).
Complete-file SHA256 anchors retain the original deterministic grids.
`make prepare-grid-corpora` reconstructs missing full files with exact rational
arithmetic, verifies every retained seed, and requires byte-identical independent
pinned references. Existing corrupt caches fail rather than being silently
repaired. `make test`, direct Make unit/hash checks and `make corpus-hash-update`
prepare caches automatically; no container is needed for per-input tests.
Pinned oracle checks still regenerate complete grids independently. `make clean`
removes generated caches, not literal seeds. Other small corpora remain
committed. Raw benchmark outputs are not committed; Markdown retains the
summaries and case tables. Before compiling/running `tools/corpus-hash.c` outside `make test`, run:

```sh
make -j1 prepare-corpora
```

`prepare-corpora` is the stable entry point for **all** generated test corpora.
It works from a fresh checkout with Python 3 and GNU Make, without an installed
SDK, compiler or container. Future generated families will join this target;
standalone and cross-target callers can keep using the same name. Prepare on
the native host before copying the tree into environments without Python.
Existing corrupt caches fail; the target does not silently replace them.


`tests/corpus/` holds the oracle's answers for every function: 22,451 inputs each for
`sin`, `cos` and `tan`, 20,416 for `atan2`, 4,582 for `asin` and `acos`, and mostly 6,000 to
28,000 for the others, with the correctly rounded
result and the exact value's distance from it (for `sqrt`, the rounding functions and the exponent
functions, which have one correct answer, 2,341 to 47,036 inputs and the answer itself, which the test
requires to the bit), written by MPFR (through gmpy2,
cross-checked against mpmath) in a pinned container (`tools/oracle/containers/mpfr`; `make
oracle-build`, `make oracle-version`). The special values of Annex F are in it too, checked
in the generator against a second statement of the rules.
`make test` checks every result against it with no container, and checks the
hash of all the results against `tests/corpus/trig.hash` (the value over all nineteen, and one per function), the value the other
targets must print (`suite/tools/xarch/shape.sh`, `suite/tools/xwin/shape.sh`).
When the container is present `make test` also checks a fresh sample drawn that
day; `GHOTI_ORACLE_REQUIRED=1` makes its absence a failure instead of a printed
SKIPPED. `make check-planted` builds the library with a constant perturbed, a
reduction branch skipped, a table entry changed and some hundreds of other defects and requires each to fail.
`make oracle-fit` regenerates the reduction constants and the tables and
polynomials (`src/elementary/trig_tables.h`, `trig_kernel_table.h`, `explog_tables.h`,
`atan2_table.h`, `hypot_table.h`; `cr_constants.h` comes from `tools/oracle/gen_cr_constants.py`,
which needs no image); `make oracle-corpus` and
`make corpus-hash-update` regenerate the corpus and its hash after a deliberate
change.

The [inverse sine/cosine family](documentation/inverse-sine-cosine.md) shares a
compact literal reference corpus for four APIs; no preparation is needed for
that committed payload. `make check-inverse-trig` runs its focused checks.

The binary64 arctangent grid is stored compactly: `atan-seeded.corpus` keeps
all 2,000 seeded per-input answers, `atan-special.hash` pins observed result/state
compatibility, and complete-file SHA256 anchors pin the independent numerical
references. `make prepare-atan-corpus` reconstructs the deterministic rows with
Decimal half-angle reduction and an alternating series, accepting only the exact
MPFR/mpmath-certified bytes. `make test` prepares this ignored cache before its
per-input checks, without a container; every failing input is still named.
Existing corrupt caches fail rather than being silently repaired. `make clean`
removes these two generated grids. `make check-atan-oracle` independently
regenerates them with the pinned container and compares complete bytes; native
reconstruction is not an additional proof of transcendental accuracy.
Directly compiled corpus probes also need these prepared files. Run
`make prepare-corpora` before copying the tree into a cross environment
without Python; version-header generation alone does not prepare test data.
The SDK itself does not depend on the test cache.

The remainder corpus has a separate, container-free oracle:
`tools/oracle/gen_corpus_remainder.py` uses exact rational arithmetic to compute
`x - trunc(x/y)*y`, and verifies that the result is exactly representable.
`make check-remainder-corpus` reproduces the committed files and checks a fresh
sample in every rounding mode. `make check-planted-remainder` verifies that
deliberate defects fail the tests. The remainder result hashes are supplemental
entries in `trig.hash`, preserving the existing aggregate hash.

To regenerate the committed remainder files from the library directory:

```bash
python3 tools/oracle/gen_corpus_remainder.py --out tests/corpus --seed 20261026 --count 3000
make corpus-hash-update
```

Pass the same `PREFIX` used for the build when updating the hash.

Extrema use the independent rational/IEEE oracle in
`tools/oracle/gen_corpus_extrema.py`. `make check-extrema-corpus` reproduces its
committed files and checks fresh cases in all rounding modes;
`make check-planted-extrema` checks implementation and hash defects. To
regenerate those committed files, run:

```bash
python3 tools/oracle/gen_corpus_extrema.py --out tests/corpus --seed 20261026 --count 3000
make corpus-hash-update
```

Base-logarithm references use the pinned MPFR image, cross-checked against
mpmath, with direct binary32 rounding for float results. `make
check-logbase-oracle` checks a fresh sample and regenerates the reciprocal
constants for comparison when the image is available. Without it, the fresh
check skips loudly and the committed corpus still runs;
`GHOTI_ORACLE_REQUIRED=1` makes the missing image a failure. Regenerate with
`make oracle-fit-logbase oracle-logbase corpus-hash-update`, passing the build's
`PREFIX`. `make check-planted-logbase` checks implementation defects, the oracle
self-check, wrong hashes and omitted probe entries.

Binary exponential references use the same pinned tools: `make oracle-exp2
corpus-hash-update` regenerates the committed sample. `make check-exp2-oracle`
runs that sample, reproduces it and checks fresh inputs when the image is
available; `make check-planted-exp2` proves implementation, oracle and hash
defects are rejected. Both respect `GHOTI_ORACLE_REQUIRED=1` for missing images.

## Building

```bash
make test PREFIX="$PWD/.local"
make install PREFIX="$PWD/.local"
```

Dependencies are found by pkg-config and nothing else; a missing one is an
error that names the fix. The libraries this one needs: cutil.

The production library and examples link through the C compiler without `-lm`
or a C++ runtime. `make check-production-link` checks Linux link commands and
ELF dependencies, then links and runs C clients against the entire archive and
the shared library without either dependency. Host-libm comparisons and platform
floating-point-environment tests use separate test link flags, which are not
exported by the package metadata. Explicitly forced or unsupported-port fenv
query configurations can still require the platform fenv runtime; the native
backend checks do not establish a universal result for those configurations.

Determinism is a requirement, not a hope: every `double` stage builds with
`-ffp-contract=off` and no x87, and elementary functions come from `math`, not
libm. `make check-gates` shows each of those rules failing on a planted
violation.

## License

LGPL-3.0-only. See `COPYING` and `COPYING.LESSER`. Patches are not being
accepted at this time; see `CONTRIBUTING.md`.

The final fifteen Float/Double math names (`powf`, error/gamma functions,
NaN constructors, native-direction nexttoward, and exact fused multiply-add)
are described in [remaining-fifteen.md](documentation/remaining-fifteen.md).
The native default suite includes `make check-remaining`; required independent
regeneration is the explicit preflight `make check-remaining-oracle`.

### Native long-double foundation

The library supplies all 57 classic real long-double interface names on binary64,
extended80, binary128 and IBM double-double. See
[the long-double contract and evidence](documentation/long-double.md),
[integer arithmetic](documentation/long-double-integer-arithmetic.md), and
[the final-family numerical design](documentation/long-double-seventeen.md).
Name coverage does not establish complete libm behavioral parity.

The fifteen-interface foundation includes `frexpl`; scaling and adjacency add
five, integer arithmetic adds nine, roots/exponentials/logarithms/power add
eleven, and the final family adds seventeen. All four previously deferred DD
interfaces are available. DD `frexpl`, `fmodl`, `remainderl` and `remquol` return
exact results when representable and otherwise round once to nearest actual DD,
ties to even, independently of the caller's rounding mode. This explicit DD
exception preserves the exact component-sum input and exact quotient selection;
it cannot promise an unrepresentable exact result. The binary formats retain
exact decomposition and remainder semantics.

See [the container-free reference gates and required oracle preflight](documentation/long-double-seventeen-corpus.md).
The 122 existing Float/Double populations and their aggregate stay separate.
