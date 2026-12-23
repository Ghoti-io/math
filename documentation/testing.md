# Testing

`make test PREFIX=...` builds and runs the unit tests and every default gate.
It takes a while. The accuracy checks compare the library with reference answers
from other implementations, most of them stored in `tests/corpus/`; this page
says where those answers come from and how to regenerate them.

## Generated corpora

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
library, compiler or container. Prepare on
the native host before copying the tree into environments without Python.
Existing corrupt caches fail; the target does not silently replace them.

## The oracle's answers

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

The [inverse sine/cosine family](inverse-sine-cosine.md) shares a
compact literal reference corpus for four APIs; no preparation is needed for
that committed payload. `make check-inverse-trig` runs its focused checks.

## The arctangent grid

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
The library itself does not depend on the test cache.

## Remainder, minimum and maximum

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

## Logarithms and powers of two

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

## Error, gamma and long-double functions

`make check-remaining` checks `powf`, the error and gamma functions, the NaN
constructors, `nexttoward` and the fused multiply-add, and is part of
`make test`. `make check-remaining-oracle` regenerates their references
independently. See [remaining-fifteen.md](remaining-fifteen.md), and
[the long-double corpus](long-double-seventeen-corpus.md) for the long-double
functions.

## Linking and build rules

The library and its examples link through the C compiler without `-lm` or a C++
runtime. `make check-production-link` checks the Linux link commands and ELF
dependencies, then links and runs C clients against the whole static archive and
the shared library without either. The tests that compare with the host's libm,
or that use the platform's floating-point environment, use link flags of their
own, which the package metadata does not export. A build that forces, or a port
that needs, the platform's own rounding-mode query can still need the
platform's floating-point runtime.

Every `double` stage builds with `-ffp-contract=off` and without x87, and
`make check-libm` refuses every libm symbol. `make check-gates` shows each of
those rules failing on a planted violation.
