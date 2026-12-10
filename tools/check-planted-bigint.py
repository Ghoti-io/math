#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-3.0-only
# Copyright (C) 2026 Corey Pennycuff
"""Prove the bounded-work test (tests/unit/test_bigint_work.cpp) rejects jobs
that break the work bound, and that its instrument sees work the job does not
report.

The test and src/bigint/job.c are compiled with GMATH_BIGINT_WORK_PROBE, which
counts every limb, digit and character a job touches.  The unmodified control
must pass under the probe: that is the bound checked against a measure the
job does not supply.  Then each plant must fail it:

* a step that does more than a quantum, or ignores or stops short of its
  budget, is caught by the job's own report (spent < budget + Q, and
  spent >= budget unless finished);
* a pass whose work is under-reported keeps the report within the bound,
  and is caught only by the probe: each of these plants is also run without
  the probe, where it must pass, so it is the probe that sees it.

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
TEST = Path('tests/unit/test_bigint_work.cpp')
FILTER = 'BigIntWork.*'

PROBE_ONLY = None  # the plants after this marker are seen only by the probe

PLANTS = [
    # Caught by the report: a quantum larger than stated.
    ('linear-chunk-larger-than-stated', 'return min64(GMI_CH, end - i);',
     'return min64(GMI_CH * 64u, end - i);'),
    ('schoolbook-threshold-larger-than-stated', '#define GMI_KT 32u', '#define GMI_KT 64u'),
    # Caught by the report: the budget not honoured.
    ('step-ignores-budget', 'c->budget = budget_bits / 32u + (budget_bits % 32u != 0);',
     'c->budget = UINT64_MAX;'),
    ('step-stops-short', '    if (c->spent >= c->budget) {',
     '    if (c->spent + 2u >= c->budget) {'),
    # Caught only by the probe: work done but not reported.
    PROBE_ONLY,
    ('schoolbook-unreported', '      c->spent += 2u * n + xa * ya;',
     '      c->spent += 2u * n;'),
    ('division-pass-unreported', '    w[TD_C] = rem;\n    c->spent += k;',
     '    w[TD_C] = rem;\n    c->spent += 1u;'),
    ('multiply-subtract-unreported', '    f[K_B] = borrow;\n    c->spent += k;',
     '    f[K_B] = borrow;\n    c->spent += k / 2u;'),
    ('karatsuba-add-unreported',
     '    f[F_C] = carry;\n    c->spent += k;\n    if (f[F_I] == len) {',
     '    f[F_C] = carry;\n    c->spent += 1u;\n    if (f[F_I] == len) {'),
    ('copy-unreported', '    PROBE_SPAN(2u * k);\n  }\n  c->spent += k;',
     '    PROBE_SPAN(2u * k);\n  }\n  c->spent += k / 4u;'),
]


def output_tail(path):
    with path.open('rb') as stream:
        stream.seek(0, 2)
        stream.seek(max(0, stream.tell() - 4000))
        return stream.read().decode('utf-8', errors='replace')


def command(argv, log, env=None, timeout=300):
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
    except KeyError as error:
        raise RuntimeError('missing required environment setting %s' % error) from error
    work.mkdir(parents=True, exist_ok=True)
    probe = ['-DGMATH_BIGINT_WORK_PROBE']
    test_objects = {}
    for probed in (True, False):
        obj = work / ('test_bigint_work%s.o' % ('' if probed else '-unprobed'))
        log = work / ('test-compile%s.log' % ('' if probed else '-unprobed'))
        rc = command(cxx + (probe if probed else []) + cxx_include +
                     ['-c', str(TEST), '-o', str(obj)], log)
        if rc != 0:
            raise RuntimeError('test compile failed:\n%s' % output_tail(log))
        test_objects[probed] = obj
    original = (SOURCE / 'job.c').read_text()
    run_env = dict(env, LD_LIBRARY_PATH=ld_path)

    def build_run(name, replacement=None, probed=True):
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
        compile_log = stage / 'compile.log'
        rc = command(cc + cflags + (probe if probed else []) + ['-I', str(SOURCE), '-c', str(stage / 'job.c'),
                                            '-o', str(stage / 'job.o')], compile_log)
        if rc != 0:
            raise RuntimeError('%s: compile failed:\n%s' % (name, output_tail(compile_log)))
        link_log = stage / 'link.log'
        binary = stage / 'testBigintWork'
        rc = command(cxx + ['-o', str(binary), str(test_objects[probed]), str(stage / 'job.o')] +
                     others + ldflags, link_log)
        if rc != 0:
            raise RuntimeError('%s: link failed:\n%s' % (name, output_tail(link_log)))
        test_log = stage / 'test.log'
        rc = command([str(binary), '--gtest_filter=' + FILTER, '--gtest_brief=1'],
                     test_log, run_env)
        if rc not in (0, 1):
            raise RuntimeError('%s: test crashed or exited unexpectedly (%d):\n%s' %
                               (name, rc, output_tail(test_log)))
        if not probed:
            if rc != 0:
                raise RuntimeError('%s: failed without the probe, so the probe is not what '
                                   'sees it:\n%s' % (name, output_tail(test_log)))
            print('  ok   %-42s %s' % (name, 'passes without the probe'), flush=True)
            return
        if replacement is None and rc != 0:
            raise RuntimeError('%s: unmodified control failed under the probe:\n%s' %
                               (name, output_tail(test_log)))
        if replacement is not None and rc != 1:
            raise RuntimeError('%s: defect escaped the tests' % name)
        print('  ok   %-42s %s' % (name, 'passes' if replacement is None else 'detected'),
              flush=True)

    build_run('control')
    probe_only = False
    for plant in PLANTS:
        if plant is PROBE_ONLY:
            probe_only = True
            continue
        name, old, new = plant
        build_run(name, (old, new))
        if probe_only:
            build_run(name, (old, new), probed=False)
    print('check-planted-bigint: every planted defect is caught, and the control passes')


if __name__ == '__main__':
    try:
        main()
    except RuntimeError as error:
        print('check-planted-bigint: FAIL: %s' % error, file=sys.stderr)
        sys.exit(1)
