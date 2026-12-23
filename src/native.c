/* Native AGA renderer for the stages (included by engine.c).
   Two 4-plane playfields, 896 pixels wide, scrolled by hardware: the back one is single buffered, the front one has
   two buffers plus a clean copy used to erase blitter objects. The copper gives every 16-line band its own 15+15
   colours: it loads the next band's palette into a hidden bank and switches banks with one BPLCON4 move.
   Characters use the 8 hardware sprites as 4 attached 64-pixel, 15-colour ones; zoomed or surplus objects and the
   status text go through the blitter. Scenes it cannot show (rotation plane, other layer setups) use the CPU renderer. */
#define RB    112                         /* bytes per row of one plane; planes interleaved */
#define LINE  (RB*4)
#define BACKP 0x040000
#define CLEAN 0x058800
#define BUF(n) (0x080000+(n)*0x18800)
#define HUDP  0x0b1800                    /* 28 text rows: image + mask, 38 bytes x 32 lines each */
#define BOBSM 0x0c2800                    /* NSM cache slots of 1536 bytes */
#define BOBLG 0x110000                    /* NLG cache slots of 5120 bytes */
#define NSM 160
#define NLG 88
#define SPRP(b,c) (0x028000+(b)*0x9000+(c)*0x1200)
#define NCOP(b)   ((u16*)(0x03a000+(b)*0x2000))
#define TB(pf,band) ((u32*)(0x920000+(u32)((pf)*14+(band))*0x2000))   /* tile pen -> plane bits */
#define BOBT(band)  ((u8*)(0x958000+(u32)(band)*0x1000))              /* sprite pen -> colour, per band */
#define HWT    ((u32*)0x966000)                                       /* sprite pen -> plane bits, hardware sprites */
#define SHADOW ((u16*)0x96a000)                                       /* map cells as last drawn, 4 layers */
#define HWCACHE 0x972000                                              /* 256 sprites: 32 rows of mask + 4 planes */
/* a third scroll speed: far layers and the masked middle ones are merged by the blitter into a small buffer */
#define FARP  0x17e000
#define MIDM  0x196800
#define COMP(n) (0x1af000+(n)*0x9c00)     /* 44 bytes x 4 planes x 224 */
#define SKYP  0x1c2800                    /* fixed layer 4: 52 bytes x 4 planes x 224, 8 bytes in */
#define SKB 52
#define FARM  0x1ce000                    /* mask of the far layers, used over the fixed one */
#define YTOP 0x20
#define BANDS 14

u8 *pal_target[32]; volatile u8 pal_dirty;                            /* set by hook_pal */
typedef struct { u16 rep[16]; u32 rgb[16]; u8 n,flag; u16 cool,runs; u32 tol; } Quant;
static Quant Q[BANDS*2+1];                                            /* front bands, back bands, hardware sprites */
#define QHW (BANDS*2)
typedef struct { u16 off,w,h; } Rect;                                 /* off: byte offset / 2 */
#define dmg ((Rect(*)[400])0x9f8000)
 static u16 ndmg[2]; static u8 dmgfull[2];
static u8 native; static u8 pfl[3][4],npfl[3]; static s16 psx[3];     /* layers of each playfield, bottom first; 2 = far part of the back one */
static u8 three,sky; static u16 compver; static u8 rowstate[3][28]; static u16 skyshadow[28*36];
static u32 lastrgb[2][BANDS*2+1][16]; static u8 paltodo[2];
static u16 hwver; static u16 nframe;
static u16 hudshadow[28*36]; static u8 hudused[28]; static u16 hudver[28],bandver[BANDS];

static u32 target_rgb(u16 p){
  u8 *t=pal_target[p>>8]; if(!t)return rgb_of(p); t+=p&255; return (u32)t[0]<<16|(u32)t[256]<<8|t[512];
}
static inline u32 dist(u32 a,u32 b){
  s16 r=(s16)(a>>16&255)-(s16)(b>>16&255),g=(s16)(a>>8&255)-(s16)(b>>8&255),l=(s16)(a&255)-(s16)(b&255);
  return (u32)((s32)r*r)*2+(u32)((s32)g*g)*4+(u32)((s32)l*l);
}
static const u32 spread[16]={0,0x01000000,0x00010000,0x01010000,0x00000100,0x01000100,0x00010100,0x01010100,
  1,0x01000001,0x00010001,0x01010001,0x00000101,0x01000101,0x00010101,0x01010101};
static void set_map(u16 q,u16 p,u8 s){
  if(q==QHW) HWT[p]=spread[s];
  else if(p&0x1000) TB(q>=BANDS,q>=BANDS?q-BANDS:q)[p&0x7ff]=spread[s];
  else BOBT(q)[p]=s;
}
static u8 nearest(Quant *z,u32 c,u32 *err){
  u16 i; u8 b=1; u32 best=0xffffffff; for(i=1;i<=z->n;i++){ u32 d=dist(c,z->rgb[i]); if(d<best){best=d;b=i;if(!d)break;} } *err=best; return b;
}
static u8 map_pen(u16 q,u16 p){                                       /* first use of a pen in a band */
  Quant *z=Q+q; u32 c=target_rgb(p),e; u8 s=nearest(z,c,&e);
  if(e>60&&z->n<15){ s=++z->n; z->rep[s]=p; z->rgb[s]=c; paltodo[0]=paltodo[1]=1; }
  else if(e>z->tol){ z->flag=1; if(e>5000&&z->cool>4)z->cool=4; }
  set_map(q,p,s); return s;
}
/* choose the 15 colours of a band again from pen counts */
#define hist ((u16*)0x99a000)
static u16 plist[1024]; static u16 npl;
static inline void count(u16 p,u16 w){ if(!hist[p]){ if(npl>=1024)return; plist[npl++]=p; } hist[p]+=w; }
static void choose(u16 q){
  u32 *col=(u32*)0x99d000,*dd=(u32*)0x99e000; Quant *z=Q+q; u16 i,k,n=npl; u32 worst=2000;
  for(i=0;i<n;i++){ u16 h=hist[plist[i]],r=1; col[i]=target_rgb(plist[i]); dd[i]=60000; while(r<40&&r*r<h)r++; hist[plist[i]]=r; }
  z->n=0;
  for(k=1;k<16&&n;k++){ u32 best=0; u16 b=0; u32 c;
    for(i=0;i<n;i++){ u32 v=(dd[i]>>2)*hist[plist[i]]; if(v>best){best=v;b=i;} }
    if(best<40)break; c=col[b]; z->rep[k]=plist[b]; z->rgb[k]=c; z->n=k;
    for(i=0;i<n;i++){ u32 d=dist(c,col[i]); if(d<dd[i])dd[i]=d; } }
  { u32 *t; if(q==QHW){ t=HWT; k=4096; while(k--)*t++=0; hwver++; }
    else { t=TB(q>=BANDS,q>=BANDS?q-BANDS:q); k=2048; while(k--)*t++=0;
      if(q<BANDS){ t=(u32*)BOBT(q); k=1024; while(k--)*t++=0; bandver[q]++; } } }
  for(i=0;i<n;i++){ u32 e; set_map(q,plist[i],nearest(z,col[i],&e)); hist[plist[i]]=0; if(e>worst)worst=e; }
  npl=0; z->tol=worst+(worst>>1); z->flag=0; z->cool=8<<z->runs; if(z->runs<3)z->runs++; paltodo[0]=paltodo[1]=1;
}

