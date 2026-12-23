#!/usr/bin/env python3
"""Sound logs of the arcade sound CPU (tools/snd.sh) -> Paula sequences and samples.
usage: sndconv.py ROMDIR OUTDIR YMRENDER LOGDIR_BANK0 LOGDIR_BANK80 ...   (later directories win)
Music keeps, at every moment, the four loudest notes; effects are one-channel sequences."""
import numpy as np,os,sys,glob,subprocess,struct,multiprocessing,pickle
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
from sndnotes import *
PAULA=3546895.0;MAXRATE=28400.0;YR=3579545/64.0;BASE_A,SIZE_A=0x340000,0xc0000;BASE_B,SIZE_B=0x462000,0x4e000;EXTRA=[(0x42a000,0x16000),(0x4f2000,0xe000)]
SEMI=[0,1,2,2,3,4,5,5,6,7,8,8,9,10,11,11]
def lowpass(x,cut):                                             # windowed sinc, cut as a fraction of the sample rate
    n=int(8/cut)|1;k=np.arange(n)-n//2;h=2*cut*np.sinc(2*cut*k)*np.blackman(n);return np.convolve(x,h/h.sum(),'same')
def resample(x,r0,r1):
    if r1<r0:x=lowpass(x,.46*r1/r0)
    return np.interp(np.arange(int(len(x)*r1/r0))*r0/r1,np.arange(len(x)),x)
class Bank:
    """sample store: 8-bit, peak normalised; entries shared by contents"""
    def __init__(s,V,half=()):s.V=V;s.half=half;s.e=[];s.ix={};s.env={}
    def add(s,name,make):
        if name not in s.ix:
            x,loop=make();pk=max(1.,np.abs(x).max());g=min(127*256/pk,6.);y=np.clip(np.round(x*g/256),-127,127).astype(np.int8)
            if name[0]=='Y':
                a=np.nonzero(np.abs(y)>1)[0];y=y[:(a[-1]+1 if len(a) else 1)]
            s.ix[name]=len(s.e);s.e.append(dict(name=name,d=y,loop=loop,g=g))
        return s.ix[name]
    def c140(s,key,loop,half):
        def make():
            x=s.V.pcm(key);lp=None if loop is None else max(0,min(len(x)-2,loop-key[1]))
            if half:
                x=lowpass(x,.23)[::2];lp=None if lp is None else lp//2
            return x,lp
        return s.add(('C',key,loop,half),make)
    def rms(s,i):
        if i not in s.env:
            y=s.e[i]['d'].astype(float);n=(len(y)+127)//128;y=np.pad(y,(0,n*128-len(y)));s.env[i]=np.sqrt((y.reshape(-1,128)**2).mean(1))
        return s.env[i]
class Note:pass
def frames(chg,t,e,F,conv):
    """per-frame (rate, volume) from t to e"""
    a=int(round(t*FPS));b=min(F,max(a+1,int(round(e*FPS))));o=[];j=0
    for f in range(a,b):
        while j+1<len(chg) and chg[j+1][0]<=(f+.9)/FPS:j+=1
        o.append(conv(chg[j]))
    return a,o
def c140_notes(B,L,F):
    out=[]
    N=[n for n in pcm_notes(L) if n['t']*FPS<F]
    ref={}
    for n in N:
        a,o=frames(n['chg'],n['t'],n['e'],F,lambda c:(c[1],(c[2]+c[3])/2))
        if not o or max(v for r,v in o)<3:continue
        r=np.array([x[0] for x in o]);v=np.array([x[1] for x in o])
        for m in reversed(out[-10:]):                           # detuned doubles -> one note
            if m.key==n['key'] and abs(m.a-a)<=2 and abs(m.r[0]/max(1,r[0])-1)<.02:
                k=min(len(m.v),len(v));m.v[:k]=np.sqrt(m.v[:k]**2+v[:k]**2)*1.1;break
        else:
            m=Note();m.a=a;m.r=r;m.v=v;m.key=n['key'];m.loop=n['loop'];out.append(m)
    for m in out:
        half=m.r.max()>MAXRATE or m.key in B.half;m.s=B.c140(m.key,m.loop,half);m.r=m.r/(2 if half else 1);m.v=m.v/255*64/B.e[m.s]['g']*MIX
    return out
