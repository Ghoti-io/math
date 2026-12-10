#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-3.0-only
# Copyright (C) 2026 Corey Pennycuff
"""Take the whole big-integer corpus and the bounded-work test through the
subquadratic methods, and prove both see defects planted in them.

src/bigint/job.c is compiled with GMATH_BIGINT_SMALL_THRESHOLDS, which takes
the transform multiply, Newton's division and the divide-and-conquer radix
conversions at the smallest sizes they accept (and caps the transform at 2^7
limbs, its leaves at 2^3 and its quantum at 4 butterflies, so that products
are cut into pieces of both factors and transforms into passes), and with
GMATH_BIGINT_WORK_PROBE, which counts every limb, digit and character a job
touches.  Against it are linked testBigint (both committed corpora, whose
every product, quotient and conversion then goes through the new methods) and
testBigint_work (each job stepped under every budget, its report and the probe
checked at each step).

The unmodified control must pass both.  Then each arithmetic plant must fail
the corpus, and each accounting plant must fail the work test under the probe
while passing without it, so that it is the probe that sees it.

Working sources are never changed: job.c is staged in the work directory.
Each replacement must match exactly once; a compile or link error, a crash or
a timeout is a failure of this instrument, never evidence of a caught defect.
"""
import os
from pathlib import Path
import shlex
import subprocess
import sys

SOURCE = Path('src/bigint')
TESTS = {'corpus': Path('tests/unit/test_bigint.cpp'),
         'work': Path('tests/unit/test_bigint_work.cpp')}
FILTERS = {'corpus': 'Corpus.*:LargeCorpus.*', 'work': 'BigIntWork.*'}
SMALL = ['-DGMATH_BIGINT_SMALL_THRESHOLDS']
PROBE = ['-DGMATH_BIGINT_WORK_PROBE']

# Arithmetic plants: each must make the corpus fail.
ARITHMETIC = [
    # (Negating the forward butterfly's difference is not a defect: both factors' transforms
    # are negated at the same places, and the pointwise product cancels it.)
    ('inverse-butterfly-sign', '    AT(a, j + h) = msub(u, v, p);',
     '    AT(a, j + h) = msub(v, u, p);'),
    ('transform-twiddle-offset', '  uint32_t w = mpow(step, j0, pr);',
     '  uint32_t w = mpow(step, j0 + (j0 != 0), pr);'),
    ('transform-leaf-level-order', '    unsigned s = inverse ? t : lg + 1u - t;',
     '    unsigned s = t;'),
    ('transform-length-scale', '      uint32_t ninv = pq->p - (uint32_t) ((pq->p - 1u) >> lg);',
     '      uint32_t ninv = pq->p - (uint32_t) ((pq->p - 1u) >> (lg + (lg > 3u)));'),
    ('garner-carry-high-word-misplaced', '      carry = (s2 << 32) | (s1 & UINT32_MAX);',
     '      carry = (s2 << 31) | (s1 & UINT32_MAX);'),
    ('trim-drops-a-top-limb-of-one', '      if (LIMB(c, s, o + n - 1u) != 0) {',
     '      if (LIMB(c, s, o + n - 1u) > 1u) {'),
    ('reciprocal-correction-skipped', '    if (LIMB(c, SS, to + n + h) == 0) {\n      f[F_PH] = RP_NEG;',
     '    if (LIMB(c, SS, to + n + h) < 2u) {\n      f[F_PH] = RP_NEG;'),
    # (U's limb 2h + 1 is always zero, U being below 4 2^(64 h): dropping it is no defect.)
    ('reciprocal-assembly-low-limbs-shifted',
     '        LIMB(c, SS, xout + i) = LIMB(c, SS, uo + 2u * h - l + i);',
     '        LIMB(c, SS, xout + i) = LIMB(c, SS, uo + 2u * h - l + i + 1u);'),
    ('block-quotient-never-corrected', '        f[F_PH] = r > v ? BP_ADJ : BP_STORE;',
     '        f[F_PH] = BP_STORE;'),
    ('truncated-quotient-never-corrected', '      w[J_PH] = borrow != 0 ? D_FIXADD : D_QCHK;',
     '      w[J_PH] = D_QCHK;'),
    ('split-dividend-shift-off-by-one',
     '    shl_limbs(c, SS, ao + w[TD_PC] * 2u * t, 2u * t, SS, wo, w[TD_SH], i0, i0 + n);',
     '    shl_limbs(c, SS, ao + w[TD_PC] * 2u * t, 2u * t, SS, wo, w[TD_SH] - (w[TD_SH] > 0),'
     ' i0, i0 + n);'),
    ('first-leaf-keeps-a-leading-zero', '    w[TD_C] = i; /* the zeros */',
     '    w[TD_C] = i - (i > 0); /* the zeros */'),
    ('reading-leaf-one-digit-short', '    uint64_t n = min64(end - first, k << b);',
     '    uint64_t n = min64(end - first, (k << b) - 1u);'),
    ('reading-pair-multiplies-the-low-half',
     '    return push_mul(c, SS, ao + (2u * w[FD_PC] + 1u) * t, t, SS, po + t - 1u, t, SS, to, mo);',
     '    return push_mul(c, SS, ao + 2u * w[FD_PC] * t, t, SS, po + t - 1u, t, SS, to, mo);'),
]

