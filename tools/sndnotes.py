"""Sound logs (tools/snd.sh) -> notes. C140 voices become (start, end, sample, per-frame rate and volume)."""
import numpy as np,os,sys
FPS=60.0
def load(p):
    L=[]
    for l in open(p):
        l=l.split()
        if len(l)!=4:break
        t,k,r,d=l;L.append((float(t),k,int(r,16),int(d,16)))
    return L
class Voices:
    def __init__(s,romdir):
        s.v=[np.fromfile(os.path.join(romdir,f),np.uint8) for f in('rts_voi1.3m','rts_voi2.3l')]
        i=np.arange(256);j=np.where(i<128,i,i-256);s1=j&7;s2=np.abs(j>>3)&31      # C140 compressed samples
        t=((0x80<<s1)&0xff00)+(s2<<np.where(s1>0,s1+3,4));s.t=np.where(j<0,-t,t)
    def pcm(s,k):
        bank,a,b,mode=k
        d=s.v[bank>>5&1][((bank&7)<<16)+a:((bank&7)<<16)+b]
        return s.t[d].astype(float) if mode&8 else d.astype(np.int8).astype(float)*256
def pcm_notes(L):
    """list of dict(v,t,e,key=(bank,start,end,mode),loop, chg=[(t,rate,l,r)])"""
    R=[0]*0x180;cur=[None]*24;N=[]
    def state(v):return ((R[v*16+2]<<8|R[v*16+3])*2*21333.33/65536,R[v*16+1],R[v*16])
    for t,k,r,d in L:
        if k!='C' or r>=0x180:continue
        R[r]=d;v,o=r>>4,r&15
        if o==5:
            if d&0x80 or(d&0x40 and cur[v]):
                b=R[v*16:v*16+16]
                if cur[v]:cur[v]['e']=t
                n=dict(v=v,t=t,e=None,key=(b[4],b[6]<<8|b[7],b[8]<<8|b[9],d&8),loop=(b[10]<<8|b[11]) if d&0x10 else None,chg=[(t,)+state(v)])
                cur[v]=n;N.append(n)
            elif cur[v]:cur[v]['e']=t;cur[v]=None
        elif o<4 and cur[v]:cur[v]['chg'].append((t,)+state(v))
    for n in N:
        if n['e'] is None:n['e']=1e9
    return N
def find_loop(L):
    """(start, length, score) in 1/60 s of the repeating part, or None: onset grid (sample, semitone) compared with itself, shifted"""
    N=[(int(round(n['t']*60)),(n['key'],int(round(12*np.log2(max(1,n['chg'][min(6,len(n['chg'])-1)][1])/440.)*1)))) for n in pcm_notes(L)]
    kc={}
    for t,k,r,d in L:
        if k=='Y':
            if r>>3==5:kc[r&7]=d
            if r==8 and d>>3:N.append((int(round(t*60)),('Y',d&7,kc.get(d&7,0))))
    F=max(n[0] for n in N)+3;K={}
    for t,k in N:K.setdefault(k,len(K))
    G=np.zeros((F,len(K)),np.float32);np.add.at(G,([n[0] for n in N],[K[n[1]] for n in N]),1)
    B=G.copy();B[1:]+=G[:-1];B[:-1]+=G[1:];B=np.minimum(B,1);on=np.minimum(G,1)
    s=F//3;tot=None;best=[]                                             # look at the last two thirds
    for P in range(300,F-s-600):
        a=on[s+P:];m=(a*B[s:F-P]).sum()/max(1,a.sum())
        if m>.93:best.append((P,m))
    if not best:return None
    P,m=max([b for b in best if b[0]<best[0][0]+5],key=lambda b:b[1])
    ok=(on[P:]*B[:F-P]).sum(1);w=on[P:].sum(1);bad=np.nonzero(w>ok+.5)[0]
    # start = earliest point after which nearly everything repeats
    cb=np.cumsum((w-ok)[::-1])[::-1];cw=np.cumsum(w[::-1])[::-1];g=np.nonzero(cb<=.015*np.maximum(cw,1)+1)[0]
    return int(g[0]),P,round(float(m),3)
if __name__=='__main__':
    V=Voices(sys.argv[1])
    for p in sys.argv[2:]:
        L=load(p);N=pcm_notes(L);end=L[-1][0] if L else 0
        if not N:continue
        A=[]
        for n in N:                                                               # natural end of one-shot samples
            ln=n['key'][2]-n['key'][1];r=np.median([c[1] for c in n['chg']]) or 1
            e=min(n['e'],end);  e=e if n['loop'] is not None else min(e,n['t']+ln/r)
            A.append((n['t'],e,r,max(c[2]+c[3] for c in n['chg'])))
        g=np.zeros(int(end*60)+2,int)
        for t,e,r,v in A:g[int(t*60):int(e*60)+1]+=v>4
        S={n['key'] for n in N}
        print(os.path.basename(p),'end %.1f notes %d samples %d bytes %d poly mean %.1f p90 %d max %d rate med %d max %d loops %d'%(end,len(N),len(S),sum(k[2]-k[1] for k in S),g.mean(),np.percentile(g,90),g.max(),np.median([a[2] for a in A]),max(a[2] for a in A),sum(n['loop'] is not None for n in N)))
