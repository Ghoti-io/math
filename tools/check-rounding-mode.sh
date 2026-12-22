#!/bin/sh
#
# The rounding mode is read from the processor, never from the C library, whose
# fegetround may be in libm (src/elementary/nearby_mode.h). This checks:
#
#   source    nothing else in src/ uses fenv.h, an fe... function or FLT_ROUNDS;
#             a file that does is refused
#   reader    tools/probe-rounding-mode.c agrees with fesetround and with the
#             arithmetic, at -O0 and -O2, and links without libm's fegetround
#   planted   a reader whose codes are wrong fails
#   refused   a processor nobody wrote a reader for does not compile
#
# usage: check-rounding-mode.sh [source|reader]    both when not given
#
# Environment: CC (may carry options), MODE_RUNNER (such as an emulator),
# MODE_CFLAGS, MODE_WORK, and MODE_COMPILE_ONLY=1 for a target whose C library
# is not here: the reader is then built and its object must call nothing.

set -u
cd "$(dirname "$0")/.." || exit 1
CC="${CC:-cc}"
work="${MODE_WORK:-$(mktemp -d)}"
mkdir -p "$work" || exit 1
[ -n "${MODE_WORK:-}" ] || trap 'rm -r "$work"' EXIT
H=src/elementary/nearby_mode.h
fail() { printf 'check-rounding-mode: FAIL: %s\n' "$*" >&2; exit 1; }