# Accounting plants: each must fail the work test under the probe only.
ACCOUNTING = [
    ('transform-pass-unreported', '    c->spent += 2u * (j1 - j0);\n    f[F_I] = j1;\n    if (j1 < h) {',
     '    c->spent += 1u;\n    f[F_I] = j1;\n    if (j1 < h) {'),
    ('transform-leaf-unreported', '    c->spent += ((uint64_t) s << s) + 1u;', '    c->spent += 1u;'),
    ('garner-unreported', '    c->spent += 2u * (j1 - j0);\n    f[F_I] = j1;\n    f[F_C] = carry;',
     '    c->spent += 1u;\n    f[F_I] = j1;\n    f[F_C] = carry;'),
    ('block-subtract-unreported', '    f[B_C] = borrow;\n    c->spent += k;\n    if (f[B_I] == n) {\n      if (borrow != 0) {\n        return GMATH_ERR_INTERNAL;\n      }\n      f[B_I] = t + 1u;',
     '    f[B_C] = borrow;\n    c->spent += 1u;\n    if (f[B_I] == n) {\n      if (borrow != 0) {\n        return GMATH_ERR_INTERNAL;\n      }\n      f[B_I] = t + 1u;'),
    ('reciprocal-assembly-unreported', '    f[R_C] = carry;\n    c->spent += k;\n    if (f[R_I] == n + 1u) {',
     '    f[R_C] = carry;\n    c->spent += 1u;\n    if (f[R_I] == n + 1u) {'),
    ('split-shift-unreported', '    w[TD_I] += n;\n    c->spent += n;\n    if (w[TD_I] == 2u * t) {',
     '    w[TD_I] += n;\n    c->spent += 1u;\n    if (w[TD_I] == 2u * t) {'),
    ('leaf-digits-unreported', '    c->spent += K;\n', '    c->spent += 1u;\n'),
    ('reading-pair-add-unreported', '    w[FD_C] = carry;\n    c->spent += n;',
     '    w[FD_C] = carry;\n    c->spent += 1u;'),
]


def output_tail(path):
    with path.open('rb') as stream:
        stream.seek(0, 2)
        stream.seek(max(0, stream.tell() - 4000))
        return stream.read().decode('utf-8', errors='replace')


def command(argv, log, env=None, timeout=1200):
    with log.open('w') as stream:
        try:
            result = subprocess.run(argv, stdout=stream, stderr=subprocess.STDOUT,
                                    env=env, timeout=timeout, check=False)
        except (OSError, subprocess.TimeoutExpired) as error:
            raise RuntimeError('%s: %s' % (log, error)) from error
    return result.returncode