/* ---------- playfield cells ---------- */
static inline u8 *chrof(u16 code){ u16 t=(code&0x7ff)|(code>>14&1)<<11|(code>>15)<<12|(code>>11&1)<<13|(code>>12&1)<<14; return CHR+(u32)(t&0x3fff)*64; }
static void map_tile(u16 q,u16 code,u16 bank,u32 *t){
  u8 *s=chrof(code),*m=SHA+(u32)code*8; u16 y,x; for(y=0;y<8;y++){ u8 k=*m++; for(x=0;x<8;x++,k<<=1){ u8 c=*s++; if(k&0x80&&!t[c]) map_pen(q,0x1000|bank<<8|c); } }
}
static void tile_planes(u16 q,u16 code,u16 bank,u32 *out,u8 cls){      /* 8 rows, one byte per plane, over what is there */
  u32 *t=TB(q>=BANDS,q>=BANDS?q-BANDS:q)+(bank<<8); u8 *s=chrof(code),*m=SHA+(u32)code*8; u16 y;
  for(y=0;y<8;){
    u32 a; u8 k=m[y],o;
#define P(i) t[s[i]]
    a=P(0);a=a+a|P(1);a=a+a|P(2);a=a+a|P(3);a=a+a|P(4);a=a+a|P(5);a=a+a|P(6);a=a+a|P(7);
#undef P
    { u32 z=a|a>>16; o=z|z>>8; }
    if((o&k)!=k){ map_tile(q,code,bank,t); continue; }
    if(cls==1) out[y]=a; else { u32 w=k*0x01010101u; out[y]=(out[y]&~w)|(a&w); }
    y++; s+=8;
  }
}
static __attribute__((noinline)) void draw_cell(u8 pf,u16 c,u16 r,u16 my){                       /* map column, screen row, map row */
  u32 b[8]; s16 i,n=npfl[pf]; u16 y; u8 *d; u16 q=(pf?BANDS:0)+(r>>1),codes[4]; u8 cl[4];
  for(i=0;i<n;i++){ u16 l=pfl[pf][i]; u32 o=((u32)l<<12)+my*64+c; codes[i]=SHADOW[o]=VRAM[o]; cl[i]=CLS[codes[i]]; }
  for(i=n-1;i>0&&cl[i]!=1;i--);
  if(cl[i]!=1) for(y=0;y<8;y++)b[y]=0;
  if(pf){ compver++; if((pf==1&&three)||(pf==2&&sky)){ u16 cc; u32 k0=0,k1=0; if(cl[i]==1)k0=k1=0xffffffff; else { s16 j; for(j=i;j<n;j++) if(cl[j]){ u32 *m=(u32*)(SHA+(u32)codes[j]*8); k0|=m[0]; k1|=m[1]; } }
    for(cc=c;cc<RB;cc+=64){ u8 *e=(u8*)(pf==1?MIDM:FARM)+(u32)r*8*LINE+cc; for(y=0;y<8;y++,e+=LINE){ u8 k=(y<4?k0:k1)>>(24-(y&3)*8); e[0]=e[RB]=e[RB*2]=e[RB*3]=k; } } } }
  for(;i<n;i++) if(cl[i]) tile_planes(q,codes[i],TCTL[24+pfl[pf][i]]&7,b,cl[i]);
  for(;c<RB;c+=64){
    d=(u8*)(pf==2?FARP:pf?BACKP:CLEAN)+(u32)r*8*LINE+c;
    for(y=0;y<8;y++,d+=LINE){ u32 v=b[y]; d[0]=v>>24; d[RB]=v>>16; d[RB*2]=v>>8; d[RB*3]=v; }
  }
}
static void damage(u8 b,u32 off,u16 w,u16 h){ Rect *r; if(ndmg[b]>=400){dmgfull[b]=1;return;} r=dmg[b]+ndmg[b]++; r->off=off>>1; r->w=w; r->h=h; }
extern u32 first_diff(u32 *a,u32 *b,u32 n);
static u16 map_row(u8 pf){ return !npfl[pf]?0:(((TCTL[pfl[pf][0]*4+3]+24)&511)>>3); }
static void row_kind(u8 pf,u16 r,u16 my){                             /* 0 nothing, 1 mixed, 2 hides what is behind */
  u16 c; s16 i; u8 any=0,all=1; for(c=0;c<64;c++){ u8 a=0; for(i=0;i<npfl[pf];i++){ u8 k=CLS[VRAM[((u32)pfl[pf][i]<<12)+my*64+c]]; if(k==1)a=1; else if(k&&!a)a=2; } if(a)any=1; if(a!=1)all=0; if(any&&!all)break; }
  rowstate[pf][r]=any?all?2:1:0;
}
static void update_cells(u8 pf){
  static u8 mark[64][28]; u8 rows[28]; u16 tx=(psx[pf]>>3)&62,my=map_row(pf),r,i,any=0; u8 *cm=0;
  for(i=0;i<npfl[pf];i++){ u32 base=(u32)pfl[pf][i]<<12;
    for(r=0;r<28;r++){ u32 *a,*s; u16 k,c=tx; u32 o=base+((my+r)&63)*64;
      a=(u32*)(VRAM+o+c); s=(u32*)(SHADOW+o+c);
      for(k=19;k;){ u16 run=(64-c)>>1,cc; if(run>k)run=k; k-=run;
        while(run){ u16 n=first_diff(a,s,run); if(n==run)break; a+=n+1; s+=n+1; run-=n+1; cc=(u16*)a-(VRAM+o)-2; mark[cc][r]=mark[cc+1][r]=1; any=1; }
        c=0; a=(u32*)(VRAM+o); s=(u32*)(SHADOW+o); } } }
  if(!any)return; for(r=0;r<28;r++)rows[r]=0;
  for(i=0;i<64;i++){ s16 st=-1; for(r=0;r<=28;r++){
      if(r<28&&mark[i][r]){ mark[i][r]=0; rows[r]=1; draw_cell(pf,i,r,(my+r)&63); if(st<0)st=r; }
      else if(st>=0){ if(!pf){ u16 c; for(c=i;c<RB;c+=64){ u32 o=(u32)st*8*LINE+(c&~1); damage(0,o,1,(r-st)*32); damage(1,o,1,(r-st)*32); } } st=-1; } } }
  if(pf&&three) for(r=0;r<28;r++) if(rows[r])row_kind(pf,r,(my+r)&63);
}
static void poison(u8 pf,u16 r0,u16 n){ u16 i,my=map_row(pf); for(;n;n--,r0++) for(i=0;i<npfl[pf];i++){ u32 o=((u32)pfl[pf][i]<<12)+((my+r0)&63)*64; u16 k; for(k=0;k<64;k++)SHADOW[o+k]=~VRAM[o+k]; } }