# Uses of the floating-point environment, comments left out, as file:line:text.
uses() {
  for f in "$@"; do
    "$AWK" -v name="$f" '
      { line = $0; out = ""
        while (line != "") {
          if (inside) { i = index(line, "*/"); if (!i) break; line = substr(line, i + 2); inside = 0; continue }
          i = index(line, "/*"); j = index(line, "//")
          if (j && (!i || j < i)) { out = out substr(line, 1, j - 1); break }
          if (!i) { out = out line; break }
          out = out substr(line, 1, i - 1) " "; line = substr(line, i + 2); inside = 1 }
        if (out ~ /fenv\.h|FLT_ROUNDS|flt_rounds|(^|[^A-Za-z0-9_])(__builtin_)?fe(get|set|test|clear|raise|hold|update)[a-z]*[ \t]*\(/)
          print name ":" NR ":" $0 }' "$f"
  done
}
AWK="${AWK:-awk}"

check_source() {
  files=$(find src -name '*.c' -o -name '*.h' | sort)
  n=$(printf '%s\n' "$files" | wc -l)
  [ "$n" -gt 50 ] || fail "only $n files under src: measuring nothing"
  # shellcheck disable=SC2086
  found=$(uses $files | grep -v "^$H:")
  [ -z "$found" ] || fail "the C library's floating-point environment is used in src:
$found"
  # In the reader it is allowed once, under the test-only macro.
  [ "$(uses "$H" | wc -l)" -eq 2 ] || fail "$H uses fenv.h outside its GMATH_NEARBY_FENV_QUERY branch: $(uses "$H")"
  for plant in '#include <fenv.h>' 'int m(void) { return fegetround(); }' \
    'int m(void) { return __builtin_fegetround (); }' 'int m = FLT_ROUNDS;' '/* a */ int m(void) { /* b */ return fesetround(0); }'; do
    printf '%s\n' "$plant" > "$work/plant.c"
    [ -n "$(uses "$work/plant.c")" ] || fail "the source check does not see: $plant"
  done
  printf '/* fegetround() is\n * not fenv.h */\nint fetch(int x); // fegetround()\n' > "$work/plant.c"
  [ -z "$(uses "$work/plant.c")" ] || fail "the source check refuses a comment"
  printf 'check-rounding-mode: %s source files ask the C library for no floating-point state\n' "$n"
}

check_reader() {
  flags="-std=c17 -Wall -Wextra -Werror -Iinclude ${MODE_CFLAGS:-}"
  # shellcheck disable=SC2086
  macros=$($CC $flags -dM -E -include "$H" -x c /dev/null) || fail "$H does not compile for $CC ${MODE_CFLAGS:-}"
  has() { printf '%s\n' "$macros" | grep -q "^#define $1 "; }
  if has GMATH_NEARBY_ALWAYS_NEAREST; then
    key=nearest; from='return 0;'; new='return 2;'
  elif has GMATH_NEARBY_ARM_NATIVE; then key=arm; from='control >> 22'; new='control >> 23'
  elif has GMATH_NEARBY_RISCV_NATIVE; then key=riscv; from='(int)code - 1)'; new='(int)code)'
  elif has __SSE__; then key=sse; from='control >> 13'; new='control >> 12'
  elif has __i386__ || has __x86_64__; then key=x87; from='control >> 10'; new='control >> 11'
  elif has __aarch64__; then key=aarch64; from='control >> 22'; new='control >> 23'
  else key=other; from='code == 3u ? 1'; new='code == 3u ? 2'
  fi
  case $key in
    nearest) start='#elif defined(GMATH_NEARBY_ALWAYS_NEAREST)' ;;
    arm) start='#elif defined(GMATH_NEARBY_ARM_NATIVE)' ;;
    riscv) start='#elif defined(GMATH_NEARBY_RISCV_NATIVE)' ;;
    *) start='static inline int nearby_mode' ;;
  esac
  mkdir -p "$work/planted/src/elementary" "$work/planted/tools" || exit 1
  cp tools/probe-rounding-mode.c "$work/planted/tools/" || exit 1
  "$AWK" -v start="$start" -v from="$from" -v new="$new" '
    index($0, start) { on = 1 }
    { i = index($0, from)
      if (on && i) { $0 = substr($0, 1, i - 1) new substr($0, i + length(from)); if (start !~ /^static/) on = 0 }
      print }' "$H" > "$work/planted/$H"
  cmp -s "$H" "$work/planted/$H" && fail "the plant for $key changed nothing"
  for opt in -O0 -O2; do
    if [ "${MODE_COMPILE_ONLY:-}" = 1 ]; then
      printf '#include "%s/%s"\nint gmath_mode_probe(void);\nint gmath_mode_probe(void) { return nearby_mode(); }\n' "$PWD" "$H" > "$work/only.c"
      # shellcheck disable=SC2086
      $CC $flags $opt -ffreestanding -c "$work/only.c" -o "$work/only.o" || fail "$key $opt does not compile"
      ${NM:-nm} -u "$work/only.o" | grep -q . && fail "$key $opt calls something: $(${NM:-nm} -u "$work/only.o")"
      continue
    fi
    # shellcheck disable=SC2086
    $CC $flags $opt tools/probe-rounding-mode.c -o "$work/good" -lm || fail "$key $opt does not build"
    # shellcheck disable=SC2086
    out=$(${MODE_RUNNER:-} "$work/good") || fail "$key $opt: $out"
    # shellcheck disable=SC2086
    $CC $flags $opt "$work/planted/tools/probe-rounding-mode.c" -o "$work/bad" -lm || fail "the planted $key $opt does not build"
    # shellcheck disable=SC2086
    if bad=$(${MODE_RUNNER:-} "$work/bad"); then fail "the planted $key $opt passed: $bad"; fi
    case "$bad" in *'read '*) ;; *) fail "the planted $key $opt failed for another reason: $bad" ;; esac
  done
  if [ "${MODE_COMPILE_ONLY:-}" = 1 ]; then out="compiled, not run; calls nothing"; else out="$out; the wrong codes are caught"; fi
  # The compiler's names for the processor taken away: a port nobody has done.
  {
    printf '#include <stdint.h>\n#include <string.h>\n'
    for m in __i386__ __x86_64__ __aarch64__ __arm__ __riscv __s390x__ __powerpc__ __powerpc64__ __sparc__; do printf '#undef %s\n' "$m"; done
    printf '#include "%s/%s"\n' "$PWD" "$H"
  } > "$work/unknown.c"
  # shellcheck disable=SC2086
  if err=$($CC $flags -Wno-builtin-macro-redefined -E "$work/unknown.c" 2>&1 >/dev/null); then fail "an unknown processor compiles"; fi
  case "$err" in *'cannot read the rounding mode'*) ;; *) fail "an unknown processor is refused for another reason: $err" ;; esac
  printf 'check-rounding-mode: %s: %s; an unknown processor is refused\n' "$key" "$out"
}

case "${1:-both}" in
  source) check_source ;;
  reader) check_reader ;;
  both) check_source && check_reader ;;
  *) fail "usage: check-rounding-mode.sh [source|reader]" ;;
esac
