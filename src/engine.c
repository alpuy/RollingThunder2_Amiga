/* Rolling Thunder 2 A1200 engine: replaces System 2 video, input and timing around the original game code. */
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32;
typedef signed short s16; typedef signed int s32;
#define W16(a) (*(volatile u16*)(a))
#define CUST(r) (*(volatile u16*)(0xdff000+(r)))
#define CUSTL(r) (*(volatile u32*)(0xdff000+(r)))

/* arcade memory as laid out by build.py */
#define VRAM   ((u16*)0x400000)
#define TCTL   ((u16*)0x420000)
#define PALRAM ((u8*)0x440000)
#define DPRAM(n) (*(volatile u8*)(0x460001+(n)*2))
#define SPRAM  ((u16*)0x4b0000)
#define GFXCTL W16(0x4c0000)
#define ROZRAM ((u16*)0x4d0000)
#define ROZCTL ((s16*)0x4f0000)
/* graphics */
#define CHR   ((u8*)0x500000)
#define OBJ   ((u8*)0x600000)
#define ROZ   ((u8*)0x800000)
#define SHA   ((u8*)0x880000)
#define CLS   ((u8*)0x900000)
/* work buffers (overlap the boot-time copy of low.bin) */
#define TCACHE ((u8*)0x920000)          /* 8192 recoloured tiles */
#define TTAG   ((u32*)0x9a0000)
#define CHUNKY ((u8*)0x9a8000)
#define STRIDE 304
#define PIX(x,y) (CHUNKY+((y)+8)*STRIDE+(x)+8)
/* chip RAM */
#define SCR(n)  (0x040000+(n)*0x12000)  /* 3 screens of 8 planes, 40 bytes x 224 */
#define COPPER  ((u16*)0x078000)

extern void call_isr(u32 h,u32 sp),call_sub(u32 h,u32 sp);
extern volatile u8 roz_dirty;
void c2p(u8 *src,u8 *dst);

/* ---------- colours: arcade pen (bank<<8|pen) -> hardware colour, allocated when first drawn ---------- */
static u8 remap[32][256];
static u16 owner[256];
static u32 hwrgb[256];
static u8 shade[256];
static u16 ncol; static u8 exhausted; static u16 since_flush;

static u32 rgb_of(u16 p){
  u32 o=((u32)(p&0x1800)<<3)|(p&0x7ff)*2+1;            /* 4 blocks of R,G,B; low bytes of words */
  return (u32)PALRAM[o]<<16|(u32)PALRAM[o+0x1000]<<8|PALRAM[o+0x2000];
}
static void flush_colors(void){
  u32 *p=(u32*)remap,n=sizeof remap/4; while(n--)*p++=0;
  p=TTAG; n=8192; while(n--)*p++=0xffffffff;
  p=(u32*)shade; n=64; while(n--)*p++=0;
  ncol=1; exhausted=0; since_flush=0; hwrgb[0]=0xffffffff;
}
static u8 alloc_color(u16 p){
  u16 i,b=0; u32 c;
  if(ncol<256){ i=ncol++; owner[i]=p; hwrgb[i]=0xffffffff; return remap[p>>8][p&255]=i; }
  exhausted=1; c=rgb_of(p); s32 best=0x7fffffff;
  s16 r=c>>16,g=c>>8&255,l=c&255;
  for(i=1;i<256;i++){ u32 h=hwrgb[i]; s32 dr=(s16)(h>>16&255)-r,dg=(s16)(h>>8&255)-g,db=(s16)(h&255)-l;
    s32 d=dr*dr+2*dg*dg+db*db; if(d<best){best=d;b=i;} }
  return remap[p>>8][p&255]=b;
}
static u8 pal_new[256*3]; static u8 pal_mark[256]; static volatile u8 pal_ready; static u8 pal_any;
static void update_palette(void){
  u16 i; pal_any=0;
  for(i=1;i<ncol;i++){ u32 c=rgb_of(owner[i]); if(c!=hwrgb[i]){ hwrgb[i]=c; pal_mark[i]=1; pal_any=1; } }
}
static void write_palette(void){
  u16 b,i; if(!pal_any)return;
  for(b=0;b<8;b++){
    u16 any=0; for(i=0;i<32;i++) any|=pal_mark[b*32+i]; if(!any)continue;
    CUST(0x106)=b<<13|0x0c00;
    for(i=0;i<32;i++) if(pal_mark[b*32+i]){ u32 c=hwrgb[b*32+i]; CUST(0x180+i*2)=(c>>12&0xf00)|(c>>8&0xf0)|(c>>4&15); }
    CUST(0x106)=b<<13|0x0e00;
    for(i=0;i<32;i++) if(pal_mark[b*32+i]){ u32 c=hwrgb[b*32+i]; CUST(0x180+i*2)=(c>>8&0xf00)|(c>>4&0xf0)|(c&15); pal_mark[b*32+i]=0; }
  }
  CUST(0x106)=0x0c00; pal_any=0;
}

