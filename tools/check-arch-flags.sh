#!/bin/sh
#
# On 32-bit x86 the library must be compiled with -msse2 -mfpmath=sse, or the
# x87 stack rounds twice and results differ from every other target. This checks
# that the Makefile takes that from the compiler's target:
#
#   control   the compiler as it is: the flags are there exactly if it builds
#             32-bit x86
#   32-bit    the same compiler with -m32, in CC and in EXTRA_CFLAGS: they are there
#   planted   a Makefile that asks `uname -m` instead must fail that second check
#
# Environment: CC, MAKE (`make check-arch-flags` sets them).

set -u
cd "$(dirname "$0")/.." || exit 1
CC="${CC:-cc}"
MAKE="${MAKE:-make}"
want='-msse2 -mfpmath=sse'
planted="$(mktemp)"
trap 'rm -f "$planted"' EXIT INT TERM

fail() { printf 'check-arch-flags: FAIL: %s\n' "$*" >&2; exit 1; }
flags() { # makefile, then variables
  makefile="$1"; shift
  $MAKE -s --no-print-directory -f "$makefile" "$@" print-arch-fp-flags 2>/dev/null
}
is_i386() { "$@" -dM -E -x c /dev/null 2>/dev/null | grep -qw __i386__; }

if is_i386 $CC; then expected="$want"; else expected=; fi
got="$(flags Makefile CC="$CC")" || fail "the Makefile does not print its flags"
[ "$got" = "$expected" ] || fail "$CC gets '$got', expected '$expected'"

if ! is_i386 $CC -m32; then
  printf 'check-arch-flags: ok; the 32-bit checks were NOT RUN: %s has no -m32 for x86\n' "$CC"
  exit 0
fi
[ "$(flags Makefile CC="$CC -m32")" = "$want" ] || fail "CC='$CC -m32' does not get $want"
[ "$(flags Makefile CC="$CC" EXTRA_CFLAGS=-m32)" = "$want" ] || fail "EXTRA_CFLAGS=-m32 does not get $want"

sed 's/^ARCH_FP_FLAGS := .*/ARCH_FP_FLAGS := $(if $(filter i386 i686,$(shell uname -m)),-msse2 -mfpmath=sse)/' Makefile > "$planted"
cmp -s Makefile "$planted" && fail "the plant changed nothing"
case "$(uname -m)" in
  i?86) printf 'check-arch-flags: the plant was NOT RUN: this host is 32-bit x86\n' ;;
  *) [ -z "$(flags "$planted" CC="$CC -m32")" ] || fail "the planted uname test was not caught" ;;
esac
printf 'check-arch-flags: the SSE flags follow the compiler, with and without -m32\n'
