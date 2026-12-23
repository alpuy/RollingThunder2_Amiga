#!/usr/bin/env python3
"""Builds the Amiga data files from the user's own rthun2 ROMs: patches both 68000 programs and converts graphics.

usage: build.py ROMDIR OUTDIR"""
import sys,os,re
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
import numpy as np
import trace68k
SROM,SRAM=0x240000,0x260000                     # slave program and its private RAM
def interleave(a,b):
    o=np.empty(len(a)*2,np.uint8);o[0::2]=a;o[1::2]=b;return o
class Patcher:
    def __init__(s,data,code):s.d=bytearray(data);s.code=code;s.log=0
    def put(s,a,old,new):
        old=bytes.fromhex(old);new=bytes.fromhex(new);assert len(old)==len(new),hex(a)
        assert s.d[a:a+len(old)]==old,(hex(a),s.d[a:a+len(old)].hex());s.d[a:a+len(new)]=new
    def long(s,a,v):s.d[a:a+4]=v.to_bytes(4,'big')
    def L(s,a):return int.from_bytes(s.d[a:a+4],'big')
    def operands(s,fn):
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
def hw(v,i,imm,is_dst):
    if 0xc00000<=v<0xc04000:return v-0xc00000+0x4b0000
    if v==0xc40000:return 0x4c0000
    if 0xc80000<=v<0xca0000:return v-0xc80000+0x4d0000
    if 0xcc0000<=v<0xcc0010:return v-0xcc0000+0x4f0000
    if imm:return None
    if v==0xd00006:return 0xdff006                # random source -> beam position
    if v==0xd00004:return 0x4f1020 if is_dst and not i.op_str.startswith('$d00004') else 0x4f1010
    if 0xd00000<=v<0xd00010:return v-0xd00000+0x4f1000
def patch_master(d,hooks):
    import analyze
    _,code,*_=analyze.trace('master.bin');p=Patcher(d,code);p.operands(hw)
    p.long(0x430,0x4d0000)                                              # ROZ RAM in the clear table
    p.put(0x42a8,'0c79013f','0c7913ec')                 # protection check reads back what was written
    j=lambda op,n:op+'%08x'%hooks[n]
    p.put(0x420a,'4a7900409002',j('4eb9','hook_boot'))                  # start the slave program
    p.put(0x423a,'46fc2300','46fc2000')
    p.put(0x4258,'4a7900100002',j('4ef9','hook_frame'))                 # wait for vblank -> engine
    p.put(0x72d2,'4a7900409002',j('4eb9','hook_slave'))                 # wait for slave map loader
    p.put(0x4812,'43f9004d0000',j('4eb9','hook_roz'))                   # ROZ map changes
    return p
def patch_slave(d,hooks):
    import analyze
    _,code,*_=analyze.trace('slave.bin');p=Patcher(d,code)
    def fn(v,i,imm,dst):
        if 0x100000<=v<0x110001:return v-0x100000+SRAM
        if 0x400<=v<0x20000 and not imm:return v+SROM
        return hw(v,i,imm,dst)
    p.operands(fn)
    for a in range(0x142c,0x15d4,8):p.long(a,p.L(a)+SROM)               # palette table
    for a in range(0x7b8,0x7c8,4):p.long(a,p.L(a)-0x100000+SRAM)
    for a in list(range(0xc6a,0xc7a,4))+list(range(0x61fe,0x627e,4)):p.long(a,p.L(a)+SROM)
    for h in range(0x61fe,0x627e,4):                                    # level map headers: word, block pointer
        a=p.L(h)-SROM+2;assert 0x400<p.L(a)<0x20000;p.long(a,p.L(a)+SROM)
    p.put(0x6cc,'7e0233c0001e6000','4ef9%08x4e71'%hooks['hook_pal'])   # palette upload
    p.put(0x1206,'44413441346a1212','4ef9%08x4e71'%hooks['hook_sndcmd'])   # table read through a low ROM address
    p.put(0xdfe,'21c01000','4e714e71')                                  # stray write to ROM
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
    sha=rd('rts_sha0.7n');r=sha.reshape(-1,8);cls=np.where((r==255).all(1),1,np.where((r==0).all(1),0,2)).astype(np.uint8)
    low=b''.join([d0.tobytes(),d1.tobytes(),bytes(ps.d),bytes(pm.d[:0x24100])]);open(out+'/low.bin','wb').write(low)
    o=np.empty((0x80000,4),np.uint8)
    for i,f in enumerate(('rts_obj3.4d','rts_obj2.5d','rts_obj1.4b','rts_obj0.5b')):o[:,i]=rd(f)
    b=np.unpackbits(o,axis=1).reshape(-1,8,4);w=(1<<np.arange(7,-1,-1)).astype(np.uint8)
    obj=(b*w[None,:,None]).sum(1).astype(np.uint8)
    open(out+'/assets.bin','wb').write(b''.join(x.tobytes() for x in(rd('rts_chr0.11n'),rd('rts_chr1.11p'),obj,rd('rts_roz0.1a'),sha,cls)))
    print('low.bin',len(low),'assets.bin',os.path.getsize(out+'/assets.bin'))
if __name__=='__main__':main(*sys.argv[1:])