/* ---------- tiles ---------- */
static const u32 nib[16]={0,0xff,0xff00,0xffff,0xff0000,0xff00ff,0xffff00,0xffffff,
 0xff000000,0xff0000ff,0xff00ff00,0xff00ffff,0xffff0000,0xffff00ff,0xffffff00,0xffffffff};
static u8 *tile(u16 code,u16 bank){
  u16 h=(code^bank<<10^code>>13<<8)&8191; u32 tag=(u32)bank<<16|code; u8 *d=TCACHE+(u32)h*64;
  if(TTAG[h]!=tag){
    u16 t=(code&0x7ff)|(code>>14&1)<<11|(code>>15)<<12|(code>>11&1)<<13|(code>>12&1)<<14|(code>>13&1)<<15;
    u8 *s=CHR+(u32)(t&0x3fff)*64,*m=SHA+(u32)code*8,*r=remap[16+bank],*o=d; u16 y,x;
    TTAG[h]=tag;
    for(y=0;y<8;y++){ u8 k=*m++; for(x=0;x<8;x++,k<<=1){ u8 c=*s++,v; if(k&0x80){ v=r[c]; if(!v)v=alloc_color((16+bank)<<8|c); } else v=0; *o++=v; } }
  }
  return d;
}
static inline void put_tile(u8 *d,u16 code,u16 bank){
  u8 c=CLS[code]; u16 y; if(!c)return;
  u32 *s=(u32*)tile(code,bank);
  if(c==1){
#define R(n) *(u32*)(d+n*STRIDE)=s[n*2]; *(u32*)(d+n*STRIDE+4)=s[n*2+1];
    R(0)R(1)R(2)R(3)R(4)R(5)R(6)R(7)
  }else{
    u8 *m=SHA+(u32)code*8;
    for(y=8;y;y--,d+=STRIDE,s+=2){ u8 k=*m++; if(!k)continue;
      if(k==0xff){ ((u32*)d)[0]=s[0]; ((u32*)d)[1]=s[1]; continue; }
      if(k>>4){ u32 a=nib[k>>4]; ((u32*)d)[0]=(((u32*)d)[0]&~a)|s[0]; }
      if(k&15){ u32 a=nib[k&15]; ((u32*)d)[1]=(((u32*)d)[1]&~a)|s[1]; }
    }
  }
}
static void draw_layer(u16 i){
  static const u8 adj[4]={4,2,1,0};
  u16 bank=TCTL[24+i]&7,x,y,tx,ty,nx,ny; s16 px,py; u16 *map; u16 wm;
  if(i<4){ u16 sx=(TCTL[i*4+1]+44+adj[i])&511,sy=(TCTL[i*4+3]+24)&511;
    map=VRAM+((u32)i<<12); tx=sx>>3; ty=sy>>3; px=-(sx&7); py=-(sy&7); nx=37; ny=29; wm=63; }
  else { map=VRAM+0x4008+(i-4)*0x400; tx=ty=0; px=py=0; nx=36; ny=28; wm=0; }
  for(y=0;y<ny;y++){
    u8 *d=PIX(px,py+y*8);
    if(wm){ u16 *r=map+((ty+y)&63)*64; for(x=0;x<nx;x++,d+=8) put_tile(d,r[(tx+x)&63],bank); }
    else { u16 *r=map+y*36; for(x=0;x<nx;x++,d+=8) put_tile(d,r[x],bank); }
  }
}

