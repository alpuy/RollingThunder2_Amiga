#include <unistd.h>
/* PC test bench: runs the A1200 build on Musashi with a minimal Amiga around it. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "m68k.h"
void m68k_set_instr_hook_callback(void (*callback)(unsigned int pc));
static unsigned char mem[0x1000000]; static unsigned vb_intreq,intena,coplc; static long cyc,nextvb; static int frame,keyq=-1; static unsigned pal[256],bplcon3=0xc00; static unsigned bpl[8];
static struct{unsigned a;char n[40];long c;}sym[400];static int ns;static unsigned S_i1,S_i2,S_ticks,S_drawn,S_crash,S_crashpc,S_nat; static FILE*bad; static long nbad; static int joy1,fire; static unsigned rnd=1;
extern unsigned int m68ki_cpu_dummy;
/* FBASE=hex: the loader put the fast RAM block there instead of $200000; any use of the old place is reported */
static unsigned FBD; static void oops(const char*w,unsigned a,unsigned v);
static unsigned PCX(int r){ unsigned p=m68k_get_reg(0,r); return p-FBD>=0x200000&&p-FBD<0xa00000?p-FBD:p; }
static unsigned xl(unsigned a){ if(!FBD)return a&0xffffff; if(a-FBD>=0x200000&&a-FBD<0xa00000)return a-FBD; if(a>=0x1000000||(a>=0x200000&&a<0xa00000))oops("OLD ADDRESS",a,0); return a&0xffffff; }
static long wfl; static void irq(void){ unsigned a=vb_intreq&intena&0x3fff; int l=0; if(intena&0x4000){ if(a&0x2000)l=6;else if(a&0x780)l=4;else if(a&0x70)l=3;else if(a&8)l=2; } m68k_set_irq(l); }
static void oops(const char*w,unsigned a,unsigned v){ if(nbad++<60) fprintf(stderr,"f%d %s %06x=%x pc %06x\n",frame,w,a,v,PCX(M68K_REG_PPC)); }
static int ok(unsigned a,int w){
  if(a<0x200000){ return !(w&&(a<0x24800)); }   /* master ROM must stay clean */
  if((a>=0x43b000&&a<0x440000)||(a>=0x410000&&a<0x420000))return 1; if((a>=0x340000&&a<0x400000)||(a>=0x462000&&a<0x4b0000)||(a>=0x42a000&&a<0x440000)||(a>=0x4f2000&&a<0x500000))return !w; if(a>=0x420800&&a<0x42a000)return 1; if(a>=0x43b000&&a<0x440000)return 1;
  if(a<0x240000)return !w; if(a<0x260000)return !w; if(a<0x270000)return 1; if(a>=0x300000&&a<0x340000)return !w;
  if(a>=0x400000&&a<0x409000)return 1; if(a>=0x409000&&a<0x410000)return 1; if(a>=0x420000&&a<0x420040)return 1; if(a>=0x440000&&a<0x450000)return 1;
  if(a>=0x460000&&a<0x461000)return 1; if(a>=0x4b0000&&a<0x4b4000)return 1; if(a>=0x4c0000&&a<0x4c0002)return 1; if(a>=0x4d0000&&a<0x4f0010)return 1; if(a>=0x4f1000&&a<0x4f1100)return 1;
  if(a>=0x500000&&a<0x900000)return !w; if(a>=0x900000&&a<0xa00000)return 1; return 0; }
static int booted; static long gamec[2]; static unsigned wa,wb; static long wh[0x10000][2]; static int wf[0x10000][2];
static FILE*sndf;
static void chk(unsigned a,int w,unsigned v){ if(sndf&&w&&a>=0x460200&&a<0x460900&&booted) fprintf(sndf,"%d %x %x\n",frame,a,v); if(wa&&w&&a>=wa&&a<wb){ unsigned p=PCX(M68K_REG_PPC); if(p<0x24100||(p>=0x240000&&p<0x248000)){ int k=p>=0x240000?p-0x240000+0x8000*0:p>>0; int t=p>=0x240000; if(!wh[k&0xffff][t]++)wf[k&0xffff][t]=frame; } } if(booted&&!ok(a,w))oops(w?"WR":"RD",a,v); }
extern int m68ki_remaining_cycles; static long kbase; static double blitend,total; static int blitpend;
static double CK=4; static long wblit,wvb; static double blitc;   /* CPU cycles per colour clock: the chipset keeps its speed whatever the CPU's */
#define NOW ((total+kbase+m68k_cycles_run())/CK)
 static int slow=1;               /* FASTCHIP=1: free chip RAM and instant blitter, as before */
