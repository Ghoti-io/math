# SPDX-License-Identifier: LGPL-3.0-only
# Copyright (C) 2026 Corey Pennycuff
"""Independent raw populations and exact packing for cancellation-safe APIs."""
from fractions import Fraction
import random
SEED=20261103
# Sixteen largest target-relative residual scores per function/format from
# MPFR/mpmath seed20261104/count4096, de-duplicated with both signs retained.
MIDPOINT_CASES={64:(0x3d0726c5d0e4afdb,0x3d0fffffffffffff,0x3d8fffffffffffff,0x3e0fffffffffffff,0x3fba000000000000,0x3fefffffffffffdb,0x400351798fda3816,0x400601dcd201e0b0,0x40203cc087d877ee,0x40206db06ae7d7d3,0x4039a22e7635043a,0x403b98bc48f18937,0x403d237f0750c865,0x4043fffffffffffd,0x4047acc0106c9960,0x404bee32d2e8e977,0x4052dd0da05fe307,0x4052fd557a946b42,0x40531a9dd3228a5d,0x405572755b2082f4,0x405a4fce7b3a362b,0x405e9754a25311d6,0x4078b70c269c510f,0x4085bf5bafff56cd,0x475456d123ae72e4,0x4e4baf4b7748b8dc,0x518fffffffffffff,0x6db7c112bbad8ae8),32:(0x337fffff,0x34000000,0x34000001,0x347fffff,0x357fffff,0x367fffff,0x377fffff,0x3b5f5ec8,0x3c000000,0x3f11f759,0x3f2d0000,0x3f7fffb8,0x3f800074,0x3fb53ecb,0x40000001,0x42004685,0x42646afd,0x4280ff32,0x4283fd38,0x42a7565d,0x572f47a4,0x72fe5af7)}

# Double arguments whose log1p or expm1 is hard to round. TABLE4: the worst cases
# of log1p, for all rounding modes (Brisebarre, Hanrot, Muller, Zimmermann,
# "Correctly-rounded evaluation of a function: why, how, and at what cost?", 2025).
# TINY: the arguments up to 2^-51 nearest to a midpoint, from
# tools/oracle/check_tiny_breakpoints.py. SEARCH: the hardest found among 2.4e9
# (log1p) and 1.9e9 (expm1) random arguments, within 2^-81 of a midpoint.
TABLE4_CASES=(0x3cd8000000000003,0xbcd7fffffffffffd)
TINY_CASES=(0x3c9ffffffffffffe,0x3c9fffffffffffff,0x3ca0000000000000,0x3ca6a09e667f3bcc,0x3ca6a09e667f3bcd,
            0x3cb0000000000000,0x3cbbb67ae8584caa,0x3cbbb67ae8584cab,0x3cbfffffffffffff)
SEARCH_CASES=(0x3e0b62fffb72c24c,0x41304982968f53df,0x3f1b2b8244a89eaf,0x3eaad5cf874faf60,0x3e5266045233e31d,
              0x3f5dd9b4e59e9f49,0x401578f5b28a6910,0x4179359ddca96407,0xbfc2599052d2ca4b,
              0xbfd4e9e2ef5529ae,0xbe1298dc607e8c3d,0x3fa0e9c84fdcff74,0xbe3be115cf799f32,0x3e405561f9f9409f,
              0x3fb770d107f7bfd7,0x40838de503be4b85,0xbfb98d3867992484)

def decode(word,width):
    p,bias=(52,1023) if width==64 else (23,127)
    sign=1<<(width-1);a=word&(sign-1);e=a>>p;m=a&((1<<p)-1)
    if e==2*bias+1:raise ValueError('nonfinite rational')
    if e:m+=1<<p
    return (-1 if word&sign else 1)*Fraction(m)*Fraction(2)**((e or 1)-bias-p)