MIX=2.0;FMIX=1.0
def fm_notes(B,L,F,yr,tag,tmp):
    """YM2151 notes: every channel is rendered alone and cut into notes; notes with the same patch share samples"""
    if not any(k=='Y' and r==8 and d>>3 for t,k,r,d in L):return []
    sec=F/FPS+1;subprocess.check_call([yr,L.path,str(sec),tmp]);W=np.fromfile(tmp,np.int16).reshape(-1,8);os.remove(tmp)
    R=[0]*256;cur=[None]*8;N=[]
    pitch=lambda c:(R[0x28+c]>>4)*12+SEMI[R[0x28+c]&15]+(R[0x30+c]>>2)/64
    for t,k,r,d in L:
        if k!='Y' or t*FPS>=F:continue
        if r==8:
            c=d&7
            if d>>3:
                n=dict(c=c,t=t,off=None,e=sec,sig=(R[0x20+c]&0x3f,R[0x38+c])+tuple(R[b+o*8+c] for b in(0x40,0x80,0xa0,0xc0,0xe0) for o in range(4))+((R[0xf],) if c==7 and R[0xf]&0x80 else ()),chg=[(t,pitch(c))])
                if cur[c]:cur[c]['e']=t
                cur[c]=n;N.append(n)
            elif cur[c] and cur[c]['off'] is None:cur[c]['off']=t
            continue
        R[r]=d
        if 0x28<=r<0x38 and cur[r&7]:cur[r&7]['chg'].append((t,pitch(r&7)))
    G={}
    for n in N:
        w=W[int(n['t']*YR):int(n['e']*YR),n['c']].astype(float)
        if len(w)<256:continue
        h=np.sqrt((w[:len(w)//256*256].reshape(-1,256)**2).mean(1));pk=h.max()
        if pk<12:continue
        n['h']=h;n['pk']=pk;a=np.nonzero(h>pk*.03)[0][-1];n['e']=min(n['e'],n['t']+(a+1)*256/YR);n['w']=w[:(a+1)*256]
        n['p0']=n['chg'][min(1,len(n['chg'])-1)][1];G.setdefault((n['sig'],int(n['p0']//7)),[]).append(n)
    out=[]
    for gi,(k,g) in enumerate(sorted(G.items(),key=lambda x:str(x[0]))):
        rep=max(g,key=lambda n:min(len(n['w']),FMLEN*YR)*(.3+n['pk']/max(m['pk'] for m in g)))
        w=rep['w'][:int(FMLEN*YR)]
        if len(rep['w'])>len(w):w=w*np.minimum(1,(len(w)-np.arange(len(w)))/(YR*.1))
        rate=FMRATE;i=B.add(('Y',tag,gi),lambda:(resample(w,YR,rate),None))
        for n in g:
            a,o=frames(n['chg'],n['t'],n['e'],F,lambda c:(rate*2**((c[1]-rep['p0'])/12),1.))
            if not o:continue
            m=Note();m.a=a;m.r=np.minimum(MAXRATE,np.array([x[0] for x in o]));q=min(len(n['h']),len(rep['h']),12)
            gain=np.sqrt((n['h'][:q]**2).mean()/max(1,(rep['h'][:q]**2).mean()))
            m.v=np.full(len(o),gain*64/B.e[i]['g']*FMIX);m.s=i;m.key=('Y',gi);m.loop=None;out.append(m)
    return out
def energy(B,m):
    y=B.rms(m.s);pos=np.concatenate([[0],np.cumsum(m.r/FPS)[:-1]]);e=B.e[m.s];n=len(e['d'])
    if e['loop'] is not None:p=np.where(pos<n,pos,e['loop']+(pos-n)%max(2,n-e['loop']))
    else:p=pos
    i=(p//128).astype(int);return np.where(i<len(y),y[np.minimum(i,len(y)-1)],0)*m.v
def allocate(B,N,F,nch):
    """greedy: a new note takes a free channel, or the weakest one if it is clearly louder"""
    order=[0,1,2,3][:nch];ch=[None]*nch;out=[];at={}
    for m in N:
        m.E=energy(B,m);z=np.nonzero(m.E>max(m.E.max()*.04,8))[0];m.n=z[-1]+1 if len(z) else 0
        if m.n:at.setdefault(m.a,[]).append(m)
    kept=total=0.
    for f in range(F):
        for c in range(nch):
            if ch[c] and f>=ch[c].a+ch[c].n:ch[c]=None
        now=lambda m:m.E[f-m.a:f-m.a+10].mean()*(1 if m.a<f else 1.25)
        for m in sorted(at.get(f,[]),key=lambda m:-m.E[:10].mean()):
            total+=(m.E**2).sum();free=[c for c in order if ch[c] is None]
            if free:c=free[0] if m.n>8 else free[-1]
            else:
                c=min(order,key=lambda c:now(ch[c]))
                if now(ch[c])>=now(m)*.9:continue
                kept-=(ch[c].E[f-ch[c].a:]**2).sum();ch[c].n=f-ch[c].a
            m.c=c;ch[c]=m;out.append(m);kept+=(m.E**2).sum()
    return [m for m in out if m.n>0],(kept/total if total else 1)
def per(r):return int(min(65535,max(124,round(PAULA/max(r,55)))))
def encode(notes,F,loop,nch):
    """byte stream: 00-7f wait n+1 frames; 80|c note: sample,period.w,volume; 90|c period.w; a0|c volume; b0|c off; c0 loop back.l; c1 end"""
    ev={}
    for m in notes:
        v=np.minimum(64,np.round(m.v)).astype(int);v=np.maximum(v,np.where(m.v>.25,1,0));p=per(m.r[0]);w=v[0]
        ev.setdefault(m.a,[]).append((1,struct.pack('>BBHB',0x80|m.c,m.s,p,w)))
        for i in range(1,m.n):
            if abs(per(m.r[i])/p-1)>.0045:p=per(m.r[i]);ev.setdefault(m.a+i,[]).append((2,struct.pack('>BH',0x90|m.c,p)))
            if abs(int(v[i])-w)>=max(1,(w+3)//7):w=int(v[i]);ev.setdefault(m.a+i,[]).append((2,struct.pack('>BB',0xa0|m.c,w)))
        m.end=m.a+m.n
        ev.setdefault(m.end,[]).append((0,struct.pack('>B',0xb0|m.c)))
    end=loop[0]+loop[1] if loop else max([m.end for m in notes])+1
    o=bytearray();t=0;ls=None
    marks=sorted(set([f for f in ev if f<end]+[end]+([loop[0]] if loop else [])))
    for f in marks:
        while t<f:n=min(128,f-t);o.append(n-1);t+=n
        if loop and f==loop[0]:ls=len(o)
        if f==end:break
        for _,b in sorted(ev.get(f,[]),key=lambda x:x[0]):o+=b
    if loop:
        for c in range(nch):                                     # nothing may hang over the loop point
            live=lambda f:next((m.s for m in notes if m.c==c and m.a<f<m.end),None)
            if live(end)!=live(loop[0]) and live(end) is not None:o.append(0xb0|c)
        o+=struct.pack('>BI',0xc0,len(o)+1-ls)
    else:o.append(0xc1)
    return bytes(o)
FMLEN=.75;FMRATE=11025.
class Log(list):pass
def keyon(L):return any(k=='C' and r&15==5 and d&0x80 or k=='Y' and r==8 and d>>3 for t,k,r,d in L)
def prepare(p):
    """loads a log; returns (path, events, loop, last frame)"""
    c=p+'.pickle'
    if os.path.exists(c) and os.path.getmtime(c)>max(os.path.getmtime(p),os.path.getmtime(os.path.join(os.path.dirname(os.path.abspath(__file__)),'sndnotes.py'))):r=pickle.load(open(c,'rb'));return r and (p,)+r[1:]
    L=load(p);r=None
    if keyon(L):
        end=L[-1][0]
        try:loop=find_loop(L) if end>100 else None
        except ValueError:loop=None
        r=(p,L,loop,int(end*FPS))
    pickle.dump(r,open(c,'wb'));return r
def commands(slave):
    s=open(slave,'rb').read();o=[]
    for i in range(1,64):
        v=int.from_bytes(s[0x60fe+i*4:0x6102+i*4],'big');sl=v>>16
        if v!=0xffffffff and v&0xff!=0xff:o.append((v&0xf00,6 if sl&0x8000 else sl,v&255))
    return sorted(set(o))
def simulate(B,notes,F,rate=22050):
    """what Paula would play (mono), for tools/sndcheck.py"""
    o=np.zeros(int(F/FPS*rate)+2)
    for m in notes:
        e=B.e[m.s];d=e['d'].astype(float);n=len(d);k0=int(m.a/FPS*rate);cnt=min(len(o)-k0,int(m.n/FPS*rate))
        if cnt<=0:continue
        fi=np.minimum(np.arange(cnt)*FPS/rate,m.n-1).astype(int);pos=np.cumsum(m.r[fi])/rate
        if e['loop'] is not None:pos=np.where(pos<n,pos,e['loop']+(pos-n)%max(2,n-e['loop']))
        i=pos.astype(int);o[k0:k0+cnt]+=np.where(i<n,d[np.minimum(i,n-1)],0)*np.minimum(64,m.v[fi])
    return o
def song(a):
    """worker: one log -> chosen notes and their samples"""
    rom,out,yr,(p,L,loop,F),half=a;B=Bank(Voices(rom),half);L=Log(L);L.path=p;name=os.path.basename(p)[:-4];g,sl,c=[int(x,16) for x in name.split('_')]
    music=g==0x400 and sl==0 or(g==0x200 and sl==7);nch=4 if music else 1
    if loop:F=min(F,loop[0]+loop[1]+60)
    tmp='%s/%s.raw'%(out,name)
    if g==0x200 and sl==7 and loop:                                  # FM loop that does not split into notes well: rendered whole
        P=loop[1]/FPS;subprocess.check_call([yr,p,str(loop[0]/FPS+3*P),tmp]);w=np.fromfile(tmp,np.int16).reshape(-1,8).sum(1).astype(float);os.remove(tmp)
        w=w[int((loop[0]/FPS+P)*YR):int((loop[0]/FPS+2*P)*YR)];rate=11025.;i=B.add(('W',name),lambda:(resample(w,YR,rate),0));m=Note();m.a=0;F=loop[1]*20
        m.r=np.full(F,rate*len(B.e[i]['d'])/(P*rate));m.v=np.full(F,min(64,64/B.e[i]['g']*FMIX*2));m.s=i;m.key=0;N=[m];loop=(0,F)
    elif g==0x200 and sl!=7:                                         # short FM effects: one ready-made sample
        subprocess.check_call([yr,p,'3',tmp]);w=np.fromfile(tmp,np.int16).reshape(-1,8).sum(1).astype(float);os.remove(tmp)
        t=np.nonzero(np.abs(w)>200)[0];w=w[:t[-1]+1];rate=16574.;i=B.add(('Y',name),lambda:(resample(w,YR,rate),None));m=Note();m.a=0;n=int(len(B.e[i]['d'])/rate*FPS)+2
        m.r=np.full(n,rate);m.v=np.full(n,min(64,64/B.e[i]['g']*FMIX*2));m.s=i;m.key=0;N=[m]
    else:
        N=c140_notes(B,L,F)+fm_notes(B,L,F,yr,name,tmp);N.sort(key=lambda m:m.a)
    sel,q=allocate(B,N,F,nch) if N else([],0)
    sim=os.environ.get('SNDSIM')
    if sim and music and sel:simulate(B,sel,min(F,3600)).astype(np.float32).tofile('%s/%s_%s.sim'%(sim,os.path.basename(os.path.dirname(p)),name))
    for m in sel:m.E=None
    return p,sel,F,loop,nch,q,len(N),B.e
def main():
    rom,out,yr=sys.argv[1:4];D={0:sys.argv[4].split(','),0x80:sys.argv[5].split(',')};cm=commands(os.path.join(out,'slave.bin'))
    def path(bank,g,sl,c):
        r=None
        for d in D[0x80-bank]+D[bank]:
            q='%s/%x_%x_%02x.log'%(d,g,sl,c)
            q=q if os.path.exists(q) else '%s/%x_%x_%x.log'%(d,g,sl,c)
            if os.path.exists(q) and (os.path.getsize(q)>5000 or keyon(load(q))):r=q if d in D[bank] or g!=0x400 or sl or r is None else r
        return r
    want={(b,)+x:path(b,*x) for b in(0,0x80) for x in cm};files=sorted({p for p in want.values() if p})
    with multiprocessing.Pool(4) as P:info=dict(zip(files,P.map(prepare,files,chunksize=1)))
    seq={};done={};pack=[];todo=[]
    for p in files:
        if not info[p]:continue
        N=pcm_notes(info[p][1]);sig=(tuple((n['v'],n['key']) for n in N[:80]),sum(k=='Y' and r==8 for t,k,r,d in info[p][1][:3000])//40)
        if sig in done and p.split('_')[-3][-3:]!='200':
            q=done[sig]                                              # same music in both banks: keep the log with a loop
            if info[p][2] and not info[q][2]:todo[todo.index(q)]=p;done[sig]=p;seq={k:(p if v==q else v) for k,v in seq.items()};seq[p]=p
            else:seq[p]=q
        else:done[sig]=p;seq[p]=p;todo.append(p)
    rates={}
    for p in todo:
        for n in pcm_notes(info[p][1]):rates.setdefault(n['key'],[]).append(max(c[1] for c in n['chg']))
    half={k for k,r in rates.items() if np.mean(np.array(r)>MAXRATE)>.03}          # these are only ever kept at half rate
    with multiprocessing.Pool(4) as P:res=P.map(song,[(rom,out,yr,info[p],half) for p in sorted(todo,key=lambda p:-os.path.getsize(p))],chunksize=1)
    B=Bank(None);at_={}
    for p,sel,F,loop,nch,q,n,ent in sorted(res,key=lambda r:r[0]):
        if not sel:continue
        for e in [ent[i] for i in sorted({m.s for m in sel})]:
            if e['name'] not in B.ix:B.ix[e['name']]=len(B.e);B.e.append(e)
        for m in sel:m.s=B.ix[ent[m.s]['name']]
        e=encode(sel,F,loop,nch);at_[p]=len(pack);pack.append(e)
        print('%-24s loop %-20s notes %4d of %4d energy kept %3d%% bytes %d'%(p[-24:],loop,len(sel),n,q*100,len(e)))
    seq={k:at_[v] for k,v in seq.items() if v in at_}
    data={}
    for i,e in enumerate(B.e):data.setdefault(e['d'].tobytes(),[]).append(i)
    kind={}
    for d,l in data.items():n=B.e[l[0]]['name'];kind[n[0]]=kind.get(n[0],0)+len(d)
    print('bytes by kind (C = C140, Y = FM):',kind,'entries',len(B.e),'distinct',len(data))
    used=sorted([l[0] for l in data.values()],key=lambda i:-len(B.e[i]['d']));A=bytearray();C=bytearray();head=16+len(B.e)*12+2*3*0x60*4
    ptr=[0]*len(B.e);seqs=sum((len(x)+1)&~1 for x in pack)
    area=[[BASE_A,SIZE_A,bytearray()],[BASE_B+head+seqs,SIZE_B-head-seqs,bytearray()]]+[[a,n,bytearray()] for a,n in EXTRA]
    for i in used:
        d=B.e[i]['d'].tobytes();d+=bytes(-len(d)%4)
        r=next((r for r in area if len(r[2])+len(d)<=r[1]),None)
        if r is None:raise SystemExit('sound data too big')
        ptr[i]=r[0]+len(r[2]);r[2].extend(d)
    print('samples',len(B.e),'sequences',len(pack),seqs,'free',[r[1]-len(r[2]) for r in area]);A,C=area[0][2],area[1][2]
    for l in data.values():
        for i in l:ptr[i]=ptr[l[0]]
    o=bytearray(struct.pack('>4sIII',b'RT2S',len(B.e),0,0))
    for i,e in enumerate(B.e):o+=struct.pack('>III',ptr[i],len(e['d']),0xffffffff if e['loop'] is None else e['loop'])
    at=[];a=BASE_B+head
    for x in pack:at.append(a);a+=(len(x)+1)&~1
    for b in(0,0x80):
        for g in(0x200,0x400,0x800):
            T=[0]*0x60
            for k,p in want.items():
                if k[0]==b and k[1]==g and p in seq:T[k[3]]=at[seq[p]]
            o+=struct.pack('>96I',*T)
    assert len(o)==head
    for x in pack:o+=x+bytes(len(x)&1)
    open(out+'/sound1.bin','wb').write(A);open(out+'/sound2.bin','wb').write(o+C)
    for k in(2,3):open(out+'/sound%d.bin'%(k+1),'wb').write(area[k][2]+b'\0\0\0\0')
    miss=[k for k,p in want.items() if p not in seq];print('no sound for',' '.join('%x:%x:%x'%(k[0],k[1],k[3]) for k in miss))
if __name__=='__main__':main()
