# Ghoti.io Math

Math functions that give the same answer on every machine. The C library's
`sin()` or `pow()` can differ in the last digit from one computer to the next;
these don't, for `double` and `float`. There are also tools for turning numbers
into text and back, exact sums, and integers of any size.

It is written in C17, works from C++, and is part of the
[Ghoti.io suite](https://github.com/Ghoti-io/suite). It uses no locale,
allocates no memory, and never calls the C library's own math functions.

**Contents:** [A first look](#a-first-look) · [Get it](#get-it) · [What's in the box](#whats-in-the-box) · [More examples](#more-examples) · [Good to know](#good-to-know) · [Learn more](#learn-more) · [Platforms](#platforms-and-status) · [Working on Math](#working-on-math)

## A first look

The functions have the names you know, with `gmath_` in front. This program is
`angle.c`:

```c
#include <ghoti.io/math/math.h>
#include <stdio.h>

int main(void) {
  double x = 3.0;
  double y = 4.0;
  printf("length %.17g\n", gmath_hypot(x, y));
  printf("angle  %.17g\n", gmath_atan2(y, x));
  printf("sine   %.17g\n", gmath_sin(1e22));
  return 0;
}
```

It prints this, whatever computer it runs on:

```text
length 5
angle  0.92729521800161219
sine   -0.85220084976718879
```

## Get it

Math comes with the Ghoti.io suite. Follow the
[suite's instructions](https://github.com/Ghoti-io/suite) to build and install
the libraries, then compile your program with:

```bash
cc -o angle angle.c $(pkg-config --cflags --libs ghoti.io-math-0)
```

You don't need `-lm`. The suite's "Use a library in your program" section covers
the setup this command needs.

## What's in the box

[`math.h`](include/ghoti.io/math/math.h) includes everything below.

| I want to... | Header | Start with |
| --- | --- | --- |
| Use trigonometry, powers, logarithms or roots | [`elementary.h`](include/ghoti.io/math/elementary.h) | `gmath_sin()`, `gmath_pow()`, `gmath_log()`, `gmath_hypot()` |
| Round, find a remainder, or take apart a number | [`basic.h`](include/ghoti.io/math/basic.h) | `gmath_sqrt()`, `gmath_round()`, `gmath_fmod()`, `gmath_frexp()` |
| Read a number from text | [`decimal.h`](include/ghoti.io/math/decimal.h) | `gmath_decimal_parse()`, `gmath_radix_parse()` |
| Get a number's digits, short or rounded | [`decimal.h`](include/ghoti.io/math/decimal.h) | `gmath_decimal_shortest()`, `gmath_decimal_round_fraction()` |
| Lay a number out with separators, a currency or a unit | [`number_format.h`](include/ghoti.io/math/number_format.h) | `gmath_number_format()` |
| Add up many numbers without losing anything | [`sum.h`](include/ghoti.io/math/sum.h) | `gmath_sum_add()` |
| Do arithmetic on very large integers | [`bigint.h`](include/ghoti.io/math/bigint.h) | `gmath_int_add()`, `gmath_int_mul()` |
| Convert to and from 16-bit floating point | [`binary16.h`](include/ghoti.io/math/binary16.h) | `gmath_binary16_from_double()` |

Most functions come in three types, as in C: `gmath_sin()` for `double`,
`gmath_sinf()` for `float` and `gmath_sinl()` for `long double`.

## More examples

### Add numbers exactly

Ordinary addition rounds at every step. Here it loses the 1 altogether.

```c
#include <ghoti.io/math/sum.h>
#include <stdio.h>

int main(void) {
  const double values[] = {1e100, 1.0, -1e100};
  double plain = 0;
  double exact = 0;

  GMATH_Sum sum;
  gmath_sum_init(&sum);
  for (size_t i = 0; i < 3; i++) {
    plain += values[i];
    gmath_sum_add(&sum, values[i]);
  }
  gmath_sum_result(&sum, &exact);

  printf("plain %g, exact %g\n", plain, exact);
  return 0;
}
```

It prints `plain 0, exact 1`.

### Read a number, and write it back

`gmath_decimal_shortest()` gives the fewest digits that read back as the same
`double`. You place the decimal point yourself.

```c
#include <ghoti.io/math/decimal.h>
#include <stdio.h>
#include <string.h>

int main(void) {
  const char * text = "0.1em";
  double value = 0;
  size_t used = 0;

  // The last argument can report rounding; NULL means we don't need it.
  if (gmath_decimal_parse(text, strlen(text), &value, &used, NULL)
      != GMATH_OK) {
    fprintf(stderr, "that is not a number\n");
    return 1;
  }
  printf("read %zu characters, then \"%s\"\n", used, text + used);

  GMATH_Decimal digits;
  if (gmath_decimal_shortest(value, &digits) == GMATH_OK) {
    printf("%s%s times 10 to the %d\n", digits.negative ? "-" : "",
        digits.digits, digits.exponent);
  }
  return 0;
}
```

```text
read 3 characters, then "em"
1 times 10 to the -1
```

## Good to know

- **Almost every `double` function gives the closest possible answer.** Those
  that don't, such as `gmath_exp2()`, `gmath_erf()` and `gmath_tgamma()`, aim to
  be within one step of it, as do the `float` functions. Each function's
  comment in the header says what it aims for, and
  [the design](documentation/design.md) says what has been proven.
- **`long double` is different on each platform,** so its results can be too.
  Some of those functions also need 2 MiB of stack, which can be more than a
  thread has.
- **Leave the processor's rounding mode at its usual setting.** The accuracy
  above assumes "round to nearest".
- **It is not a drop-in replacement for the C library's math.** For example,
  nothing here sets `errno`, and `gmath_rint()` always rounds halves to the even
  number. [The comparison](documentation/libm-compatibility-audit.md) lists the
  differences.
- **`gmath_sin()` and the other plain functions cannot fail.** They return NaN
  or infinity where the C library would. The functions for text, sums and large
  integers return a `GMATH_Result`, so check it for `GMATH_OK`.
- **Large integers live in memory you supply.** Each operation has a partner
  ending in `_size` that says how much room to set aside.
- **Text is read by one fixed rule.** The decimal point is always `.`, there are
  no thousands separators, and leading spaces are not skipped.

## Learn more

- **How it works:** [the design](documentation/design.md), with the reasoning
  behind each function
- **Families of functions:**
  [sine and cosine, reversed](documentation/inverse-sine-cosine.md),
  [hyperbolic](documentation/hyperbolic.md) and
  [their inverses](documentation/inverse-hyperbolic.md),
  [`log1p` and `expm1`](documentation/log1p-expm1.md),
  [error and gamma](documentation/remaining-fifteen.md),
  [`long double`](documentation/long-double.md)
- **Changing the library:** [testing](documentation/testing.md)

For the full reference, run `make docs` and open `docs/html/index.html`.

## Platforms and status

Math has not had its first release, so its API can still change. It covers the
real-number functions of C99 in all three types, but not complex numbers or the
`<tgmath.h>` macros.

| Platform | State |
| --- | --- |
| Linux | The main platform, tested with every change |
| Windows | Built with MinGW and tested under Wine, not yet on Windows itself |
| macOS | Has build support, but no confirmed test results |

## Working on Math

The build looks for [CUtil](https://github.com/Ghoti-io/cutil), which the suite
installs for you. The tests also need
[GoogleTest](https://github.com/google/googletest) and Python 3.

From the directory that holds `suite/` and `libs/`, after a local install:

```bash
export PKG_CONFIG_PATH="$PWD/.local/share/pkgconfig"
make -C libs/math test PREFIX="$PWD/.local"
```

| Command | What it does |
| --- | --- |
| `make test` | Runs the tests and every check (this takes a while) |
| `make test-quiet` | Runs only the tests, one line for each group |
| `make test-asan` | Runs them with memory and undefined-behavior checks |
| `make bench` | Times the functions against the C library's |
| `make check-libm` | Checks that nothing uses the C library's math |
| `make help` | Lists everything else |

## License

LGPL-3.0-only. See [COPYING.LESSER](COPYING.LESSER) for the license, and
[COPYING](COPYING) for the GPL text it is written as additional permissions
on top of.

Contributions are not being accepted at this time; see
[CONTRIBUTING.md](CONTRIBUTING.md) for what is useful instead.