/* ---------- rotation/zoom plane ---------- */
static u8 roz_used;
static void scan_roz(void){
  u32 *p=(u32*)ROZRAM,n=0x8000,f=p[0]; roz_dirty=0; roz_used=0;
  while(n--) if(*p++!=f){ roz_used=1; return; }
  { u8 *t=ROZ+(u32)(ROZRAM[0]&0x1fff)*64; u16 i; for(i=0;i<64;i++) if(t[i]!=255) roz_used=1; }
}
static void draw_roz(void){
  s32 xx=(s32)ROZCTL[0]<<8,xy=(s32)ROZCTL[1]<<8,yx=(s32)ROZCTL[2]<<8,yy=(s32)ROZCTL[3]<<8;
  s32 u=((s32)ROZCTL[4]<<12)+38*xx,v=((s32)ROZCTL[5]<<12)+38*xy; u16 y,x,bank=GFXCTL>>8&15;
  u8 *r=remap[bank]; u16 wrap=((u16*)ROZCTL)[7]==0x4400;
  for(y=0;y<224;y++,u+=yx,v+=yy){
    u8 *d=PIX(0,y); s32 a=u,b=v;
    if(!xy){ u16 ty=b>>16; if(!wrap&&ty>=2048)continue; ty&=2047;
      { u16 *row=ROZRAM+(ty>>3)*256; u16 fy=(ty&7)*8;
        for(x=0;x<288;x++,d++,a+=xx){ u16 tx=a>>16; u8 c,k; if(tx>=2048){ if(!wrap)continue; tx&=2047; }
          c=ROZ[((u32)(row[tx>>3]&0x1fff)<<6)+fy+(tx&7)]; if(c==255)continue; k=r[c]; if(!k)k=alloc_color(bank<<8|c); *d=k; } }
    } else for(x=0;x<288;x++,d++,a+=xx,b+=xy){ u16 tx=a>>16,ty=b>>16; u8 c,k;
      if((tx|ty)>=2048){ if(!wrap)continue; tx&=2047; ty&=2047; }
      c=ROZ[((u32)(ROZRAM[(ty>>3)*256+(tx>>3)]&0x1fff)<<6)+(ty&7)*8+(tx&7)]; if(c==255)continue;
      k=r[c]; if(!k)k=alloc_color(bank<<8|c); *d=k; }
  }
}

/* ---------- sprites ---------- */
static u8 shaded(u8 i){ u16 p; if(shade[i])return shade[i]; p=owner[i]; if((p&0x1800)!=0x1000)return i;
  p|=0x800; { u8 k=remap[p>>8][p&255]; if(!k)k=alloc_color(p); return shade[i]=k; } }
static void draw_sprite(u16 *e){
  u16 a=e[0],b=e[1],c3=e[3],hh=a>>10,ww=c3>>10; s16 x,y,W,H,z,x0,x1,i,yy; u8 *g; u8 *r; u16 bank=c3>>4&15; s16 step=1;
  static u8 xs[72];
  if(!hh||!ww)return;
  y=(s16)(0x1ff-(a&0x1ff))-0x4e; x=(s16)(e[2]&0x7ff)-0x49; if(x>1024)x-=2048; 
  g=OBJ+((u32)(b>>2&0x7ff)<<10); z=32;
  if(!(a&0x200)){ z=16; g+=(b&2?512:0)+(b&1?16:0); W=(ww+1)>>1; H=hh+1; } else { W=ww+1; H=hh+1; }
  if(y>=224&&y+H>512)y-=512; if(y>=224||y+H<=0||x>=288||x+W<=0)return;
  r=remap[bank]; x0=x<0?-x:0; x1=x+W>288?288-x:W;
  if(W!=z||b&0x4000) for(i=0;i<W;i++){ s16 q=W==z?i:(i*z)/W; xs[i]=b&0x4000?z-1-q:q; }
  for(yy=0;yy<H;yy++){
    s16 sy=y+yy,q; u8 *s,*d,*e2; if(sy<0||sy>=224)continue;
    q=H==z?yy:(yy*z)/H; if(b&0x8000)q=z-1-q;
    s=g+q*32; d=PIX(x+x0,sy);
    if(W==z&&!(b&0x4000)){ u8 *t=s+x0; for(e2=s+x1;t<e2;d++){ u8 c=*t++,k; if(c==255)continue;
        if((k=r[c])){*d=k;continue;} if(c==254&&bank==15){*d=shaded(*d);continue;} *d=alloc_color(bank<<8|c); } }
    else { u8 *t=xs+x0; for(e2=xs+x1;t<e2;d++){ u8 c=s[*t++],k; if(c==255)continue;
        if((k=r[c])){*d=k;continue;} if(c==254&&bank==15){*d=shaded(*d);continue;} *d=alloc_color(bank<<8|c); } }
  }
}