/* ---------- blitter ---------- */
void __attribute__((noinline)) blit_wait(void){ (void)CUST(2); while(CUST(2)&0x4000); }
static void blit_copy(u32 s,u32 d,u16 w,u16 h){
  blit_wait(); CUSTL(0x40)=0x09f00000; CUSTL(0x44)=0xffffffff; CUST(0x64)=CUST(0x66)=RB-w*2; CUSTL(0x50)=s; CUSTL(0x54)=d; CUST(0x58)=h<<6|w;
}
static void blit_bob(u32 img,u32 mask,u32 d,u16 w,u16 h,u16 sh,s16 mod){
  blit_wait(); CUST(0x40)=0x0fca|sh<<12; CUST(0x42)=sh<<12; CUSTL(0x44)=0xffffffff;
  CUST(0x60)=CUST(0x66)=RB-w*2; CUST(0x62)=CUST(0x64)=mod;
  CUSTL(0x48)=d; CUSTL(0x4c)=img; CUSTL(0x50)=mask; CUSTL(0x54)=d; CUST(0x58)=h<<6|w;
}
static void sky_cells(void){                                          /* draw changed cells of the fixed layer */
  u16 *v=VRAM+0x4008,*h=skyshadow,r,c,y,bank=TCTL[28]&7; u8 w=0;
  for(r=0;r<28;r++,v+=36,h+=36) if(first_diff((u32*)v,(u32*)h,18)!=18) for(c=0;c<36;c++) if(v[c]!=h[c]){ u32 px[8]; u8 cl=CLS[v[c]],*d=(u8*)SKYP+(u32)r*8*SKB*4+8+c; h[c]=v[c];
    if(!w){ blit_wait(); w=1; compver++; } for(y=0;y<8;y++)px[y]=0; if(cl)tile_planes(BANDS+(r>>1),v[c],bank,px,cl); for(y=0;y<8;y++,d+=SKB*4){ u32 q=px[y]; d[0]=q>>24; d[SKB]=q>>16; d[SKB*2]=q>>8; d[SKB*3]=q; } }
}
static void sky_poison(u16 r0,u16 n){ u16 *v=VRAM+0x4008+r0*36,*h=skyshadow+r0*36,k=n*36; while(k--)*h++=~*v++; }
static void merge_blit(u16 con,u16 sh,u32 a,u32 bb,s16 bm,u32 c,s16 cm,u32 d,u16 rows){
  blit_wait(); CUSTL(0x44)=0xffffffff; CUST(0x64)=RB-44; CUST(0x62)=bm; CUST(0x60)=cm; CUST(0x66)=0; CUST(0x42)=sh<<12; CUST(0x40)=con|(sh<16?sh<<12:0);                /* bit 8 of sh: do not shift A */
  CUSTL(0x50)=a; CUSTL(0x4c)=bb; CUSTL(0x48)=c; CUSTL(0x54)=d; CUST(0x58)=(rows*32)<<6|22;
}
static __attribute__((noinline)) void merge_back(u8 b){               /* fixed + far + middle layers -> back playfield, when any moved */
  static u16 last[2][3]; u16 org=((psx[1]-32+((32-psx[1])&31))&~31)-32,far=(psx[2]-psx[1]+org)&511,sk=64+org-psx[1],r,n,fs=-far&15,ks=-sk&15,key=sky?psx[1]:org; u8 moved;
  if(sky)sky_cells();
  moved=last[b][1]!=key||last[b][2]!=compver; if(!moved&&last[b][0]==far)return; last[b][0]=far; last[b][1]=key; last[b][2]=compver;
  for(r=0;r<28;r+=n){ u8 m=rowstate[1][r],f=rowstate[2][r]; u32 o=(u32)r*8*LINE,d=COMP(b)+(u32)r*8*176,mp=BACKP+o+(org>>3),mm=MIDM+o+(org>>3),fo=o+((far+fs)>>4)*2;
    for(n=1;r+n<28&&rowstate[1][r+n]==m&&rowstate[2][r+n]==f;n++);
    if(m==2){ if(moved)merge_blit(0x03aa,0,0,0,0,mp,RB-44,d,n); continue; }
    if(sky&&f!=2){ merge_blit(0x05cc,ks,0,SKYP+(u32)r*8*SKB*4+((sk+ks)>>4)*2,SKB-44,0,0,d,n);
      if(f)merge_blit(0x0fca,fs,FARM+fo,FARP+fo,RB-44,d,0,d,n);
      if(m)merge_blit(0x0fca,0,mm,mp,RB-44,d,0,d,n); }
    else if(m)merge_blit(0x0fac,fs|0x100,mm,FARP+fo,RB-44,mp,RB-44,d,n);
    else merge_blit(0x05cc,fs,0,FARP+fo,RB-44,0,0,d,n); }
}
static __attribute__((noinline)) void restore(u8 b){
  Rect *r=dmg[b]; u16 n=ndmg[b];
  if(dmgfull[b]){ blit_copy(CLEAN,BUF(b),RB/2,896); dmgfull[b]=0; } else for(;n;n--,r++){ u32 o=(u32)r->off*2; blit_copy(CLEAN+o,BUF(b)+o,r->w,r->h); }
  ndmg[b]=0;
}

/* ---------- objects ---------- */
typedef struct { s16 x,y; u8 W,H,pri,hw; u16 a,b,bank; } Obj;      /* hw 2: 64x64 block of the rotation plane */
static Obj obj[164]; static u16 nobj; static u8 roz_native;
static __attribute__((noinline)) void collect(void){
  u16 *e=SPRAM+(GFXCTL&15)*512,i; Obj *o=obj; nobj=0;
  for(i=0;i<128;i++,e+=4){ u16 a=e[0],c3=e[3],hh=a>>10,ww=c3>>10; s16 W,H;
    if(!hh||!ww)continue;
    o->y=(s16)(0x1ff-(a&0x1ff))-0x4e; o->x=(s16)(e[2]&0x7ff)-0x49; if(o->x>1024)o->x-=2048;
    W=a&0x200?ww+1:(ww+1)>>1; H=hh+1; if(W==33)W=32; if(H==33)H=32; if(W==17)W=16; if(H==17)H=16;
    if(o->y+H>512)o->y-=512; if(o->y>=224||o->y+H<=0||o->x>=288||o->x+W<=0)continue;
    o->W=W; o->H=H; o->pri=c3&7; o->a=a&0x200; o->b=e[1]; o->bank=c3>>4&15; o->hw=(W==H&&W==(a&0x200?32:16)); o++; nobj++; }
  if(roz_native){ s16 u=((s32)ROZCTL[4]<<12>>16)+38,v=(s32)ROZCTL[5]<<12>>16,x,y; u8 pr=GFXCTL>>12&7,wrap=((u16*)ROZCTL)[7]==0x4400;   /* unscaled: 1 plane pixel = 1 pixel */
    for(y=-(v&63);y<224;y+=64) for(x=-(u&63);x<288;x+=64){ s16 mx=(s16)(u+x)>>6,my=(s16)(v+y)>>6; u16 sum=0,used=0,*m; if(nobj>=164)return; if(wrap){ mx&=31;my&=31; } else if(mx<0||my<0||mx>31||my>31)continue;
      m=ROZRAM+my*2048+mx*8; for(i=0;i<8&&!used;i++,m+=248){ u16 j,c=0xffff; for(j=0;j<8;j++,m++) if(*m!=c){ c=*m; if(!roz_blank[c&0x1fff]){used=1;break;} } if(used)break; }
      if(!used)continue; o->x=x; o->y=y; o->W=o->H=64; o->pri=pr; o->a=sum; o->b=my<<5|mx; o->bank=(GFXCTL>>8&15)|0x10; o->hw=2; o++; nobj++; } }
}
static inline u8 *objsrc(Obj *o){ u8 *g=OBJ+((u32)(o->b>>2&0x7ff)<<10); if(!o->a)g+=(o->b&2?512:0)+(o->b&1?16:0); return g; }

