"""Looks for wrong priorities: pictures of the harness (BURST=1) against the picture the hardware would make of the same
video memory (checked with MAME snapshots). prio.py DIR...: per directory, pictures, mean difference, pixels of objects seen
that should be hidden, hidden that should be seen, and other very different pixels per picture."""
import sys,glob,os,collections;sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
from refrender import *
from multiprocessing import Pool
def full(p):
    s=State(p); out=np.full((224,288),-1);pri=np.zeros((224,288),int)
    x0,x1,y0,y1=s.clip[0]-0x4a,s.clip[1]-0x4a,s.clip[2]-0x21,s.clip[3]-0x21
    clip=np.zeros((224,288),bool);clip[max(0,y0):max(0,y1),max(0,x0):max(0,x1)]=1; kind=np.zeros((224,288),int)
    r=s.rozc.astype(np.int64); sg=lambda v:((v&0xffff)^0x8000)-0x8000; pr=s.gfx>>12&7; oddroz=False
    for q in range(8):
        for i in range(6):
            k=s.ctl[16+i]
            if k&8 or (k&7)!=q:continue
            px,mk,col=layer(s,i);mk=mk&clip; out[mk]=(px+col)[mk];pri[mk]=q;kind[mk]=i+1
        if q==pr and pr:
            if (r[0]&0xffff,r[1]&0xffff,r[2]&0xffff,r[3]&0xffff)!=(0x100,0,0,0x100): oddroz=True
            else:
                m=np.fromfile(p+'.rozm','>u2').reshape(256,256); wr=(r[7]&0xffff)==0x4400
                u=(sg(r[4])>>4)+38+np.arange(288);v=(sg(r[5])>>4)+np.arange(224)
                U,V=np.meshgrid(u,v); ok=np.ones(U.shape,bool) if wr else (U>=0)&(U<2048)&(V>=0)&(V<2048); U=U&2047;V=V&2047
                px=ROZ[m[V>>3,U>>3]&0x1fff,V&7,U&7]; mk=(px!=255)&ok&clip; out[mk]=(px.astype(int)+((s.gfx>>8&15)<<8))[mk];pri[mk]=q;kind[mk]=9
    sp=np.full((224,288),-1);spp=np.zeros((224,288),int); flash=False
    for k in range(128):
        a,b,x,d=s.spr[(s.gfx&15)*512+k*4:][:4];h=a>>10&63;w=d>>10&63
        if not h or not w:continue
        if (b&0x3fe0)==0x10a0 and w>47:flash=True
        g=OBJ[(b>>2&0xfff)%len(OBJ)]
        if not a&0x200:g=g[16*(b>>1&1):,16*(b&1):][:16,:16]
        if b&0x4000:g=g[:,::-1]
        if b&0x8000:g=g[::-1]
        z=len(g);W,H=(w+1,h+1) if z==32 else ((w+1)//2,h+1)
        if z==16:H=(h+1)//2 if h==31 and w==31 else H
        W=32 if W==33 else 16 if W==17 else W; H=32 if H==33 else 16 if H==17 else H
        sy=0x1ff-(a&0x1ff)-0x4e;sx=(x&0x7ff)-0x49
        ys=np.arange(H);yy=(sy+ys)&0x1ff;xs=np.arange(W);xx=(sx+xs)&0x7ff;oy=(yy<224);ox=(xx<288)
        if not oy.any() or not ox.any():continue
        q=g[(ys*z//H)[oy]][:,(xs*z//W)[ox]];ix=np.ix_(yy[oy],xx[ox]);t=sp[ix];uu=spp[ix];m=(q!=255)&~((q==254)&((d>>4&15)==15));t[m]=(q+((d>>4&15)<<8))[m];uu[m]=d&7;sp[ix]=t;spp[ix]=uu
    rgb=lambda o:np.where((o>=0)[...,None],s.rgb[np.maximum(o,0)],0).astype(int)
    m=(sp>=0)&clip; vis=m&(spp>=pri); R=np.where(vis,sp,out)
    return rgb(R),rgb(np.where(m,sp,out)),rgb(out),m&~vis,vis,spp,pri,kind,flash or oddroz
def one(p):
    f=int(p[-6:]); ours=np.asarray(Image.open(p+'.ppm')).astype(int); best=None
    if f<700:return None
    for l in range(0,4):
        q=p[:-6]+'%06d'%(f-l)
        if not os.path.exists(q+'.rozm'):continue
        x=full(q)
        if x[8]:return None
        d=abs(ours-x[0]).sum(2); e=np.minimum(d,200).mean()
        if best is None or e<best[0]:best=(e,x,d,l)
    e,(R,A,G,hid,vis,spp,pri,kind,_),d,l=best
    if e>45:return (p,l,e,0,0,0,None)
    bad=(d>150); wh=hid&bad&(abs(ours-A).sum(2)*3<d); ws=vis&bad&(abs(ours-G).sum(2)*3<d); 
    C=collections.Counter(zip(spp[wh].tolist(),pri[wh].tolist(),kind[wh].tolist())).most_common(2),collections.Counter(zip(spp[ws].tolist(),pri[ws].tolist(),kind[ws].tolist())).most_common(2)
    return (p,l,e,int(wh.sum()),int(ws.sum()),int((bad&~hid&~vis).sum()),C)
if __name__=='__main__':
    P=Pool(4)
    for t in sys.argv[1:]:
        L=[r for r in P.map(one,[t+'/%06d'%f for f in range(703,2600,50) if os.path.exists(t+'/%06d.rozm'%f)]) if r]
        if not L:print(t,'nada');continue
        print(t,'n',len(L),'err %.0f'%np.mean([r[2] for r in L]),'oculto-visible',sum(r[3] for r in L),'visible-oculto',sum(r[4] for r in L),'fondo',sum(r[5] for r in L)//len(L),'peores',[(r[0][-4:],r[3],r[4],r[6]) for r in sorted(L,key=lambda r:-max(r[3],r[4]))[:2]],'fondo peor',max((r[5],r[0][-4:]) for r in L),flush=True)
