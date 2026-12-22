#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-3.0-only
# Copyright (C) 2026 Corey Pennycuff
"""Rebuild the own-project pre-optimization Float cube root, without modifying Git.

Compile with the current caller-supplied library arguments, then rename only
its public symbol. Metadata identifies declared source and actual build bytes.

The prior Float function called the Double cube root, which has since become
correctly rounded; the prior revision's Double cube root is therefore built
alongside it, linked into the one object, and its symbol made local, so that the
baseline is the prior arithmetic and not the prior caller of the present kernel.
"""
import argparse
import hashlib
import json
from pathlib import Path
import shlex
import subprocess
import sys
from adjacent_baseline import compiler_digest,digest_file,flags_digest
REVISION='412417c7a0edc5b0066296e578400dd21d4685e4'

def run(args):
    return subprocess.check_output(args,stderr=subprocess.STDOUT,timeout=120)

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--out',type=Path,required=True);p.add_argument('--cc',required=True);p.add_argument('--flags',required=True)
    p.add_argument('--nm',default='nm');p.add_argument('--objcopy',default='objcopy');a=p.parse_args()
    if run(['git','rev-parse',REVISION+'^{commit}']).decode().strip()!=REVISION:raise RuntimeError('prior revision unavailable')
    source=run(['git','show',REVISION+':src/elementary/float_cbrt.c'])
    double=run(['git','show',REVISION+':src/elementary/cbrt.c'])
    table=run(['git','show',REVISION+':src/elementary/cbrt_table.h'])
    helper=run(['git','show',REVISION+':src/elementary/elem_common.h'])
    # The prior source is compiled with its own helper; the metadata records the current one too.
    current_helper=Path('src/elementary/elem_common.h').read_bytes()
    a.out.mkdir(parents=True,exist_ok=True)
    (a.out/'float_cbrt.c').write_bytes(source);(a.out/'elem_common.h').write_bytes(helper)
    (a.out/'cbrt.c').write_bytes(double);(a.out/'cbrt_table.h').write_bytes(table)
    single=a.out/'float.o';kernel=a.out/'double.o';public=a.out/'public.o';prior=a.out/'prior.o'
    cc=shlex.split(a.cc);flags=shlex.split(a.flags)
    run(cc+flags+['-c',str(a.out/'float_cbrt.c'),'-o',str(single)])
    run(cc+flags+['-c',str(a.out/'cbrt.c'),'-o',str(kernel)])
    def symbols(path):
        return [line.split()[-1] for line in run(shlex.split(a.nm)+['-g','--defined-only',str(path)]).decode().splitlines() if line.strip() and not line.split()[-1].startswith(('__x86.get_pc_thunk.','__sparc_get_pc_thunk.'))]
    names=symbols(single);kernels=symbols(kernel)
    if len(names)!=1 or not names[0].endswith('_gmath_cbrtf'):raise RuntimeError('unexpected public symbols')
    if len(kernels)!=1 or not kernels[0].endswith('_gmath_cbrt'):raise RuntimeError('unexpected prior Double symbols')
    run(cc+['-r','-nostdlib','-o',str(public),str(single),str(kernel)])
    run(shlex.split(a.objcopy)+['--redefine-sym',names[0]+'=gmath_cbrtf_prior','--localize-symbol',kernels[0],str(public),str(prior)])
    if symbols(prior)!=['gmath_cbrtf_prior']:raise RuntimeError('prior public symbol rename failed')
    metadata=dict(revision=REVISION,object_sha256=digest_file(prior),flags_sha256=flags_digest(flags),compiler_sha256=compiler_digest(a.cc),source_sha256=hashlib.sha256(source).hexdigest(),double_source_sha256=hashlib.sha256(double).hexdigest(),table_sha256=hashlib.sha256(table).hexdigest(),helper_sha256=hashlib.sha256(helper).hexdigest(),current_helper_sha256=hashlib.sha256(current_helper).hexdigest(),compiler_command=cc,library_arguments=flags)
    Path(str(prior)+'.json').write_text(json.dumps(metadata,indent=2)+'\n')
    print('cbrtf prior object rebuilt from '+REVISION+': '+str(prior))

if __name__=='__main__':
    try:main()
    except (OSError,ValueError,RuntimeError,subprocess.SubprocessError) as error:
        output=getattr(error,'output',None)
        if output:print(output.decode(errors='replace')[-4000:] if isinstance(output,bytes) else output[-4000:],file=sys.stderr)
        raise SystemExit('cbrtf baseline build: FAIL: '+str(error))