/* hardware sprites: objects are packed into 64-pixel blocks on 4 attached channels */
typedef struct { s16 x0,x1,y0,y1; u8 ch,n; u8 o[24]; } Block;
static Block blk[16]; static u16 nblk;
static u8 room(Block *me,u8 ch,s16 y0,s16 y1){ u16 i; for(i=0;i<nblk;i++) if(blk+i!=me&&blk[i].ch==ch&&y0<=blk[i].y1&&y1>=blk[i].y0)return 0; return 1; }
static __attribute__((noinline)) void pack(void){
  u16 i,j; nblk=0;
  for(i=0;i<nobj;i++){ Obj *o=obj+i; s16 x0=o->x,x1=x0+o->W,y0=o->y<0?0:o->y,y1=o->y+o->H>224?224:o->y+o->H; if(o->hw!=1)continue;
    for(j=0;j<nblk;j++){ Block *k=blk+j; s16 a=x0<k->x0?x0:k->x0,b=x1>k->x1?x1:k->x1,c=y0<k->y0?y0:k->y0,d=y1>k->y1?y1:k->y1;
      if(b-a<=64&&y0<=k->y1+8&&y1>=k->y0-8&&k->n<24&&room(k,k->ch,c,d)){ k->x0=a;k->x1=b;k->y0=c;k->y1=d;k->o[k->n++]=i; break; } }
    if(j<nblk)continue;
    { s16 ch=3; for(;ch>=0;ch--) if(nblk<16&&room(0,ch,y0,y1))break; if(ch<0){ o->hw=0; continue; }
      { Block *k=blk+nblk++; k->x0=x0;k->x1=x1;k->y0=y0;k->y1=y1;k->ch=ch;k->n=1;k->o[0]=i; } } }
}
static u32 hwtag[256]; static u16 hwtver[256];
static __attribute__((noinline)) u32 *hw_image(Obj *o){                                         /* rows of mask,p0,p1,p2,p3 */
  u32 tag=(u32)o->b<<8|(o->a?0x10:0)|o->bank; u16 h=(o->b>>2^o->b<<5&0xe0^o->b>>13^o->bank<<4)&255; u32 *im=(u32*)(HWCACHE+(u32)h*640),*d=im; u16 y,z=o->a?32:16; u8 *g;
  if(hwtag[h]==tag&&hwtver[h]==hwver)return im;
  hwtag[h]=tag; hwtver[h]=hwver; g=objsrc(o);
  for(y=0;y<z;y++,d+=5){ u8 *s=g+(o->b&0x8000?z-1-y:y)*32; s16 st=1; u32 m=0,p0=0,p1=0,p2=0,p3=0,*t=HWT+(o->bank<<8); u16 i,x;
    if(o->b&0x4000){ s+=z-1; st=-1; }
    for(i=0;i<z>>3;i++){ u32 a=0; u8 k=0; for(x=0;x<8;x++,s+=st){ u8 c=*s; a+=a; k+=k; if(c!=255&&!(c==254&&o->bank==15)){ u32 v=t[c]; if(!v)v=spread[map_pen(QHW,o->bank<<8|c)]; a|=v; k|=1; } }
      m=m<<8|k; p0=p0<<8|a>>24; p1=p1<<8|(a>>16&255); p2=p2<<8|(a>>8&255); p3=p3<<8|(a&255); }
    if(z==16){ m<<=16;p0<<=16;p1<<=16;p2<<=16;p3<<=16; }
    d[0]=m;d[1]=p0;d[2]=p1;d[3]=p2;d[4]=p3; }
  return im;
}
static u8 frontuse[4];                                                /* layers of the front playfield above priority p */
static __attribute__((noinline)) u32 *behind(Obj *o,u32 *im){                                   /* cut an object by the tiles in front of it */
  static u32 t[160]; u16 i,k; u8 copied=0; s16 sx=psx[0]+o->x; u16 my=map_row(0); s16 r,c;
  for(i=0;i<npfl[0];i++){ u16 l=pfl[0][i]; if((TCTL[16+l]&7)<=o->pri)continue;
    for(r=o->y>>3;r<=(o->y+o->H-1)>>3;r++){ if(r<0||r>27)continue; for(c=sx>>3;c<=(sx+o->W-1)>>3;c++){
      u16 code=VRAM[((u32)l<<12)+((my+r)&63)*64+(c&63)]; u8 *m; s16 rx,yy; if(!CLS[code])continue;
      if(!copied){ for(k=0;k<160;k++)t[k]=im[k]; copied=1; im=t; }
      m=SHA+(u32)code*8; rx=c*8-sx; yy=r*8-o->y;
      for(k=0;k<8;k++,yy++) if(yy>=0&&yy<o->H){ u32 w=(u32)m[k]<<24,*q=t+yy*5; w=rx>=0?w>>rx:w<<-rx; w=~w; q[0]&=w;q[1]&=w;q[2]&=w;q[3]&=w;q[4]&=w; } } } }
  return im;
}
static u32 *sprend[2][8];
extern void compose(u32 *dst,u32 *im,u32 rows,u32 dx);                /* 64-pixel rows of 4 planes */
static __attribute__((noinline)) void hw_sprites(u8 b){
  u32 *cb=(u32*)0x9a0000; u16 i,j,c; u8 order[16];
  for(i=0;i<nblk;i++){ for(j=i;j&&blk[order[j-1]].y0>blk[i].y0;j--)order[j]=order[j-1]; order[j]=i; }
  for(c=0;c<4;c++){ u32 *e=(u32*)SPRP(b,c*2),*d=(u32*)SPRP(b,c*2+1);
    for(i=0;i<nblk;i++){ Block *k=blk+order[i]; u16 h=k->y1-k->y0,n; u32 *p=cb; u32 pos,ctl; if(k->ch!=c)continue;
      for(n=h*2;n;n--){*p++=0;*p++=0;*p++=0;*p++=0;}
      for(j=0;j<k->n;j++){ Obj *o=obj+k->o[j]; u32 *im=hw_image(o); s16 y=o->y,rows=o->H; if(o->pri<7)im=behind(o,im);
        if(y<0){ im-=y*5; rows+=y; y=0; } if(y+rows>224)rows=224-y; { u16 dx=o->x-k->x0; compose(cb+(y-k->y0)*8+(dx>>5),im,rows,dx&31); } }
      { u16 v=YTOP+k->y0,vs=YTOP+k->y1,x=0xa0+k->x0; pos=(u32)(v<<8|x>>1&255)<<16; ctl=(u32)((vs&255)<<8|0x80|(vs>>8)<<1|(x&1))<<16; }
      e[0]=d[0]=pos; e[1]=d[1]=0; e[2]=d[2]=ctl; e[3]=d[3]=0; e+=4; d+=4;
      for(p=cb,n=h;n;n--){ *e++=*p++;*e++=*p++;*e++=*p++;*e++=*p++; *d++=*p++;*d++=*p++;*d++=*p++;*d++=*p++; } }
    e[0]=e[1]=e[2]=e[3]=0; d[0]=d[1]=d[2]=d[3]=0; }
}

