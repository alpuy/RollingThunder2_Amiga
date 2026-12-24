#!/usr/bin/env python3
"""Builds the Amiga data files from the user's own rthun2 ROMs: patches both 68000 programs and converts graphics.

usage: build.py ROMDIR OUTDIR"""
import sys,os,re,struct,subprocess
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
import numpy as np
import trace68k
SROM,SRAM=0x240000,0x260000                     # slave program and its private RAM
def interleave(a,b):
    o=np.empty(len(a)*2,np.uint8);o[0::2]=a;o[1::2]=b;return o
FAST=lambda v:0x200000<=v<0xa00000              # the block the loader may place elsewhere
class Patcher:
    def __init__(s,data,code):s.d=bytearray(data);s.code=code;s.log=0;s.done=set();s.rel=set()   # rel: offsets of longs that hold an address in that block
    def put(s,a,old,new):
        for b,i in s.code.items():                  # nothing may jump into the middle of a patch
            if b not in s.done and i.mnemonic[0] in 'bdj' and not i.mnemonic.startswith(('btst','bset','bclr','bchg','div')):
                t=re.findall(r'\$([0-9a-f]+)(?:\.l|\(pc\))?$',i.op_str);assert not(t and a<int(t[0],16)<a+len(old)//2),(hex(a),hex(b))
        old=bytes.fromhex(old);new=bytes.fromhex(new);assert len(old)==len(new),hex(a)
        assert s.d[a:a+len(old)]==old,(hex(a),s.d[a:a+len(old)].hex());s.d[a:a+len(new)]=new;s.done.add(a);s.rel-=set(range(a-1,a+len(new)))
        if new[:2] in(b'\x4e\xb9',b'\x4e\xf9'):s.rel.add(a+2)                       # call or jump into the engine
    def long(s,a,v):
        s.d[a:a+4]=v.to_bytes(4,'big')
        if FAST(v):s.rel.add(a)
    def ptr(s,*at):
        for a in at:assert FAST(s.L(a)),(hex(a),hex(s.L(a)));s.rel.add(a)
    def lists(s,*ranges):
        """tile map block lists: destination, source, size words"""
        for a,b in ranges:
            n=[x for x in range(a,b-7,2) if s.d[x:x+2]==b'\0\x40' and s.d[x+4:x+7] in(b'\0\x30'+bytes([k]) for k in range(0xc0,0xd0))];assert n,hex(a)
            for x in n:s.ptr(x,x+4)
    def pens(s,*ranges):
        """palette pointer lists, with or without counts between them"""
        for a,b in ranges:
            while a<b:
                if s.d[a:a+2]==b'\0\x44':s.ptr(a);a+=4
                else:a+=2
    def L(s,a):return int.from_bytes(s.d[a:a+4],'big')
    def unreached(s,*ranges):
        """absolute operands of code the trace does not reach: a long after an opcode that takes one"""
        W=lambda a:s.d[a]<<8|s.d[a+1];ea=lambda w:w&0x3f==0x39 or (w>>6&0x3f==0x0f and 0<w>>12<4)
        for lo,hi in ranges:
            for a in range(lo,hi-3,2):
                v=s.L(a);w=W(a-2);w2=W(a-4)
                if not 0x400000<=v<0x461000 or any(a+k in s.rel for k in(-2,0,2)):continue
                if ea(w) or (w2>>8 in(0,2,4,6,8,0x0c) and ea(w2)) or (w2>>6&0x3f==0x0f and w2>>12 in(1,3) and w2&0x3f==0x3c):s.rel.add(a)
    def operands(s,fn,pointers=()):
        """rewrites 32-bit absolute addresses and pointer immediates inside traced instructions"""
        for a,i in s.code.items():
            if i.size<6:continue
            abs_={int(h,16) for h in re.findall(r'(?<!#)\$([0-9a-f]+)\.l',i.op_str)}
            imm={int(h,16) for h in re.findall(r'#\$([0-9a-f]+)',i.op_str)} if i.mnemonic in('move.l','movea.l','cmpa.l','cmpi.l','addi.l') else set()
            for o in range(2,i.size-3,2):
                v=int.from_bytes(i.bytes[o:o+4],'big')
                if v in abs_ or v in imm:
                    n=fn(v,i,v in imm and v not in abs_,o+4==i.size)
                    if n is not None and n!=v:s.long(a+o,n);s.log+=1
                    elif FAST(v) and (v in abs_ or a in pointers):s.rel.add(a+o)
def hw(v,i,imm,is_dst):
    if 0xc00000<=v<0xc04000:return v-0xc00000+0x4b0000
    if v==0xc40000:return 0x4c0000
    if 0xc80000<=v<0xca0000:return v-0xc80000+0x4d0000
    if 0xcc0000<=v<0xcc0010:return v-0xcc0000+0x4f0000
    if imm:return None
    if 0x1c0000<=v<0x200000 and not v&0x1fff:return 0x4f1040+(v-0x1c0000>>12)   # interrupt controller, watchdog: chip RAM with pictures here
    if v==0xd00006:return 0xdff006                # random source -> beam position
    if v==0xd00004:return 0x4f1020 if is_dst and not i.op_str.startswith('$d00004') else 0x4f1010
    if 0xd00000<=v<0xd00010:return v-0xd00000+0x4f1000
# immediates that are addresses (others with such values are pairs of words or speeds)
MIMM=(0x4390,0x45ea,0x7cfc,0xdcd6,0x108f2,0x1090c,0x10926,0x14af8,0x15718)
SIMM=(0x588,0x98e,0x9bc,0xa3c,0xa6e,0xb56)
def patch_master(d,hooks):
    import analyze
    _,code,*_=analyze.trace('master.bin');p=Patcher(d,code);p.operands(hw,MIMM)
    p.long(0x430,0x4d0000)                                              # ROZ RAM in the clear table
    p.put(0x42a8,'0c79013f','0c7913ec')                 # protection check reads back what was written
    j=lambda op,n:op+'%08x'%hooks[n]
    p.put(0x420a,'4a7900409002',j('4eb9','hook_boot'))                  # start the slave program
    p.put(0x423a,'46fc2300','46fc2000')
    p.put(0x4258,'4a7900100002',j('4ef9','hook_frame'))                 # wait for vblank -> engine
    p.put(0x72d2,'4a7900409002',j('4eb9','hook_slave'))                 # wait for slave map loader
    p.put(0x4812,'43f9004d0000',j('4ef9','hook_roz'))                   # picture into the ROZ map, as a whole
    p.put(0x4ac2,'4df9001001b2',j('4ef9','hook_objects'))               # loop over the objects
    assert p.L(0x4638)==0x1e6000;p.long(0x4638,0x4f1066)                 # watchdog in a piece the trace does not reach
    p.ptr(*range(0x400,0x430,8),*range(0x6070,0x607c,4))
    for a in(0x1dbc,0x1dd4,0x1de8):p.ptr(a,a+4,a+8)
    p.lists((0x2c60,0x2cb0),(0x2ee2,0x2f72),(0x3306,0x33f2),(0x343e,0x34c4),(0x10af8,0x10b88))
    p.pens((0x10390,0x103d8),(0x10482,0x104c4),(0x10540,0x10570),(0x108be,0x108e2),(0x10992,0x109a4),(0x10a94,0x10aa6))
    p.ptr(0x4374,0x437a,0x4384,0x6348,0x6376,0x66fc,0x6710,0x6f6a,0x6f96,0x70ea,0x70f2,0x10ae8)      # operands of code the trace does not reach
    p.ptr(*range(0x155d6,0x15606,8),0x15a44,0x15a4c,0x15a54,0x16164,0x1616c,0x16172,0x16178,0x16180,0x16186,0x1618c,0x1619a,0x161ac,0x161ec,0x161fa,0x1620a,0x16210)
    p.unreached((0x4960,0x4980),(0x14e00,0x16400))
    for x in re.finditer(rb'\x0c\0(\x46\0|\x40\xf0)',bytes(p.d[0x143d0:0x14800])):p.ptr(0x143d0+x.start()+1)       # numbers inside the service menu texts
    return p
def patch_slave(d,hooks):
    import analyze
    _,code,*_=analyze.trace('slave.bin');p=Patcher(d,code)
    def fn(v,i,imm,dst):
        if 0x100000<=v<0x110001:return v-0x100000+SRAM
        if 0x400<=v<0x20000 and not imm:return v+SROM
        return hw(v,i,imm,dst)
    p.operands(fn,SIMM)
    for a in range(0x142c,0x15d4,8):p.long(a,p.L(a)+SROM)               # palette table
    for a in range(0x7b8,0x7c8,4):p.long(a,p.L(a)-0x100000+SRAM)
    for a in list(range(0xc6a,0xc7a,4))+list(range(0x61fe,0x627e,4)):p.long(a,p.L(a)+SROM)
    for h in range(0x61fe,0x627e,4):                                    # level map headers: word, block pointer
        a=p.L(h)-SROM+2;assert 0x400<p.L(a)<0x20000;p.long(a,p.L(a)+SROM)
    p.ptr(*range(0x7c8,0x7d8,4),*(a for a in range(0x13f8,0x15d4,8) if p.L(a) in(0x440000,0x448000)));p.lists((0x15e4,0x1870));p.unreached((0xdb0,0x13c0),(0x152d0,0x16400))
    p.put(0x6e6,'51cfffe6','51cfffec')                                  # its loop goes on after the hook
    p.put(0x6cc,'7e0233c0004f1066','4ef9%08x4e71'%hooks['hook_pal'])   # palette upload
    p.put(0x1206,'44413441346a1212','4ef9%08x4e71'%hooks['hook_sndcmd'])   # table read through a low ROM address
    p.put(0xdfe,'21c01000','4e714e71')                                  # stray write to ROM
    p.put(0xe5c,'4a98660850485357','4ef9%08x4e71'%hooks['hook_sprites'])   # skips empty places of the sprite list
    p.put(0x47a,'46fc2300','4e754e71')                                  # init returns
    p.put(0x498,'60e4','4e75')                                          # main body returns
    return p
def main(romdir,out):
    rd=lambda f:np.fromfile(os.path.join(romdir,f),np.uint8)
    os.makedirs(out,exist_ok=True)
    m=interleave(rd('rts2_mpr0.11d'),rd('rts2_mpr1.13d'));s=interleave(rd('rts2_spr0.11k'),rd('rts2_spr1.13k'))
    trace68k.W=os.path.join(out,'');m.tofile(out+'/master.bin');s.tofile(out+'/slave.bin')
    import analyze
    hooks={l.split()[2]:int(l.split()[0],16) for l in open(out+'/engine.sym')}
    pm=patch_master(bytes(m),hooks);ps=patch_slave(bytes(s),hooks);print('patched operands: master',pm.log,'slave',ps.log)
    d0=interleave(rd('rts1_data0.13s'),rd('rts1_data1.13p'));e=rd('rts1_data2.13r');d1=interleave(e,np.full_like(e,255))
    # tile codes 2000-3fff, which the game does not use, stand for the tiles of the rotation plane
    sha=rd('rts_sha0.7n');sha=np.array(sha);sha[0x10000:0x20000]=np.packbits(rd('rts_roz0.1a').reshape(-1,64)!=255,axis=1).reshape(-1);r=sha.reshape(-1,8);cls=np.where((r==255).all(1),1,np.where((r==0).all(1),0,2)).astype(np.uint8);cls[0x1000]=0
    low=b''.join([d0.tobytes(),d1.tobytes(),bytes(ps.d),bytes(pm.d[:0x24100])]);open(out+'/low.bin','wb').write(low)
    rel=[0x920000+0x80000+a for a in ps.rel]+[0x920000+0xa0000+a for a in pm.rel];n=len(rel)       # where the loader finds them
    for l in subprocess.run(['m68k-linux-gnu-readelf','-rW',out+'/engine.elf'],capture_output=True,text=True,check=True).stdout.split('\n'):
        f=l.split()
        if len(f)>=5 and f[2]=='R_68K_32':
            v=int(f[3],16)+(int(f[6],16)*(-1 if f[5]=='-' else 1) if len(f)>6 else 0);a=int(f[0],16)
            if f[4]=='FB' or FAST(v):assert 0x910000<=a<0x920000;rel.append(a)    # FB alone too: the compiler may add the rest later
    rel=sorted(set(rel));open(out+'/reloc.bin','wb').write(b''.join(struct.pack('>I',a-0x200000) for a in rel)+bytes(4));print('relocations: game',n,'engine',len(rel)-n)
    o=np.empty((0x80000,4),np.uint8)
    for i,f in enumerate(('rts_obj3.4d','rts_obj2.5d','rts_obj1.4b','rts_obj0.5b')):o[:,i]=rd(f)
    b=np.unpackbits(o,axis=1).reshape(-1,8,4);w=(1<<np.arange(7,-1,-1)).astype(np.uint8)
    obj=(b*w[None,:,None]).sum(1).astype(np.uint8)
    open(out+'/assets.bin','wb').write(b''.join(x.tobytes() for x in(rd('rts_chr0.11n'),rd('rts_chr1.11p'),obj,rd('rts_roz0.1a'),sha,cls)))
    print('low.bin',len(low),'assets.bin',os.path.getsize(out+'/assets.bin'))
if __name__=='__main__':main(*sys.argv[1:])