#define CHIP(a) do{ if((a)<0x200000&&slow)(m68ki_remaining_cycles-=(int)(1.5*CK)); }while(0)
static unsigned io_r(unsigned a){ a&=0x1fe; if(slow)(m68ki_remaining_cycles-=(int)(1.5*CK)); switch(a){case 2:return slow&&NOW<blitend?0x4000:0;case 6:rnd=rnd*1103515245+12345;return rnd>>16&0xffff;case 0x0c:return joy1;case 0x16:return 0xffff;case 0x1e:return vb_intreq;case 0x1c:return intena;} return 0; }
static unsigned short cr[256]; static unsigned cop1; static long blitw;
#define R16(a) (mem[(a)&0x1ffffe]<<8|mem[((a)&0x1ffffe)+1])
#define R32(r) ((cr[(r)/2]<<16|cr[(r)/2+1])&0x1fffff)
static void blit(void){ unsigned c0=cr[0x20],c1=cr[0x21],A=R32(0x50),B=R32(0x4c),C=R32(0x48),D=R32(0x54),w=cr[0x2c]&63,h=cr[0x2c]>>6,pa=0,pb=0; if(!w)w=64;if(!h)h=1024; int sa=c0>>12,sb=c1>>12;
  if(c1&1)fprintf(stderr,"blit mode %x\n",c1); { static const unsigned char cyc[16]={2,2,2,3,2,3,3,4,2,2,2,3,2,3,3,4}; int n=cyc[c0>>8&15]; blitw+=w*h*n; if(NOW<blitend&&slow)fprintf(stderr,"f%d blitter restarted while busy\n",frame); blitend=NOW+w*h*n*1.15; blitc+=w*h*n*1.15; blitpend=1; }
  int st=c1&2?-2:2,ms=c1&2?-1:1;
  for(unsigned y=0;y<h;y++){ for(unsigned x=0;x<w;x++){ unsigned a=0,b=0,c=0,d=0; if(c0&0x800){a=R16(A);A+=st;} if(!x)a&=cr[0x22]; if(x==w-1)a&=cr[0x23]; if(c0&0x400){b=R16(B);B+=st;} if(c0&0x200){c=R16(C);C+=st;}
      unsigned aa=((pa<<16|a)>>sa)&0xffff,bb=((pb<<16|b)>>sb)&0xffff; pa=a;pb=b; for(int m=0;m<8;m++)if(c0>>m&1)d|=(m&4?aa:~aa)&(m&2?bb:~bb)&(m&1?c:~c);
      if(c0&0x100){ if(D<0x40000||(D+1>=0x100000&&D<0x110000)||D>=0x1ff000)oops("BLIT",D,d); mem[D]=d>>8;mem[D+1]=d; D+=st; } }
    if(c0&0x800)A+=ms*(short)cr[0x32]; if(c0&0x400)B+=ms*(short)cr[0x31]; if(c0&0x200)C+=ms*(short)cr[0x30]; if(c0&0x100)D+=ms*(short)cr[0x33]; } }
/* Paula: four channels, written to a stereo WAV when SNDWAV is set. Time runs 59605 colour clocks per frame. */
static long kbase; static double at; static FILE*wav; static long wavn; static struct{ int on,first,byte; unsigned p,n; double left; } au[4];
static double cck(void){ double k=(kbase+m68k_cycles_run())/4.0; return frame*59605.0+(k>59604?59604:k); }
static void aud_run(double to){ if(!wav)return; const double st=3579545/22050.0; for(;at+st<=to;at+=st){ int o[2]={0,0}; for(int c=0;c<4;c++)if(au[c].on){ unsigned per=cr[(0xa6+c*16)/2]; if(per<124)per=124; int v=cr[(0xa8+c*16)/2]&127; if(v>64)v=64; o[c==1||c==2]+=(signed char)mem[au[c].p&0x1fffff]*v; 
      for(au[c].left+=st;au[c].left>=per;au[c].left-=per){ au[c].p++; if(!--au[c].n){ au[c].p=R32(0xa0+c*16); au[c].n=cr[(0xa4+c*16)/2]*2; if(!au[c].n)au[c].n=131072; } } }
    short s[2]={o[0]*2,o[1]*2}; fwrite(s,2,2,wav); wavn++; } }
