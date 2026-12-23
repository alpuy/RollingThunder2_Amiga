"""Finds jump tables: a base from lea/movea (An|PC,Dn), later reached by jmp/jsr (An)."""
import re
def find(d,code):
    P=lambda a:int.from_bytes(d[a:a+4],'big')
    W=lambda a:int.from_bytes(d[a:a+2],'big',signed=True)
    out={}
    order=sorted(code);pos={a:n for n,a in enumerate(order)}
    for a in order:
        i=code[a]
        if i.mnemonic.split('.')[0] not in('jmp','jsr'):continue
        m=re.fullmatch(r'\((a\d)\)',i.op_str)
        if not m:continue
        base=None;kind='l'
        for b in reversed(order[max(0,pos[a]-8):pos[a]]):
            o=code[b].op_str;mn=code[b].mnemonic
            q=re.match(r'\$([0-9a-f]+)\(pc, d\d\.w\), a\d',o)
            if q and mn=='movea.l': base=int(q[1],16);break
            if mn=='adda.w' and re.match(r'\(a\d, d\d\.w\)',o):kind='w'
            q=re.match(r'\$([0-9a-f]+)(?:\(pc\)|\.l), a\d$',o)
            if q and mn=='lea.l': base=int(q[1],16);break
        if base is None:out.setdefault(None,[]).append(a);continue
        t=[];p=base;lim=len(d)
        while p<lim and p not in code:
            if kind=='l':
                v=P(p)
                if not(0x400<=v<len(d)) or v&1 or d[v:v+2]==b'\xff\xff':break
                p+=4
            else:
                v=base+W(p)
                if v&1 or v<=base or v-base>0x2000:break
                p+=2
            if v>base:lim=min(lim,v)
            t.append(v)
        out[base]=t
    return out

def state_tables(d,code,seen_starts):
    """movea.w T(a0),a0 / jmp H(pc,a0.w): T is a word table of offsets from H, ending where the next table starts."""
    order=sorted(code);pos={a:n for n,a in enumerate(order)};use=[];un=[]
    for a in order:
        m=re.fullmatch(r'\$([0-9a-f]+)\(pc, a0\.w\)',code[a].op_str)
        if not m or code[a].mnemonic not in('jmp','jsr'):continue
        for b in reversed(order[max(0,pos[a]-4):pos[a]]):
            q=re.fullmatch(r'\$([0-9a-f]+)\(a0(?:, d\d\.w)?\), a0',code[b].op_str)
            if q and code[b].mnemonic=='movea.w':
                use.append((a,int(q[1],16),int(m[1],16)));seen_starts.add(int(q[1],16));break
        else:un.append(a)
    st=sorted(seen_starts);out={}
    for a,t,h in use:
        end=next((x for x in st if x>t),t+2);v=[]
        for p in range(t,end,2):
            x=h+int.from_bytes(d[p:p+2],'big',signed=True)
            if x&1 or not 0x400<=x<len(d) or d[x:x+2]==b'\xff\xff':break
            v.append(x)
        out[a]=(t,h,v)
    return out,un