/* ---------- frame composition ---------- */
static u8 back;                                   /* screen being drawn */
static volatile u8 show,flip_pending;
void render(void){
  u16 p,i,*sp=SPRAM+(GFXCTL&15)*512; u8 prim=0;
  if(exhausted&&since_flush>30) flush_colors(); since_flush++;
  if(roz_dirty) scan_roz();
  for(i=0;i<128;i++) prim|=1<<(sp[i*4+3]&7);
  { u32 *q=(u32*)PIX(-8,0); u16 n=224*STRIDE/16; while(n--){*q++=0;*q++=0;*q++=0;*q++=0;} }
  for(p=0;p<8;p++){
    for(i=0;i<6;i++){ u16 k=TCTL[16+i]; if(!(k&8)&&(k&7)==p) draw_layer(i); }
    if(roz_used&&(GFXCTL>>12&7)==p) draw_roz();
    if(prim&1<<p) for(i=0;i<128;i++) if((sp[i*4+3]&7)==p) draw_sprite(sp+i*4);
  }
  /* clip window registers of the C116 */
  { u8 *g=PALRAM+0xb001; s16 x0=(g[0]<<8|g[2])-0x4a,x1=(g[4]<<8|g[6])-0x4a,y0=(g[7]<<8|g[9])-0x21,y1=(g[11]<<8|g[13])-0x21,x,y;   /* game writes Y through even bytes */
    if(x0>0||x1<288||y0>0||y1<224) for(y=0;y<224;y++){ u8 *d=PIX(0,y);
      if(y<y0||y>=y1) for(x=0;x<288;x++)d[x]=0; else { for(x=0;x<x0&&x<288;x++)d[x]=0; for(x=x1<0?0:x1;x<288;x++)d[x]=0; } } }
}

/* ---------- display ---------- */
static u16 *cop_bpl;
static void make_copper(void){
  u16 *c=COPPER,i;
#define M(r,v) *c++=(r); *c++=(v);
  M(0x1fc,3) M(0x100,0x0211) M(0x102,0) M(0x104,0x224) M(0x106,0x0c00)
  M(0x092,0x40) M(0x094,0xc8) M(0x08e,0x2c91) M(0x090,0x0cb1) M(0x1e4,0x2000)   /* 288x224 window */
  M(0x108,0) M(0x10a,0) cop_bpl=c;
  for(i=0;i<8;i++){ M(0xe0+i*4,0) M(0xe2+i*4,0) }
  M(0xffff,0xfffe)
}
static void set_screen(u16 n){ u32 a=SCR(n); u16 i; for(i=0;i<8;i++,a+=40*224){ cop_bpl[i*4+1]=a>>16; cop_bpl[i*4+3]=a; } }

