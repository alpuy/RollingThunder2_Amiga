"""Per-layer statistics of captured frames, to choose the native Amiga display mode:
colours used by each visible layer (whole screen, and worst 16-line band), scroll position, sprites and sprite colours."""
import sys,glob,os;sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
from refrender import *
for f in sys.argv[1:]:
    s=State(f);out=[];order=sorted((int(s.ctl[16+i])&7,i) for i in range(6) if not s.ctl[16+i]&8)
    for p,i in order:
        px,mk,c=layer(s,i)
        if not mk.any():continue
        v=np.asarray(px).astype(np.int64)
        if v.ndim==3:v=(v[...,0]<<16)|(v[...,1]<<8)|v[...,2]
        band=max(len(np.unique(v[y:y+16][mk[y:y+16]])) for y in range(0,224,16))
        pos=(int(s.ctl[i*4+1])&511,int(s.ctl[i*4+3])&511) if i<4 else 'fixed'
        out.append(f'L{i} pri{p} col{len(np.unique(v[mk]))} band{band} cover{100*mk.mean():.0f}% pos{pos}')
    print(os.path.basename(os.path.dirname(f))+'/'+os.path.basename(f),' | '.join(out))
