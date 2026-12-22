#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-3.0-only
# Copyright (C) 2026 Corey Pennycuff
"""Complete-payload/population gate and focused family defect checks."""
import argparse
import hashlib
import os
import re
import sys
from pathlib import Path
import shlex
import subprocess
import tempfile
from hyperbolic_reference import SEED, population

TEST_NAMES={'IndependentFamilyCorpusAndCallerState','AnalyticSpecialValuesAndFlagPriority',
            'SymmetryMonotonicityAndBounds','ClosedCellsAndNormalSubnormalBoundary',
            'PreserveFlushToZeroControlAndState'}

def clean_env(env=None):
    return {key:value for key,value in (os.environ if env is None else env).items() if not key.startswith('GTEST_')}

def run(cmd,log,env=None):
    with log.open('w') as f:return subprocess.run(cmd,env=clean_env(env),stdout=f,stderr=subprocess.STDOUT,timeout=180).returncode

def require_defect(cmd,log,env,stage):
    code=run(cmd,log,env)
    output=log.read_text()
    if code!=1 or '[  FAILED  ] Hyperbolic.' not in output or 'hyperbolic: rejected at row' not in output or 'stage='+stage+' ' not in output:
        raise RuntimeError('defect failed outside intended numerical/state/loader assertion: '+str(log))

