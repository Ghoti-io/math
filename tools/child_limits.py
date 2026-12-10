# SPDX-License-Identifier: LGPL-3.0-only
# Copyright (C) 2026 Corey Pennycuff
"""A limit on a gate's child process that does not depend on how busy the host is.

A wall-clock timeout fails a gate on a loaded host even though the child did
exactly the work it always does.  cpu_limit(seconds) instead limits the
child's CPU time (RLIMIT_CPU, so the kernel ends it with SIGXCPU), which load
does not change, and keeps a wall-clock timeout of WALL_FACTOR times as long
only to end a child that blocks without running.  Pass the result to
subprocess.run as keyword arguments:

    subprocess.run(args, ..., **cpu_limit(1800))

Each caller states the CPU time it measured and the margin it chose.  Where
the resource module is missing (Windows), only the wall-clock timeout applies.
"""
import signal

try:
    import resource
except ImportError:  # not POSIX
    resource = None

WALL_FACTOR = 4


def cpu_limit(seconds):
    """subprocess.run keyword arguments limiting a child to `seconds` of CPU."""
    limits = {'timeout': seconds * WALL_FACTOR}
    if resource is not None:
        def apply():
            resource.setrlimit(resource.RLIMIT_CPU, (seconds, seconds + 5))
        limits['preexec_fn'] = apply
    return limits


def describe(returncode, seconds):
    """A reason for a child's status when it was ended by its CPU limit, else ''."""
    if resource is not None and returncode in (-signal.SIGXCPU, -signal.SIGKILL):
        return ' (its CPU limit of %d s: SIGXCPU at the soft limit, SIGKILL 5 s later)' % seconds
    return ''
