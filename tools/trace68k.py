# recursive descent over both 68000 programs
import sys
from capstone import *
from capstone.m68k import *
md=Cs(CS_ARCH_M68K,CS_MODE_M68K_000);md.detail=True
W='/home/user/rt2/work/'
def run(fn,extra=()):
    d=open(W+fn,'rb').read();L=lambda a:int.from_bytes(d[a:a+4],'big')
    q=[L(4*i) for i in list(range(1,13))+list(range(25,32))+[47]]+list(extra)
    code={};bad=[];ind=[]
    while q:
        a=q.pop()
        while a not in code and 0x100<=a<len(d) and a%2==0:
            i=next(md.disasm(d[a:a+12],a,1),None)
            if not i or i.mnemonic.startswith('dc'): bad.append(a);break
            code[a]=i;m=i.mnemonic.split('.')[0];o=i.op_str
            t=None
            if m in('jmp','jsr','bra','bsr') or (m[0]=='b' and m[:3] in('bhi','bls','bcc','bcs','bne','beq','bvc','bvs','bpl','bmi','bge','blt','bgt','ble')) or m.startswith('db'):
                s=o.split(', ')[-1]
                if s.startswith('$') and '(' not in s: t=int(s.split('.')[0][1:],16)
                elif i.bytes[0]==0x4e and (i.bytes[1]&0x3f)==0x3a: t=a+2+int.from_bytes(i.bytes[2:4],'big',signed=True)
                else: ind.append((a,m,o))
                if t is not None:q.append(t)
            a+=i.size
            if m in('rts','rte','rtr','jmp','bra','illegal','stop') and m!='stop':break
    return d,code,bad,ind
if __name__=='__main__':
    for f in('master.bin','slave.bin'):
        d,c,b,ind=run(f)
        print(f,len(c),sum(i.size for i in c.values()),'bad',[hex(x) for x in b][:20]);
        for x in ind:print(hex(x[0]),x[1:])
        open(W+f[:-4]+'.lst','w').writelines('%06x %-20s %s %s\n'%(a,c[a].bytes.hex(),c[a].mnemonic,c[a].op_str) for a in sorted(c))