static void io_w(unsigned a,unsigned v){ a&=0x1fe; if(a==0x96||(a>=0xa0&&a<0xe0))aud_run(cck());
  if(a==0x96)for(int c=0;c<4;c++)if(v>>c&1){ if(!(v&0x8000))au[c].on=0; else if(!au[c].on){ au[c].on=1; au[c].left=0; au[c].p=R32(0xa0+c*16); au[c].n=cr[(0xa4+c*16)/2]*2; } }
  cr[a/2]=v; if(a==0x58)blit(); if(a==0x88)cop1=R32(0x80); 

  if(a==0x9a){ if(v&0x8000)intena|=v&0x7fff;else intena&=~v; irq(); } else if(a==0x9c){ if(v&0x8000)vb_intreq|=v&0x7fff;else vb_intreq&=~v; irq(); }
  else if(a==0x106)bplcon3=v; else if(a>=0x180&&a<0x1c0){ int i=(bplcon3>>13)*32+(a-0x180)/2; unsigned r=v>>8&15,g=v>>4&15,b=v&15; if(bplcon3&0x200)pal[i]=(pal[i]&0xf0f0f0)|r<<16|g<<8|b; else pal[i]=r*0x110000|g*0x1100|b*0x11; } }
unsigned m68k_read_memory_8(unsigned a){ a=xl(a); if(a>=0xdff000&&a<0xdff200)return io_r(a&~1)>>((a&1)?0:8)&255; if((a&0xfff000)==0xbfe000){ if(a==0xbfe001)return fire?0x7f:0xff; if(a==0xbfed01)return 0; return 0; } if(a==0xbfdd00)return 0; if(a==0xbfd400||a==0xbfd500){ unsigned e=0xffff-((unsigned long)(cck()/5)&0xffff); return a==0xbfd500?e>>8:e&255; } chk(a,0,0); return mem[a]; }
unsigned m68k_read_memory_16(unsigned a){ a=xl(a); CHIP(a); if(a>=0xdff000&&a<0xdff200)return io_r(a); chk(a,0,0); return mem[a]<<8|mem[a+1]; }
static FILE*ptrf; static unsigned char pseen[0x40000];                 /* PTRLOG=file: longs read from the game's ROMs that look like addresses above chip RAM */
static void ptrlog(unsigned a,unsigned v){ unsigned p=PCX(M68K_REG_PPC),k; if(v<0x200000||v>=0x500000||(a-p)<12)return; if(a<0x24100)k=a; else if(a>=0x200000&&a<0x260000)k=a-0x200000+0x40000; else if(a>=0x300000&&a<0x340000)k=a-0x300000+0xa0000; else return;
  if(p>=0x260000||(p>=0x24100&&p<0x240000))return; if(pseen[k>>1&0x3ffff]++)return; fprintf(ptrf,"%06x %08x %06x\n",a,v,p); fflush(ptrf); }