def main():
    env = os.environ
    try:
        work = Path(env['PLANT_WORK'])
        cc = shlex.split(env['PLANT_CC'])
        cflags = shlex.split(env['PLANT_CFLAGS'])
        cxx = shlex.split(env['PLANT_CXX'])
        cxx_include = shlex.split(env['PLANT_CXX_INCLUDE'])
        ldflags = shlex.split(env['PLANT_LDFLAGS'])
        others = shlex.split(env['PLANT_OTHER_OBJS'])
        ld_path = env['PLANT_LD_PATH']
        corpus_dir = env['PLANT_CORPUS_DIR']
    except KeyError as error:
        raise RuntimeError('missing required environment setting %s' % error) from error
    work.mkdir(parents=True, exist_ok=True)
    objects = {}
    for kind, source in TESTS.items():
        for probed in (True, False):
            tag = '%s%s' % (kind, '' if probed else '-unprobed')
            obj = work / ('test-%s.o' % tag)
            log = work / ('test-compile-%s.log' % tag)
            rc = command(cxx + SMALL + (PROBE if probed else []) + cxx_include +
                         ['-c', str(source), '-o', str(obj)], log)
            if rc != 0:
                raise RuntimeError('test compile failed:\n%s' % output_tail(log))
            objects[(kind, probed)] = obj
    original = (SOURCE / 'job.c').read_text()
    run_env = dict(env, LD_LIBRARY_PATH=ld_path, GMATH_BIGINT_CORPUS_DIR=corpus_dir)

    def build(name, replacement, probed):
        stage = work / (name if probed else name + '-unprobed')
        stage.mkdir(parents=True, exist_ok=True)
        text = original
        if replacement is not None:
            old, new = replacement
            if old == new or text.count(old) != 1:
                raise RuntimeError('%s: replacement must match once (found %d)' %
                                   (name, text.count(old)))
            text = text.replace(old, new, 1)
        (stage / 'job.c').write_text(text)
        log = stage / 'compile.log'
        rc = command(cc + cflags + SMALL + (PROBE if probed else []) +
                     ['-I', str(SOURCE), '-c', str(stage / 'job.c'), '-o', str(stage / 'job.o')],
                     log)
        if rc != 0:
            raise RuntimeError('%s: compile failed:\n%s' % (name, output_tail(log)))
        return stage

    def run(name, stage, kind, probed):
        binary = stage / ('test-%s' % kind)
        log = stage / ('link-%s.log' % kind)
        rc = command(cxx + ['-o', str(binary), str(objects[(kind, probed)]),
                            str(stage / 'job.o')] + others + ldflags, log)
        if rc != 0:
            raise RuntimeError('%s: link failed:\n%s' % (name, output_tail(log)))
        log = stage / ('test-%s.log' % kind)
        rc = command([str(binary), '--gtest_filter=' + FILTERS[kind], '--gtest_brief=1'],
                     log, run_env)
        if rc not in (0, 1):
            raise RuntimeError('%s: %s test crashed or exited unexpectedly (%d):\n%s' %
                               (name, kind, rc, output_tail(log)))
        return rc, log

    stage = build('control', None, True)
    for kind in TESTS:
        rc, log = run('control', stage, kind, True)
        if rc != 0:
            raise RuntimeError('control: the %s test failed at the small thresholds:\n%s' %
                               (kind, output_tail(log)))
        print('  ok   %-44s %s passes' % ('control', kind), flush=True)
    for name, old, new in ARITHMETIC:
        stage = build(name, (old, new), False)
        rc, _ = run(name, stage, 'corpus', False)
        if rc != 1:
            raise RuntimeError('%s: defect escaped the corpus' % name)
        print('  ok   %-44s %s' % (name, 'detected by the corpus'), flush=True)
    for name, old, new in ACCOUNTING:
        stage = build(name, (old, new), True)
        rc, _ = run(name, stage, 'work', True)
        if rc != 1:
            raise RuntimeError('%s: defect escaped the probe' % name)
        stage = build(name, (old, new), False)
        rc, log = run(name, stage, 'work', False)
        if rc != 0:
            raise RuntimeError('%s: failed without the probe, so the probe is not what sees '
                               'it:\n%s' % (name, output_tail(log)))
        print('  ok   %-44s %s' % (name, 'detected by the probe only'), flush=True)
    print('check-bigint-subquadratic: the corpus and the work bound hold through the '
          'subquadratic methods, and every planted defect is caught')


if __name__ == '__main__':
    try:
        main()
    except RuntimeError as error:
        print('check-bigint-subquadratic: FAIL: %s' % error, file=sys.stderr)
        sys.exit(1)