/* ---------- input: joystick in port 2, keyboard; player 2 in port 1 ---------- */
static volatile u8 keys[128]; static u8 held1,held2,coinlast;
void ports_int(void){
  u8 icr=*(volatile u8*)0xbfed01;
  if(icr&8){ u8 k=~*(volatile u8*)0xbfec01; u16 l; *(volatile u8*)0xbfee01|=0x40; k=k>>1|k<<7; keys[k&127]=!(k&128);
    l=CUST(6)>>8; { u16 n=0; while(n<3){ u16 m=CUST(6)>>8; if(m!=l){n++;l=m;} } } *(volatile u8*)0xbfee01&=~0x40; }
  CUST(0x9c)=8;
}
static u8 joy(u16 reg,u8 fire,u16 potbit){
  u16 j=CUST(reg); u8 r=0; if(j&2)r|=1; if(j&0x200)r|=2; if((j^j>>1)&1)r|=4; if((j^j>>1)&0x100)r|=8;
  if(!(*(volatile u8*)0xbfe001&fire))r|=0x10; if(!(CUST(0x16)&potbit))r|=0x20; return r;
}
static void read_input(void){
  u8 a=joy(0x0c,0x80,0x4000),b=joy(0x0a,0x40,0x0400),c;
  if(keys[0x4e])a|=1; if(keys[0x4f])a|=2; if(keys[0x4d])a|=4; if(keys[0x4c])a|=8;   /* cursor keys */
  if(keys[0x63]||keys[0x31])a|=0x10;                                               /* Ctrl or Z: fire */
  if(keys[0x64]||keys[0x32])a|=0x20;                                               /* Alt or X: jump */
  if(keys[1])a|=0x80; if(keys[2])b|=0x80;                                          /* 1, 2: start */
  c=keys[5]; if(c&&!coinlast)DPRAM(0x46)++; coinlast=c;                             /* 5: coin */
  DPRAM(0)=a; DPRAM(3)=a&~held1; held1=a; DPRAM(1)=b; DPRAM(4)=b&~held2; held2=b;
  if(DPRAM(0x48)==8)DPRAM(0x48)=0;
  CUST(0x34)=0xff01;
}

/* ---------- timing and game bridge ---------- */
volatile u32 ticks; static u32 done; u32 frames_drawn;
void vblank_int(void){
  if(CUST(0x1e)&0x20){ ticks++; if(flip_pending){ set_screen(show); write_palette(); flip_pending=0; } }
  CUST(0x9c)=0x70;
}
void audio_int(void){ CUST(0x9c)=0x780; }
void slave_main(void){ call_sub(0x240486,0x26fff0); }
void engine_boot(void){ call_sub(0x240406,0x26fff0); DPRAM(0x3a)=0xa6; }
static void game_tick(u32 msp){
  read_input();
  call_isr(0x4276,msp); GFXCTL=W16(0x10014e);
  call_isr(0x2404ae,0x26fff0);
}
extern u32 mastersp;
void __attribute__((noinline)) idle_tick(void){ while((s32)(ticks-done)<0); }
void __attribute__((noinline)) idle_flip(void){ while(flip_pending); }
void engine_frame(void){
  if(W16(0x260002)) slave_main();
  if((s32)(ticks-done)<=1 || ticks-frames_drawn>6){       /* on time, or too many frames skipped already */
    render(); idle_flip(); update_palette();
    back=show==2?0:show+1; c2p(PIX(0,0),(u8*)SCR(back)); show=back; flip_pending=1; frames_drawn=ticks;
  }
  if((s32)(ticks-done)>8) done=ticks;                      /* never try to catch up a long stall */
  done++; idle_tick();
  game_tick(mastersp);
}
void engine_init(void){
  u32 *p=(u32*)SCR(0),n=3*0x12000/4; while(n--)*p++=0;
  flush_colors(); make_copper(); set_screen(0); ncol=1; roz_dirty=1;
  CUST(0x106)=0x0c00; CUST(0x180)=0; CUST(0x106)=0x0e00; CUST(0x180)=0; CUST(0x106)=0x0c00;
  CUST(0x1dc)=0;                                           /* NTSC timing: 60 Hz like the arcade */
  CUSTL(0x80)=(u32)COPPER; CUST(0x88)=0; CUST(0x96)=0x8380;
  *(volatile u8*)0xbfe201=3; *(volatile u8*)0xbfed01=0x88; CUST(0x9a)=0xc028;
}