unsigned m68k_read_memory_32(unsigned a){ unsigned l=FBD?xl(a):a&0xffffff; if(ptrf&&a<0x340000)ptrlog(a,mem[a]<<24|mem[a+1]<<16|mem[a+2]<<8|mem[a+3]); if(l<0x200000&&slow)(m68ki_remaining_cycles+=(int)(1.5*CK)); return m68k_read_memory_16(a)<<16|m68k_read_memory_16(a+2); }
void m68k_write_memory_8(unsigned a,unsigned v){ a=xl(a); CHIP(a); if((a&0xffe000)==0xbfc000||(a&0xffe000)==0xbfe000)return; chk(a,1,v); mem[a]=v; }
void m68k_write_memory_16(unsigned a,unsigned v){ a=xl(a); CHIP(a); if(a>=0xdff000&&a<0xdff200){io_w(a,v);return;} chk(a,1,v); mem[a]=v>>8;mem[a+1]=v; }
void m68k_write_memory_32(unsigned a,unsigned v){ if((FBD?xl(a):a&0xffffff)<0x200000&&slow)(m68ki_remaining_cycles+=(int)(1.5*CK)); m68k_write_memory_16(a,v>>16); m68k_write_memory_16(a+2,v&0xffff); }
unsigned m68k_read_disassembler_8(unsigned a){return mem[a&0xffffff];} unsigned m68k_read_disassembler_16(unsigned a){a&=0xffffff;return mem[a]<<8|mem[a+1];} unsigned m68k_read_disassembler_32(unsigned a){return m68k_read_disassembler_16(a)<<16|m68k_read_disassembler_16(a+2);}
static unsigned hist[64];static int hp;
/* STAGE=n STAGEAT=k [CHECKP=c]: the k-th start goes to stage n, checkpoint c (0-based), XPOS=x YPOS=y: at that map position; in stage n (0-based); logs every stage change */
static void stage_hook(unsigned pc){ if(pc==0x1f7e){ unsigned a=(m68k_get_reg(0,M68K_REG_A6)&0xffffff)+14; static int n; int g=mem[a]<<8|mem[a+1]; const char*e=getenv("STAGE"); if(e&&getenv("STAGEAT")&&n==atoi(getenv("STAGEAT"))){mem[a]=0;mem[a+1]=atoi(e); e=getenv("CHECKP"); if(e){mem[a+10]=0;mem[a+11]=atoi(e)*4;} e=getenv("XPOS"); if(e){ int t=0x200a+(mem[0x200a+mem[a+1]*2]<<8|mem[0x200b+mem[a+1]*2])+mem[a+11]; mem[t]=atoi(e)>>8; mem[t+1]=atoi(e); } e=getenv("YPOS"); if(e){ int t=0x200a+(mem[0x200a+mem[a+1]*2]<<8|mem[0x200b+mem[a+1]*2])+mem[a+11]+2; mem[t]=atoi(e)>>8; mem[t+1]=atoi(e); } } n++; printf("stage start #%d f%d object %06x stage %d -> %d\n",n,frame,a-14,g,mem[a+1]); } }

