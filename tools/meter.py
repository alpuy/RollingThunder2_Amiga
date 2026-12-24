"""decodes the border meter (build with DEF=-DMETER) from FS-UAE screenshots: frames drawn and game steps per second"""
import sys;from PIL import Image;import numpy as np
for f in sys.argv[1:]:
    a=np.asarray(Image.open(f).convert('RGB')).astype(int);col=a[:,60] if len(a)==600 else a[:,a.shape[1]//13]
    on=[y for y in range(len(col)) if col[y,2]>200]
    if len(on)<100:print(f[-8:],'no meter');continue
    y0,y1=on[0],on[-1]+1;h=(33.6 if len(col)>=600 else (y1-y0)/14);v=0
    for i in range(14):v=v*2+(col[int(y0+(i+.6)*h),0]>128)
    print(f[-8:],'drawn/s',v>>7,'steps/s',v&127)
