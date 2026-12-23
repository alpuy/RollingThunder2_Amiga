"""Preview of AGA dual playfield: back layer 16 colours, front layers 15, palettes reloaded by the copper every BAND lines.
Left: original colours. Middle: one palette per playfield. Right: copper palettes. (Sprites and text are left out.)"""
import sys,os;sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
from refrender import *
from PIL import Image
def quant(rgb,mask,n,band):
    out=rgb.copy()
    for y in range(0,224,band):
        m=mask[y:y+band]; p=rgb[y:y+band][m]
        if not len(p):continue
        q=Image.fromarray(p.reshape(1,-1,3).astype(np.uint8)).quantize(n,Image.Quantize.MAXCOVERAGE,kmeans=8,dither=Image.Dither.NONE).convert('RGB')
        b=out[y:y+band]; b[m]=np.asarray(q).reshape(-1,3)
    return out
rows=[]
for f in sys.argv[2:]:
    s=State(f);ls=[]
    for p,i in sorted((int(s.ctl[16+i])&7,i) for i in range(5) if not s.ctl[16+i]&8):
        px,mk,c=layer(s,i)
        if mk.any(): ls.append((np.asarray(px),mk,c))
    rgb=lambda l:s.rgb[l[0].astype(int)+l[2]]
    def flat(g):
        im=np.zeros((224,288,3),np.uint8);m=np.zeros((224,288),bool)
        for l in g:im[l[1]]=rgb(l)[l[1]];m|=l[1]
        return im,m
    cut=1 if len(ls)<4 else 2
    b,bm=flat(ls[:cut]);a,am=flat(ls[cut:]);mix=lambda x,y:np.where(am[...,None],y,x)
    rows.append(np.hstack([mix(b,a),mix(quant(b,bm,16,224),quant(a,am,15,224)),mix(quant(b,bm,16,16),quant(a,am,15,16))]))
Image.fromarray(np.vstack(rows)).resize((288*3*2,224*2*len(rows)),0).save(sys.argv[1])
