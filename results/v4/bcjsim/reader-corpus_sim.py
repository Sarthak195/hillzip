# Own Python port of paca x86 BCJ (paca_transforms.c:691-757, detect 759-775) applied per 256 KiB block
# with base_pc = blk_off, as paca_compress_v3 does (paca_codec.c:1035). Counts encode hangs and
# encode->decode mismatches. Input: MinGW-w64 (gcc) x86-64 PE files read as data.
import sys, os, re
ALLOWED=[1,1,1,0,1,0,0,0]; BITNUM=[0,1,2,2,3,3,3,3]
CAND=re.compile(b'[\xe8\xe9]')
class Hang(Exception): pass
def bcj(data, ip, enc, fixed=False, stats=None):
    size=len(data)
    if size<5: return
    limit=size-4; pos=0; prev=-1; mask=0
    while pos<limit:
        m=CAND.search(data,pos,limit)
        if not m: break
        pos=m.start()
        d=pos-prev; prev=pos
        inverted=False
        if d>3: mask=0
        else:
            mask=(mask<<(d-1))&7
            if mask:
                b=data[pos+4-BITNUM[mask]]; ms=(b==0 or b==255)
                skip=(not ALLOWED[mask]) or (ms if fixed else not ms)
                if skip:
                    mask=(mask<<1)|1; pos+=1; continue
                inverted=True
        msb=data[pos+4]
        if msb==0 or msb==255:
            src=msb<<24|data[pos+3]<<16|data[pos+2]<<8|data[pos+1]
            it=0
            while True:
                it+=1
                if it>64: raise Hang(pos)
                dest=(src+(ip+pos+5))&0xFFFFFFFF if enc else (src-(ip+pos+5))&0xFFFFFFFF
                if mask==0: break
                idx=BITNUM[mask]; b=(dest>>(24-idx*8))&0xFF
                if not (b==0 or b==255): break
                src=dest^((1<<(32-idx*8))-1)
            if inverted and stats is not None: stats.append(pos)
            data[pos+4]=0xFF if (dest>>24)&1 else 0
            data[pos+3]=(dest>>16)&0xFF; data[pos+2]=(dest>>8)&0xFF; data[pos+1]=dest&0xFF
            pos+=5; mask=0
        else:
            mask=(mask<<1)|1; pos+=1
def detect(blk):
    n=len(blk)
    if n<2048: return False
    s=min(n,32768); near=tot=0; i=0
    while i+5<=s:
        if blk[i]&0xFE==0xE8:
            tot+=1
            if blk[i+4] in (0,255): near+=1
            i+=5
        else: i+=1
    return near>=32 and near*100>=tot*55 and near*250>=s
d=sys.argv[1]; files=sorted(f for f in os.listdir(d) if f.lower().endswith(('.dll','.exe')))
buf=bytearray()
for f in files:
    buf+=open(os.path.join(d,f),'rb').read()
    if len(buf)>=int(sys.argv[2]): break
buf=buf[:int(sys.argv[2])]
B=1<<18; nb=(len(buf)+B-1)//B
det=hang=bad=badbytes=inv=0; hang_blocks=[]
for b in range(nb):
    off=b*B; blk=buf[off:off+B]
    if not detect(blk): continue
    det+=1
    e=bytearray(blk); st=[]
    try: bcj(e,off,1,stats=st)
    except Hang as h: hang+=1; hang_blocks.append((off,h.args[0])); continue
    inv+=len(st)
    dd=bytearray(e)
    try: bcj(dd,off,0)
    except Hang: print("decode hang block",off); continue
    nd=sum(1 for x,y in zip(dd,blk) if x!=y)
    if nd: bad+=1; badbytes+=nd
print("bytes",len(buf),"blocks",nb,"x86-detected",det,"encode-hang blocks",hang,hang_blocks[:5],
      "inverted-branch conversions (non-hang blocks)",inv,"blocks w/ mismatch",bad,"mismatched bytes",badbytes)
