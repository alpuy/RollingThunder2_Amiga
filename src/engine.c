/* Rolling Thunder 2 A1200 engine: replaces System 2 video, input and timing around the original game code. */
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32;
typedef signed char s8; typedef signed short s16; typedef signed int s32;
#define W16(a) (*(volatile u16*)(a))
extern u8 FB[];                                              /* start of the fast RAM block minus $200000: every use is corrected by the loader */
#define F(a) ((u32)(FB+(a)))
#define CUST(r) (*(volatile u16*)(0xdff000+(r)))
#define CUSTL(r) (*(volatile u32*)(0xdff000+(r)))

/* arcade memory as laid out by build.py */
#define VRAM   ((u16*)F(0x400000))
#define TCTL   ((u16*)F(0x420000))
#define PALRAM ((u8*)F(0x440000))
#define DPRAM(n) (*(volatile u8*)(F(0x460001)+(n)*2))
#define SPRAM  ((u16*)F(0x4b0000))
#define GFXCTL W16(F(0x4c0000))
#define ROZRAM ((u16*)F(0x4d0000))
#define ROZCTL ((s16*)F(0x4f0000))
/* graphics */
#define CHR   ((u8*)F(0x500000))
#define OBJ   ((u8*)F(0x600000))
#define ROZ   ((u8*)F(0x800000))
#define SHA   ((u8*)F(0x880000))
#define CLS   ((u8*)F(0x900000))
/* work buffers (overlap the boot-time copy of low.bin) */
#define TCACHE ((u8*)F(0x920000))          /* 8192 recoloured tiles */
#define TTAG   ((u32*)F(0x9a0000))
static u8 *chunky=(u8*)F(0x9a8000),*chprev=(u8*)F(0x9bc000);   /* this frame and the previous one */
#define STRIDE 304
#define PIX(x,y) (chunky+((y)+8)*STRIDE+(x)+8)
/* chip RAM */
#define SCR(n)  (0x040000+(n)*0x12000)  /* 2 screens of 8 planes, 40 bytes x 224 */
#define COPPER  ((u16*)0x078000)

extern void call_isr(u32 h,u32 sp),call_sub(u32 h,u32 sp);
extern volatile u8 roz_dirty;
extern void c2p_run(u8 *src,u8 *dst,u32 blocks);         /* 32x8 pixel blocks */
extern u32 block_same(u8 *a,u8 *b);

/* ---------- colours: arcade pen (bank<<8|pen) -> hardware colour, allocated when first drawn ---------- */
#define remap ((u8(*)[256])F(0x9f4000))      /* above the CPU renderer's lists */
static u16 owner[256];
static u32 hwrgb[256];
static u8 shade[256];
static u16 ncol; static u8 exhausted; static u16 since_flush;