void instr_hook(unsigned pc){ static int done; if(done)return; if(pc>=0x137b0&&pc<0x13920){ done=1; fprintf(stderr,"game exception handler %06x vbr %x, trail:",pc,m68k_get_reg(0,M68K_REG_VBR)); for(int i=0;i<24;i++)fprintf(stderr," %06x",hist[(hp-24+i)&63]); fprintf(stderr,"\n"); } hist[hp++&63]=pc; }
static unsigned L(unsigned a){return mem[a]<<24|mem[a+1]<<16|mem[a+2]<<8|mem[a+3];}
static void load(const char*d,const char*f,unsigned a){ char p[500]; sprintf(p,"%s/%s",d,f); FILE*h=fopen(p,"rb"); if(!h){perror(p);exit(1);} fread(mem+a,1,0x1000000-a,h); fclose(h); }
static void colw(unsigned *p,unsigned con3,unsigned a,unsigned v){ int i=(con3>>13)*32+(a-0x180)/2; unsigned r=v>>8&15,g=v>>4&15,b=v&15; if(con3&0x200)p[i]=(p[i]&0xf0f0f0)|r<<16|g<<8|b; else p[i]=r*0x110000|g*0x1100|b*0x11; }
static void shot(const char*d){ /* walks the copper list line by line: 8-plane or dual playfield + attached 64-pixel sprites */
  char p[500]; sprintf(p,"%s/%06d.ppm",d,frame); FILE*h=fopen(p,"wb"); fprintf(h,"P6\n288 224\n255\n"); unsigned c=cop1,sp[8]={0},P[256]; static unsigned char img[256+64][288][3]; memset(img,0,sizeof img); unsigned short r[256]; memcpy(r,cr,512); memcpy(P,pal,sizeof P); unsigned con3=0xc00,b[8]={0}; int st[8]={0},sv[8],se[8],sx[8]; unsigned sd[8]; int dual0=0,past=0;
  int Y0=0x20; for(unsigned q=cop1;R16(q)!=0xffff;q+=4)if(R16(q)==0x8e){Y0=R16(q+2)>>8;break;}
  for(int y=0;y<Y0+224;y++){
    int moves=0; for(;;){ unsigned a=R16(c),v=R16(c+2); if(a&1){ if(a==0xffff)break; if(a==0xffe1){ if(y<256)break; past=1; c+=4; continue; } int wl=(a>>8)+(past?256:0)+((a&0xfe)>=0xd0); if(wl>y)break; if(wl<y&&y>=Y0&&!(wl==y))fprintf(stderr,"f%d copper late: wait %x at line %d\n",frame,a,y); c+=4; continue; } a&=0x1fe; r[a/2]=v; moves++; if(a==0x106)con3=v; if(a>=0x180&&a<0x1c0)colw(P,con3,a,v); if(a>=0xe0&&a<0x100){int i=(a-0xe0)/4; b[i]=a&2?(b[i]&0xffff0000)|v:(b[i]&0xffff)|v<<16;} if(a>=0x120&&a<0x140){int i=(a-0x120)/4; sp[i]=a&2?(sp[i]&0xffff0000)|v:(sp[i]&0xffff)|v<<16;} c+=4; if(moves>3000){fprintf(stderr,"copper runaway\n");return;} }
    if(y<Y0)continue; int dual=r[0x80]&0x400,n=dual?8:(r[0x80]&0x10?8:0); unsigned x4=r[0x86];
    for(int i=0;i<8&&dual;i++){ if(y==Y0){st[i]=0;sd[i]=sp[i];} while(1){ if(!st[i]){ unsigned pos=R16(sd[i]),ctl=R16(sd[i]+8); if(!pos&&!ctl){st[i]=3;break;} sv[i]=(pos>>8)|(ctl&4)<<6; se[i]=(ctl>>8)|(ctl&2)<<7; sx[i]=(pos&255)<<1|(ctl&1); sd[i]+=16; st[i]=1; if(sv[i]<y){fprintf(stderr,"f%d sprite %d starts late: v %d..%d at line %d\n",frame,i,sv[i],se[i],y);} } if(st[i]==1&&se[i]==y){st[i]=0;continue;} break; } }
    for(int x=0;x<288;x++){ unsigned v=0,col; 
      if(dual){ int d1=(r[0x81]&15)|(r[0x81]>>6&16),d2=(r[0x81]>>4&15)|(r[0x81]>>10&16),f=0,k=0; for(int i=0;i<4;i++){ int q=x+32-d1; f|=(mem[(b[i*2]+q/8)&0x1fffff]>>(7-(q&7))&1)<<i; q=x+32-d2; k|=(mem[(b[i*2+1]+q/8)&0x1fffff]>>(7-(q&7))&1)<<i; } v=f?f:k?(1<<((con3>>10&7)))/1*(((con3>>10)&7)?1:0)+k:0; col=v^(x4>>8);
        for(int i=3;i>=0;i--){ int e=i*2; if(st[e]==1&&y>=sv[e]&&y<se[e]){ int q=x+0xa0-sx[e]; if(q>=0&&q<64){ int m=0; for(int j=0;j<4;j++)m|=(mem[(sd[e+(j>>1)]+(j&1)*8+q/8)&0x1fffff]>>(7-(q&7))&1)<<j; if(m)col=(x4&15)*16+m; } } } }
      else if(n){ for(int i=0;i<8;i++) v|=(mem[(b[i]+x/8)&0x1fffff]>>(7-(x&7))&1)<<i; col=v; } else col=0;
      img[y][x][0]=P[col]>>16;img[y][x][1]=P[col]>>8;img[y][x][2]=P[col]; }
    for(int i=0;i<8;i++) b[i]+=40+(short)r[0x84+(i&1)]; for(int i=0;i<8&&dual;i++) if(st[i]==1&&y>=sv[i])sd[i]+=16; }
  fwrite(img[Y0],1,288*224*3,h); fclose(h); }
