"""Complete static trace using jump tables; classifies absolute references by hardware block."""
import sys,os,collections,re
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
from trace68k import run,W
from tables import find,state_tables
MAP=((0,0x40000,'rom'),(0x100000,0x110001,'ram'),(0x180000,0x184000,'eeprom'),(0x1c0000,0x200000,'c148'),(0x200000,0x400000,'data'),(0x400000,0x409000,'tilemap'),(0x409000,0x410000,'shared-ram'),(0x420000,0x420040,'tilectl'),(0x440000,0x450000,'palette'),(0x460000,0x470000,'dpram'),(0x480000,0x4c0000,'serial'),(0xc00000,0xc04000,'sprites'),(0xc40000,0xc40002,'gfxctl'),(0xc80000,0xca0000,'rozram'),(0xcc0000,0xcc0010,'rozctl'),(0xd00000,0xd00010,'key'))
region=lambda v:next((n for lo,hi,n in MAP if lo<=v<hi),None)
def trace(f):
    seen=set();starts=set()
    while 1:
        d,code,bad,ind=run(f,seen);t=find(d,code)
        new={x for k,v in t.items() if k is not None for x in v}
        if f.startswith('slave'):   # sound command dispatcher: word table at $1212, offsets from $1206
            w=lambda a:int.from_bytes(d[a:a+2],'big',signed=True);end=min(0x1206+w(0x1214+2*i) for i in range(3))
            new|={0x1206+w(x) for x in range(0x1214,end,2)}
        n0=len(starts);st,un=state_tables(d,code,starts)
        new|={x for t0,h,v in st.values() for x in v}
        if new<=seen and len(starts)==n0:return d,code,bad,ind,{**t,None:t.get(None,[])+un},st
        seen|=new
if __name__=='__main__':
  for f in('master.bin','slave.bin'):
    d,code,bad,ind,t,st=trace(f)
    print(f,'instr',len(code),'bytes',sum(i.size for i in code.values()),'tables',len(t),'state tables',len(st),'bad',[hex(x) for x in bad][:12],'indirect',len(ind),'unresolved',[hex(x) for x in t.get(None,[])][:30])
    refs=collections.defaultdict(collections.Counter)
    for a,i in code.items():
        for h in re.findall(r'\$([0-9a-f]+)\.l',i.op_str):
            v=int(h,16);refs[region(v) or 'unknown'][v]+=1
    for k,v in refs.items():print('  %-10s %4d refs %4d addrs'%(k,sum(v.values()),len(v)),[hex(x) for x,_ in v.most_common(6)] if k not in('rom','ram') else '')
    open(W+f[:-4]+'.lst','w').writelines('%06x %-20s %s %s\n'%(a,code[a].bytes.hex(),code[a].mnemonic,code[a].op_str) for a in sorted(code))