def validate(directory,seed=SEED,count=512):
    if not(0<=seed<1<<64 and 0<=count<=10000):raise ValueError('seed/count outside bounds')
    if (directory/'hyperbolic.corpus').stat().st_size>16*1024*1024:raise ValueError('reference file exceeds bound')
    data=(directory/'hyperbolic.corpus').read_bytes()
    pin=(directory/'hyperbolic.sha256').read_text()
    if pin!=hashlib.sha256(data).hexdigest()+'  hyperbolic.corpus\n':raise ValueError('hyperbolic SHA differs')
    if b'\r' in data or not data.endswith(b'\n'):raise ValueError('noncanonical LF')
    lines=data.decode('ascii').splitlines()
    if len(lines)<2:raise ValueError('missing headers')
    expected_header='# hyperbolic-v1 seed=%d count=%d MPFR-directed-1200/2400 mpmath-independent'%(seed,count)
    if lines[0]!=expected_header:raise ValueError('wrong requested population metadata')
    if lines[1]!='# width input sinh-target/flags/residual-low/high cosh-target/flags/residual-low/high tanh-target/flags/residual-low/high; residual scale=2^30 ULP':raise ValueError('wrong column/scale metadata')
    rows=[line.split() for line in lines[2:]]
    expected=[(width,word) for width in (64,32) for word in population(width,seed,count)]
    if len(rows)!=len(expected):raise ValueError('omitted/extra rows')
    for row,(width,word) in zip(rows,expected):
        if len(row)!=14 or row[0]!=str(width) or row[1]!=format(word,'0%dx'%(width//4)):raise ValueError('wrong input/population/order')
    return data

def verify_candidate(test,directory,data,log,inherited=None):
    env=dict(clean_env(inherited),GMATH_HYPERBOLIC_CORPUS_DIR=str(directory))
    if run([str(test)],log,env):raise RuntimeError('positive family control failed')
    output=log.read_text();rows=len(data.decode().splitlines())-2
    ran=re.findall(r'\[ RUN\s+\]\s+Hyperbolic\.(\w+)',output)
    passed=set(re.findall(r'\[\s+OK\s+\]\s+Hyperbolic\.(\w+)',output))
    skipped=set(re.findall(r'\[\s+SKIPPED\s+\]\s+Hyperbolic\.(\w+)',output))
    if len(ran)!=5 or set(ran)!=TEST_NAMES or passed|skipped!=TEST_NAMES or skipped-{'PreserveFlushToZeroControlAndState'}:
        raise RuntimeError('candidate omitted required family tests')
    loaded=[Path(line.removeprefix('hyperbolic: loaded ')).resolve() for line in output.splitlines() if line.startswith('hyperbolic: loaded ')]
    if not loaded or any(path!=(directory/'hyperbolic.corpus') for path in loaded):
        raise RuntimeError('candidate ignored requested reference directory')
    if 'hyperbolic: %d rows;'%rows not in output:
        raise RuntimeError('candidate did not report requested population count')
    return env

def no_control_writes(obj):
    undefined=subprocess.check_output(['nm','-u',str(obj)],text=True)
    if any(name in undefined for name in ['fesetround','fesetenv','feupdateenv','feholdexcept']):
        raise ValueError('runtime object references a control-writing operation')
    disassembly=subprocess.check_output(['objdump','-d',str(obj)],text=True).lower()
    if not re.search(r'<[^>]+>:',disassembly):raise RuntimeError('object inspection read no instructions')
    forbidden=r'\b(?:fldcw|ldmxcsr|vldmxcsr|frstor|fldenv|fxrstor\w*|xrstor\w*|sfpc|fscsr|fsrm|mtfs\w*)\b|\bmsr\s+fpcr|\bld\w*\s+[^\n]*%fsr'
    if re.search(forbidden,disassembly):raise ValueError('runtime object contains a control write')

def main():
    parser=argparse.ArgumentParser();parser.add_argument('--test',type=Path,required=True)
    parser.add_argument('--directory',type=Path,required=True);parser.add_argument('--work',type=Path,required=True)
    parser.add_argument('--fresh',action='store_true');parser.add_argument('--seed',type=int);parser.add_argument('--count',type=int)
    a=parser.parse_args();a.test=a.test.resolve();a.directory=a.directory.resolve();a.work.mkdir(parents=True,exist_ok=True)
    if a.fresh and (a.seed is None or a.count is None):raise ValueError('fresh verification requires seed and count')
    if not a.fresh and (a.seed is not None or a.count is not None):raise ValueError('seed/count options require --fresh')
    data=validate(a.directory,a.seed if a.fresh else SEED,a.count if a.fresh else 512)
    env=verify_candidate(a.test,a.directory,data,a.work/'control.log')
    if a.fresh:
        print('hyperbolic: complete requested fresh population/SHA/path/count/public API checks passed');return
    # Reference faults exercise the actual test loader/numerical/state checks;
    # every disposable source/object/binary is reclaimed before returning.
    with tempfile.TemporaryDirectory(prefix='reference-',dir=a.work) as temp:
        directory=Path(temp);env_bad=dict(env,GMATH_HYPERBOLIC_CORPUS_DIR=str(directory))
        lines=data.decode().splitlines()
        variants={'empty':'','missing-newline':data.decode().rstrip('\n'),'truncated':'\n'.join(lines[:2]+[lines[2].split()[0]])+'\n',
                  'wrong-width':'\n'.join(lines[:2]+[lines[2].replace('64 ','16 ',1)]+lines[3:])+'\n',
                  'oversized-word':'\n'.join(lines[:2]+[lines[2].replace('0000000000000000','f'*80,1)]+lines[3:])+'\n',
                  'oversized-residual':'\n'.join(lines[:2]+[lines[2].replace(' 0 0 ', ' '+'9'*80+' 0 ',1)]+lines[3:])+'\n',
                  'wrong-column-header':'\n'.join([lines[0],lines[1].replace('scale=2^30','scale=2^29')]+lines[2:])+'\n'}
        # Zero is an independently exact input, so changing its target must fail.
        fields=lines[2].split();fields[2]='3ff0000000000000'
        variants['wrong-target']='\n'.join(lines[:2]+[' '.join(fields)]+lines[3:])+'\n'
        fields=lines[2].split();fields[3]='2'
        variants['wrong-flags']='\n'.join(lines[:2]+[' '.join(fields)]+lines[3:])+'\n'
        for name,text in variants.items():
            (directory/'hyperbolic.corpus').write_text(text)
            require_defect([str(a.test)],a.work/(name+'.log'),env_bad,
                'accuracy' if name=='wrong-target' else 'reference' if name=='wrong-flags' else 'loader')
        for width in [64,32]:
            one=0x3ff0000000000000 if width==64 else 0x3f800000
            position=next(i for i,line in enumerate(lines[2:],2) if line.split()[:2]==[str(width),format(one,'0%dx'%(width//4))])
            for kind in range(3):
                fields=lines[position].split();field=2+4*kind;fields[field]=format(int(fields[field],16)+8,'0%dx'%(width//4))
                (directory/'hyperbolic.corpus').write_text('\n'.join(lines[:position]+[' '.join(fields)]+lines[position+1:])+'\n')
                require_defect([str(a.test)],a.work/('ordinary-result-%d-%d.log'%(width,kind)),env_bad,'accuracy')
        # Exercise every complete-payload protection even when an attacker
        # updates a digest to match a parse-valid, incomplete/wrong population.
        reordered=lines[:2]+[lines[3],lines[2]]+lines[4:]
        duplicate=lines[:2]+[lines[3],lines[3]]+lines[4:]
        validators={
            'omission':('\n'.join(lines[:-1])+'\n').encode(),
            'order':('\n'.join(reordered)+'\n').encode(),
            'duplicate':('\n'.join(duplicate)+'\n').encode(),
            'CRLF':data.replace(b'\n',b'\r\n'),
            'seed':data.replace(b'seed=20261105',b'seed=20261104',1),
            'columns':data.replace(b'scale=2^30',b'scale=2^29',1),
        }
        for name,payload in validators.items():
            (directory/'hyperbolic.corpus').write_bytes(payload)
            (directory/'hyperbolic.sha256').write_text(hashlib.sha256(payload).hexdigest()+'  hyperbolic.corpus\n')
            try:validate(directory)
            except ValueError:pass
            else:raise RuntimeError('payload defect escaped: '+name)
        (directory/'hyperbolic.corpus').write_bytes(data)
        (directory/'hyperbolic.sha256').write_text('0'*64+'  hyperbolic.corpus\n')
        try:validate(directory)
        except ValueError:pass
        else:raise RuntimeError('wrong digest escaped')
        for name,bounds in [('interval-inverted',('1','0')),('interval-outside',('-536870914','0'))]:
            fields=lines[2].split();fields[4:6]=bounds
            (directory/'hyperbolic.corpus').write_text('\n'.join(lines[:2]+[' '.join(fields)]+lines[3:])+'\n')
            require_defect([str(a.test)],a.work/(name+'.log'),env_bad,'reference' if name=='interval-inverted' else 'loader')
        # A parse-valid changed residual need not violate a one-ULP result
        # contract. Its integrity belongs to the complete-payload digest gate.
        fields=lines[2].split();fields[4:6]=['-1','0']
        shifted=('\n'.join(lines[:2]+[' '.join(fields)]+lines[3:])+'\n').encode()
        (directory/'hyperbolic.corpus').write_bytes(shifted)
        (directory/'hyperbolic.sha256').write_text(hashlib.sha256(data).hexdigest()+'  hyperbolic.corpus\n')
        try:validate(directory)
        except ValueError:pass
        else:raise RuntimeError('residual digest mutation escaped')
        # Demonstrate that a two-zero-row fake fresh report cannot pass the
        # public requested-population wrapper, even with a matching new digest.
        zero_rows=[next(line for line in lines[2:] if line.split()[:2]==[str(width),'0'*(width//4)]) for width in [64,32]]
        subset=('\n'.join(lines[:2]+zero_rows)+'\n').encode();(directory/'hyperbolic.corpus').write_bytes(subset)
        (directory/'hyperbolic.sha256').write_text(hashlib.sha256(subset).hexdigest()+'  hyperbolic.corpus\n')
        code=run([sys.executable,__file__,'--fresh','--seed',str(SEED),'--count','512','--test',str(a.test),'--directory',str(directory),'--work',str(directory/'fresh-control')],a.work/'fresh-truncation.log')
        if code!=1 or 'omitted/extra rows' not in (a.work/'fresh-truncation.log').read_text():raise RuntimeError('truncated fresh sample escaped requested population check')
        # The real test with its directory environment deliberately ignored
        # still passes its default data. The wrapper must reject that context.
        wrapper=directory/'ignore-directory.py'
        wrapper.write_text('#!'+sys.executable+'\nimport os\nos.environ.pop("GMATH_HYPERBOLIC_CORPUS_DIR",None)\nos.execv('+repr(str(a.test))+', ['+repr(str(a.test))+'])\n');wrapper.chmod(0o755)
        (directory/'hyperbolic.corpus').write_bytes(data)
        (directory/'hyperbolic.sha256').write_text(hashlib.sha256(data).hexdigest()+'  hyperbolic.corpus\n')
        try:verify_candidate(wrapper,directory,data,a.work/'ignored-directory.log')
        except RuntimeError as error:
            if 'ignored requested reference directory' not in str(error):raise
        else:raise RuntimeError('ignored directory escaped actual path check')
    hostile=dict(env,GTEST_FILTER='NoSuchSuite.*',GTEST_TOTAL_SHARDS='37',GTEST_SHARD_INDEX='36',GTEST_FAIL_FAST='1')
    verify_candidate(a.test,a.directory,data,a.work/'filter-shard-neutralized.log',hostile)
    with tempfile.TemporaryDirectory(prefix='filter-',dir=a.work) as temp:
        wrapper=Path(temp)/'filtered.py'
        wrapper.write_text('#!'+sys.executable+'\nimport os\nos.execv('+repr(str(a.test))+', ['+repr(str(a.test))+', "--gtest_filter=Hyperbolic.IndependentFamilyCorpusAndCallerState"])\n');wrapper.chmod(0o755)
        try:verify_candidate(wrapper,a.directory,data,a.work/'omitted-tests.log')
        except RuntimeError as error:
            if 'omitted required family tests' not in str(error):raise
        else:raise RuntimeError('omitted family tests escaped exact run-name check')
    # binary64 is in exp_log.c, binary32 in hyperbolic.c: each defect is planted in its
    # own file, and the other file's object, from the library, is the control.
    sources={name:Path('src/elementary',name).read_text() for name in ('hyperbolic.c','exp_log.c')}
    def region(file,start,end):
        text=sources[file];i=text.index(start);return i,text.index(end,i)
    def plant(file,before,after,start=None,end=None):
        text=sources[file];i,j=region(file,start,end) if start else (0,len(text))
        if text[i:j].count(before)!=1:raise RuntimeError('source defect anchor missing or repeated: '+before)
        return file,text[:i]+text[i:j].replace(before,after)+text[j:]
    F='hyperbolic.c';D='exp_log.c'
    public={fn:'double gmath_%s(double x) {\n  uint64_t '%fn for fn in ('sinh','cosh','tanh')}
    mutations={
      'float-errno':(F,'static float hy_float(float x,unsigned kind) {','static float hy_float(float x,unsigned kind) { errno=0;'),
      'float-mode':(F,'static float hy_float(float x,unsigned kind) {','static float hy_float(float x,unsigned kind) { (void)fesetround(FE_UPWARD);'),
      'float-incoming':(F,'static float hy_float(float x,unsigned kind) {','static float hy_float(float x,unsigned kind) { (void)feclearexcept(FE_ALL_EXCEPT);'),
      'forced-inexact':(F,'volatile double ignored=one+tiny;','volatile double ignored=one+tiny*0.0;'),
      'tiny-underflow':(F,'(void)gmath_underflow(0)','hy_inexact()'),
      'tiny-inexact':(F,'else hy_inexact();','else (void)0;'),
      'sinh-local-reciprocal':(F,'hy_add(t,hy_div(t,denominator))','t'),
      'cosh-local-square':(F,'hy_mul(t,t)','t'),
      'tanh-denominator':(F,'hy_add(t,two)','hy_add(t,hy_times(two,0.5))'),
      'exp-series':(F,'hy_exp_coeff[n]','hy_exp_coeff[n ? n : 1]'),
      'half-scale':(F,'exponent-half','exponent-half*0'),
      'early-large-approximation':(F,'if(a>=40.0)','if(a>=0.5)'),
      'cosh-reciprocal-sign':(F,'kind==0?hy_neg(reciprocal):reciprocal','hy_neg(reciprocal)'),
      'early-overflow-float':(F,'0x42b2d4fd','0x42b2d4fc'),
      'early-tanh-saturation-float':(F,'0x41200000','0x3f800000'),
      'signaling-invalid-float':(F,'if(!(a&UINT32_C(0x00400000)))(void)gmath_invalid();','if(0)(void)gmath_invalid();'),
      'double-odd-sign':(D,'gmath_cr_sinh_cosh_finite(gmath_double(ab), 0)) | (xb & GMATH_SIGN_BIT));','gmath_cr_sinh_cosh_finite(gmath_double(ab), 0)));'),
      'tanh-odd-sign':(D,'  return gmath_double(gmath_bits(y) | (xb & GMATH_SIGN_BIT));\n}\n\n/* ----','  return y;\n}\n\n/* ----'),
      'early-overflow-double':(D,'#define GMATH_CR_HYP_OVER 0x1.633ce8fb9f87ep9','#define GMATH_CR_HYP_OVER 0x1.633ce8fb9f87dp9'),
      'late-overflow-double':(D,'#define GMATH_CR_HYP_OVER 0x1.633ce8fb9f87ep9','#define GMATH_CR_HYP_OVER 0x1.633ce8fb9f87fp9'),
      'early-tanh-saturation-double':(D,'#define GMATH_CR_TANH_ONE 0x1.319999999999ap4','#define GMATH_CR_TANH_ONE 0x1p0'),
      'tiny-threshold-double':(D,'#define GMATH_CR_HYP_TINY 0x1p-27','#define GMATH_CR_HYP_TINY 0x1p-20'),
    }
    for fn in ('sinh','cosh','tanh'):
        mutations['double-errno-'+fn]=(D,public[fn],public[fn].replace('{\n','{ errno=0;\n'))
        mutations['double-mode-'+fn]=(D,public[fn],public[fn].replace('{\n','{ (void)fesetround(FE_UPWARD);\n'))
        mutations['double-incoming-'+fn]=(D,public[fn],public[fn].replace('{\n','{ (void)feclearexcept(FE_ALL_EXCEPT);\n'))
    variants={}
    state_names={'float-errno','float-mode','float-incoming','forced-inexact','tiny-underflow','tiny-inexact','early-overflow-double',
                 'early-overflow-float','signaling-invalid-float'}
    for name,(file,before,after) in mutations.items():
        variants[name]=plant(file,before,after)+('special' if name in ('late-overflow-double','tiny-threshold-double') else 'state' if name in state_names or name.startswith('double-') and name!='double-odd-sign' else 'accuracy',)
    # Each arm of each binary64 edge: a signaling NaN raises invalid, a tiny argument
    # inexact (and underflow when the result is subnormal), overflow its flag.
    edges={fn:('static double gmath_cr_%s_edge(double x) {'%fn,'double gmath_%s(double x) {'%fn) for fn in ('sinh','cosh','tanh')}
    for fn in ('sinh','cosh','tanh'):
        variants['signaling-invalid-'+fn]=plant(D,'    return gmath_nan_of(x);','    return gmath_double(GMATH_QNAN_BITS);',*edges[fn])+('state',)
    variants['tiny-flags-sinh']=plant(D,'    return gmath_cr_tiny(x);','    return x;',*edges['sinh'])+('state',)
    variants['tiny-flags-tanh']=plant(D,'    return gmath_cr_tiny(x);','    return x;',*edges['tanh'])+('state',)
    variants['tiny-inexact-cosh']=plant(D,'      (void)gmath_cr_tiny(1.0); /* inexact */','      (void)0;',*edges['cosh'])+('state',)
    variants['saturation-inexact-tanh']=plant(D,'    (void)gmath_cr_tiny(1.0); /* inexact */','    (void)0;',*edges['tanh'])+('state',)
    variants['overflow-flag-sinh']=plant(D,'  return gmath_overflow(gmath_bits(x) & GMATH_SIGN_BIT);','  return gmath_double((gmath_bits(x) & GMATH_SIGN_BIT) | GMATH_INF_BITS);',*edges['sinh'])+('state',)
    variants['overflow-flag-cosh']=plant(D,'  return gmath_overflow(0);','  return gmath_double(GMATH_INF_BITS);',*edges['cosh'])+('state',)
    variants['infinity-cosh']=plant(D,'    return gmath_double(GMATH_INF_BITS);','    return gmath_double(GMATH_QNAN_BITS);',*edges['cosh'])+('accuracy',)
    # Individual public results: one wrong at 1, and in a directed mode only.
    for fn in ('sinh','cosh','tanh'):
        file,text=plant(D,public[fn],'static double gmath_%s_plain(double x) {\n  uint64_t '%fn)
        variants['result-'+fn]=(file,text+'\ndouble gmath_%s(double x) {\n  double value = gmath_%s_plain(x);\n  return gmath_bits(x) == 0x3ff0000000000000ull ? value + 0x1p-48 : value;\n}\n'%(fn,fn),'accuracy')
    for fn,bad in (('sinh','gmath_double(gmath_bits(value) ^ GMATH_SIGN_BIT)'),('tanh','gmath_double(GMATH_QNAN_BITS)')):
        file,text=plant(D,public[fn],'static double gmath_%s_plain(double x) {\n  uint64_t '%fn)
        variants['directed-sanity-'+fn]=(file,'#include <fenv.h>\n'+text+'\ndouble gmath_%s(double x) {\n  double value = gmath_%s_plain(x);\n  return fegetround() != FE_TONEAREST && gmath_bits(x) == 0x3ff0000000000000ull ? %s : value;\n}\n'%(fn,fn,bad),'sanity')
    for fn,typ,kind,bits,one,offset in (('sinhf','float',0,'hy_fbits','UINT32_C(0x3f800000)','0x1p-18f'),('coshf','float',1,'hy_fbits','UINT32_C(0x3f800000)','0x1p-18f'),
                                        ('tanhf','float',2,'hy_fbits','UINT32_C(0x3f800000)','0x1p-18f')):
        before='float gmath_%s(float x){return hy_float(x,%d);}'%(fn,kind)
        variants['result-'+fn]=plant(F,before,'float gmath_%s(float x){float value=hy_float(x,%d);return hy_fbits(x)==%s?value+%s:value;}'%(fn,kind,one,offset))+('accuracy',)
    for fn,kind,bad in (('coshf',1,'0.0f'),('tanhf',2,'2.0f')):
        before='float gmath_%s(float x){return hy_float(x,%d);}'%(fn,kind)
        variants['directed-sanity-'+fn]=plant(F,before,'float gmath_%s(float x){float value=hy_float(x,%d);return fegetround()!=FE_TONEAREST&&hy_fbits(x)==UINT32_C(0x3f800000)?%s:value;}'%(fn,kind,bad))+('sanity',)
    cc=shlex.split(os.environ['HYP_CC']);cxx=shlex.split(os.environ['HYP_CXX'])
    cflags=shlex.split(os.environ['HYP_CFLAGS']);link=shlex.split(os.environ['HYP_LINK'])
    objects=shlex.split(os.environ['HYP_TEST_OBJ'])+shlex.split(os.environ.get('HYP_HELPER_OBJ',''))
    for obj in shlex.split(os.environ['HYP_RUNTIME_OBJ']):no_control_writes(Path(obj))
    with tempfile.TemporaryDirectory(prefix='source-',dir=a.work) as temp:
        directory=Path(temp);exe=directory/'test'
        # A write followed by restoration evades before/after mode snapshots,
        # so calibrate the object-level prohibition with actual compiled code.
        path=directory/D;obj=directory/'exp_log.o'
        restored=plant(D,public['sinh'],public['sinh'].replace('{\n','{ int saved=fegetround(); (void)fesetround(FE_TONEAREST); (void)fesetround(saved);\n'))[1]
        path.write_text('#include <fenv.h>\n'+restored)
        if run(cc+cflags+['-Isrc/elementary','-c',str(path),'-o',str(obj)],a.work/'restored-control-compile.log'):raise RuntimeError('control-write fixture failed to compile')
        try:no_control_writes(obj)
        except ValueError:pass
        else:raise RuntimeError('restored control write escaped scoped object gate')
        for name,(file,variant,stage) in variants.items():
            path=directory/file;obj=directory/(Path(file).stem+'.o')
            path.write_text('#include <errno.h>\n#include <fenv.h>\n'+variant)
            if run(cc+cflags+['-Isrc/elementary','-c',str(path),'-o',str(obj)],a.work/(name+'-compile.log')):raise RuntimeError('defect compile failed: '+name)
            if run(cxx+objects+[str(obj),os.environ['HYP_ARCHIVE']]+link+['-o',str(exe)],a.work/(name+'-link.log')):raise RuntimeError('defect link failed: '+name)
            require_defect([str(exe)],a.work/(name+'.log'),env,stage)
    print('hyperbolic: positive; loader, ordinary accuracy, residual, integrity, fresh population/path controls; %d numerical/state source defects and restored-control object fault passed'%len(variants))
if __name__=='__main__':main()
