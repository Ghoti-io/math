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
from inverse_hyperbolic_reference import SEED, population

CANONICAL_SHA="131fc7b3bcfcbe4f2163a5f62368b4c43d5a2b2b5d5ffd67aedb7d43d16f1e32"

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
    if code!=1 or '[  FAILED  ] InverseHyperbolic.' not in output or 'inverse-hyperbolic: rejected at row' not in output or 'stage='+stage+' ' not in output:
        raise RuntimeError('defect failed outside intended numerical/state/loader assertion: '+str(log))

def validate(directory,seed=SEED,count=512,canonical=True):
    if not(0<=seed<1<<64 and 0<=count<=10000):raise ValueError('seed/count outside bounds')
    if (directory/'inverse-hyperbolic.corpus').stat().st_size>16*1024*1024:raise ValueError('reference file exceeds bound')
    data=(directory/'inverse-hyperbolic.corpus').read_bytes()
    pin=(directory/'inverse-hyperbolic.sha256').read_text()
    if canonical and hashlib.sha256(data).hexdigest()!=CANONICAL_SHA:raise ValueError('canonical target/residual payload differs')
    if pin!=hashlib.sha256(data).hexdigest()+'  inverse-hyperbolic.corpus\n':raise ValueError('hyperbolic SHA differs')
    if b'\r' in data or not data.endswith(b'\n'):raise ValueError('noncanonical LF')
    lines=data.decode('ascii').splitlines()
    if len(lines)<2:raise ValueError('missing headers')
    expected_header='# inverse-hyperbolic-v1 seed=%d count=%d MPFR-directed-1200/2400 mpmath-independent'%(seed,count)
    if lines[0]!=expected_header:raise ValueError('wrong requested population metadata')
    if lines[1]!='# width input asinh-target/flags/residual-low/high acosh-target/flags/residual-low/high atanh-target/flags/residual-low/high; residual scale=2^30 ULP':raise ValueError('wrong column/scale metadata')
    rows=[line.split() for line in lines[2:]]
    expected=[(width,word) for width in (64,32) for word in population(width,seed,count)]
    if len(rows)!=len(expected):raise ValueError('omitted/extra rows')
    for row,(width,word) in zip(rows,expected):
        if len(row)!=14 or row[0]!=str(width) or row[1]!=format(word,'0%dx'%(width//4)):raise ValueError('wrong input/population/order')
    return data

def verify_candidate(test,directory,data,log,inherited=None):
    env=dict(clean_env(inherited),GMATH_INVERSE_HYPERBOLIC_CORPUS_DIR=str(directory))
    if run([str(test)],log,env):raise RuntimeError('positive family control failed')
    output=log.read_text();rows=len(data.decode().splitlines())-2
    ran=re.findall(r'\[ RUN\s+\]\s+InverseHyperbolic\.(\w+)',output)
    passed=set(re.findall(r'\[\s+OK\s+\]\s+InverseHyperbolic\.(\w+)',output))
    skipped=set(re.findall(r'\[\s+SKIPPED\s+\]\s+InverseHyperbolic\.(\w+)',output))
    if len(ran)!=5 or set(ran)!=TEST_NAMES or passed|skipped!=TEST_NAMES or skipped-{'PreserveFlushToZeroControlAndState'}:
        raise RuntimeError('candidate omitted required family tests')
    loaded=[Path(line.removeprefix('inverse-hyperbolic: loaded ')).resolve() for line in output.splitlines() if line.startswith('inverse-hyperbolic: loaded ')]
    if not loaded or any(path!=(directory/'inverse-hyperbolic.corpus') for path in loaded):
        raise RuntimeError('candidate ignored requested reference directory')
    if 'inverse-hyperbolic: %d rows;'%rows not in output:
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
    data=validate(a.directory,a.seed if a.fresh else SEED,a.count if a.fresh else 512,canonical=not a.fresh)
    env=verify_candidate(a.test,a.directory,data,a.work/'control.log')
    if a.fresh:
        print('inverse-hyperbolic: complete requested fresh population/SHA/path/count/public API checks passed');return
    # Reference faults exercise the actual test loader/numerical/state checks;
    # every disposable source/object/binary is reclaimed before returning.
    with tempfile.TemporaryDirectory(prefix='reference-',dir=a.work) as temp:
        directory=Path(temp);env_bad=dict(env,GMATH_INVERSE_HYPERBOLIC_CORPUS_DIR=str(directory))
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
            (directory/'inverse-hyperbolic.corpus').write_text(text)
            require_defect([str(a.test)],a.work/(name+'.log'),env_bad,
                'accuracy' if name=='wrong-target' else 'reference' if name=='wrong-flags' else 'loader')
        for width in [64,32]:
            one=0x3ff0000000000000 if width==64 else 0x3f800000
            words=[one,one+(1<<(52 if width==64 else 23)),one-(1<<(52 if width==64 else 23))]
            for kind,word in enumerate(words):
                position=next(i for i,line in enumerate(lines[2:],2) if line.split()[:2]==[str(width),format(word,'0%dx'%(width//4))])
                fields=lines[position].split();field=2+4*kind;fields[field]=format(int(fields[field],16)+8,'0%dx'%(width//4))
                (directory/'inverse-hyperbolic.corpus').write_text('\n'.join(lines[:position]+[' '.join(fields)]+lines[position+1:])+'\n')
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
            'seed':data.replace(b'seed=20261107',b'seed=20261106',1),
            'columns':data.replace(b'scale=2^30',b'scale=2^29',1),
        }
        for name,payload in validators.items():
            (directory/'inverse-hyperbolic.corpus').write_bytes(payload)
            (directory/'inverse-hyperbolic.sha256').write_text(hashlib.sha256(payload).hexdigest()+'  inverse-hyperbolic.corpus\n')
            try:validate(directory)
            except ValueError:pass
            else:raise RuntimeError('payload defect escaped: '+name)
        (directory/'inverse-hyperbolic.corpus').write_bytes(data)
        (directory/'inverse-hyperbolic.sha256').write_text('0'*64+'  inverse-hyperbolic.corpus\n')
        try:validate(directory)
        except ValueError:pass
        else:raise RuntimeError('wrong digest escaped')
        for name,bounds in [('interval-inverted',('1','0')),('interval-outside',('-536870914','0'))]:
            fields=lines[2].split();fields[4:6]=bounds
            (directory/'inverse-hyperbolic.corpus').write_text('\n'.join(lines[:2]+[' '.join(fields)]+lines[3:])+'\n')
            require_defect([str(a.test)],a.work/(name+'.log'),env_bad,'reference' if name=='interval-inverted' else 'loader')
        # A parse-valid changed residual need not violate a one-ULP result
        # contract. Its integrity belongs to the complete-payload digest gate.
        fields=lines[2].split();fields[4:6]=['-1','0']
        shifted=('\n'.join(lines[:2]+[' '.join(fields)]+lines[3:])+'\n').encode()
        (directory/'inverse-hyperbolic.corpus').write_bytes(shifted)
        (directory/'inverse-hyperbolic.sha256').write_text(hashlib.sha256(shifted).hexdigest()+'  inverse-hyperbolic.corpus\n')
        try:validate(directory)
        except ValueError:pass
        else:raise RuntimeError('residual digest mutation escaped')
        # Demonstrate that a two-zero-row fake fresh report cannot pass the
        # public requested-population wrapper, even with a matching new digest.
        zero_rows=[next(line for line in lines[2:] if line.split()[:2]==[str(width),'0'*(width//4)]) for width in [64,32]]
        subset=('\n'.join(lines[:2]+zero_rows)+'\n').encode();(directory/'inverse-hyperbolic.corpus').write_bytes(subset)
        (directory/'inverse-hyperbolic.sha256').write_text(hashlib.sha256(subset).hexdigest()+'  inverse-hyperbolic.corpus\n')
        code=run([sys.executable,__file__,'--fresh','--seed',str(SEED),'--count','512','--test',str(a.test),'--directory',str(directory),'--work',str(directory/'fresh-control')],a.work/'fresh-truncation.log')
        if code!=1 or 'omitted/extra rows' not in (a.work/'fresh-truncation.log').read_text():raise RuntimeError('truncated fresh sample escaped requested population check')
        # The real test with its directory environment deliberately ignored
        # still passes its default data. The wrapper must reject that context.
        wrapper=directory/'ignore-directory.py'
        wrapper.write_text('#!'+sys.executable+'\nimport os\nos.environ.pop("GMATH_INVERSE_HYPERBOLIC_CORPUS_DIR",None)\nos.execv('+repr(str(a.test))+', ['+repr(str(a.test))+'])\n');wrapper.chmod(0o755)
        (directory/'inverse-hyperbolic.corpus').write_bytes(data)
        (directory/'inverse-hyperbolic.sha256').write_text(hashlib.sha256(data).hexdigest()+'  inverse-hyperbolic.corpus\n')
        try:verify_candidate(wrapper,directory,data,a.work/'ignored-directory.log')
        except RuntimeError as error:
            if 'ignored requested reference directory' not in str(error):raise
        else:raise RuntimeError('ignored directory escaped actual path check')
    hostile=dict(env,GTEST_FILTER='NoSuchSuite.*',GTEST_TOTAL_SHARDS='37',GTEST_SHARD_INDEX='36',GTEST_FAIL_FAST='1')
    verify_candidate(a.test,a.directory,data,a.work/'filter-shard-neutralized.log',hostile)
    with tempfile.TemporaryDirectory(prefix='filter-',dir=a.work) as temp:
        wrapper=Path(temp)/'filtered.py'
        wrapper.write_text('#!'+sys.executable+'\nimport os\nos.execv('+repr(str(a.test))+', ['+repr(str(a.test))+', "--gtest_filter=InverseHyperbolic.IndependentFamilyCorpusAndCallerState"])\n');wrapper.chmod(0o755)
        try:verify_candidate(wrapper,a.directory,data,a.work/'omitted-tests.log')
        except RuntimeError as error:
            if 'omitted required family tests' not in str(error):raise
        else:raise RuntimeError('omitted family tests escaped exact run-name check')
    # binary64 is in exp_log.c, binary32 in inverse_hyperbolic.c: each defect is planted
    # in its own file, and the other file's object, from the library, is the control.
    sources={name:Path('src/elementary',name).read_text() for name in ('inverse_hyperbolic.c','exp_log.c')}
    source=sources['inverse_hyperbolic.c']
    def plant(file,before,after,start=None,end=None):
        text=sources[file];i=text.index(start) if start else 0;j=text.index(end,i) if start else len(text)
        if text[i:j].count(before)!=1:raise RuntimeError('source defect anchor missing or repeated: '+before)
        return file,text[:i]+text[i:j].replace(before,after)+text[j:]
    F='inverse_hyperbolic.c';D='exp_log.c'
    public={fn:'double gmath_%s(double x) {\n  uint64_t '%fn for fn in ('asinh','acosh','atanh')}
    mutations={
      'float-errno':(F,'static float ih_float(float x,unsigned kind) {','static float ih_float(float x,unsigned kind) { errno=0;','state'),
      'float-mode':(F,'static float ih_float(float x,unsigned kind) {','static float ih_float(float x,unsigned kind) { (void)fesetround(FE_UPWARD);','state'),
      'float-incoming':(F,'static float ih_float(float x,unsigned kind) {','static float ih_float(float x,unsigned kind) { (void)feclearexcept(FE_ALL_EXCEPT);','state'),
      'forced-inexact':(F,'volatile double ignored=one+tiny;','volatile double ignored=one+tiny*0.0;','state'),
      'tiny-underflow':(F,'(void)gmath_underflow(0)','ih_inexact()','state'),
      'tiny-inexact':(F,'else ih_inexact();','else (void)0;','state'),
      'log-series':(F,'ih_log_coeff[n]','ih_log_coeff[n ? n : 1]','accuracy'),
      'acosh-product':(F,'ih_add(t,two)','ih_add(t,ih_times(two,0.5))','accuracy'),
      'asinh-local-sign':(F,'ih_add(arg,ih_div(square,ih_add(one,root)))','ih_add(arg,ih_neg(ih_div(square,ih_add(one,root))))','accuracy'),
      'asinh-general-root':(F,'ih_add(arg,root)','ih_add(arg,ih_times(root,0.5))','accuracy'),
      'atanh-denominator':(F,'gmath_two_sum(1.0,-a)','gmath_two_sum(1.0,a)','accuracy'),
      'atanh-half':(F,'ih_atanh_denominator(a))),0.5)','ih_atanh_denominator(a))),1.0)','accuracy'),
      'early-huge':(F,'if(a>=0x1p60)','if(a>=2.0)','accuracy'),
      'acosh-domain-float':(F,'if(sign||a<UINT32_C(0x3f800000))','if(a<UINT32_C(0x3f800000))','state'),
      'atanh-pole-float':(F,'(void)gmath_div_by_zero(0);','(void)0;','state'),
      'acosh-one-float':(F,'if(a==UINT32_C(0x3f800000))return 0.0f;','if(a==UINT32_C(0x3f800000)){ih_inexact();return 0.0f;}','state'),
      'signaling-invalid-float':(F,'if(!(a&UINT32_C(0x00400000)))(void)gmath_invalid();','if(0)(void)gmath_invalid();','state'),
      'acosh-domain-double':(D,'  return gmath_invalid(); /* below 1, -infinity included */','  return gmath_double(GMATH_QNAN_BITS);','state'),
      'acosh-negative-double':(D,'  if (xb == GMATH_INF_BITS) {\n    return x;\n  }\n  return gmath_invalid(); /* below 1','  if ((xb & GMATH_ABS_MASK) == GMATH_INF_BITS) {\n    return gmath_double(GMATH_INF_BITS);\n  }\n  return gmath_invalid(); /* below 1','state'),
      'atanh-pole-double':(D,'return gmath_div_by_zero(xb & GMATH_SIGN_BIT); /* the pole */','return gmath_double((xb & GMATH_SIGN_BIT) | GMATH_INF_BITS); /* the pole */','state'),
      'atanh-outside-double':(D,'  return gmath_invalid(); /* |x| > 1, infinities included */','  return gmath_double(GMATH_QNAN_BITS);','state'),
      'acosh-one-double':(D,'  if (xb == 0x3ff0000000000000ull) {\n    return 0.0;','  if (xb == 0x3ff0000000000000ull) {\n    return gmath_cr_tiny(1.0) * 0.0;','state'),
      'asinh-odd-sign':(D,'    y = gmath_cr_slow_result(gmath_cr_asinh_mp(rm_raw(ab, 52, 1023)), GMATH_CR_MP_ERROR);\n  }\n  return gmath_double(gmath_bits(y) | (xb & GMATH_SIGN_BIT));','    y = gmath_cr_slow_result(gmath_cr_asinh_mp(rm_raw(ab, 52, 1023)), GMATH_CR_MP_ERROR);\n  }\n  return y;','accuracy'),
      'atanh-odd-sign':(D,'    y = gmath_cr_slow_result(gmath_cr_atanh_mp(rm_raw(ab, 52, 1023)), GMATH_CR_MP_ERROR);\n  }\n  return gmath_double(gmath_bits(y) | (xb & GMATH_SIGN_BIT));','    y = gmath_cr_slow_result(gmath_cr_atanh_mp(rm_raw(ab, 52, 1023)), GMATH_CR_MP_ERROR);\n  }\n  return y;','accuracy'),
      'tiny-threshold-double':(D,'#define GMATH_CR_HYP_TINY 0x1p-27','#define GMATH_CR_HYP_TINY 0x1p-20','special'),
      'large-threshold-double':(D,'#define GMATH_CR_ARC_LARGE 0x1p26','#define GMATH_CR_ARC_LARGE 0x1p6','accuracy'),
    }
    for fn in ('asinh','acosh','atanh'):
        mutations['double-errno-'+fn]=(D,public[fn],public[fn].replace('{\n','{ errno=0;\n'),'state')
        mutations['double-mode-'+fn]=(D,public[fn],public[fn].replace('{\n','{ (void)fesetround(FE_UPWARD);\n'),'state')
        mutations['double-incoming-'+fn]=(D,public[fn],public[fn].replace('{\n','{ (void)feclearexcept(FE_ALL_EXCEPT);\n'),'state')
    variants={name:plant(file,before,after)+(stage,) for name,(file,before,after,stage) in mutations.items()}
    # Each arm of each binary64 edge: a signaling NaN raises invalid, a tiny argument
    # inexact (and underflow when the result is subnormal).
    edges={fn:('static double gmath_cr_%s_edge(double x) {'%fn,'double gmath_%s(double x) {'%fn) for fn in ('asinh','acosh','atanh')}
    for fn in ('asinh','acosh','atanh'):
        variants['signaling-invalid-'+fn]=plant(D,'    return gmath_nan_of(x);','    return gmath_double(GMATH_QNAN_BITS);',*edges[fn])+('state',)
    for fn in ('asinh','atanh'):
        variants['tiny-flags-'+fn]=plant(D,'    return gmath_cr_tiny(x);','    return x;',*edges[fn])+('state',)
    # Individual public results: one wrong at a chosen argument, and in a directed mode only.
    for fn,word in (('asinh','0x3ff0000000000000ull'),('acosh','0x4000000000000000ull'),('atanh','0x3fe0000000000000ull')):
        file,text=plant(D,public[fn],'static double gmath_%s_plain(double x) {\n  uint64_t '%fn)
        variants['result-'+fn]=(file,text+'\ndouble gmath_%s(double x) {\n  double value = gmath_%s_plain(x);\n  return gmath_bits(x) == %s ? value + 0x1p-48 : value;\n}\n'%(fn,fn,word),'accuracy')
    for fn,word,bad in (('asinh','0x3ff0000000000000ull','gmath_double(gmath_bits(value) ^ GMATH_SIGN_BIT)'),('atanh','0x3fe0000000000000ull','gmath_double(GMATH_QNAN_BITS)')):
        file,text=plant(D,public[fn],'static double gmath_%s_plain(double x) {\n  uint64_t '%fn)
        variants['directed-sanity-'+fn]=(file,text+'\ndouble gmath_%s(double x) {\n  double value = gmath_%s_plain(x);\n  return fegetround() != FE_TONEAREST && gmath_bits(x) == %s ? %s : value;\n}\n'%(fn,fn,word,bad),'sanity')
    words=['UINT32_C(0x3f800000)','UINT32_C(0x40000000)','UINT32_C(0x3f000000)']
    for kind,fn in enumerate(['asinhf','acoshf','atanhf']):
        before='float gmath_%s(float x){return ih_float(x,%d);}'%(fn,kind)
        variants['result-'+fn]=plant(F,before,'float gmath_%s(float x){float value=ih_float(x,%d);return ih_fbits(x)==%s?value+0x1p-18f:value;}'%(fn,kind,words[kind]))+('accuracy',)
    for fn,kind,word,bad in (('acoshf',1,'UINT32_C(0x40000000)','0.0f'),('atanhf',2,'UINT32_C(0x3f000000)','ih_float_of(ih_fbits(value)^UINT32_C(0x80000000))')):
        before='float gmath_%s(float x){return ih_float(x,%d);}'%(fn,kind)
        variants['directed-sanity-'+fn]=plant(F,before,'float gmath_%s(float x){float value=ih_float(x,%d);return fegetround()!=FE_TONEAREST&&ih_fbits(x)==%s?%s:value;}'%(fn,kind,word,bad))+('sanity',)
    cc=shlex.split(os.environ['INVH_CC']);cxx=shlex.split(os.environ['INVH_CXX'])
    cflags=shlex.split(os.environ['INVH_CFLAGS']);link=shlex.split(os.environ['INVH_LINK'])
    objects=shlex.split(os.environ['INVH_TEST_OBJ'])+shlex.split(os.environ.get('INVH_HELPER_OBJ',''))
    for obj in shlex.split(os.environ['INVH_RUNTIME_OBJ']):no_control_writes(Path(obj))
    with tempfile.TemporaryDirectory(prefix='source-',dir=a.work) as temp:
        directory=Path(temp);path=directory/'inverse_hyperbolic.c';obj=directory/'inverse_hyperbolic.o';exe=directory/'test'
        # A write followed by restoration evades before/after mode snapshots,
        # so calibrate the object-level prohibition with actual compiled code.
        restored=plant(D,public['asinh'],public['asinh'].replace('{\n','{ int saved=fegetround(); (void)fesetround(FE_TONEAREST); (void)fesetround(saved);\n'))[1]
        (directory/D).write_text('#include <fenv.h>\n'+restored)
        if run(cc+cflags+['-Isrc/elementary','-c',str(directory/D),'-o',str(directory/'exp_log.o')],a.work/'restored-control-compile.log'):raise RuntimeError('control-write fixture failed to compile')
        try:no_control_writes(directory/'exp_log.o')
        except ValueError:pass
        else:raise RuntimeError('restored control write escaped scoped object gate')
        # Isolated low-part calibration: dropping these parts can remain
        # within the public one-ULP tolerance, so inspect the actual reductions.
        # The binary32 results round away an error in the low part of a square
        # root or of a logarithm's argument, so those are inspected directly too.
        for name,before,after,expression in [
            ('acosh-subtraction','return gmath_two_sum(a,-1.0);','gmath_pair r={a-1.0,0.0};return r;',
             'gmath_pair r=ih_acosh_offset(0x1p54);return !(r.hi==0x1p54&&r.lo==-1.0);'),
            ('atanh-subtraction','return gmath_two_sum(1.0,-a);','gmath_pair r={1.0-a,0.0};return r;',
             'gmath_pair r=ih_atanh_denominator(0x1p-60);return !(r.hi==1.0&&r.lo==-0x1p-60);'),
            ('sqrt-correction','(residual.hi+residual.lo)/(2.0*s)','-4.0*(residual.hi+residual.lo)/(2.0*s)',
             'gmath_pair two={2.0,0.0},r=ih_sqrt(two);double e=r.lo+0x1.bdd3413b26456p-54;return !(r.hi==0x1.6a09e667f3bcdp0&&e<0x1p-100&&e>-0x1p-100);'),
            ('log-low-correction','y.lo/y.hi','-8.0*y.lo/y.hi',
             'gmath_pair y={3.0,0x1p-52},z={3.0,0.0},u=ih_log_pair(y),v=ih_log_pair(z);double e=((u.hi-v.hi)+(u.lo-v.lo))-0x1.5555555555555p-54;return !(e<0x1p-100&&e>-0x1p-100);')]:
            if before not in source:raise RuntimeError('compensation anchor missing')
            for fault,body in [(False,source),(True,source.replace(before,after))]:
                label=name+('-fault' if fault else '-control')
                path.write_text(body+'\nint main(void){'+expression+'}\n')
                if run(cc+cflags+['-Isrc/elementary','-c',str(path),'-o',str(obj)],a.work/(label+'-compile.log')):raise RuntimeError('compensation fixture compile failure')
                if run(cxx+[str(obj),os.environ['INVH_ARCHIVE']]+link+['-o',str(exe)],a.work/(label+'-link.log')):raise RuntimeError('compensation fixture link failure')
                if run([str(exe)],a.work/(label+'.log'))!=int(fault):raise RuntimeError('compensation low-part calibration failure')
        for name,(file,variant,stage) in variants.items():
            path=directory/file;obj=directory/(Path(file).stem+'.o')
            path.write_text('#include <errno.h>\n#include <fenv.h>\n'+variant)
            if run(cc+cflags+['-Isrc/elementary','-c',str(path),'-o',str(obj)],a.work/(name+'-compile.log')):raise RuntimeError('defect compile failed: '+name)
            if run(cxx+objects+[str(obj),os.environ['INVH_ARCHIVE']]+link+['-o',str(exe)],a.work/(name+'-link.log')):raise RuntimeError('defect link failed: '+name)
            require_defect([str(exe)],a.work/(name+'.log'),env,stage)
    print('inverse-hyperbolic: positive; loader, ordinary accuracy, residual, integrity, fresh population/path controls; %d numerical/state source defects plus four low-part controls/faults and restored-control object fault passed'%len(variants))
if __name__=='__main__':main()
