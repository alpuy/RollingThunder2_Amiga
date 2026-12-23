"""usage: sndcheck.py ref.wav refstart ours.wav|.sim start seconds : compares pitch content (chroma), loudness curve and tempo"""
import numpy as np,sys,wave
def rd(p,t,n):
    if p.endswith('.sim'):x=np.fromfile(p,np.float32);r=22050;return x[int(t*r):int((t+n)*r)],r
    w=wave.open(p);r=w.getframerate();x=np.frombuffer(w.readframes(w.getnframes()),np.int16).reshape(-1,w.getnchannels()).mean(1)
    return x[int(t*r):int((t+n)*r)],r
def feat(x,r):
    N=int(r*.12);H=int(r*.02);w=np.hanning(N);k=(len(x)-N)//H;S=np.abs(np.array([np.fft.rfft(x[i*H:i*H+N]*w,4*N) for i in range(k)]));f=np.arange(S.shape[1])*r/(4*N)
    n=np.round(12*np.log2(np.maximum(f,1)/440)).astype(int);C=np.stack([S[:,n==i].max(1) if (n==i).any() else np.zeros(k) for i in range(-36,40)],1)
    return np.log1p(C/ (C.max()*.01)),np.sqrt((S**2).sum(1))
a=sys.argv;n=float(a[5]);X,Y=(feat(*rd(a[1],float(a[2]),n)),feat(*rd(a[3],float(a[4]),n)))
def corr(p,q):p=p-p.mean();q=q-q.mean();return (p*q).sum()/np.sqrt((p**2).sum()*(q**2).sum()+1e-9)
m=min(len(X[0]),len(Y[0]))
def best(s,e):return max((corr(X[0][max(s,s-l):e-abs(l)],Y[0][max(s,s-l)+l:e-abs(l)+l]),l) for l in range(-LAG,LAG+1) if s+l>=0 and e-abs(l)-max(s,s-l)>4)
h=m//4;LAG=min(40,h//3)
for i in range(4):
    s,e=i*h,min(m,i*h+h);c,l=best(s,e) if i else best(0,e);print('part %d: pitch correlation %.2f at lag %d ms'%(i,c,l*20))
c,l=best(0,m);p,q=X[1],Y[1];print('whole %.2f lag %d ms; shuffled control %.2f; loudness correlation %.2f'%(c,l*20,corr(X[0][:m//2],Y[0][m-m//2:m]),corr(p[max(0,-l):m-abs(l)],q[max(0,-l)+l:m-abs(l)+l])))
