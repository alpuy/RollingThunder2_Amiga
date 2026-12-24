#!/usr/bin/env python3
"""icon.py OUT.info : the Workbench icon of the loader (a tool), drawn here: four colours of the standard palette.
With --png FILE also a picture of it."""
import sys,struct
W,H=64,40
P=[[0]*W for _ in range(H)]                                             # 0 grey, 1 black, 2 white, 3 blue
def box(x0,y0,x1,y1,c):
    for y in range(max(0,y0),min(H,y1)):
        for x in range(max(0,x0),min(W,x1)):P[y][x]=c
box(0,0,W,H,1);box(1,1,W-1,H-1,3)
for y in range(1,H-1):                                                  # rays from the middle
    for x in range(1,W-1):
        dx,dy=x-31.5,(y-19.5)*1.4
        import math
        if int((math.atan2(dy,dx)+math.pi)/(math.pi/9))%2:P[y][x]=1
FONT={'R':('11110','10001','10001','11110','10100','10010','10001'),'T':('11111','00100','00100','00100','00100','00100','00100'),
      '2':('01110','10001','00001','00110','01000','10000','11111')}
def text(s,x,y,c,sx,sy):
    for ch in s:
        for j,row in enumerate(FONT[ch]):
            for i,b in enumerate(row):
                if b=='1':box(x+i*sx,y+j*sy,x+i*sx+sx,y+j*sy+sy,c)
        x+=6*sx
for dx in(-1,0,1):
    for dy in(-1,0,1):text('RT2',6+dx,6+dy,1,3,4)
text('RT2',6,6,2,3,4)
box(4,36,60,37,2)
def info():
    g=struct.pack('>I4h3H5IHI',0,0,0,W,H+1,4|1,3,1,1,0,0,0,0,0,1)       # Gadget; the image is all of it, complement when chosen
    d=struct.pack('>HH',0xe310,1)+g+struct.pack('>BBIIIIIII',3,0,0,0,0x80000000,0x80000000,0,0,8192)
    assert len(d)==78
    rw=(W+15)//16;im=struct.pack('>5hIBBI',0,0,W,H,2,1,3,0,0)
    for p in(0,1):
        for r in P:
            for w in range(rw):im+=struct.pack('>H',sum((r[w*16+b]>>p&1)<<15-b for b in range(16)))
    return d+im
open(sys.argv[1],'wb').write(info())
if '--png' in sys.argv:
    from PIL import Image
    I=Image.new('RGB',(W,H));I.putdata([[(149,149,149),(0,0,0),(255,255,255),(59,103,162)][c] for r in P for c in r]);I.resize((W*6,H*6),0).save(sys.argv[sys.argv.index('--png')+1])
