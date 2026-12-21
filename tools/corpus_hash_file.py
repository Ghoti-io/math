# SPDX-License-Identifier: LGPL-3.0-only
# Copyright (C) 2026 Corey Pennycuff
# This file is part of Ghoti.io Math, distributed under the GNU Lesser General
# Public License version 3; see COPYING.LESSER.
"""Read the aggregate line pair of tests/corpus/trig.hash.

check-corpus-hash is the gate on that file's values.  The checkers that run the
hash probe over an overlay of the corpus compare its aggregate with this one, so
that a deliberate change of a result is recorded in one place.
"""

from pathlib import Path


def aggregate(path='tests/corpus/trig.hash'):
    """The (hash, count) of the aggregate, as strings; an error unless there is one of each."""
    found = {'hash': [], 'count': []}
    for line in Path(path).read_text().splitlines():
        fields = line.split()
        if len(fields) == 2 and fields[0] in found:
            found[fields[0]].append(fields[1])
    if any(len(values) != 1 for values in found.values()):
        raise RuntimeError('%s has no single aggregate hash and count' % path)
    return found['hash'][0], found['count'][0]
