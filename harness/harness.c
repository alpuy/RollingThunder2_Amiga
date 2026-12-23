/* PC test bench: runs the A1200 build on Musashi with a minimal Amiga around it. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "m68k.h"
void m68k_set_instr_hook_callback(void (*callback)(unsigned int pc));
static unsigned char mem[0x1000000]; static unsigned vb_intreq,intena,coplc; static long cyc,nextvb; static int frame,keyq=-1; static unsigned pal[256],bplcon3=0xc00; static unsigned bpl[8];
static struct{unsigned a;char n[40];long c;}sym[400];static int ns;static unsigned S_i1,S_i2,S_ticks,S_drawn,S_crash,S_crashpc; static FILE*bad; static long nbad; static int joy1,fire; static unsigned rnd=1;
extern unsigned int m68ki_cpu_dummy;
static void irq(void){ unsigned a=vb_intreq&intena&0x3fff; int l=0; if(intena&0x4000){ if(a&0x2000)l=6;else if(a&0x780)l=4;else if(a&0x70)l=3;else if(a&8)l=2; } m68k_set_irq(l); }
static void oops(const char*w,unsigned a,unsigned v){ if(nbad++<60) fprintf(stderr,"f%d %s %06x=%x pc %06x\n",frame,w,a,v,m68k_get_reg(0,M68K_REG_PPC)); }
static int ok(unsigned a,int w){
  if(a<0x200000){ return !(w&&(a<0x40000)); }   /* master ROM must stay clean */
  if(a<0x240000)return !w; if(a<0x260000)return !w; if(a<0x270000)return 1; if(a>=0x300000&&a<0x340000)return !w;
  if(a>=0x400000&&a<0x409000)return 1; if(a>=0x409000&&a<0x410000)return 1; if(a>=0x420000&&a<0x420040)return 1; if(a>=0x440000&&a<0x450000)return 1;
  if(a>=0x460000&&a<0x461000)return 1; if(a>=0x4b0000&&a<0x4b4000)return 1; if(a>=0x4c0000&&a<0x4c0002)return 1; if(a>=0x4d0000&&a<0x4f0010)return 1; if(a>=0x4f1000&&a<0x4f1100)return 1;
  if(a>=0x500000&&a<0x900000)return !w; if(a>=0x900000&&a<0xa00000)return 1; return 0; }
static int booted; static long gamec[2];
static void chk(unsigned a,int w,unsigned v){ if(booted&&!ok(a,w))oops(w?"WR":"RD",a,v); }
static unsigned io_r(unsigned a){ a&=0x1fe; switch(a){case 6:rnd=rnd*1103515245+12345;return rnd>>16&0xffff;case 0x0c:return joy1;case 0x16:return 0xffff;case 0x1e:return vb_intreq;case 0x1c:return intena;} return 0; }
static void io_w(unsigned a,unsigned v){ a&=0x1fe; 
  if(a==0x9a){ if(v&0x8000)intena|=v&0x7fff;else intena&=~v; irq(); } else if(a==0x9c){ if(v&0x8000)vb_intreq|=v&0x7fff;else vb_intreq&=~v; irq(); }
  else if(a==0x106)bplcon3=v; else if(a>=0x180&&a<0x1c0){ int i=(bplcon3>>13)*32+(a-0x180)/2; unsigned r=v>>8&15,g=v>>4&15,b=v&15; if(bplcon3&0x200)pal[i]=(pal[i]&0xf0f0f0)|r<<16|g<<8|b; else pal[i]=r*0x110000|g*0x1100|b*0x11; } }