static void dumpf(const char*d,const char*e,unsigned a,int n){ char p[500]; sprintf(p,"%s/%06d.%s",d,frame,e); FILE*h=fopen(p,"wb"); fwrite(mem+a,1,n,h); fclose(h); }
static void state(const char*d){ for(int i=0;i<8;i++)mem[0x443001+i*2]=mem[0x44b000+i*2+(i<4)]; dumpf(d,"vram",0x400000,0x9000);dumpf(d,"ctl",0x420000,0x40);dumpf(d,"pal",0x440000,0x10000);dumpf(d,"spr",0x4b0000,0x4000);dumpf(d,"gfx",0x4c0000,2);dumpf(d,"rozc",0x4f0000,16);dumpf(d,"ram",0x100000,0x10000); }
int main(int c,char**v){ /* harness builddir outdir frames step cyclesPerFrame keyspec */
  int end=atoi(v[3]),step=atoi(v[4]),from=getenv("FROM")?atoi(getenv("FROM")):0; long cpf=atol(v[5]); const char*ks=c>6?v[6]:""; char q[600]; FILE*h; char ln[200];
  load(v[1],"assets.bin",0x500000); if(!access("build/sound1.bin",0)){ load(v[1],"sound1.bin",0x340000); load(v[1],"sound2.bin",0x462000); load(v[1],"sound3.bin",0x42a000); load(v[1],"sound4.bin",0x4f2000); } load(v[1],"engine.bin",0x910000); load(v[1],"low.bin",0x920000);
  if(getenv("FBASE")){ FBD=strtoul(getenv("FBASE"),0,16)-0x200000; sprintf(q,"%s/reloc.bin",v[1]); h=fopen(q,"rb"); unsigned char o[4]; while(fread(o,4,1,h)==1&&(o[0]|o[1]|o[2]|o[3])){ unsigned p=0x200000+(o[0]<<24|o[1]<<16|o[2]<<8|o[3]),x=(mem[p]<<24|mem[p+1]<<16|mem[p+2]<<8|mem[p+3])+FBD; for(int i=0;i<4;i++)mem[p+i]=x>>(24-8*i); } fclose(h); }
  sprintf(q,"%s/engine.sym",v[1]); h=fopen(q,"r"); unsigned a;char t,n[99]; while(fscanf(h,"%x %c %98s",&a,&t,n)==3){ if(!strcmp(n,"crash"))S_crash=a; if((t|32)=='t'&&ns<400){sym[ns].a=a;strncpy(sym[ns].n,n,39);ns++;} if(!strcmp(n,"idle_tick"))S_i1=a; if(!strcmp(n,"idle_flip"))S_i2=a; if(!strcmp(n,"native"))S_nat=a; if(!strcmp(n,"crashpc"))S_crashpc=a; if(!strcmp(n,"frames_drawn"))S_drawn=a; if(!strcmp(n,"keys"))S_ticks=a; } fclose(h);
  if(getenv("FASTCHIP"))slow=0;
  if(getenv("PTRLOG"))ptrf=fopen(getenv("PTRLOG"),"w");
  if(getenv("SNDWAV")){ wav=fopen(getenv("SNDWAV"),"wb"); fwrite(ln,1,44,wav); }
  if(getenv("SNDLOG"))sndf=fopen(getenv("SNDLOG"),"w"); if(getenv("WATCH"))sscanf(getenv("WATCH"),"%x-%x",&wa,&wb);
  m68k_init(); m68k_set_cpu_type(M68K_CPU_TYPE_68020); m68k_pulse_reset(); m68k_set_instr_hook_callback(getenv("TRAIL")?instr_hook:stage_hook); m68k_set_reg(M68K_REG_SR,0x2700); m68k_set_reg(M68K_REG_PC,0x910000+FBD);
  long busy=0; unsigned last=0,shown=0;
  while(frame<end){ int k=0; static long c2; static int at; if(!at){ at=getenv("THEN")?620:1<<30; if(getenv("THEN"))c2=atol(getenv("THEN")); } if(frame==at)cpf=c2; { double o=CK; CK=cpf<1000000?cpf/59605.0:4; if(o!=CK&&blitpend)blitend=(total+1)/CK; }   /* THEN=n: n cycles per frame from frame 620 on */ static double vbn; double per=cpf*1.2; if(vbn<total||vbn>total+per)vbn=total+per; int cia=intena&0x2000&&!getenv("HZ60"); while(k<cpf){ if(cia&&total+k>=vbn){ vb_intreq|=0x20; irq(); vbn+=per; } kbase=k; long sl=cpf-k<2000?cpf-k:2000; if(blitpend){ double z=blitend*CK-total-k; if(z<sl)sl=z<20?20:z; } int d=m68k_execute(sl); k+=d; kbase=k-m68k_cycles_run(); if(blitpend&&(!slow||(total+k)/CK>=blitend)){ blitpend=0; vb_intreq|=0x40; irq(); } unsigned pc=PCX(M68K_REG_PC); { int b=0; for(int i=1;i<ns;i++) if(sym[i].a<=pc&&sym[i].a>sym[b].a)b=i; if(pc<0x900000)gamec[pc>=0x240000]+=d; else sym[b].c+=d; } if((pc>=S_i1&&pc<S_i1+14)||(pc>=S_i2&&pc<S_i2+8)){ if(vb_intreq&intena&0x2070)continue; long lim=cia&&vbn-total<cpf?(long)(vbn-total)+1:cpf; if(lim<k)lim=k; if(!blitpend){ wvb+=lim-k; if(pc>=S_i2&&pc<S_i2+8)wfl+=lim-k; k=lim; continue; } long z=blitend*CK-total-k; if(z>lim-k)z=lim-k; if(z>0){ k+=z; wblit+=z; } } } busy+=k; total+=k; frame++; kbase=0; aud_run(frame*59605.0); if(!booted&&(intena&0x4000))booted=1;
    { const char*p=ks; int from,to,per,len,key; for(int i=0;i<128;i++)mem[S_ticks+i]=0; while(sscanf(p,"%d-%d/%d/%d:%x",&from,&to,&per,&len,&key)==5){ if(frame>=from&&frame<to&&(frame-from)%per<len)mem[S_ticks+key]=1; p=strchr(p,',');if(!p)break;p++; } }
    { static int god=-1; if(god<0)god=!!getenv("GOD"); if(god&&frame>560){ static const unsigned char pt[]={0x4a,0x6e,0,0x1a}; memcpy(mem+0x5868,pt,4); mem[0x5838]=0x4e; mem[0x5839]=0x71; mem[0x10036a]=0; mem[0x10036b]=2;
      { static int bx,cnt; int x=(int)L(0x1003a2)>>8,y=L(0x1003a6); if(x>bx+8||x<bx-8){bx=x;cnt=0;} else if(++cnt>110&&frame>700&&getenv("BOT")){ unsigned v=(x+40)<<8; y-=0x3000; for(int i=0;i<4;i++){ mem[0x1003a2+i]=v>>(24-8*i); mem[0x1003a6+i]=y>>(24-8*i); } cnt=0; } } }   /* BOT=1: moved on when it gets stuck */ }   /* GOD=1: life never runs out */
    { static int rk=-1,left; static unsigned sd,mv; if(rk<0){ rk=getenv("RNDKEYS")?1:0; sd=rk?atoi(getenv("RNDKEYS")):0; }     /* RNDKEYS=seed: plays at random from frame 620, TARGET=x: goes there; CLEARAT=frame: from then on no enemy counts as alive */
      if(rk&&frame>620){ if(--left<=0){ sd=sd*1103515245+12345; mv=sd>>16&15; left=20+(sd>>20&63); } static int tx=-1; if(tx<0)tx=getenv("TARGET")?atoi(getenv("TARGET")):0; int px=(int)L(0x1003a2)>>8,lf=tx&&px>tx+50,go=mv<8; if(tx&&(px>tx+50||px<tx-50))go=mv<13;
        mem[S_ticks+0x4e]=lf?mv==15:go; mem[S_ticks+0x4f]=lf?go:!go&&mv<13;
        if(getenv("CLEARAT")&&frame>atoi(getenv("CLEARAT"))) for(int i=0;i<128;i++){ int o=0x1001b2+i*0x8a; if(mem[o+1]==0xa&&!mem[o])mem[o+0x1a]=mem[o+0x1b]=0; } 
        if(getenv("LIFTY")&&frame>1200&&frame%600==0){ int y=atoi(getenv("LIFTY"))<<8; for(int k=0;k<4;k++)mem[0x1003a6+k]=y>>(24-8*k); }     /* LIFTY=y: put at that height now and then */
        if(getenv("EXITY")&&frame>atoi(getenv("CLEARAT"))&&mem[0x100351]==1){ int f=0,o; for(int i=16;i<128;i++){ o=0x1001b2+i*0x8a; if(mem[o+1]==0x49&&!mem[o])f=1; else mem[o]=mem[o+1]=0; }     /* EXITY=y: no enemies, and the exit there */
          if(!f){ int v[2]={tx<<8,atoi(getenv("EXITY"))<<8}; o=0x1001b2+40*0x8a; memset(mem+o,0,0x8a); mem[o+1]=0x49; mem[o+3]=40; for(int k=0;k<8;k++)mem[o+0x52+k]=v[k/4]>>(24-8*(k&3)); } } mem[S_ticks+0x4c]=mv==5||mv==13; mem[S_ticks+0x4d]=mv==14||mv==12; mem[S_ticks+0x63]=frame%12<3; mem[S_ticks+0x64]=(mv==5||mv==3||mv==14||mv==13||mv==10)&&left>12&&left<20; } }
    vb_intreq|=cia?0x2000:0x20; irq(); if(L(S_drawn)!=last){last=L(S_drawn);shown++;}
    if(PCX(M68K_REG_PC)>=S_crash&&PCX(M68K_REG_PC)<S_crash+48){ printf("CRASH f%d pc %06x\n",frame,L(S_crashpc)); for(int i=0;i<16;i++)printf("%08x ",L(S_crashpc-64+i*4)); puts(""); return 1; }
    if(frame==from&&step>1&&getenv("PROF")){ wblit=wvb=wfl=0; blitc=0; gamec[0]=gamec[1]=0; for(int i=0;i<ns;i++)sym[i].c=0; blitw=busy=shown=0; }      /* count from here on */
    if(getenv("BURST")?frame>=from&&frame%step<(atoi(getenv("BURST"))>4?atoi(getenv("BURST")):4):(frame-from)%step==0&&frame>=from+(step>1&&getenv("PROF")!=0)){ shot(v[2]); state(v[2]); if(getenv("BURST"))dumpf(v[2],"rozm",0x4d0000,0x20000);   /* BURST=n: n (at least 4) frames in a row every step, for tools/prio.py */
      if(getenv("RAMDUMP")){ char n[300]; snprintf(n,300,"%s/%06d.ram",v[2],frame); FILE*g=fopen(n,"wb"); if(atoi(getenv("RAMDUMP"))==2)fwrite(mem,1,0xa00000,g); else fwrite(mem+0x100000,1,0x10000,g); fclose(g); } if(getenv("PEEK")){ unsigned z=strtoul(getenv("PEEK"),0,16); printf("peek %u %u %u %u\n",L(z),L(z+4),L(z+8),L(z+12)); } printf("f%d%s blit words %ld pc %06x drawn %u bad %ld main %04x busy %ld at %d,%d\n",frame,L(S_nat)>>24?" NATIVE":"",blitw/step,PCX(M68K_REG_PC),shown,nbad,m68k_read_disassembler_16(0x100000),busy/step,(int)L(0x100350+0x52)>>8,(int)L(0x100350+0x56)>>8); busy=blitw=0; if(getenv("PROF")){ printf("   WAITBLIT %ld WAITVB %ld BLITTER %ld",wblit/step,wvb/step,(long)(blitc*CK)/step); wblit=wvb=0; blitc=0; printf(" idleflip %ld",wfl/step); wfl=0; printf(" master %ld slave %ld",gamec[0]/step,gamec[1]/step); gamec[0]=gamec[1]=0; for(int i=0;i<ns;i++){ if(sym[i].c/step>100)printf(" %s %ld",sym[i].n,sym[i].c/step); sym[i].c=0; } puts(""); } fflush(stdout); shown=0; } }
  if(wav){ unsigned hd[11]={0x46464952,36+wavn*4,0x45564157,0x20746d66,16,0x00020001,22050,88200,0x00100004,0x61746164,wavn*4}; rewind(wav); fwrite(hd,4,11,wav); fclose(wav); }
  if(wa)for(int t=0;t<2;t++)for(int i=0;i<0x10000;i++)if(wh[i][t])printf("%s %06x writes %ld first f%d\n",t?"slave":"master",i,wh[i][t],wf[i][t]);
  return 0; }