/* blitter objects: planar images cached in chip RAM */
typedef struct { u32 k1,k2; u16 ver,used; u8 w; } Bob;
static Bob bobs[NSM+NLG];
#define ROZCODES(i) ((u16*)0x9a2000+(i)*64)                           /* plane cells drawn in each large slot */
static void roz_cells(Obj *o,u16 slot,s16 y0,s16 y1,u8 all){          /* (re)draw the cells of a plane block that changed */
  u16 *m=ROZRAM+(o->b>>5)*2048+(o->b&31)*8,*k=ROZCODES(slot),r,c; u8 *a=(u8*)BOBLG+(u32)slot*5120; u32 sz=(u32)(y1-y0)*40; u8 w=0;
  for(r=0;r<8;r++,m+=256,k+=8){ if(!all&&first_diff((u32*)m,(u32*)k,4)==4)continue;
    for(c=0;c<8;c++) if(all||m[c]!=k[c]){ u16 code=k[c]=m[c],j; s16 y=o->y+r*8; u8 bl=roz_blank[code&0x1fff],*g=ROZ+((u32)(code&0x1fff)<<6); if(!w){blit_wait();w=1;}
      for(j=0;j<8;j++,y++,g+=8){ u8 *d,*e; u32 acc=0; u8 kk=0; if(y<y0||y>=y1)continue; d=a+(u32)(y-y0)*40+c; e=d+sz;
        if(!bl){ u8 *t=BOBT(y>>4)+((o->bank&15)<<8); u16 x; for(x=0;x<8;x++){ u8 q=g[x],v; acc+=acc; kk+=kk; if(q!=255){ v=t[q]; if(!v)v=map_pen(y>>4,(o->bank&15)<<8|q); acc|=spread[v]; kk|=1; } } }
        d[0]=acc>>24; d[10]=acc>>16; d[20]=acc>>8; d[30]=acc; e[0]=e[10]=e[20]=e[30]=kk; } } }
}
static __attribute__((noinline)) void bob_draw(Obj *o,u8 b){
  s16 y0=o->y<0?0:o->y,y1=o->y+o->H>224?224:o->y+o->H,yy; u16 h=y1-y0,wd=(o->W+15)>>4,i,lo,hi; u8 big=o->W>32||o->H>32; Bob *z,*f=0;
  u32 k1=(u32)o->b<<16|(u8)o->y<<8|(o->hw==2?0x88|(o->bank&7):o->bank<<4|(o->a?1:0)),k2=(u32)(o->W<<8|o->H)<<16|(o->y<0)|(o->hw&2)<<1,a,m,d; u32 sz; u16 bobver=0;
  for(i=y0>>4;i<=(y1-1)>>4;i++)bobver+=bandver[i];
  lo=big?NSM:0; hi=big?NSM+NLG:NSM;
  for(i=lo;i<hi;i++){ z=bobs+i; if(z->k1==k1&&z->k2==k2&&z->ver==bobver)break; if(!f||(u16)(nframe-z->used)>(u16)(nframe-f->used))f=z; }
  if(i==hi){ u8 xs[72]; u8 *g=objsrc(o); u16 zz=o->a?32:16; u16 x,fl=o->b&0x4000; z=f; if((u16)(nframe-z->used)<2)return;       /* cache full this frame */
    blit_wait(); z->k1=k1; z->k2=k2; z->ver=bobver; i=z-bobs; if(o->hw==2){ u16 n; u32 *q=(u32*)(BOBLG+(u32)(i-NSM)*5120+8); for(n=h*8;n;n--,q=(u32*)((u8*)q+10))*(u16*)q=0; roz_cells(o,i-NSM,y0,y1,1); goto ready; } a=big?BOBLG+(u32)(i-NSM)*5120:BOBSM+(u32)i*1536; sz=(u32)(wd+1)*8*h; m=a+sz;
    for(x=0;x<o->W;x++){ u16 q=x*zz/o->W; xs[x]=fl?zz-1-q:q; }
    for(yy=y0;yy<y1;yy++){ u16 q=(yy-o->y)*zz/o->H,band=yy>>4; u8 *s,*t=BOBT(band)+((o->bank&15)<<8); u16 *di=(u16*)(a+(u32)(yy-y0)*(wd+1)*8),*dm=(u16*)(m+(u32)(yy-y0)*(wd+1)*8); u16 wi;
      if(o->b&0x8000)q=zz-1-q; s=g+q*32;
      { u8 *di8=(u8*)di,*dm8=(u8*)dm,*xp=xs; u16 st=(wd+1)*2,W=o->W,cut=o->bank==15?254:255;
        for(wi=0;wi<st;wi++,di8++,dm8++){ u32 acc=0; u8 k=0; u16 n=W>8?8:W;
          for(x=n;x;x--){ u8 c=s[*xp++],v; acc+=acc; k+=k; if(c<cut){ v=t[c]; if(!v)v=map_pen(band,(o->bank&15)<<8|c); acc|=spread[v]; k|=1; } }
          if(n<8){ acc=n?acc<<(8-n):0; k<<=8-n; } W-=n;
          di8[0]=acc>>24; di8[st]=acc>>16; di8[st*2]=acc>>8; di8[st*3]=acc; dm8[0]=dm8[st]=dm8[st*2]=dm8[st*3]=k; } } } }
  else if(o->hw==2) roz_cells(o,i-NSM,y0,y1,0);
ready:
  z->used=nframe; i=z-bobs; a=big?BOBLG+(u32)(i-NSM)*5120:BOBSM+(u32)i*1536; sz=(u32)(wd+1)*8*h; m=a+sz;
  { u16 x=psx[0]+o->x; d=(u32)y0*LINE+(x>>4)*2; blit_bob(a,m,BUF(b)+d,wd+1,h*4,x&15,0); damage(b,d,wd+1,h*4); }
}
static __attribute__((noinline)) void uncover(Obj *o,u8 b){                                     /* put back front tiles above a blitter object */
  u16 i,k,my=map_row(0); s16 sx=psx[0]+o->x,r,c; u8 waited=0;
  for(i=0;i<npfl[0];i++){ u16 l=pfl[0][i]; if((TCTL[16+l]&7)<=o->pri)continue;
    for(r=o->y>>3;r<=(o->y+o->H-1)>>3;r++){ if(r<0||r>27)continue; for(c=sx>>3;c<=(sx+o->W-1)>>3;c++){
      u16 code=VRAM[((u32)l<<12)+((my+r)&63)*64+(c&63)]; u8 *m,*s,*d; u32 of; if(!CLS[code]||c<0||c>=RB)continue;
      if(!waited){blit_wait();waited=1;} m=SHA+(u32)code*8; of=(u32)r*8*LINE+c; s=(u8*)CLEAN+of; d=(u8*)BUF(b)+of;
      for(k=0;k<8;k++){ u8 w=m[k]; u16 p; for(p=0;p<4;p++,s+=RB,d+=RB) *d=(*d&~w)|(*s&w); } } } }
}

