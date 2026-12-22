#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-3.0-only
# Copyright (C) 2026 Corey Pennycuff
"""Real unary arctangent numerical/state defects in C17 and C++ callers."""
import json
import os
from pathlib import Path
import shlex
import subprocess
import time

def main():
 e=os.environ;work=Path(e['PLANT_WORK']);work.mkdir(parents=True,exist_ok=True);records=[]
 def words(name):return shlex.split(e[name])
 def run(cmd,label,status=0):
  start=time.time();r=subprocess.run(cmd,capture_output=True,text=True,timeout=180)
  (work/(label+'.log')).write_text(r.stdout+r.stderr);records.append(dict(label=label,command=cmd,returncode=r.returncode,elapsed_seconds=time.time()-start));(work/'commands.json').write_text(json.dumps(records,indent=2)+'\n')
  if r.returncode!=status:raise RuntimeError(label+' actual status '+str(r.returncode)+' expected '+str(status)+' '+r.stderr[-600:])
  return r
 source=Path('src/elementary/atan2.c').read_text()
 def build(label,text,status=1):
  file=work/(label+'.c');obj=work/(label+'.o');raw=work/(label+'-raw');unit=work/(label+'-unit')
  file.write_text('#include <errno.h>\n#include <fenv.h>\n'+text)
  run(words('PLANT_CC')+words('PLANT_CFLAGS')+['-Isrc/elementary','-c',str(file),'-o',str(obj)],label+'-compile')
  run(words('PLANT_CC')+words('PLANT_CFLAGS')+['tools/probe-atan.c',str(obj),e['PLANT_ARCHIVE']]+words('PLANT_LDFLAGS')+['-lm','-o',str(raw)],label+'-C-link')
  run(words('PLANT_CXX')+[e['PLANT_TEST_OBJ'],str(obj),e['PLANT_ARCHIVE']]+words('PLANT_UNIT_LDFLAGS')+['-lm','-o',str(unit)],label+'-CPP-link')
  result=run([str(raw),'tests/corpus'],label+'-C',status)
  if status and 'atan corpus invalid/accuracy/state failure' not in result.stderr:raise RuntimeError('atan source fault failed outside numerical/state layer '+label)
  run([str(unit),'--gtest_brief=1'],label+'-CPP',status)
  print('atan source/state '+label+' calibrated',flush=True)
 build('control',source,0)
 faults=[
 ('signaling-invalid-loss','  if (ab > GMATH_INF_BITS) {\n    return gmath_nan_of(x);\n  }\n  if (ab < gmath_bits(GMATH_ARC_TINY)) {','  if (ab > GMATH_INF_BITS) {\n    return gmath_double(GMATH_QNAN_BITS);\n  }\n  if (ab < gmath_bits(GMATH_ARC_TINY)) {'),
 ('quiet-invalid-gain','  if (ab > GMATH_INF_BITS) {\n    return gmath_nan_of(x);\n  }\n  if (ab < gmath_bits(GMATH_ARC_TINY)) {','  if (ab > GMATH_INF_BITS) {\n    return gmath_invalid();\n  }\n  if (ab < gmath_bits(GMATH_ARC_TINY)) {'),
 ('nan-payload','  if (ab > GMATH_INF_BITS) {\n    return gmath_nan_of(x);\n  }\n  if (ab < gmath_bits(GMATH_ARC_TINY)) {','  if (ab > GMATH_INF_BITS) {\n    (void)gmath_nan_of(x);\n    return gmath_double(xb | UINT64_C(0x0008000000000000));\n  }\n  if (ab < gmath_bits(GMATH_ARC_TINY)) {'),
 ('zero-inexact','    return gmath_cr_tiny(x);\n  }\n  return gmath_arc_constant(GMATH_PIO2_HI, xb ^ ab);','    (void)gmath_cr_tiny(1.0);\n    return gmath_cr_tiny(x);\n  }\n  return gmath_arc_constant(GMATH_PIO2_HI, xb ^ ab);'),
 ('zero-sign','    return gmath_cr_tiny(x);\n  }\n  return gmath_arc_constant(GMATH_PIO2_HI, xb ^ ab);','    return ab == 0 ? 0.0 : gmath_cr_tiny(x);\n  }\n  return gmath_arc_constant(GMATH_PIO2_HI, xb ^ ab);'),
 ('tiny-exact','    return gmath_cr_tiny(x);\n  }\n  return gmath_arc_constant(GMATH_PIO2_HI, xb ^ ab);','    return x;\n  }\n  return gmath_arc_constant(GMATH_PIO2_HI, xb ^ ab);'),
 ('normal-underflow-gain','    return gmath_cr_tiny(x);\n  }\n  return gmath_arc_constant(GMATH_PIO2_HI, xb ^ ab);','    if (ab == UINT64_C(0x0010000000000000)) {\n      (void)gmath_underflow(0);\n    }\n    return gmath_cr_tiny(x);\n  }\n  return gmath_arc_constant(GMATH_PIO2_HI, xb ^ ab);'),
 ('tiny-cutoff','#define GMATH_ARC_TINY 0x1p-30','#define GMATH_ARC_TINY 0x1p-26'),
 ('large-early','#define GMATH_ARC_LARGE 0x1p54','#define GMATH_ARC_LARGE 0x1p52'),
 ('constant-exact','  (void)gmath_cr_tiny(1.0); /* inexact */','  (void)0;'),
 ('large-constant','  return gmath_arc_constant(GMATH_PIO2_HI, xb ^ ab);','  return gmath_arc_constant(GMATH_PI_HI, xb ^ ab);'),
 ('large-sign','  return gmath_arc_constant(GMATH_PIO2_HI, xb ^ ab);','  return gmath_arc_constant(GMATH_PIO2_HI, 0);'),
 ('general-sign','    return gmath_arc_slow_result(gmath_arc_atan2_mp(x, 1.0));\n  }\n  return gmath_flip(y, xb ^ ab);','    return gmath_arc_slow_result(gmath_arc_atan2_mp(x, 1.0));\n  }\n  return y;'),
 ('slow-abscissa','gmath_arc_slow_result(gmath_arc_atan2_mp(x, 1.0))','gmath_arc_slow_result(gmath_arc_atan2_mp(x, -1.0))'),
 ('undecided-accepted','  if (!gmath_cr_test(w.hi, w.lo, err, &y)) {\n    return gmath_arc_slow_result(gmath_arc_atan2_mp(x, 1.0));','  if (gmath_cr_test(w.hi, w.lo, err, &y) > 1) {\n    return gmath_arc_slow_result(gmath_arc_atan2_mp(x, 1.0));')]
 marker='double gmath_atan(double x) {\n'
 for label,operation in [('errno-zero','errno=0;'),('errno-clean','if(errno==0)errno=17;'),('incoming-inexact','(void)feclearexcept(FE_INEXACT);'),('incoming-invalid','(void)feclearexcept(FE_INVALID);'),('mixed-incoming','if((fetestexcept(FE_INVALID|FE_DIVBYZERO)&(FE_INVALID|FE_DIVBYZERO))==(FE_INVALID|FE_DIVBYZERO))(void)feclearexcept(FE_DIVBYZERO);'),('mode','(void)fesetround(FE_TONEAREST);')]:faults.append((label,marker,marker+'  '+operation+'\n'))
 for label,old,new in faults:
  if source.count(old)!=1:raise RuntimeError('atan mutation anchor differs '+label)
  build(label,source.replace(old,new,1))
 macros=run(words('PLANT_CC')+words('PLANT_CFLAGS')+['-dM','-E','src/elementary/atan2.c'],'macros').stdout
 if '#define __SSE__ ' in macros:
  operation='uint32_t control;__asm__ volatile("stmxcsr %0":"=m"(control)::"memory");control^=UINT32_C(0x8000);__asm__ volatile("ldmxcsr %0"::"m"(control):"memory");'
  build('native-control',source.replace(marker,marker+'  '+operation+'\n',1))
 else:print('atan SSE control plant SKIPPED: actual compiler target lacks SSE',flush=True)
 print('atan %d source/state plants and supported native control defect detect in C17/C++, with passing control'%len(faults),flush=True)
if __name__=='__main__':
 try:main()
 except (OSError,ValueError,RuntimeError,subprocess.SubprocessError) as error:raise SystemExit('atan plants: FAIL: '+str(error))