static inline __attribute__((always_inline)) u32 rgb_at(u16 p){
  u8 *q=PALRAM+(((u32)(p&0x1800)<<3)|(p&0x7ff)*2+1); return (u32)q[0]<<16|(u16)(q[0x1000]<<8)|q[0x2000];
}
static u32 rgb_of(u16 p){
  u32 o=((u32)(p&0x1800)<<3)|(p&0x7ff)*2+1;            /* 4 blocks of R,G,B; low bytes of words */
  return (u32)PALRAM[o]<<16|(u32)PALRAM[o+0x1000]<<8|PALRAM[o+0x2000];
}
static void flush_colors(void){
  u32 *p=(u32*)remap,n=0x2000/4; while(n--)*p++=0;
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
/* Tiles are listed front to back so that cells fully hidden by opaque tiles of upper layers are dropped,
   then drawn back to front together with the sprites. */
typedef struct { u8 *dst,*src; } OpTile;
typedef struct { u8 *dst,*src,*mask; } PaTile;
static OpTile *oplist[6]; static PaTile *palist[6];
#define LISTMEM F(0x9d0000)
extern void draw_opaque(OpTile *l),draw_partial(PaTile *l);
static u8 cover[29][48];                /* one bit per pixel column and 8-line band; bit 8 = screen x 0 */
static s16 cover_fy;
static __attribute__((optimize("Os"))) void list_layer(u16 i){
  static const u8 adj[4]={4,2,1,0};
  u16 bank=TCTL[24+i]&7,x,y,tx,ty,nx,ny,sh; s16 px,py; u16 *map; u16 scr=i<4; u8 cull;
  OpTile *o=oplist[i]=(OpTile*)(LISTMEM+i*0x6000); PaTile *q=palist[i]=(PaTile*)(LISTMEM+i*0x6000+0x2800);
  if(scr){ u16 sx=(TCTL[i*4+1]+44+adj[i])&511,sy=(TCTL[i*4+3]+24)&511;
    map=VRAM+((u32)i<<12); tx=sx>>3; ty=sy>>3; px=-(sx&7); py=-(sy&7); nx=px?37:36; ny=py?29:28; }
  else { map=VRAM+0x4008+(i-4)*0x400; tx=ty=0; px=py=0; nx=36; ny=28; }
  if(cover_fy<0) cover_fy=-py; cull=cover_fy==-py; sh=px&7;
  { u32 last=0x10000; u16 cls=0; u8 *src=0;
  for(y=0;y<ny;y++){
    u8 *d=PIX(px,py+y*8),*cv=cover[y]+(px?0:1); u16 *r,*e; u16 n=nx;
    if(scr){ r=map+((ty+y)&63)*64; e=r+64; r+=tx; } else { r=map+y*36; e=r+99; }
    do{
      u32 code=*r++; if(r==e) r-=64;
      if(code!=last){ last=code; cls=CLS[code]; src=0; }
      if(cls){
        if(cull){ u16 w=cv[0]<<8|cv[1]; u16 m=0xff00>>sh;
          if((w&m)==m) goto next;
          if(cls==1){ w|=m; cv[0]=w>>8; cv[1]=w; } }
        if(!src) src=tile(code,bank);
        if(cls==1){ o->dst=d; o->src=src; o++; } else { q->dst=d; q->src=src; q->mask=SHA+code*8; q++; }
      }
next: d+=8; cv++;
    }while(--n);
  } }
  o->dst=0; q->dst=0;
}

/* ---------- rotation/zoom plane ---------- */
static u8 roz_used; static s16 rx0,rx1,ry0,ry1;
#define roz_blank ((u8*)F(0x9f6000))
static u8 roz_blank_done,roz_rescan;
static void blank_table(void){ u16 t; roz_blank_done=1; for(t=0;t<8192;t++){ u32 *q=(u32*)(ROZ+(u32)t*64); u16 i; for(i=0;i<16&&q[i]==0xffffffff;i++); roz_blank[t]=i==16; } }
static void scan_roz(void){
  u16 *p=ROZRAM; s16 x,y; u16 last=0xffff; u8 b=1;
  if(!roz_blank_done)blank_table(); roz_rescan=0;
  roz_dirty=0; rx0=ry0=999; rx1=ry1=-1;
  for(y=0;y<256;y++) for(x=0;x<256;x++){ u16 c=*p++; if(c!=last){ last=c; b=roz_blank[c&0x1fff]; }
    if(!b){ if(x<rx0)rx0=x; if(x>rx1)rx1=x; if(y<ry0)ry0=y; if(y>ry1)ry1=y; } }
  roz_used=rx1>=0; rx0*=8; ry0*=8; rx1=rx1*8+7; ry1=ry1*8+7;
}
/* narrows [*a,*b) to the x for which lo <= (p+x*k)>>16 <= hi */
static void span(s32 p,s32 k,s32 lo,s32 hi,s16 *a,s16 *b){
  s32 l=(lo<<16)-p,h=(hi<<16)+0xffff-p,x0,x1;
  if(!k){ if(l>0||h<0)*b=*a; return; }
  if(k<0){ s32 t=-l; l=-h; h=t; k=-k; }
  if(h<0){ *b=*a; return; }
  x0=l<=0?0:(l-1)/k+1; x1=h/k+1;
  if(x0>*a)*a=x0>288?288:x0; if(x1<*b)*b=x1;
}
static void draw_roz(void){
  s32 xx=(s32)ROZCTL[0]<<8,xy=(s32)ROZCTL[1]<<8,yx=(s32)ROZCTL[2]<<8,yy=(s32)ROZCTL[3]<<8;
  s32 u=((s32)ROZCTL[4]<<12)+38*xx,v=((s32)ROZCTL[5]<<12)+38*xy; u16 y,x,bank=GFXCTL>>8&15;
  u8 *r=remap[bank]; u16 wrap=((u16*)ROZCTL)[7]==0x4400;
  u8 box=1;
  if(wrap){ s32 cu[4]={u,u+287*xx,u+223*yx,u+287*xx+223*yx},cv[4]={v,v+287*xy,v+223*yy,v+287*xy+223*yy};
    for(y=0;y<4;y++) if((u32)cu[y]>=2048<<16||(u32)cv[y]>=2048<<16) box=0; }
  for(y=0;y<224;y++,u+=yx,v+=yy){
    u8 *d; s32 a,b; s16 l=0,h=288; u16 lt=0xffff,ltx=0xffff; u8 *t=0,bl=1;
    if(box){ span(u,xx,rx0,rx1,&l,&h); span(v,xy,ry0,ry1,&l,&h); }
    if(l>=h)continue;
    d=PIX(l,y); a=u+l*xx; b=v+l*xy; x=h-l;
    if(!xy){ u16 ty=(b>>16)&2047; u16 *row=ROZRAM+(ty>>3)*256; u16 fy=(ty&7)*8;
      for(;x;x--,d++,a+=xx){ u16 tx=(a>>16)&2047; u8 c,k; if(tx>>3!=ltx){ u16 g; ltx=tx>>3; g=row[ltx]&0x1fff; bl=roz_blank[g]; t=ROZ+((u32)g<<6)+fy; }
        if(bl)continue; c=t[tx&7]; if(c==255)continue; k=r[c]; if(!k)k=alloc_color(bank<<8|c); *d=k; }
    } else for(;x;x--,d++,a+=xx,b+=xy){ u16 tx=a>>16,ty=b>>16,m; u8 c,k;
        m=(ty&2040)<<5|(tx&2040)>>3; if(m!=lt||!t){ u16 g; lt=m; g=ROZRAM[m]&0x1fff; bl=roz_blank[g]; t=ROZ+((u32)g<<6); }
        if(bl)continue; c=t[(ty&7)<<3|(tx&7)]; if(c==255)continue; k=r[c]; if(!k)k=alloc_color(bank<<8|c); *d=k; }
  }
}

/* ---------- sprites ---------- */
static u8 shaded(u8 i){ u16 p; if(shade[i])return shade[i]; p=owner[i]; if((p&0x1800)!=0x1000)return i;
  p|=0x800; { u8 k=remap[p>>8][p&255]; if(!k)k=alloc_color(p); return shade[i]=k; } }
static __attribute__((noinline,optimize("Os"))) void draw_sprite(u16 *e){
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
static volatile u8 show,disp,flip_pending,flip_ready;             /* last picture finished, the one on the screen, whether they differ, blits done */
__attribute__((optimize("Os"))) void render(void){
  u16 p,i,*sp=SPRAM+(GFXCTL&15)*512; u8 prim=0;
  if(exhausted&&since_flush>30) flush_colors(); since_flush++;
  if(roz_dirty||roz_rescan) scan_roz();
  for(i=0;i<128;i++) prim|=1<<(sp[i*4+3]&7);
  { u32 *q=(u32*)cover; u16 n=sizeof cover/4; while(n--)*q++=0; } cover_fy=-1;
  { s16 pr; for(pr=7;pr>=0;pr--) for(i=6;i--;){ u16 k=TCTL[16+i]; if(!(k&8)&&(k&7)==pr) list_layer(i); } }
  for(p=0;p<29;p++){ u8 *c=cover[p]; u32 a=0xffffffff; for(i=0;i<9;i++) a&=*(u32*)(c+1+i*4);   /* backdrop only where needed */
    if(a!=0xffffffff){ u32 *q=(u32*)PIX(-8,p*8-cover_fy); u16 n=STRIDE*8/16; while(n--){*q++=0;*q++=0;*q++=0;*q++=0;} } }
  for(p=0;p<8;p++){
    for(i=0;i<6;i++){ u16 k=TCTL[16+i]; if(!(k&8)&&(k&7)==p){ draw_opaque(oplist[i]); draw_partial(palist[i]); } }
    if(roz_used&&(GFXCTL>>12&7)==p) draw_roz();
    if(prim&1<<p) for(i=0;i<128;i++) if((sp[i*4+3]&7)==p) draw_sprite(sp+i*4);
  }
  /* clip window registers of the C116 */
  { u8 *g=PALRAM+0xb001; s16 x0=(g[0]<<8|g[2])-0x4a,x1=(g[4]<<8|g[6])-0x4a,y0=(g[7]<<8|g[9])-0x21,y1=(g[11]<<8|g[13])-0x21,x,y;   /* game writes Y through even bytes */
    if(x0>0||x1<288||y0>0||y1<224) for(y=0;y<224;y++){ u8 *d=PIX(0,y);
      if(y<y0||y>=y1) for(x=0;x<288;x++)d[x]=0; else { for(x=0;x<x0&&x<288;x++)d[x]=0; for(x=x1<0?0:x1;x<288;x++)d[x]=0; } } }
}

/* ---------- display ---------- */
static u8 chg[2][28][10];
static void convert(u32 scr,u8 which){
  u16 y,x; u8 (*now)[10]=chg[which],(*was)[10]=chg[which^1]; u8 *old=chprev+8*STRIDE+8,*src=PIX(0,0);
  for(y=0;y<28;y++,src+=STRIDE*8,old+=STRIDE*8,scr+=320){ u16 st=99;
    for(x=0;x<=9;x++){ u8 d=0;
      if(x<9){ d=now[y][x]=!block_same(src+x*32,old+x*32); d|=was[y][x]; }
      if(d){ if(st==99)st=x; } else if(st!=99){ c2p_run(src+st*32,(u8*)scr+st*4,x-st); st=99; } }
  }
  { u8 *t=chunky; chunky=chprev; chprev=t; }
}
static u16 *cop_bpl;
/* The display runs at 50 Hz (PAL) and the game at its 60 steps per second, counted by a CIA timer. With hz60 each picture of
   the display is a step. steady: a new picture every two of the display (25 or 30 per second), not as many as possible */
static u8 hz60,steady;
#define YTOP (hz60?0x20:0x3c)
static void make_copper(void){
  u16 *c=COPPER,i;
#define M(r,v) *c++=(r); *c++=(v);
  M(0x1fc,3) M(0x10c,0x0011) M(0x100,0x0211) M(0x102,0x4400) M(0x104,0x224) M(0x106,0x0c00)
  M(0x092,0x38) M(0x094,0xb8) M(0x08e,YTOP<<8|0x91) M(0x090,((YTOP+224)&255)<<8|0xb1) M(0x1e4,0x2100)   /* 288x224 window */
  M(0x108,0) M(0x10a,0) cop_bpl=c;
  for(i=0;i<8;i++){ M(0xe0+i*4,0) M(0xe2+i*4,0) }
  M(0xffff,0xfffe)
}
static void set_screen(u16 n){ u32 a=SCR(n); u16 i; for(i=0;i<8;i++,a+=40*224){ cop_bpl[i*4+1]=a>>16; cop_bpl[i*4+3]=a; } }

void idle_flip(void);
#include "native.c"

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
/* One-button joysticks: fire with up is jump; with a diagonal, a plain jump up there and a leap to the floor below down
   there. A second button, once pressed, ends this for its port. 1 right, 2 left, 4 down, 8 up, 0x10 fire, 0x20 jump */
static u8 one_button(u8 r,u8 n){
  static u8 two[2],mode[2]; u8 *m=mode+n; if(r&0x20)two[n]=1;
  if(two[n])return r;
  if(!(r&0x10)){ *m=0; return r; }
  if(!*m)*m=r&8?2:(r&4)&&(r&3)?3:1;                       /* decided when fire goes down */
  if(*m==1)return r;
  r=(r&~0x10)|0x20; if(*m==3)return (r&~3)|4; return r&3?r&~8:r;
}
static __attribute__((noinline,optimize("Os"))) void read_input(void){
  u8 a=one_button(joy(0x0c,0x80,0x4000),0),b=one_button(joy(0x0a,0x40,0x0400),1),c;
  if(keys[0x4e])a|=1; if(keys[0x4f])a|=2; if(keys[0x4d])a|=4; if(keys[0x4c])a|=8;   /* cursor keys */
  if(keys[0x63]||keys[0x31])a|=0x10;                                               /* Ctrl or Z: fire */
  if(keys[0x64]||keys[0x32])a|=0x20;                                               /* Alt or X: jump */
  if(keys[1])a|=0x80; if(keys[2])b|=0x80;                                          /* 1, 2: start */
  c=keys[5]; if(c&&!coinlast)DPRAM(0x46)++; coinlast=c;                             /* 5: coin */
  DPRAM(0)=a; DPRAM(3)=a&~held1; held1=a; DPRAM(1)=b; DPRAM(4)=b&~held2; held2=b;
  if(DPRAM(0x48)==8)DPRAM(0x48)=0;
  CUST(0x34)=0xff01;
}

#include "sound.c"
/* ---------- timing and game bridge ---------- */
volatile u32 ticks; static u32 done; u32 frames_drawn;
void vblank_int(void){                                          /* vertical blank, or a game tick (int6 asks for it with the copper's interrupt) */
  u16 r=CUST(0x1e)&0x30; CUST(0x9c)=r;
  static u8 vbs; if(r&0x20){ if(hz60){ ticks++; r|=0x10; } if(vbs<2)vbs++; }
  if(r&0x20){ if(flip_pending&&vbs>steady&&(flip_ready||!blq_on)){ vbs=0; disp=show; if(native){ CUSTL(0x80)=(u32)NCOP(show); CUST(0x96)=0x8020; } else { set_screen(show); write_palette(); CUSTL(0x80)=(u32)COPPER; CUST(0x96)=0x0020; } CUST(0x88)=0; flip_pending=0; } }
  if(r&0x10) sound_tick();
}
void audio_int(void){ CUST(0x9c)=0x780; }
void slave_main(void){ call_sub(F(0x240486),F(0x26fff0)); }
void engine_boot(void){ blank_table(); call_sub(F(0x240406),F(0x26fff0)); DPRAM(0x3a)=0xa6; }
static void game_tick(u32 msp){
  read_input();
  call_isr(0x4276,msp);                                       /* also latches GFXCTL and ROZCTL, both one step late */
  call_isr(F(0x2404ae),F(0x26fff0));
}
extern u32 mastersp;
void __attribute__((noinline)) idle_tick(void){ while((s32)(ticks-done)<0); }
void __attribute__((noinline)) idle_flip(void){ while(flip_pending); }
static void set_hz(void){
  if(hz60){ CUST(0x1dc)=0; CUST(0x9a)=0x2000; } else { CUST(0x1dc)=0x20; CUST(0x9a)=0xa000; }
}
static __attribute__((noinline,optimize("Os"))) void display_keys(void){       /* F1 all the pictures it can, F2 25/30 steady, F3 50 Hz, F4 60 Hz */
  u8 z=keys[0x52]?0:keys[0x53]?1:hz60; if(keys[0x50])steady=0; if(keys[0x51])steady=1;
  if(z!=hz60){ idle_flip(); hz60=z; if(native)native_leave(); else { make_copper(); set_screen(show); } set_hz(); }
}
__attribute__((optimize("Os"))) void engine_frame(void){
  if(W16(F(0x260002))) slave_main();
  flash_scan();
#ifdef STAGE                                                           /* test builds: start at stage STAGE (0-7), checkpoint CHECKP */
  { static u8 set; if(W16(0x1001b2)==0x18&&W16(0x1001be)<=2&&!set&&W16(0x100000)){ *(volatile u16*)0x1001c0=STAGE; *(volatile u16*)0x1001ca=CHECKP*4; } }
#endif
  static u8 skipped,due; s32 late=ticks-done; display_keys(); due+=5+hz60;              /* due: 12 for each picture of the steady rate */
  if((steady?late<=2&&due>=12:late<=1) || ++skipped>9){                 /* on time, or too many game steps without a picture */
    skipped=0; due=due<12?0:due<24?due-12:11;
    if(native_setup()){
      if(!native) native_enter();
      for(back=0;back==show||back==disp;back++);               /* three pictures: one shown, one waiting, one being drawn */
      render_native(back); idle_flip();
    } else {
      if(native) native_leave();
      render(); idle_flip(); update_palette(); back=show^1; convert(SCR(back),back);
    }
    flip_ready=0; show=back; flip_pending=1; frames_drawn=ticks;
  }
  if((s32)(ticks-done)>12) done=ticks-6;                      /* never try to catch up a long stall */
#ifdef METER
  m_steps++;
#endif
  done++; idle_tick();
  game_tick(mastersp);
}
void engine_init(void){
#ifdef HZ60
  hz60=1;
#endif
#ifdef STEADY
  steady=1;
#endif
  sound_init();
  u32 *p=(u32*)SCR(0),n=2*0x12000/4; while(n--)*p++=0;
  { u8 *q=(u8*)chg; u16 k=sizeof chg; while(k--)*q++=1; p=(u32*)F(0x9a8000); n=0x28000/4; while(n--)*p++=0; }
  flush_colors(); make_copper(); set_screen(0); ncol=1; roz_dirty=1;
  CUST(0x106)=0x0c00; CUST(0x180)=0; CUST(0x106)=0x0e00; CUST(0x180)=0; CUST(0x106)=0x0c00;
  *(volatile u8*)0xbfdf00=0; *(volatile u8*)0xbfd600=11822&255; *(volatile u8*)0xbfd700=11822>>8; *(volatile u8*)0xbfdd00=0x82; *(volatile u8*)0xbfdf00=0x11;   /* CIA-B timer B: 709379/11823 = 60 Hz */
  CUSTL(0x80)=(u32)COPPER; CUST(0x88)=0; CUST(0x96)=0x83c0;
  *(volatile u8*)0xbfe201=3; *(volatile u8*)0xbfed01=0x88; CUST(0x9a)=0xe038; set_hz();
}