unsigned m68k_read_memory_8(unsigned a){ a&=0xffffff; if(a>=0xdff000&&a<0xdff200)return io_r(a&~1)>>((a&1)?0:8)&255; if((a&0xfff000)==0xbfe000){ if(a==0xbfe001)return fire?0x7f:0xff; if(a==0xbfed01)return 0; return 0; } if(a==0xbfdd00)return 0; chk(a,0,0); return mem[a]; }
unsigned m68k_read_memory_16(unsigned a){ a&=0xffffff; if(a>=0xdff000&&a<0xdff200)return io_r(a); chk(a,0,0); return mem[a]<<8|mem[a+1]; }
unsigned m68k_read_memory_32(unsigned a){ return m68k_read_memory_16(a)<<16|m68k_read_memory_16(a+2); }
void m68k_write_memory_8(unsigned a,unsigned v){ a&=0xffffff; if((a&0xffe000)==0xbfc000||(a&0xffe000)==0xbfe000)return; chk(a,1,v); mem[a]=v; }
void m68k_write_memory_16(unsigned a,unsigned v){ a&=0xffffff; if(a>=0xdff000&&a<0xdff200){io_w(a,v);return;} chk(a,1,v); mem[a]=v>>8;mem[a+1]=v; }
void m68k_write_memory_32(unsigned a,unsigned v){ m68k_write_memory_16(a,v>>16); m68k_write_memory_16(a+2,v&0xffff); }
unsigned m68k_read_disassembler_8(unsigned a){return mem[a&0xffffff];} unsigned m68k_read_disassembler_16(unsigned a){a&=0xffffff;return mem[a]<<8|mem[a+1];} unsigned m68k_read_disassembler_32(unsigned a){return m68k_read_disassembler_16(a)<<16|m68k_read_disassembler_16(a+2);}
static unsigned hist[64];static int hp;
void instr_hook(unsigned pc){ static int done; if(done)return; if(pc>=0x137b0&&pc<0x13920){ done=1; fprintf(stderr,"game exception handler %06x vbr %x, trail:",pc,m68k_get_reg(0,M68K_REG_VBR)); for(int i=0;i<24;i++)fprintf(stderr," %06x",hist[(hp-24+i)&63]); fprintf(stderr,"\n"); } hist[hp++&63]=pc; }
static unsigned L(unsigned a){return m68k_read_disassembler_32(a);}
static void load(const char*d,const char*f,unsigned a){ char p[500]; sprintf(p,"%s/%s",d,f); FILE*h=fopen(p,"rb"); if(!h){perror(p);exit(1);} fread(mem+a,1,0x1000000-a,h); fclose(h); }
static void shot(const char*d){ char p[500]; sprintf(p,"%s/%06d.ppm",d,frame); FILE*h=fopen(p,"wb"); unsigned c=0x78000,b[8]={0}; int x,y,i; fprintf(h,"P6\n288 224\n255\n");
  for(;;c+=4){ unsigned r=m68k_read_disassembler_16(c),v=m68k_read_disassembler_16(c+2); if(r==0xffff||c>0x78400)break; if(r>=0xe0&&r<0x100){ i=(r-0xe0)/4; if(r&2)b[i]=(b[i]&0xffff0000)|v; else b[i]=(b[i]&0xffff)|v<<16; } }
  for(y=0;y<224;y++)for(x=0;x<288;x++){ int v=0; for(i=0;i<8;i++) v|=(mem[(b[i]+y*40+x/8)&0x1fffff]>>(7-(x&7))&1)<<i; fputc(pal[v]>>16,h);fputc(pal[v]>>8,h);fputc(pal[v],h);} fclose(h); }
