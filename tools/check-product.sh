#!/usr/bin/env bash
# SPDX-License-Identifier: LGPL-3.0-only
#
# Copyright (C) 2026 Corey Pennycuff
#
# This file is part of Ghoti.io Math.
#
# Ghoti.io Math is free software: you can redistribute it and/or modify it
# under the terms of the GNU Lesser General Public License version 3 as
# published by the Free Software Foundation.
#
# The exact product of elem_common.h is made in two ways, by a fused multiply-add
# where the compiler's target has one and by Dekker's method elsewhere.  A build has
# one of them, so the tests see one.  This builds both, and fails unless
#
#   - the two give the same bits, and the integer product where it can be formed
#     (tools/probe-product.c)
#   - every elementary function gives the committed corpus hash with either
#   - a product with its low part spoiled is seen by both checks
#
# Usage: CC=... PRODUCT_CFLAGS=... PRODUCT_WORK=... check-product.sh PROBE_PREREQS...
#   PRODUCT_CFLAGS  the library's flags and include paths
#   PRODUCT_FUSED   the flag that gives the target a fused multiply-add
#                   (default: none if it has one, -mfma on x86)
#   PRODUCT_RUNNER  runs a program of the target, for a cross compiler
# Where the processor or the target has no fused multiply-add, only Dekker's is
# there to check, and that is said.
set -euo pipefail
cc=${CC:-cc}; work=${PRODUCT_WORK:-build/product}; runner=${PRODUCT_RUNNER:-}
flags="${PRODUCT_CFLAGS:-}"
mkdir -p "$work"
fail() { echo "check-product: FAIL: $*" >&2; exit 1; }

# has MACRO FLAGS...: whether the compiler defines it.
has() {
  local macro=$1 all; shift
  all=$($cc $flags "$@" -dM -E -x c /dev/null) || fail "the compiler does not run"
  [[ $all == *"#define $macro "* ]]
}
fused=${PRODUCT_FUSED:-}
if ! has __FP_FAST_FMA $fused; then
  fused=none
  if has __x86_64__ || has __i386__; then
    if [ -n "$runner" ] || grep -qw fma /proc/cpuinfo; then fused=-mfma; fi
  fi
fi

# build NAME INCLUDE_DIR FLAGS...: the product probe, and the corpus hash probe over the sources of INCLUDE_DIR
build() {
  local name=$1 src=$2 d="$work/$1" f; shift 2
  mkdir -p "$d"
  sed "s,\"\.\./src/elementary/elem_common.h\",\"$(cd "$src" && pwd)/elem_common.h\"," tools/probe-product.c > "$d/probe-product.c"
  $cc $flags "$@" "$d/probe-product.c" -o "$d/product" || fail "$name: the product probe does not build"
  local objects=() pids=()
  for f in "$src"/*.c src/decimal/*.c; do
    $cc $flags "$@" -c "$f" -o "$d/$(basename "$f" .c).o" & pids+=($!)
    objects+=("$d/$(basename "$f" .c).o")
    [ ${#pids[@]} -lt 4 ] || { wait "${pids[0]}" || fail "$name: a source does not compile"; pids=("${pids[@]:1}"); }
  done
  for f in "${pids[@]}"; do wait "$f" || fail "$name: a source does not compile"; done
  $cc $flags "$@" tools/corpus-hash.c "${objects[@]}" -o "$d/hash" -lm || fail "$name: the hash probe does not build"
}
hash_ok() { tools/check-corpus-hash.sh "$work/run-$1" tests/corpus tests/corpus/trig.hash > "$work/$1.log" 2>&1; }
wrap() { printf '#!/bin/sh\nexec %s "%s" "$@"\n' "$runner" "$work/$1/hash" > "$work/run-$1"; chmod +x "$work/run-$1"; }

variants=(dekker)
build dekker src/elementary -DGMATH_DEKKER_PRODUCT
if [ "$fused" != none ]; then variants+=(fused); build fused src/elementary $fused; fi
rm -rf "$work/planted-src"; mkdir -p "$work/planted-src"; cp src/elementary/*.[ch] "$work/planted-src/"
python3 - "$work/planted-src/elem_common.h" <<'PY'
import sys
s = open(sys.argv[1]).read()
for a, b in (("r.lo = __builtin_fma(a, b, -p);", "r.lo = 0.0;"),
             ("r.lo = ((ah * bh - p) + ah * bl + al * bh) + al * bl;", "r.lo = (ah * bh - p) + ah * bl + al * bh;")):
    assert s.count(a) == 1, a
    s = s.replace(a, b)
open(sys.argv[1], "w").write(s)
PY
planted=$([ "$fused" = none ] && echo -DGMATH_DEKKER_PRODUCT || echo "$fused")
build planted "$work/planted-src" $planted

want=
for v in "${variants[@]}"; do
  out=$($runner "$work/$v/product") || fail "$v: a product is wrong"
  [ "${out% *}" = "$v" ] || fail "the $v build makes its products the other way ($out)"
  [ -z "$want" ] || [ "${out#* }" = "$want" ] || fail "the two products differ: $out, $want"
  want=${out#* }
  wrap $v; hash_ok $v || { cat "$work/$v.log" >&2; fail "$v: a function's bits differ from the committed hash"; }
done
if $runner "$work/planted/product" > /dev/null 2>&1; then fail "a product without its low part passes"; fi
wrap planted; if hash_ok planted; then fail "the corpus hash does not see a product without its low part"; fi
if [ ${#variants[@]} = 2 ]; then
  echo "check-product: fused and Dekker products agree, and either gives the committed corpus hash; a spoiled one is seen"
else
  echo "check-product: Dekker products only (no fused multiply-add here): exact, and the corpus hash is the committed one; a spoiled one is seen"
fi