/* status text: fixed layer 5, one masked strip per text row in use */
static __attribute__((noinline)) void hud(u8 b){
  u16 *v=VRAM+0x4408,*s=hudshadow,r,c,y,bank=TCTL[29]&7;
  for(r=0;r<28;r++,v+=36,s+=36){ u32 im=HUDP+(u32)r*2432,mk=im+1216; u8 all=hudver[r]!=bandver[r>>1],w=0;
    if(all||first_diff((u32*)v,(u32*)s,18)!=18) for(c=0;c<36;c++) if(all||v[c]!=s[c]){ u32 px[8]; u16 code=v[c]; u8 cl=CLS[code]; u8 *d=(u8*)im+c,*m=(u8*)mk+c; if(!w){blit_wait();w=1;} s[c]=code;
        for(y=0;y<8;y++)px[y]=0; if(cl)tile_planes(r>>1,code,bank,px,cl);
        for(y=0;y<8;y++){ u8 k=cl?SHA[(u32)code*8+y]:0; u32 q=px[y]; d[0]=q>>24;d[38]=q>>16;d[76]=q>>8;d[114]=q; m[0]=m[38]=m[76]=m[114]=k; d+=152;m+=152; } }
    if(all)hudver[r]=bandver[r>>1];
    if(w){ hudused[r]=0; for(c=0;c<36;c++)if(CLS[v[c]])hudused[r]=1; }
    if(hudused[r]){ u32 d=(u32)r*8*LINE+(psx[0]>>4)*2; blit_bob(im,mk,BUF(b)+d,19,32,psx[0]&15,0); damage(b,d,19,32); }
  }
}

/* ---------- choosing colours again when a band lost too much ---------- */
static __attribute__((noinline)) void recolour(void){
  static u16 next; u16 i,q; for(i=0;i<QHW+1;i++){ if(Q[i].cool)Q[i].cool--; if(!(nframe&127)&&Q[i].runs)Q[i].runs--; }
  for(i=0;i<QHW+1;i++){ q=next; next=next==QHW?0:next+1; if(Q[q].flag&&!Q[q].cool)break; } if(i==QHW+1)return;
  if(q==QHW){ for(i=0;i<nobj;i++) if(obj[i].hw==1){ u8 *g=objsrc(obj+i); u16 x,y,z=obj[i].a?32:16; for(y=0;y<z;y+=2)for(x=y>>1&1;x<z;x+=2){ u8 c=g[y*32+x]; if(c!=255)count(obj[i].bank<<8|c,2); } } }
  else { u8 pf=q>=BANDS; u16 band=pf?q-BANDS:q,r,c,x,my=map_row(pf);
    { u8 g; for(g=pf;g<(pf?three?3:2:1);g++) for(i=0;i<npfl[g];i++){ u16 l=pfl[g][i],bk=TCTL[24+l]&7; my=map_row(g);
      for(r=band*2;r<band*2+2;r++) for(c=0;c<38;c++){ u16 code=VRAM[((u32)l<<12)+((my+r)&63)*64+(((psx[g]>>3)+c)&63)]; u8 *g,*m; if(!CLS[code])continue; g=chrof(code); m=SHA+(u32)code*8;
        for(x=0;x<64;x+=3) if(m[x>>3]<<(x&7)&0x80) count(0x1000|bk<<8|g[x],1); } } }
    if(pf&&sky){ u16 *v=VRAM+0x4008+band*72,bk=TCTL[28]&7;
      for(c=0;c<72;c++) if(CLS[v[c]]){ u8 *g=chrof(v[c]),*m=SHA+(u32)v[c]*8; for(x=c&1;x<64;x+=3) if(m[x>>3]<<(x&7)&0x80) count(0x1000|bk<<8|g[x],1); } }
    if(!pf){ u16 *v=VRAM+0x4408+band*72,bk=TCTL[29]&7;
      for(c=0;c<72;c++) if(CLS[v[c]]){ u8 *g=chrof(v[c]),*m=SHA+(u32)v[c]*8; for(x=0;x<64;x++) if(m[x>>3]<<(x&7)&0x80) count(0x1000|bk<<8|g[x],2); }
      for(i=0;i<nobj;i++){ Obj *o=obj+i; if(o->hw==2&&o->y<band*16+16&&o->y+64>band*16){ for(r=0;r<16;r+=2){ s16 yy=band*16+r-o->y; u16 *m; if(yy<0||yy>63)continue; m=ROZRAM+((o->b>>5)*8+(yy>>3))*256+(o->b&31)*8; for(x=r>>1&1;x<64;x+=2){ u8 cc=ROZ[((u32)(m[x>>3]&0x1fff)<<6)+(yy&7)*8+(x&7)]; if(cc!=255)count((o->bank&15)<<8|cc,1); } } }
        if(!o->hw&&o->y<band*16+16&&o->y+o->H>band*16){ u8 *g=objsrc(o); u16 z=o->a?32:16; for(r=0;r<z;r+=2)for(x=r>>1&1;x<z;x+=2){ u8 cc=g[r*32+x]; if(cc!=255)count(o->bank<<8|cc,1); } } } }
    poison(pf,band*2,2); if(pf&&three)poison(2,band*2,2); if(pf&&sky)sky_poison(band*2,2); }
  choose(q);
}