static void dumpf(const char*d,const char*e,unsigned a,int n){ char p[500]; sprintf(p,"%s/%06d.%s",d,frame,e); FILE*h=fopen(p,"wb"); fwrite(mem+a,1,n,h); fclose(h); }
static void state(const char*d){ for(int i=0;i<8;i++)mem[0x443001+i*2]=mem[0x44b000+i*2+(i<4)]; dumpf(d,"vram",0x400000,0x9000);dumpf(d,"ctl",0x420000,0x40);dumpf(d,"pal",0x440000,0x10000);dumpf(d,"spr",0x4b0000,0x4000);dumpf(d,"gfx",0x4c0000,2);dumpf(d,"rozc",0x4f0000,16);dumpf(d,"ram",0x100000,0x10000); }
int main(int c,char**v){ /* harness builddir outdir frames step cyclesPerFrame keyspec */
  int end=atoi(v[3]),step=atoi(v[4]); long cpf=atol(v[5]); const char*ks=c>6?v[6]:""; char q[600]; FILE*h; char ln[200];
  load(v[1],"assets.bin",0x500000); load(v[1],"engine.bin",0x910000); load(v[1],"low.bin",0x920000);
  sprintf(q,"%s/engine.sym",v[1]); h=fopen(q,"r"); unsigned a;char t,n[99]; while(fscanf(h,"%x %c %98s",&a,&t,n)==3){ if(!strcmp(n,"crash"))S_crash=a; if((t|32)=='t'&&ns<400){sym[ns].a=a;strncpy(sym[ns].n,n,39);ns++;} if(!strcmp(n,"idle_tick"))S_i1=a; if(!strcmp(n,"idle_flip"))S_i2=a; if(!strcmp(n,"crashpc"))S_crashpc=a; if(!strcmp(n,"frames_drawn"))S_drawn=a; if(!strcmp(n,"keys"))S_ticks=a; } fclose(h);
  m68k_init(); m68k_set_cpu_type(M68K_CPU_TYPE_68020); m68k_pulse_reset(); if(getenv("TRAIL"))m68k_set_instr_hook_callback(instr_hook); m68k_set_reg(M68K_REG_SR,0x2700); m68k_set_reg(M68K_REG_PC,0x910000);
  long busy=0; unsigned last=0,shown=0;
  while(frame<end){ int k=0; while(k<cpf){ int d=m68k_execute(cpf-k<2000?cpf-k:2000); k+=d; unsigned pc=m68k_get_reg(0,M68K_REG_PC); { int b=0; for(int i=1;i<ns;i++) if(sym[i].a<=pc&&sym[i].a>sym[b].a)b=i; if(pc<0x900000)gamec[pc>=0x240000]+=d; else sym[b].c+=d; } if((pc>=S_i1&&pc<S_i1+14)||(pc>=S_i2&&pc<S_i2+8))break; } busy+=k; frame++; if(!booted&&(intena&0x4000))booted=1;
    { const char*p=ks; int from,to,per,len,key; for(int i=0;i<128;i++)mem[S_ticks+i]=0; while(sscanf(p,"%d-%d/%d/%d:%x",&from,&to,&per,&len,&key)==5){ if(frame>=from&&frame<to&&(frame-from)%per<len)mem[S_ticks+key]=1; p=strchr(p,',');if(!p)break;p++; } }
    vb_intreq|=0x20; irq(); if(L(S_drawn)!=last){last=L(S_drawn);shown++;}
    if(m68k_get_reg(0,M68K_REG_PC)>=S_crash&&m68k_get_reg(0,M68K_REG_PC)<S_crash+48){ printf("CRASH f%d pc %06x\n",frame,L(S_crashpc)); for(int i=0;i<16;i++)printf("%08x ",L(S_crashpc-64+i*4)); puts(""); return 1; }
    if(frame%step==0){ shot(v[2]); state(v[2]); printf("f%d pc %06x drawn %u bad %ld main %04x busy %ld\n",frame,m68k_get_reg(0,M68K_REG_PC),shown,nbad,m68k_read_disassembler_16(0x100000),busy/step); busy=0; if(getenv("PROF")){ printf("   master %ld slave %ld",gamec[0]/step,gamec[1]/step); gamec[0]=gamec[1]=0; for(int i=0;i<ns;i++){ if(sym[i].c/step>3000)printf(" %s %ld",sym[i].n,sym[i].c/step); sym[i].c=0; } puts(""); } fflush(stdout); shown=0; } }
  return 0; }
