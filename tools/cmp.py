"""compares the A1200 renderer output (harness dumps) with the reference renderer; writes a contact sheet"""
import sys,os;sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
from refrender import *
d=sys.argv[1];L=[]
for f in sorted(glob.glob(d+'/*.ppm')):
    s=State(f[:-4]);st={};im=render(s,st);mine=np.asarray(Image.open(f)).astype(int);e=np.abs(mine-im.astype(int))
    print(f[-10:],'diff>16 %.2f%%'%(100*(e.max(-1)>16).mean()),'pens',st['pens'],'spr',st['sprites'],'gfx %04x'%s.gfx,'clip',s.clip[:4]);L.append(np.hstack([im,mine.astype(np.uint8)]))
n=int(sys.argv[2]) if len(sys.argv)>2 else 3
while len(L)%n:L.append(np.zeros_like(L[0]))
Image.fromarray(np.vstack([np.hstack(L[i:i+n]) for i in range(0,len(L),n)])).save(d+'/cmp.jpg')