/* ---------- copper ---------- */
static u16 *cop_bg[2][BANDS][2],*cop_mod[2],*cop_col[2][BANDS*2+1][2],*cop_scr[2],*cop_ptr[2],*cop_spr[2];
#ifdef METER                                                           /* border shows 14 bits: frames drawn, game steps per 60 ticks */
static u16 *cop_dbg[2][BANDS]; extern volatile u32 ticks; u16 m_steps; static u16 m_drawn,m_val; static u32 m_t;
static void meter(u8 b){ u16 i; m_drawn++; if(ticks-m_t>=60){ m_val=m_drawn<<7|m_steps; m_drawn=m_steps=0; m_t=ticks; } for(i=0;i<BANDS;i++)*cop_dbg[b][i]=m_val>>(13-i)&1?0xfff:0x00f; }
#else
#define meter(b)
#endif
#ifdef METER
#define BLNK 0
#else
#define BLNK 0x20                         /* border stays black whatever colour 0 is */
#endif
static u16 *pal_block(u16 *c,u8 b,u16 band){                          /* 15+15 colours into bank band&3, high then low bits */
  u16 h,i; for(h=0;h<2;h++){ M(0x106,(band&3)<<13|0x1000|BLNK|h<<9) cop_bg[b][band][h]=c+1; M(0x180,0) cop_col[b][band][h]=c+1; for(i=1;i<16;i++){M(0x180+i*2,0)} cop_col[b][BANDS+band][h]=c+1; for(i=17;i<32;i++){M(0x180+i*2,0)} } return c;
}
static void native_copper(u8 b){
  u16 *c=NCOP(b),i,h;
  M(0x1fc,0x000d) M(0x100,0x0611) M(0x104,0x0224) M(0x10c,0x00ff)
  M(0x092,0x38) M(0x094,0xc8) M(0x08e,YTOP<<8|0xa1) M(0x090,0x00c1) M(0x1e4,0x2100) M(0x108,LINE-40) cop_mod[b]=c+1; M(0x10a,LINE-40)
  cop_scr[b]=c+1; M(0x102,0)
  cop_ptr[b]=c+1; for(i=0;i<16;i++){ M(0xe0+i*2,0) }
  for(i=0;i<8;i++){ u32 a=SPRP(b,i); M(0x120+i*4,a>>16) M(0x122+i*4,a) }
  for(h=0;h<2;h++){ M(0x106,0xf000|BLNK|h<<9) cop_col[b][QHW][h]=c+1; for(i=17;i<32;i++){M(0x180+i*2,0)} }
  for(i=0;i<4;i++) for(h=0;h<2;h++){ M(0x106,i<<13|0x1000|BLNK|h<<9) M(0x180,0) }
  c=pal_block(c,b,0);
  for(i=0;i<BANDS;i++){ M((YTOP+i*16)<<8|0x05,0xfffe) M(0x10c,(i&3)<<13|0xff)
#ifdef METER
    M(0x106,0x1000) cop_dbg[b][i]=c+1; M(0x180,0)
#endif
    if(i<BANDS-1)c=pal_block(c,b,i+1); }
  M(0xffff,0xfffe)
}
#undef M
static __attribute__((noinline)) void native_palette(u8 b){
  u16 q,i; if(!paltodo[b])return; paltodo[b]=0;
  for(q=0;q<=QHW;q++){ u16 *h=cop_col[b][q][0],*l=cop_col[b][q][1]; for(i=1;i<=Q[q].n;i++,h+=2,l+=2){ u32 c=rgb_of(Q[q].rep[i]); if(c!=lastrgb[b][q][i]){ lastrgb[b][q][i]=c; *h=(c>>12&0xf00)|(c>>8&0xf0)|(c>>4&15); *l=(c>>8&0xf00)|(c>>4&0xf0)|(c&15); } } }
}
/* the fixed layer behind everything is a plain sky: one colour per band */
static __attribute__((noinline)) void backdrop(u8 b){
  static u16 code[BANDS][4],pen[BANDS][4]; static u32 last[2][BANDS]; u16 i,k,bk=0x1000|(TCTL[28]&7)<<8;
  for(i=0;i<BANDS;i++){ u16 *v=VRAM+0x4008+i*72; u16 r=0,g=0,l=0,n=0; u32 c;
    for(k=0;k<4;k++){ u16 t=v[4+k*9+(k&1)*36]; if(t!=code[i][k]||nframe==1){ u16 y=k*2+1; code[i][k]=t; pen[i][k]=SHA[(u32)t*8+y]&0x10?chrof(t)[y*8+3]|0x100:0; } if(pen[i][k]){ c=rgb_of(bk|(pen[i][k]&255)); r+=c>>16&255; g+=c>>8&255; l+=c&255; n++; } }
    if(n==4&&!sky){ r>>=2;g>>=2;l>>=2; } else r=g=l=0;
    c=(u32)r<<16|(u32)g<<8|l; if(c!=last[b][i]||nframe<3){ last[b][i]=c; *cop_bg[b][i][0]=(c>>12&0xf00)|(c>>8&0xf0)|(c>>4&15); *cop_bg[b][i][1]=(c>>8&0xf00)|(c>>4&0xf0)|(c&15); } }
}
static void native_scroll(u8 b){
  u16 i,con=0; for(i=0;i<2;i++){ u16 sx=psx[i],d=(32-sx)&31; u32 a=i&&three?COMP(b)+4:(i?BACKP:BUF(b))+((sx-32+d)>>3); u16 *p=cop_ptr[b]+i*4,k; con|=(i?(d&15)<<4|(d&16)<<10:(d&15)|(d&16)<<6);
    for(k=0;k<4;k++,a+=i&&three?44:RB,p+=8){ p[0]=a>>16; p[2]=a; } }
  *cop_scr[b]=con; *cop_mod[b]=three?176-40:LINE-40;
}

