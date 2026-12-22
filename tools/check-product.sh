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
#   - gmath_cbrtf gives its pinned bits in all four rounding modes with either: the two
#     products are the same only in round to nearest, and it promises the others
#   - a product with its low part spoiled is seen by both checks
#
# A default x86-64 build has both, and chooses when it is loaded (fused_choice.h).
# That build must give the committed hash too, with fused instructions in the two files
# made for them and in no other; and with the fused product alone spoiled, its hash
# must be wrong where the processor has the instruction and right where it does not,
# which shows that the choice is made and made correctly.  Such a processor is
# emulated by qemu-x86_64 where that is installed, and otherwise said to be unchecked.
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
  local objects=() pids=() only=${ONLY_FILES:-}
  for f in "$src"/*.c src/decimal/*.c; do
    # ONLY_FILES: the other objects are there already
    if [ -n "$only" ] && [[ " $only " != *" $(basename "$f") "* ]]; then objects+=("$d/$(basename "$f" .c).o"); continue; fi
    $cc $flags "$@" -c "$f" -o "$d/$(basename "$f" .c).o" & pids+=($!)
    objects+=("$d/$(basename "$f" .c).o")
    [ ${#pids[@]} -lt 4 ] || { wait "${pids[0]}" || fail "$name: a source does not compile"; pids=("${pids[@]:1}"); }
  done
  for f in "${pids[@]}"; do wait "$f" || fail "$name: a source does not compile"; done
  $cc $flags "$@" tools/corpus-hash.c "${objects[@]}" -o "$d/hash" -lm || fail "$name: the hash probe does not build"
  $cc $flags "$@" tools/probe-cbrtf.c "${objects[@]}" -o "$d/cbrtf" -lm || fail "$name: the cbrtf probe does not build"
}
hash_ok() { tools/check-corpus-hash.sh "$work/run-$1" tests/corpus tests/corpus/trig.hash > "$work/$1.log" 2>&1; }
wrap() { printf '#!/bin/sh\nexec %s "%s" "$@"\n' "$runner" "$work/$1/hash" > "$work/run-$1"; chmod +x "$work/run-$1"; }

# The builds do not depend on each other, and one large file is most of each: at once.
builds=()
finish() { local b; for b in "${builds[@]}"; do wait "$b" || exit 1; done; builds=(); }
chosen=no
if ! has __FP_FAST_FMA && has __x86_64__; then chosen=yes; build chosen src/elementary & builds+=($!); fi
variants=(dekker)
build dekker src/elementary -DGMATH_DEKKER_PRODUCT & builds+=($!)
if [ "$fused" != none ]; then variants+=(fused); build fused src/elementary $fused & builds+=($!); fi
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
build planted "$work/planted-src" $planted & builds+=($!)
finish

want=
for v in "${variants[@]}"; do
  out=$($runner "$work/$v/product") || fail "$v: a product is wrong"
  [ "${out% *}" = "$v" ] || fail "the $v build makes its products the other way ($out)"
  [ -z "$want" ] || [ "${out#* }" = "$want" ] || fail "the two products differ: $out, $want"
  want=${out#* }
  wrap $v; hash_ok $v || { cat "$work/$v.log" >&2; fail "$v: a function's bits differ from the committed hash"; }
  $runner "$work/$v/cbrtf" > "$work/$v.cbrtf.log" 2>&1 || { cat "$work/$v.cbrtf.log" >&2; fail "$v: cbrtf differs from its pinned bits in some rounding mode"; }
done
if $runner "$work/planted/product" > /dev/null 2>&1; then fail "a product without its low part passes"; fi
wrap planted; if hash_ok planted; then fail "the corpus hash does not see a product without its low part"; fi

if [ $chosen = yes ]; then
  for f in "$work"/chosen/*.o; do
    n=$(${OBJDUMP:-objdump} -d "$f" | grep -c '[[:space:]]vfn\?m' || true)
    case $f in
      *_fused.o) [ "$n" -gt 0 ] || fail "$(basename "$f") has no fused multiply-add" ;;
      *) [ "$n" = 0 ] || fail "$(basename "$f") has $n fused multiply-adds, which not every x86-64 processor has" ;;
    esac
  done
  rm -rf "$work/spoiled-src" "$work/spoiled"; mkdir -p "$work/spoiled-src"; cp src/elementary/*.[ch] "$work/spoiled-src/"
  cp -r "$work/chosen" "$work/spoiled"
  sed -i 's/r\.lo = __builtin_fma(a, b, -p);/r.lo = 0.0;/' "$work/spoiled-src/elem_common.h"
  ! cmp -s "$work/spoiled-src/elem_common.h" src/elementary/elem_common.h || fail "the fused product was not spoiled"
  ONLY_FILES="exp_log_fused.c trig_fused.c" build spoiled "$work/spoiled-src"
  # on_processor NAME yes|no: the chosen build, and which copy the spoiled one shows to run
  on_processor() {
    wrap chosen; hash_ok chosen || { cat "$work/chosen.log" >&2; fail "$1: the build that chooses differs from the committed hash"; }
    wrap spoiled
    if hash_ok spoiled; then [ "$2" = no ] || fail "$1: has the instruction, and the copy with it is not used"
    else [ "$2" = yes ] || fail "$1: does not have the instruction, and the copy with it is used"; fi
    echo "check-product: chosen at load time, $1: the committed hash, fused copy used: $2"
  }
  if [ -z "$runner" ]; then
    if grep -qw fma /proc/cpuinfo; then on_processor "this processor" yes; else on_processor "this processor" no; fi
  fi
  if qemu=$(command -v qemu-x86_64); then
    runner="$qemu -cpu Nehalem"; on_processor "a processor of 2008 (qemu)" no
  else
    echo "check-product: SKIPPED a processor without the instruction: no qemu-x86_64"
  fi
fi

if [ ${#variants[@]} = 2 ]; then
  echo "check-product: fused and Dekker products agree, and either gives the committed corpus hash; a spoiled one is seen"
else
  echo "check-product: Dekker products only (no fused multiply-add here): exact, and the corpus hash is the committed one; a spoiled one is seen"
fi
