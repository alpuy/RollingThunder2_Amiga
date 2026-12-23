"""Reference renderer for System 2 state dumps; compares with MAME snapshots and reports scene statistics."""
import sys,os,glob
import numpy as np
from PIL import Image
R='/home/user/rt2/rom/'
rd=lambda f:np.fromfile(R+f,np.uint8)
CHR=np.concatenate([rd('rts_chr0.11n'),rd('rts_chr1.11p')]).reshape(-1,8,8)
SHA=np.unpackbits(rd('rts_sha0.7n')).reshape(-1,8,8).astype(bool)
ROZ=rd('rts_roz0.1a').reshape(-1,8,8)
def objs():
    o=np.zeros((0x80000,4),np.uint8)
    for i,f in enumerate(('rts_obj3.4d','rts_obj2.5d','rts_obj1.4b','rts_obj0.5b')):o[:,i]=rd(f)
    b=np.unpackbits(o,axis=1).reshape(-1,8,4)            # [word][plane msb first][x]
    w=(1<<np.arange(7,-1,-1)).astype(np.uint8)
    return (b*w[None,:,None]).sum(1).astype(np.uint8).reshape(-1,32,32)
OBJ=objs()
c=np.arange(0x10000)
TILE=(c&0x7ff)|((c>>14&1)<<11|(c>>15&1)<<12|0)
TILE=(c&0x7ff)|((c>>14)&1)<<11|((c>>15)&1)<<12
# bitswap 13,12,11,15,14,10..0 : bits out 15..11 = in 13,12,11,15,14
TILE=(c&0x7ff)|((c>>14)&1)<<11|((c>>15)&1)<<12|((c>>11)&1)<<13|((c>>12)&1)<<14|((c>>13)&1)<<15
class State:
    def __init__(s,p):
        w=lambda e:np.fromfile(p+'.'+e,'>u2').astype(int)
        s.vram=w('vram');s.ctl=w('ctl');s.spr=w('spr');s.gfx=int(w('gfx')[0]);s.rozc=w('rozc');s.pal=w('pal')&255
        a=s.pal.reshape(4,4,0x800);s.rgb=np.stack([a[:,0],a[:,1],a[:,2]],-1).reshape(-1,3).astype(np.uint8)
        g=a[0,3];s.clip=[(g[i*2]<<8|g[i*2+1]) for i in range(6)]
def layer(s,i):
    base,W,H=((i<<12,64,64) if i<4 else (0x4008+(i-4)*0x400,36,28))
    m=s.vram[base:base+W*H].reshape(H,W);t=TILE[m]%len(CHR)
    px=CHR[t].transpose(0,2,1,3).reshape(H*8,W*8);mk=SHA[m].transpose(0,2,1,3).reshape(H*8,W*8)
    if i<4:
        sx=(s.ctl[i*4+1]&0x1ff)+44+(4,2,1,0)[i];sy=(s.ctl[i*4+3]&0x1ff)+24
        ys=(np.arange(224)+sy)%512;xs=(np.arange(288)+sx)%512
        px=px[np.ix_(ys,xs)];mk=mk[np.ix_(ys,xs)]
    return px,mk,0x1000+((s.ctl[24+i]&7)<<8)
def render(s,st=None):
    out=np.full((224,288),-1);pri=np.zeros((224,288),int);act=[]
    x0,x1,y0,y1=s.clip[0]-0x4a,s.clip[1]-0x4a,s.clip[2]-0x21,s.clip[3]-0x21
    clip=np.zeros((224,288),bool);clip[max(0,y0):max(0,y1),max(0,x0):max(0,x1)]=1
    for p in range(8):
        for i in range(6):
            k=s.ctl[16+i]
            if k&8 or (k&7)!=p:continue
            px,mk,col=layer(s,i);mk=mk&clip
            out[mk]=(px+col)[mk];pri[mk]=p
            act.append((p,i,int(mk.sum()),col>>8&7))
    sp=np.full((224,288),-1);spp=np.zeros((224,288),int);n=0;area=0
    for k in range(128):
        a,b,x,d=s.spr[(s.gfx&15)*512+k*4:][:4];h=a>>10&63;w=d>>10&63
        if not h or not w:continue
        n+=1;g=OBJ[(b>>2&0xfff)%len(OBJ)]
        if not a&0x200:g=g[16*(b>>1&1):,16*(b&1):][:16,:16]
        if b&0x4000:g=g[:,::-1]
        if b&0x8000:g=g[::-1]
        z=len(g);W,H=(w+1)*z//32,(h+1)*z//32
        W,H=(w+1,h+1) if z==32 else ((w+1)//2,h+1)
        sy=0x1ff-(a&0x1ff)-0x50+2;sx=(x&0x7ff)-0x50+7
        ys=np.arange(H);yy=(sy+ys)&0x1ff;xs=np.arange(W);xx=(sx+xs)&0x7ff
        oy=(yy<224);ox=(xx<288)
        if not oy.any() or not ox.any():continue
        q=g[(ys*z//H)[oy]][:,(xs*z//W)[ox]];ix=np.ix_(yy[oy],xx[ox])
        area+=q.size;t=sp[ix];u=spp[ix];m=q!=255;t[m]=(q+((d>>4&15)<<8))[m];u[m]=d&7;sp[ix]=t;spp[ix]=u
    m=(sp>=0)&(spp>=pri)&clip;sh=m&(sp==0xffe);m&=sp!=0xffe
    out[m]=sp[m];o=out[sh];out[sh]=np.where(o&0x1000,o|0x800,-1)
    if st is not None:st.update(layers=act,sprites=n,area=area,pens=len(np.unique(out)),shadow=int(sh.sum()))
    img=np.zeros((224,288,3),np.uint8);v=out>=0;img[v]=s.rgb[out[v]];return img
if __name__=='__main__':
    import json
    for d in sys.argv[1:]:
        snaps=sorted(glob.glob(d+'/*.png'));sts=sorted(glob.glob(d+'/*.ctl'))
        for sn,cf in list(zip(snaps,sts)):
            s=State(cf[:-4]);st={};im=render(s,st);ref=np.asarray(Image.open(sn).convert('RGB'))
            col=len(np.unique(ref.reshape(-1,3),axis=0))
            print(os.path.basename(cf)[:-4],'diff %5.2f%%'%(100*(im!=ref).any(-1).mean()),'colors',col,st['pens'],'spr',st['sprites'],'area',st['area'],'shadow',st['shadow'],'gfx %04x'%s.gfx,'L(pri,n,px,pal)',st['layers'])
            Image.fromarray(np.hstack([im,ref])).save(d+'/cmp_%s.jpg'%os.path.basename(cf)[:-4])
