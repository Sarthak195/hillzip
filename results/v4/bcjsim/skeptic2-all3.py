import sys, os, random
ALLOWED=[1,1,1,0,1,0,0,0]; BITNUM=[0,1,2,2,3,3,3,3]
def bcj(data, ip, enc, fixed=False):
    d=bytearray(data); size=len(d)
    if size<5: return d
    limit=size-4; pos=0; prev=-1; mask=0
    M=0xFFFFFFFF
    while pos<limit:
        while pos<limit and (d[pos]&0xFE)!=0xE8: pos+=1
        if pos>=limit: break
        dd=pos-prev if prev>=0 else (pos+1)  # size_t wrap: pos-(-1)=pos+1
        prev=pos
        if dd>3: mask=0
        else:
            mask=(mask<<(dd-1))&7
            if mask:
                b=d[pos+4-BITNUM[mask]]
                msbtest = (b==0 or b==0xFF)
                skip = (not ALLOWED[mask]) or (msbtest if fixed else (not msbtest))
                if skip:
                    prev=pos; mask=((mask<<1)|1); pos+=1; continue
        msb=d[pos+4]
        if msb in (0,0xFF):
            src=(msb<<24)|(d[pos+3]<<16)|(d[pos+2]<<8)|d[pos+1]
            _n=0
            while True:
                _n+=1
                if _n>1000: raise RuntimeError('LOOP')
                dest=(src+(ip+pos+5))&M if enc else (src-(ip+pos+5))&M
                if mask==0: break
                idx=BITNUM[mask]
                b=(dest>>(24-idx*8))&0xFF
                if b!=0 and b!=0xFF: break
                src=dest^((1<<(32-idx*8))-1)
            d[pos+4]=(~(((dest>>24)&1)-1))&0xFF
            d[pos+3]=(dest>>16)&0xFF; d[pos+2]=(dest>>8)&0xFF; d[pos+1]=dest&0xFF
            pos+=5; mask=0
        else:
            mask=((mask<<1)|1); pos+=1
    return d
def test(data,blk=262144,fixed=False):
    bad=0;first=None
    for off in range(0,len(data),blk):
        b=data[off:off+blk]
        e=bcj(b,off,True,fixed); r=bcj(e,off,False,fixed)
        if bytes(r)!=bytes(b):
            bad+=1
            if first is None:
                first=off+next(i for i in range(len(b)) if r[i]!=b[i])
    return bad,first


import sys
for p in ["C:/Windows/System32/ntdll.dll","C:/Windows/System32/kernel32.dll","C:/Windows/System32/shell32.dll"]:
    data=open(p,'rb').read(3_000_000)
    for fixed in (True,False):
        bad=0;hang=0;nb=0;first=None
        for off in range(0,len(data),262144):
            b=data[off:off+262144];nb+=1
            try:
                e=bcj(b,off,True,fixed); r=bcj(e,off,False,fixed)
                if bytes(r)!=bytes(b):
                    bad+=1
                    if first is None: first=off+next(i for i in range(len(b)) if r[i]!=b[i])
            except RuntimeError: hang+=1
        print(p.split('/')[-1],"fixed" if fixed else "as-written","blocks",nb,"bad",bad,"hang",hang,"first",first,flush=True)
