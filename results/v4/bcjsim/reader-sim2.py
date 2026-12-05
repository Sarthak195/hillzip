# Independent Python port of paca x86_bcj_lzma_exact (codec/paca_transforms.c:691-757 @ d49c133)
# plus a port of LZMA SDK 9.20 x86_Convert (control). Scalar path only (NEON fast-skip only skips
# 16-byte windows with no E8/E9, which is equivalent).
import random, sys
ALLOWED=[1,1,1,0,1,0,0,0]; BITNUM=[0,1,2,2,3,3,3,3]
def isms(b): return b==0 or b==0xFF
def paca(data, ip, enc, fixed=False):
    data=bytearray(data); size=len(data)
    if size<5: return data
    limit=size-4; pos=0; prev=-1; mask=0
    while pos<limit:
        while pos<limit and (data[pos]&0xFE)!=0xE8: pos+=1
        if pos>=limit: break
        d=pos-prev; prev=pos
        if d>3: mask=0
        else:
            mask=(mask<<(d-1))&7
            if mask:
                b=data[pos+4-BITNUM[mask]]
                skip = (not ALLOWED[mask]) or (isms(b) if fixed else not isms(b))
                if skip:
                    prev=pos; mask=(mask<<1)|1; pos+=1; continue
        msb=data[pos+4]
        if isms(msb):
            src=msb<<24|data[pos+3]<<16|data[pos+2]<<8|data[pos+1]
            it=0
            while True:
                it+=1
                if it>1000: raise RuntimeError('HANG pos=%d'%pos)
                dest=(src+(ip+pos+5))&0xFFFFFFFF if enc else (src-(ip+pos+5))&0xFFFFFFFF
                if mask==0: break
                idx=BITNUM[mask]; b=(dest>>(24-idx*8))&0xFF
                if not isms(b): break
                src=dest^((1<<(32-idx*8))-1)
            data[pos+4]=0xFF if (dest>>24)&1 else 0
            data[pos+3]=(dest>>16)&0xFF; data[pos+2]=(dest>>8)&0xFF; data[pos+1]=dest&0xFF
            pos+=5; mask=0
        else:
            mask=(mask<<1)|1; pos+=1
    return data
def trial(n, fixed, seed):
    r=random.Random(seed)
    alpha=[0xE8,0xE9,0x00,0xFF,0x12,0x55]
    x=bytes(r.choice(alpha) for _ in range(n))
    y=paca(paca(x,0,1,fixed),0,0,fixed)
    return x, sum(a!=b for a,b in zip(x,y))

import random
for fixed in (False, True):
    bad=hang=0; diffb=0; ex=None; hx=None
    for sd in range(3000):
        r=random.Random(sd)
        x=bytes(r.choice([0xE8,0xE9,0x00,0xFF,0x12,0x55]) for _ in range(64))
        try:
            y=paca(paca(x,0,1,fixed),0,0,fixed)
        except RuntimeError as e:
            hang+=1; hx=hx or x; continue
        d=sum(a!=b for a,b in zip(x,y))
        if d: bad+=1; diffb+=d; ex=ex or x
    print("fixed" if fixed else "as-written", "roundtrip-fail",bad,"hang",hang,"of 3000; diff bytes",diffb)
    if ex: print(" example", ex.hex()); 
    if hx: print(" hang example", hx.hex())