/* ---------- control ---------- */
static __attribute__((noinline)) u8 roz_needs_cpu(void){                                        /* also decides whether the plane is shown as blocks */
  static s16 row=256; static s16 a0,a1,b0,b1; u16 p=GFXCTL>>12&7; s16 r,x; s16 *c=ROZCTL; s32 u,v; roz_native=0;
  if(p<3)return 0;                                                    /* hidden behind the playfields */
  if(!roz_blank_done)blank_table();
  if(roz_dirty||nframe==1){ roz_dirty=0; roz_rescan=1; row=0; a0=b0=999; a1=b1=-1; }
  if(row<256){ u16 *m=ROZRAM+row*256; for(r=0;r<2;r++,row++) for(x=0;x<256;x++) if(!roz_blank[*m++&0x1fff]){ if(x<a0)a0=x; if(x>a1)a1=x; if(row<b0)b0=row; if(row>b1)b1=row; } }
  if(c[0]!=0x100||c[1]||c[2]||c[3]!=0x100)return row<256||a1>=0;
  if(row>=256){ if(a1<0)return 0; u=((s32)c[4]<<12>>16)+38; v=(s32)c[5]<<12>>16; if(((u16*)c)[7]!=0x4400&&(u>a1*8+7||u+288<=a0*8||v>b1*8+7||v+224<=b0*8))return 0; }
  roz_native=1; return 0;
}
static u8 layer_used(u16 l){                                          /* has the map layer any tile at all? */
  static u16 hit[4]; static u8 st[4]; u16 *m=VRAM+((u32)l<<12),n,i=hit[l]; if(CLS[m[i]]){ st[l]=1; return 1; }
  for(n=st[l]?4096:256;n;n--){ i=(i+1)&4095; if(CLS[m[i]]){ hit[l]=i; return st[l]=1; } } hit[l]=i; return st[l]=0;
}
static void sky_visible(void){                                        /* is the fixed layer seen through the others? two rows per frame */
  static u16 row,seen,clean; u16 c,k; if(nframe==1){ row=seen=clean=0; }
  for(k=0;k<2;k++,row++){ u16 *v=VRAM+0x4008+row*36; if(row==28)break;
    for(c=k;c<36;c+=2){ u16 t=v[c]; u8 *g; s16 i; u32 q; if(!CLS[t])continue;
      for(i=3;i>=0;i--) if(CLS[VRAM[((u32)i<<12)+((((TCTL[i*4+3]+24)>>3)+row)&63)*64+((((TCTL[i*4+1]+48)>>3)+c)&63)]]==1)break;
      if(i>=0)continue; g=chrof(t); q=target_rgb(0x1000|(TCTL[28]&7)<<8|g[27]); if((q>>16&255)>=24||(q>>8&255)>=24||(q&255)>=24)seen++; } }
  if(row>=28){ if(seen>5){ sky=1; clean=0; } else if(++clean>20)sky=0; row=seen=0; }
}
static void clear_back(void){ u32 *p=(u32*)BACKP,n=0x18800/4; while(n--)*p++=0; }
static __attribute__((noinline)) u8 native_setup(void){                                         /* can this frame be shown natively? */
  static const u8 pr[6]={2,3,4,5,1,7}; static u8 lused; u16 i; s16 k; u8 n=0,l[3][4],c[3]={0,0,0}; u8 *g=PALRAM+0xb001;
  for(i=0;i<6;i++) if((TCTL[16+i]&15)!=pr[i])return 0;
  if((g[0]<<8|g[2])!=0x4a||(g[4]<<8|g[6])!=0x16a||(g[7]<<8|g[9])!=0x21||(g[11]<<8|g[13])!=0x101)return 0;
  { static const u8 adj[4]={4,2,1,0}; u32 pos[4]; u8 keep=native==2,g,used=0;
    for(k=0;k<4;k++){ u16 x=(TCTL[k*4+1]+44+adj[k])&511,y=(TCTL[k*4+3]+24)&511; if(layer_used(k)){ used|=1<<k; if(y&7)return 0; } pos[k]=(u32)y<<16|x; }
    if(used!=lused)keep=0;
    if(keep) for(i=0;i<3;i++) for(k=1;k<npfl[i];k++) if(pos[pfl[i][k]]!=pos[pfl[i][0]])keep=0;     /* keep the current split while it holds */
    if(keep) for(i=0;i<3;i++){ c[i]=npfl[i]; for(k=0;k<c[i];k++)l[i][k]=pfl[i][c[i]-1-k]; }
    else { for(k=3;k>=0;k--) if(used>>k&1){ if(n&&(n==3||pos[k]==pos[l[n-1][0]])&&(k||n>1)) l[n-1][c[n-1]++]=k; else { l[n][0]=k; c[n]=1; n++; } } }
    lused=used; for(g=0;g<3;g++){ s16 x=c[g]?pos[l[g][0]]&511:64; psx[g]=x<64?x+512:x; } }
  if(roz_needs_cpu())return 0;
  sky_visible();
  { static u8 osky; u8 same=osky==sky; osky=sky; for(i=0;i<3;i++){ if(npfl[i]!=c[i])same=0; npfl[i]=c[i]; for(k=0;k<c[i];k++){ u8 v=l[i][c[i]-1-k]; if(pfl[i][k]!=v)same=0; pfl[i][k]=v; } }
    { static u16 my[3],bk; u16 b2=0; for(i=0;i<4;i++)b2=b2<<4|TCTL[24+i]&7; three=c[2]||sky; for(i=0;i<3;i++){ u16 m=c[i]?map_row(i):0; if(m!=my[i]){my[i]=m;same=0;} } if(b2!=bk){bk=b2;same=0;} }
    if(!same&&native==2){ { u16 r; for(r=0;r<28;r++){ if(!c[1])rowstate[1][r]=0; if(!c[2])rowstate[2][r]=0; } } if(sky)sky_poison(0,28); if(!c[1])clear_back(); if(!c[0])dmgfull[0]=dmgfull[1]=1; poison(0,0,28); poison(1,0,28); poison(2,0,28); compver++; } }
  return 1;
}
static void native_enter(void){
  u32 *p,n; u16 i; Rect *r;
  idle_flip(); blit_wait(); COPPER[5]=0x0201;
  p=(u32*)BACKP; n=(0x71000-0x40000)/4; while(n--)*p++=0;
  p=(u32*)0x920000; n=0x84000/4; while(n--)*p++=0;
  for(i=0;i<=QHW;i++){ Q[i].n=0; Q[i].flag=0; Q[i].cool=8; Q[i].runs=0; Q[i].tol=3000; }
  for(i=0;i<256;i++)hwtag[i]=0xffffffff; for(i=0;i<NSM+NLG;i++){ bobs[i].k1=0xffffffff; bobs[i].used=nframe-1000; }
  p=(u32*)lastrgb; n=sizeof lastrgb/4; while(n--)*p++=0xffffffff;
  p=(u32*)HUDP; n=28*2432/4; while(n--)*p++=0;
  for(i=0;i<28*36;i++)hudshadow[i]=0; for(i=0;i<28;i++){ hudused[i]=0; hudver[i]=bandver[i>>1]-1; }
  native_copper(0); native_copper(1); dmgfull[0]=dmgfull[1]=1; ndmg[0]=ndmg[1]=0; paltodo[0]=paltodo[1]=1;
  poison(0,0,28); poison(1,0,28); poison(2,0,28); compver++; sky_poison(0,28); native=2;
}
static void native_leave(void){ u8 *q=(u8*)chg; u16 k=sizeof chg; idle_flip(); blit_wait(); CUST(0x96)=0x0020; make_copper(); COPPER[5]=0x0201; CUSTL(0x80)=(u32)COPPER; CUST(0x88)=0; while(k--)*q++=1; { u32 *p=(u32*)0x9a8000,n=0x28000/4; while(n--)*p++=0; p=(u32*)SCR(0); n=2*0x12000/4; while(n--)*p++=0; } flush_colors(); make_copper(); set_screen(0); native=0; }
static void render_native(u8 b){
  u16 i,p; nframe++;
  if(pal_dirty){ pal_dirty=0; paltodo[0]=paltodo[1]=1; }
  collect(); pack(); recolour();
  update_cells(1); if(three){ update_cells(2); merge_back(b); } update_cells(0); restore(b);
  for(p=0;p<8;p++){ for(i=0;i<nobj;i++) if(obj[i].hw!=1&&obj[i].pri==p)bob_draw(obj+i,b); for(i=0;i<nobj;i++) if(obj[i].hw!=1&&obj[i].pri==p)uncover(obj+i,b); }
  hud(b); hw_sprites(b); native_palette(b); backdrop(b); native_scroll(b); meter(b); blit_wait();
}