def encode(q,width,negative_zero=False):
    p,bias=(52,1023) if width==64 else (23,127)
    sign=1<<(width-1) if q<0 or (not q and negative_zero) else 0;q=abs(q)
    if not q:return sign
    e=q.numerator.bit_length()-q.denominator.bit_length()
    if q<Fraction(2)**e:e-=1
    e=max(e,1-bias);value=q/Fraction(2)**(e-p);n,r=divmod(value.numerator,value.denominator)
    n+=int(2*r>value.denominator or (2*r==value.denominator and n%2))
    if n==1<<(p+1):n>>=1;e+=1
    if e>bias:return sign|((2*bias+1)<<p)
    return sign|(n if n<1<<p else ((e+bias)<<p)|(n-(1<<p)))

def population(width,seed,count,adversarial=True):
    p,bias=(52,1023) if width==64 else (23,127)
    sign=1<<(width-1);one=bias<<p;inf=(2*bias+1)<<p
    words={0,sign,inf,sign|inf,inf|1,sign|inf|1,inf|(1<<(p-1)),sign|inf|(1<<(p-1))}
    def add(word):
        word &= sign-1
        if 0<=word<inf:words.update((word,sign|word))
    centers=[0,1<<p,one,(bias-1)<<p,(bias-(60 if width==64 else 26))<<p,
             (bias+60)<<p,0x40862e42fefa39f0 if width==64 else 0x42b17218,
             encode(Fraction(40 if width==64 else 20),width),inf-1]
    for center in centers:
        for delta in range(-16,17):add(center+delta)
    for delta in range(-128,129):add(one+delta)
    for field in range(0,2*bias+1,8 if width==64 else 2):
        for mantissa in [0,1,(1<<p)-1]:add((field<<p)|mantissa)
    if adversarial:
        for exponent in [-60,-54,-53,-52,-51,-26,-25,-24,-23,-1,0,1,9,10,52,53,60]:
            center=encode(Fraction(2)**exponent,width)
            for delta in range(-8,9):add(center+delta)
        for bit in range(p-1):
            words.update((inf|(1<<bit),sign|inf|(1<<bit),
                          inf|(1<<(p-1))|(1<<bit),sign|inf|(1<<(p-1))|(1<<bit)))
        words.update((inf+(1<<(p-1))-1,sign|inf+(1<<(p-1))-1,inf+(1<<p)-1,sign|inf+(1<<p)-1))
    for i in range(1,257):add(encode(Fraction(i,256),width))
    # An exact rational ln2 approximation selects reduction boundaries without
    # reading implementation constants. Its omitted tail is below2^-405.
    ln2=2*sum((Fraction(1,3)**(2*n+1)/(2*n+1) for n in range(128)),Fraction())
    for n in sorted(set([-58,-57,-32,-1,0,1,2,31,63,127,128,255,511,512,1023,1024]+list(range(-50,1025,31)))):
        for q in [Fraction(n),Fraction(2*n+1,2)]:
            center=encode(abs(q*ln2),width)
            for delta in [-1,0,1]:add(center+delta)
    if adversarial:
        # Actual nearest transition to -1: exp(x)<=half the spacing above -1.
        boundary=encode((54 if width==64 else 25)*ln2,width)
        for delta in range(-8,9):add(boundary+delta)
        for word in MIDPOINT_CASES[width]:add(word)
        if width==64:
            for word in TABLE4_CASES+TINY_CASES+SEARCH_CASES:add(word)
            # x^2/2 is an odd number of half units of x = odd 2^(leading bit of odd-52),
            # so x+-x^2/2 is a midpoint exactly and the cubic term decides.
            for odd in [1,3,5,7,9,11,13,15,21,31,33,63,65,127,129,255,257,1023,1025,4095,4097,32767,32769]:
                add(encode(Fraction(odd)*Fraction(2)**(odd.bit_length()-1-52),width))
    rng=random.Random(seed+width)
    for _ in range(count):
        add(rng.randrange(inf));add(encode(Fraction(rng.randrange(-1024,1025),8)+Fraction(rng.getrandbits(p),1<<p),width))
    return sorted(words)
