import random,sys
A=[1,1,1,0,1,0,0,0];B=[0,1,2,2,3,3,3,3]
def f(d,ip,enc,rev):
    d=bytearray(d);n=len(d)
    if n<5:return d
    lim=n-4;pos=0;pp=-1;mask=0
    while pos<lim:
        while pos<lim and (d[pos]&0xFE)!=0xE8:pos+=1
        if pos>=lim:break
        dd=pos-pp;pp=pos
        if dd>3:mask=0
        else:
            mask=(mask<<(dd-1))&7
            if mask:
                b=d[pos+4-B[mask]]
                t=(b not in(0,255)) if rev else (b in (0,255))
                if not A[mask] or t:
                    pp=pos;mask=((mask<<1)&7)|1;pos+=1;continue
        m=d[pos+4]
        if m in(0,255):
            src=(m<<24)|(d[pos+3]<<16)|(d[pos+2]<<8)|d[pos+1]
            for _it in range(64):
                dest=(src+(ip+pos+5))&0xFFFFFFFF if enc else (src-(ip+pos+5))&0xFFFFFFFF
                if mask==0:break
                i=B[mask];b=(dest>>(24-i*8))&255
                if b not in(0,255):break
                src=dest^((1<<(32-i*8))-1)
            d[pos+4]=(~(((dest>>24)&1)-1))&255
            d[pos+3]=(dest>>16)&255;d[pos+2]=(dest>>8)&255;d[pos+1]=dest&255
            pos+=5;mask=0
        else:
            mask=((mask<<1)&7)|1;pos+=1
    return d
random.seed(1)
for rev in(True,False):
    bad=0
    for _ in range(1500):
        x=bytes(random.choice([0xE8,0xE9,0,255,1,0x10]) if random.random()<.8 else random.randrange(256) for _ in range(64))
        if f(f(x,0,1,rev),0,0,rev)!=x:bad+=1
    print("paca-as-written" if rev else "lzma",bad)
