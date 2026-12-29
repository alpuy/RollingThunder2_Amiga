/* Native AGA renderer for the stages (included by engine.c).
   Two 4-plane playfields, 896 pixels wide and 256 lines high, scrolled by hardware. The lines are a ring: map line n is
   always drawn at line n&255, so moving up or down only draws the rows that come in, and the copper sends the bitplane
   pointers back to the start where the ring ends. The front playfield has three pictures plus a clean copy used to erase
   blitter objects; the back one is put together by the blitter from up to three parts into three small pictures.
   Every 16 lines of the ring have their own 15 colours per playfield ("slot"): the copper loads the next ones into a hidden
   bank and switches banks where that band starts on the screen, apart for each playfield.
   Characters use the 8 hardware sprites as 4 attached 64-pixel, 15-colour ones; zoomed or surplus objects and the
   status text go through the blitter. Scenes it cannot show (rotation plane, other layer setups) use the CPU renderer. */
#define RB    112                         /* bytes per row of one plane; planes interleaved */
#define LINE  (RB*4)
#define RING  256
#define ROWS  32                          /* text rows of the ring */
#define BANDS 16
#define BACKP 0x040000
#define CLEAN 0x05c000
static const u32 bufp[3]={0x080000,0x09c000,0x1e3000};                /* front playfield: three pictures, so that drawing never waits for the beam */
#define BUF(n) bufp[n]
#define HUDP  0x0b8000                    /* NHUD text rows: image + mask, 38 bytes x 32 lines each */
#define NHUD 24
#define BOBSM 0x0c6400                    /* NSM cache slots of 1536 bytes */
#define NSM 150
#define BOBLG 0x16b000                    /* NLG cache slots of 5120 bytes */
#define NLG 56
#define SPRP(b,c) ((b)<2?0x028000+(b)*0x9000+(c)*0x1200:(c)<6?0x079000+(c)*0x1200:(c)==6?0x026800:0x0fe800)
#define NCOP(b)   ((u16*)(0x03a000+(b)*0x2000))
#define TB(pf,band) ((u32*)(F(0x920000)+(u32)((pf)*BANDS+(band))*0x2000))   /* tile pen -> plane bits */
static u8 *const bobt[BANDS]={
#define T(n) FB+0x960000+(n)*0x1000
  T(0),T(1),T(2),T(3),T(4),T(5),T(6),T(7),T(8),T(9),T(10),T(11),T(12),T(13),FB+0x43f000,FB+0x9fc000 };
#undef T
#define BOBT(band)  bobt[band]                                           /* sprite pen -> colour, per band */
#define HWT    ((u32*)F(0x43b000))                                       /* sprite pen -> plane bits, hardware sprites */
#define SHADOW ((u16*)F(0x96e000))                                       /* map cells as last drawn, 4 layers of ROWS */
#define SHROW(l,m) (((u32)(l)<<11)+((m)&(ROWS-1))*64)
#define HWCACHE F(0x972000)                                              /* 256 sprites: 32 rows of mask + 4 planes */
/* the parts of the back playfield: far layers and the masked middle ones */
#define FARP  0x11b000
#define MIDM  0x137000
static const u32 compp[3]={0x110000,0x153000,0x160000};                /* 44 bytes x 4 planes x RING; none crosses a 64K limit: the copper changes only low words */
#define COMP(n) compp[n]
#define SKYP  0x1cd800                    /* fixed layer 4: 52 bytes x 4 planes x 224, 8 bytes in */
#define SKB 52
#define FARM  0x1b1000                    /* mask of the far layers, used over the fixed one */

u8 *pal_target[32]; volatile u8 pal_dirty;                            /* set by hook_pal */
typedef struct { u16 rep[16]; u32 rgb[16]; u8 n,flag; u16 cool,runs; u32 tol; } Quant;
static Quant Q[BANDS*2+2];                                            /* front bands, back bands, hardware sprites */
#define QHW (BANDS*2)
/* A plane that stays put while the map goes up or down behind it (the lift) crosses the bands of colours all the time. Then
   its colours are chosen once, NFIX of them, and take the same places in every band: what is converted stays good. */
#define QPL (QHW+1)
#ifndef NFIX
#define NFIX 8
#endif
static u8 fixpl; static u16 fixband,fixver; static u32 fixtab[256];      /* in use; bands that have them; version; pen -> plane bits */
typedef struct { u16 off,w,h; } Rect;                                 /* off: byte offset / 2 */
#define dmg ((Rect(*)[400])F(0x9f8000))
 static u16 ndmg[3]; static u8 dmgfull[3];
static u8 native; static u8 pfl[3][4],npfl[3]; static s16 psx[3];     /* layers of each playfield, bottom first; 2 = far part of the back one */
static u8 masks,sky,newset;                 /* masks: the back playfield has more than one part, so each needs its mask */
static u16 skyshadow[28*36];
static u8 palchg[BANDS*2+2];              /* slots with new colours */
static u16 hwver; static u16 nframe;
static u8 qver[BANDS*2+2],fine[3];                                    /* fine: lines of the first map row above the screen */
#define TTG ((u32*)F(0x9a8000))                                          /* converted tiles (in the CPU renderer's buffers) */
#define TDT F(0x9ac000)
static u16 bandver[BANDS],bvgen;

static u16 ypos[3];                                                   /* map line shown at the top */
static s16 fardy;                                                     /* far layers: map line - that of the back playfield */
static u8 rowmap[3][ROWS];                                            /* map row that each row of the ring holds; 255 none */
static u8 bandmap[2][BANDS];                                          /* map band (0-31) that each slot has colours for */
static u8 full[3],vmove,same0;
/* The fixed layer stays while the back playfield moves up or down over it: then its lines cannot have colours of their
   own, and the whole back playfield uses one slot. backm: map band -> slot, 0 in this case. */
static u8 front0;                                                        /* a new set of layers has left the front playfield as it was */
static u8 flat,flatnew; static u16 backm=BANDS-1;
#define SLOT(y) (((u16)(ypos[0]+(y))>>4)&(BANDS-1))                      /* slot of a screen line, front playfield */
/* The plane can take the place of layer 0 (control room of stage 4): its tiles have the codes 2000-3fff, that the game does
   not use, its window is copied into a map of 64x64 cells, and its colours go by the number of a bank that is free. */
static u8 planelay,planebk=255; static u16 lx[4],ly[4];                /* map pixel of each layer at the top left of the screen */
static u16 *lmap[4]; static u8 lbank[4];
#define PMAP ((u16*)F(0x410000))                                         /* in the cell cache of the plane, not used then */
static inline u16 realpen(u16 p){ return (u8)(p>>8)==planebk?(GFXCTL&0xf00)|(p&255):p; }
static u32 target_rgb(u16 p){
  p=realpen(p);
  u8 *t=pal_target[p>>8]; if(!t)return rgb_of(p); t+=p&255; return (u32)t[0]<<16|(u32)t[256]<<8|t[512];
}
static u32 sqb[512];                                                  /* squares of -255..255 */
#define sqr (sqb+255)
static inline u32 dist(u32 a,u32 b){
  u8 *p=(u8*)&a,*q=(u8*)&b; return sqr[(s16)p[1]-(s16)q[1]]*2+sqr[(s16)p[2]-(s16)q[2]]*4+sqr[(s16)p[3]-(s16)q[3]];
}
const u32 spread[16]={0,0x01000000,0x00010000,0x01010000,0x00000100,0x01000100,0x00010100,0x01010100,
  1,0x01000001,0x00010001,0x01010001,0x00000101,0x01000101,0x00010101,0x01010101};
#define NOPEN 0x10                                                      /* in HWT: no colour yet, see hw_strip */
static void set_map(u16 q,u16 p,u8 s){
  if(q==QHW) HWT[p]=spread[s]; else if(q==QPL)fixtab[(u8)p]=spread[s];
  else if(p&0x1000) TB(q>=BANDS,q>=BANDS?q-BANDS:q)[p&0x7ff]=spread[s];
  else BOBT(q)[p]=s;
}
static u8 nearest(Quant *z,u32 c,u32 *err){
  u16 i; u8 b=1; u32 best=0xffffffff; for(i=1;i<=z->n;i++){ u32 d=dist(c,z->rgb[i]); if(d<best){best=d;b=i;if(!d)break;} } *err=best; return b;
}
static u8 map_pen(u16 q,u16 p){                                       /* first use of a pen in a band */
  Quant *z=Q+q; u32 c=target_rgb(p),e; u8 s=nearest(z,c,&e);
  if(e>60&&z->n<15){ s=++z->n; z->rep[s]=p; z->rgb[s]=c; palchg[q]=1; }
  else if(e>z->tol||(e>20000&&q==QHW)){ z->flag=1; { u16 w=z->runs<3?4:12; if(e>5000&&z->cool>w)z->cool=w; } }
  set_map(q,p,s); return s;
}
/* choose the 15 colours of a band again from pen counts */
#define hist ((u16*)F(0x99a000))
static u16 plist[1024]; static u16 npl;
static __attribute__((noinline)) void count_tile(u16 p,u8 *g,u8 *m,u16 x,u16 dx,u16 w,u8 solid){   /* pens of a tile at every dx-th pixel */
  u16 *h=hist+p; for(;x<64;x+=dx) if(solid||m[x>>3]<<(x&7)&0x80){ u8 c=g[x]; if(!h[c]){ if(npl>=1024)return; plist[npl++]=p|c; } h[c]+=w; } }
static inline void count(u16 p,u16 w){ if(!hist[p]){ if(npl>=1024)return; plist[npl++]=p; } hist[p]+=w; }
typedef struct { u32 rgb,d,err; u16 w,c; } Pen;
extern u32 pick(Pen *p,u32 n,u32 rgb,u32 *sq,u32 k),pickerr; extern void fill8(u32 *d,u32 v,u32 n);
/* The game loads other colours in the same place (after losing a life): what the pens were given may be no good any more. */
/* The pens of the plane use the number of a bank that no layer has. Once it is out of sight that number means nothing (or
   another bank): the colours chosen from it, which the map may share, stay as they were. */
#define GONE 0xffff
static __attribute__((noinline,optimize("Os"))) void plane_gone(u8 bk){
  u16 q,i; for(q=0;q<=QPL;q++){ Quant *z=Q+q; for(i=1;i<=z->n;i++) if(z->rep[i]>>8==bk){ z->rep[i]=GONE; if(q<BANDS)bandver[q]=++bvgen; } }
}
static __attribute__((noinline,optimize("Os"))) void stale(u16 q){
  Quant *z=Q+q; u16 i,w=z->runs<3?4:12; for(i=1;i<=z->n;i++){ u32 c; if(z->rep[i]==GONE)continue; c=target_rgb(z->rep[i]); if(c==z->rgb[i])continue; if(dist(c,z->rgb[i])>3000){ z->flag=1; if(z->cool>w)z->cool=w; } z->rgb[i]=c; }
}
static u8 getmap(u16 q,u16 p){ u32 v; if(q==QHW)v=HWT[p]; else if(p&0x1000)v=TB(q>=BANDS,q>=BANDS?q-BANDS:q)[p&0x7ff]; else return BOBT(q)[p];
  return (v>>24&1)|(v>>15&2)|(v>>6&4)|(v&1)<<3; }
#ifndef WOK
#define WOK 6000                                                        /* and how much worse the worst colour may be */
#endif
#ifndef MOK
#define MOK 6
#endif
#ifndef GAIN
#define GAIN 1                                                          /* how much better new colours have to be: 1/4s of their error */
#endif
/* must=0: nothing changes (returns 0) if the colours in use are about as good, because new ones mean drawing everything again */
static __attribute__((noinline,optimize("Os"))) u8 choose(u16 q,u8 must){ static Quant old; u32 eo=0,en=0,mo=0,wo=0;
  static const u8 root[]={1,1,2,2,2,3,3,3,3,3,4,4,4,4,4,4,4,5,5,5,5,5,5,5,5,5,6,6,6,6,6,6,6,6,6,6,6,7,7,7,7,7,7,7,7,7,7,7,7,7};   /* rounded up */
  Pen *pen=(Pen*)F(0x99d000),*z0; Quant *z=Q+q; u16 i,k,n=npl,b=0; u32 worst=2000,best=0;
  if(n>96){ for(i=k=0;i<n;i++){ if(hist[plist[i]]>3)plist[k++]=plist[i]; else hist[plist[i]]=0; } n=k; }    /* rare ones get the nearest colour when drawn */
  for(i=0;i<n;i++){ u16 p=plist[i],h=hist[p],r; hist[p]=0; if(h<50)r=root[h]; else for(r=8;r<40&&r*r<h;r+=h>400&&r<20?4:1); pen[i].rgb=target_rgb(p); pen[i].d=0x7fffffff; pen[i].err=0; pen[i].w=r; pen[i].c=1; if(r>best){best=r;b=i;} }
  if(!must){ stale(q); u16 *x=(u16*)&old,*y=(u16*)z; for(i=0;i<sizeof(Quant)/2;i++)*x++=*y++;
    for(i=0;i<n;i++){ u8 m=getmap(q,plist[i]); u32 e; if(m)e=dist(pen[i].rgb,z->rgb[m]); else nearest(z,pen[i].rgb,&e); if(e>wo)wo=e; if(e>60000)e=60000; e*=pen[i].w; eo+=e; if(e>mo)mo=e; } }
  best=60000; z->n=0;
  { u8 fix=q<BANDS&&fixpl?Q[QPL].n:0,top=q==QPL?NFIX+1:16;
  for(k=1;k<top&&(n||k<=fix);k++){ u32 c; u16 rp; if(k<=fix){ rp=Q[QPL].rep[k]; c=target_rgb(rp); } else { if(best<160)break; c=pen[b].rgb; rp=plist[b]; } z->rep[k]=rp; z->rgb[k]=c; z->n=k; if(!n)continue; b=pick(pen,n,c,sqr,k); best=pickerr; } }
  if(!must&&old.n){ u32 wn=WOK; for(i=0;i<n;i++){ u32 e=pen[i].d; if(e+WOK>wn)wn=e+WOK; en+=(e>60000?60000:e)*pen[i].w; }
    if(eo<=en+(en*GAIN>>2)&&mo*4<=best*MOK+2000&&wo<=wn){ u16 *x=(u16*)z,*y=(u16*)&old; for(i=0;i<sizeof(Quant)/2;i++)*x++=*y++;
      npl=0; z->flag=0; z->cool=8<<z->runs; if(z->runs<3)z->runs++; if(wo>z->tol)z->tol=wo; return 0; } }
  if(q==QHW){ fill8(HWT,NOPEN,512); hwver++; } else if(q==QPL)fill8(fixtab,0,32);
  else { fill8(TB(q>=BANDS,q>=BANDS?q-BANDS:q),0,256); if(q<BANDS){ fill8((u32*)BOBT(q),0,128); bandver[q]=++bvgen; fixband&=~(1<<q); if(fixpl)fixband|=1<<q; } }
  for(i=0,z0=pen;i<n;i++,z0++){ set_map(q,plist[i],z0->c); if(z0->d>worst)worst=z0->d; }
  if(!++qver[q])fill8(TTG,0xffffffff,512);
  npl=0; z->tol=worst+(worst>>1); z->flag=0; z->cool=8<<z->runs; if(z->runs<3)z->runs++; palchg[q]=1; return 1;
}

/* ---------- playfield cells ---------- */
static inline u8 *chrof(u16 code){ if(code&0x2000)return ROZ+((u32)(code&0x1fff)<<6); u16 t=(code&0x7ff)|(code>>14&1)<<11|(code>>15)<<12|(code>>11&1)<<13|(code>>12&1)<<14; return CHR+(u32)(t&0x3fff)*64; }
static void map_tile(u16 q,u16 code,u16 bank,u32 *t){
  u8 *s=chrof(code),*m=SHA+(u32)code*8; u16 y,x; for(y=0;y<8;y++){ u8 k=*m++; for(x=0;x<8;x++,k<<=1){ u8 c=*s++; if(k&0x80&&!t[c]) map_pen(q,0x1000|bank<<8|c); } }
}
extern u32 tile_conv(u8 *s,u32 *t,u32 *out,u8 *m,u32 row);
static u32 **held,heldbuf[4][8]; static u16 nheld;                    /* cached tiles still to be put on screen: moved away before their place is reused */
static u32 *tile_raw(u16 q,u16 code,u16 bank){                          /* 8 rows, one byte per plane; cached */
  u16 h=(code^code>>7^q<<7^bank<<4)&4095; u32 tag=(u32)qver[q]<<24|(u32)q<<19|(u32)bank<<16|code,*t,*out=(u32*)(TDT+(u32)h*32); u8 *s,*m; u16 y;
  if(TTG[h]==tag)return out;
  for(y=0;y<nheld;y++){ u32 *o=held[y]; if(o>=out&&o<out+8){ u16 i=o-out; held[y]=heldbuf[y]+i; for(;i<8;i++)heldbuf[y][i]=out[i]; } }
  TTG[h]=tag; t=TB(q>=BANDS,q>=BANDS?q-BANDS:q)+(bank<<8); s=chrof(code); m=SHA+(u32)code*8;
  for(y=0;(y=tile_conv(s,t,out,m,y))<8;) map_tile(q,code,bank,t);
  return out;
}
static void tile_planes(u16 q,u16 code,u16 bank,u32 *out,u8 cls){      /* put a tile over what is there */
  u32 *r=tile_raw(q,code,bank); u8 *m; u16 y;
  if(cls==1){ out[0]=r[0];out[1]=r[1];out[2]=r[2];out[3]=r[3];out[4]=r[4];out[5]=r[5];out[6]=r[6];out[7]=r[7]; return; }
  m=SHA+(u32)code*8; for(y=8;y;y--,out++,r++){ u32 w=*m++; w|=w<<8; w|=w<<16; *out=(*out&~w)|(*r&w); }
}
static u32 cmask[2];
#define QST(pf,r,c) ((u8*)F(0x9a5800))[((u16)(pf)*ROWS+(r))*28+((c)>>2)]    /* what 4 cells hold: 1 nothing, 2 mask all set, 0 anything */
/* the same for 16 pixels at a time, bits: 1 nothing, 2 mask all set; for the middle and far layers when they are merged */
#define pst ((u8(*)[ROWS][64])(F(0x9a6400)-ROWS*64))                    /* [1] and [2] */
#define CHANGED 0xffffffff
static u32 cdirty[3]={CHANGED,CHANGED,CHANGED},sdirty=CHANGED;                               /* rows of the ring each merged picture has to do again */
static void row_changed(u8 pf,u16 r){                                 /* a far row covers one or two of the merged picture */
  u32 m; if(pf==1)m=1UL<<r; else { u16 l=rowmap[2][r]*8-fardy; m=1UL<<(l>>3&(ROWS-1)); if(l&7)m|=1UL<<((l>>3)+1&(ROWS-1)); }
  cdirty[0]|=m; cdirty[1]|=m; cdirty[2]|=m; sdirty|=m; }
static inline u8 mask_state(u32 *a,u32 *b){ u32 z=a[0]&a[1]&b[0]&b[1]; if(z==0xffffffff)return 2; return (a[0]|a[1]|b[0]|b[1])==0; }
static void pst_clear(u8 pf){ if(!pf)return; sdirty=CHANGED; u32 *q=(u32*)pst[pf],v=npfl[pf]?0:0x01010101; u16 n=ROWS*16; while(n--)*q++=v; }
static const u32 no_tile[8]={0,0,0,0,0,0,0,0};
static u32 *cell_rows(u8 pf,u16 c,u16 my,u16 q,u16 q2,u16 cut,u8 msk,u32 *b){                     /* one map cell, all layers, 8 rows */
  s16 i,j,n=npfl[pf]; u16 y,codes[4],bank[4]; u8 cl[4];
  for(i=0;i<n;i++){ u16 l=pfl[pf][i]; codes[i]=SHADOW[SHROW(l,my)+c]=lmap[l][my*64+c]; cl[i]=CLS[codes[i]]; bank[i]=lbank[l]; }
  while(n&&!cl[n-1])n--;                                              /* empty on top */
  if(!n){ cmask[0]=cmask[1]=0; return (u32*)no_tile; }
  for(i=n-1;i>0&&cl[i]!=1;i--);
  if(msk){ u32 k0=0,k1=0; if(cl[i]==1)k0=k1=0xffffffff; else for(j=i;j<n;j++) if(cl[j]){ u32 *m=(u32*)(SHA+(u32)codes[j]*8); k0|=m[0]; k1|=m[1]; } cmask[0]=k0; cmask[1]=k1; }
  if(q2==q&&i==n-1&&cl[i]==1)return tile_raw(q,codes[i],bank[i]);
  if(cl[i]!=1) for(y=0;y<8;y++)b[y]=0;
  for(j=i;j<n;j++) if(cl[j]) tile_planes(q,codes[j],bank[j],b,cl[j]);
  if(q2!=q){ u32 e[8]; if(cl[i]!=1) for(y=0;y<8;y++)e[y]=0; for(j=i;j<n;j++) if(cl[j]) tile_planes(q2,codes[j],bank[j],e,cl[j]); for(y=cut;y<8;y++)b[y]=e[y]; }
  return b;
}
extern void put_cells(u32 **src,u8 *dst,u32 rows,u32 plane);                    /* 4 cells side by side, rows of 4 planes */
#ifdef DBG
u32 dbg[4];
#endif
static __attribute__((noinline)) void draw_cells(u8 pf,u16 c,u16 r,u16 my,u16 n){                 /* 2 or 4 cells: buffer column (map column + 0 or 64), ring row, map row */
  u32 buf[4][8],ma[4][2],*b[4]; u16 i,l=my*8-(pf==2?fardy:0),bm=pf?backm:BANDS-1,q=l>>4&bm,q2=(l+7)>>4&bm,cut=q2!=q?16-(l&15):8; u8 msk=(pf==1&&masks)||(pf==2&&sky);
  u8 nst=0,ost=QST(pf,r,c);
#ifdef DBG
  dbg[pf]++;
#endif
  if(pf){ q+=BANDS; q2+=BANDS; }
  if(n!=4){ QST(pf,r,c)=0; ost=0; }
  held=b; for(i=0;i<n;i++){ nheld=i; b[i]=cell_rows(pf,(c+i)&63,my,q,q2,cut,msk,buf[i]); if(msk){ ma[i][0]=cmask[0]; ma[i][1]=cmask[1]; } } nheld=0;
  if(msk)for(i=0;i<n;i+=2)pst[pf][r][(c+i)>>1]=mask_state(ma[i],ma[i+1]);
  if(n==4){ if(b[0]==no_tile&&b[1]==no_tile&&b[2]==no_tile&&b[3]==no_tile){ if(ost==1)return; nst=1; }
    else if(msk&&!((ma[0][0]&ma[0][1]&ma[1][0]&ma[1][1]&ma[2][0]&ma[2][1]&ma[3][0]&ma[3][1])+1))nst=2; QST(pf,r,c)=nst; }
  if(pf)row_changed(pf,r);
  { s16 yy; u32 off=(u32)r*8*LINE+c; u8 *d=(u8*)(pf==2?FARP:pf?BACKP:CLEAN)+off;
    if(n==4)put_cells(b,d,8,RB);
    else { u32 *vp=b[0],*wp=b[1]; for(yy=0;yy<8;yy++,d+=LINE){ u32 v=*vp++,w=*wp++; *(u16*)(d+RB*3)=(u16)(v<<8)|(u8)w; w>>=8; *(u16*)(d+RB*2)=(u16)(v&0xff00)|(u8)w; v>>=8; w>>=8; *(u16*)(d+RB)=(u16)(v&0xff00)|(u8)w; v>>=8; w>>=8; *(u16*)d=(u16)(v&0xff00)|(u8)w; } }
    if(nst==2&&ost==2); else if(nst==2){ u32 *e=(u32*)((pf==1?MIDM:FARM)+off); for(yy=8;yy;yy--,e+=LINE/4) e[0]=e[RB/4]=e[RB/2]=e[RB*3/4]=0xffffffff; }
    else if(msk){ u8 *e=(u8*)(pf==1?MIDM:FARM)+off; for(yy=0;yy<8;yy++,e+=LINE){ u8 *m=(u8*)ma+yy; u16 k=m[0]<<8|m[8];
        if(n==4){ u32 w=(u32)k<<16|(u16)(m[16]<<8|m[24]); *(u32*)e=*(u32*)(e+RB)=*(u32*)(e+RB*2)=*(u32*)(e+RB*3)=w; } else *(u16*)e=*(u16*)(e+RB)=*(u16*)(e+RB*2)=*(u16*)(e+RB*3)=k; } }
  }
}
/* a run of n groups of 4 cells on whole rows: as draw_cells, with everything that repeats worked out once */
static __attribute__((noinline)) void draw_row(u8 pf,u16 c,u16 n,u16 r,u16 my){
  u16 *map[4]; u32 key[4],buf[4][8],ma[4][2],*b[4]; u16 mix[4]; s16 i,nl=npfl[pf]; u16 k,q=(pf?BANDS:0)+((u16)(my*8-(pf==2?fardy:0))>>4&(pf?backm:BANDS-1)); u8 *cls=CLS,*st=&QST(pf,r,c),msk=(pf==1&&masks)||(pf==2&&sky);
  u8 *d=(u8*)(pf==2?FARP:pf?BACKP:CLEAN)+(u32)r*8*LINE+c; u32 moff=(pf==1?MIDM:FARM)-(pf==2?FARP:pf?BACKP:CLEAN);
  held=b; if(pf)row_changed(pf,r);
  for(i=0;i<nl;i++){ u16 l=pfl[pf][i],bk=lbank[l]; map[i]=lmap[l]+my*64; key[i]=(u32)qver[q]<<24|(u32)q<<19|(u32)bk<<16; mix[i]=q<<7^bk<<4; }
  for(;n;n--,c+=4,d+=4,st++){ u16 blank=0,solid=0;
    for(k=0;k<4;k++){ u16 x=(c+k)&63; u32 *t=0; nheld=k;
      for(i=nl-1;i>=0;i--){ u16 code=map[i][x]; u8 z=cls[code]; if(!z)continue;
        if(z==1){ u16 h=(code^code>>7^mix[i])&4095; t=TTG[h]==(key[i]|code)?(u32*)(TDT+(u32)h*32):tile_raw(q,code,(u16)(key[i]>>16)&7); solid++; ma[k][0]=ma[k][1]=0xffffffff; }
        else { t=cell_rows(pf,x,my,q,q,8,msk,buf[k]); ma[k][0]=cmask[0]; ma[k][1]=cmask[1]; }
        break; }
      if(!t){ t=(u32*)no_tile; blank++; ma[k][0]=ma[k][1]=0; }
      b[k]=t; }
    nheld=0; if(msk){ u8 *z=pst[pf][r]+(c>>1); if(blank==4)z[0]=z[1]=1; else if(solid==4)z[0]=z[1]=2; else { z[0]=mask_state(ma[0],ma[1]); z[1]=mask_state(ma[2],ma[3]); } }
    if(blank==4&&*st==1)continue;
    put_cells(b,d,8,RB);
    if(msk){ u8 *e=d+moff; if(solid==4){ if(*st!=2){ u32 *w=(u32*)e; for(k=8;k;k--,w+=LINE/4)w[0]=w[RB/4]=w[RB/2]=w[RB*3/4]=0xffffffff; } }
      else for(k=0;k<8;k++,e+=LINE){ u8 *m=(u8*)ma+k; u32 w=(u32)(u16)(m[0]<<8|m[8])<<16|(u16)(m[16]<<8|m[24]); *(u32*)e=*(u32*)(e+RB)=*(u32*)(e+RB*2)=*(u32*)(e+RB*3)=w; } }
    *st=blank==4?1:msk&&solid==4?2:0;
  }
}
static void damage(u8 b,u32 off,u16 w,u16 h){ Rect *r; if(ndmg[b]>=400){dmgfull[b]=1;return;} r=dmg[b]+ndmg[b]++; r->off=off>>1; r->w=w; r->h=h; }
extern u32 first_diff(u32 *a,u32 *b,u32 n);
static void damage3(u32 off,u16 w,u16 h){ damage(0,off,w,h); damage(1,off,w,h); damage(2,off,w,h); }
static u16 map_row(u8 pf){ return ypos[pf]>>3; }
static void sky_poison(void);
static void blit_copy(u32 s,u32 d,u16 w,u16 h);
/* copy a column range of all the lines of a ring (1024 rows are more than some blitters take) */
static void copy_ring(u32 s,u32 d,u16 w){ blit_copy(s,d,w,RING*2); blit_copy(s+RING/2*LINE,d+RING/2*LINE,w,RING*2); }
static void damage_rows(u16 r,u16 n,u16 c,u16 w){                     /* n map rows from r on */
  r&=ROWS-1; if(r+n>ROWS){ damage3(c,w,(r+n-ROWS)*32); n=ROWS-r; } damage3((u32)r*8*LINE+c,w,n*32); }
/* Only the visible window of each buffer is valid: columns that leave it are forgotten, and when the scroll position wraps
   around (512 pixels) the blitter moves the window to its other place. */
static s16 at[3];
static __attribute__((noinline,optimize("Os"))) void window(u8 pf,u8 fresh){
  s16 p=(psx[pf]>>3)&~1,o=at[pf],c,e; u16 r,i; if(fresh){ u8 *q=&QST(pf,0,0); u16 z=ROWS*28; while(z--)*q++=0; pst_clear(pf); } at[pf]=p; if(fresh||p==o)return;
  if(p-o>32||o-p>32){ blit_wait(); u32 s=p>o?0:64,d=64-s; u16 k; for(k=0;k<2;k++){ u32 b=k?(pf==1?MIDM:FARM):(pf==2?FARP:pf?BACKP:CLEAN); if(k&&!(pf==1?masks:pf==2&&sky))break; copy_ring(b+s,b+d,24); }
    { u8 *q=&QST(pf,0,0); u16 z=ROWS*28; while(z--)*q++=0; }
    if(!pf)dmgfull[0]=dmgfull[1]=dmgfull[2]=1; else for(sdirty=CHANGED,r=0;r<ROWS;r++){ u32 *z=(u32*)(pst[pf][r]+(s>>1)),*y=(u32*)(pst[pf][r]+(d>>1)); for(i=0;i<6;i++)*y++=*z++; }
    o+=p>o?64:-64; }
  if(p>o){ c=o; e=p; } else { c=p+38; e=o+38; }
  for(;c<e;c++) for(i=0;i<npfl[pf];i++){ u16 l=pfl[pf][i],*v=lmap[l]+(c&63),*q=SHADOW+((u32)l<<11)+(c&63); for(r=0;r<ROWS;r++,q+=64)if(rowmap[pf][r]!=255)*q=~v[(u16)rowmap[pf][r]*64]; }
}
extern void scan_rows(u16 *v,u16 *s,u32 my,u32 rows,u32 c,u8 *flags);      /* s: a ring of ROWS */
static void whole_row(u8 pf,u16 r,u16 left,u16 m){                    /* the window of one row, and note it as drawn */
  u16 c=left,e=left+38,i,tx=left&63;
  rowmap[pf][r]=m;
  if(pf!=2||!(fardy&7)){ if(c&2){ draw_cells(pf,c,r,m,2); c+=2; } draw_row(pf,c,(e-c)>>2,r,m); c+=(e-c)&~3; if(c<e)draw_cells(pf,c,r,m,2); }
  else while(c<e){ u16 n=!(c&2)&&c+4<=e?4:2; draw_cells(pf,c,r,m,n); c+=n; }
  for(i=0;i<npfl[pf];i++){ u32 *a=(u32*)(lmap[pfl[pf][i]]+m*64),*z=(u32*)(SHADOW+SHROW(pfl[pf][i],m)); u16 k,x=tx>>1;
    for(k=19;k;k--){ z[x]=a[x]; x=(x+1)&31; } for(k=13;k;k--){ z[x]=~a[x]; x=(x+1)&31; } }
}
extern void mark_row(u32 *a,u32 *s,u8 *mark,u32 x);                       /* 19 pairs of cells from pair x: mark[k*30]=1 where they differ */
static void update_cells(u8 pf){
  static u8 mark[21][30]; u8 rows[29],nr=fine[pf]?29:28; u16 left=(psx[pf]>>3)&~1,tx=left&63,my=map_row(pf),r,i,lo=99,hi=0,nw=0;
  if(full[pf]){ full[pf]=0; for(r=0;r<ROWS;r++)rowmap[pf][r]=255; }
  { u8 *rm=rowmap[pf]; u16 m=my; for(r=0;r<nr;r++,m=m+1&63) if(rm[m&(ROWS-1)]!=m){ u16 r1=r; for(;r<nr&&rowmap[pf][my+r&(ROWS-1)]!=(my+r&63);r++,nw++)whole_row(pf,my+r&(ROWS-1),left,my+r&63);
    if(!pf)damage_rows(my+r1,r-r1,left,19); m=my+r; } }
  if(nw==nr)return;
  for(r=0;r<nr;r++)rows[r]=0;
  for(i=0;i<npfl[pf];i++){ u16 l=pfl[pf][i]; scan_rows(lmap[l],SHADOW+((u32)l<<11),my,nr,tx,rows); }
  for(r=0;r<nr;r++) if(rows[r]){ if(lo==99)lo=r; hi=r;
    for(i=0;i<npfl[pf];i++){ u16 l=pfl[pf][i]; u32 *a=(u32*)(lmap[l]+(my+r&63)*64),*s=(u32*)(SHADOW+SHROW(l,my+r)); mark_row(a,s,mark[0]+r,tx>>1); } }
  if(lo==99)return;
  for(i=0;i<19;i++){ s16 st=-1; u16 c=left+i*2; for(r=lo;r<=hi+1;r++){ u8 was; u16 m=my+r&63,q=m&(ROWS-1);
      if(r<=hi&&(was=mark[i][r])){ mark[i][r]=0; if(!(c&2)&&mark[i+1][r]){ mark[i+1][r]=2; draw_cells(pf,c,q,m,4); } else if(was!=2)draw_cells(pf,c,q,m,2); if(st<0)st=r; }
      else if(st>=0){ if(!pf)damage_rows(my+st,r-st,c,1); st=-1; } } }
}
static void poison(u8 pf){ u16 r; for(r=0;r<ROWS;r++)rowmap[pf][r]=255; if(pf)cdirty[0]=cdirty[1]=cdirty[2]=CHANGED; }
static void poison_band(u16 q){                                       /* everything drawn with the colours of a slot */
  u16 b=q&(BANDS-1),r; if(q<BANDS){ rowmap[0][b*2]=rowmap[0][b*2+1]=255; return; }
  if(sky)sky_poison(); if(flat){ poison(1); poison(2); return; }
  rowmap[1][b*2]=rowmap[1][b*2+1]=255;
  if(npfl[2])for(r=0;r<ROWS;r++) if(rowmap[2][r]!=255){ u16 l=rowmap[2][r]*8-fardy; if((l>>4&(BANDS-1))==b||((l+7)>>4&(BANDS-1))==b)rowmap[2][r]=255; }
}

/* ---------- blitter ---------- */
/* Blits are queued: the interrupt at the end of one starts the next, so the CPU goes on meanwhile. The picture is shown
   once the queue is empty, or the next one has seen it empty: blit_wait must come before the first blit of a picture.
   Otherwise only code that touches what a queued blit uses must call it. */
typedef struct { u16 con0,con1,cm,bm,am,dm; u32 c,b,a,d; u16 size,lwm; } Blit;      /* lwm: BLTALWM */
static u16 lwm=0xffff;
#define BLITQ F(0x9cc000)                                                /* 256 entries of 32 bytes; also in start.S */
volatile u16 blq_head,blq_tail; volatile u8 blq_on;
void __attribute__((noinline)) blit_wait(void){ while(blq_on); flip_ready=1; }   /* what waits to be shown is complete */
static __attribute__((noinline)) void blit(u16 con0,u16 con1,u32 a,s16 am,u32 bb,s16 bm,u32 c,s16 cm,u32 d,s16 dm,u16 size){
  u16 n=(blq_head+32)&0x1fff; Blit *e; while(n==blq_tail);
  e=(Blit*)(BLITQ+(u32)blq_head); e->con0=con0; e->con1=con1; e->cm=cm; e->bm=bm; e->am=am; e->dm=dm; e->c=c; e->b=bb; e->a=a; e->d=d; e->size=size; e->lwm=lwm;
  __asm__ volatile("move.w #0x2300,%%sr":::"cc","memory");
  if(blq_on)blq_head=n;
  else { blq_on=1; CUSTL(0x40)=*(u32*)&e->con0; CUSTL(0x60)=*(u32*)&e->cm; CUSTL(0x64)=*(u32*)&e->am; CUSTL(0x48)=c; CUSTL(0x4c)=bb; CUSTL(0x50)=a; CUSTL(0x54)=d; CUST(0x46)=lwm; CUST(0x58)=size; }
  __asm__ volatile("move.w #0x2000,%%sr":::"cc","memory");
}
static void blit_copy(u32 s,u32 d,u16 w,u16 h){ blit(0x09f0,0,s,RB-w*2,0,0,0,0,d,RB-w*2,h<<6|w); }
static void blit_bob(u32 img,u32 mask,u32 d,u16 w,u16 h,u16 sh,s16 mod){ blit(0x0fca|sh<<12,sh<<12,mask,mod,img,mod,d,RB-w*2,d,RB-w*2,h<<6|w); }
static u8 covered(s16 r,s16 c){                                       /* are these 4 cells of the fixed layer behind solid tiles? */
  s16 g,i,k; u8 *cls=CLS; for(g=0;g<3;g++) if(npfl[g]){ u16 px=psx[g]+c*8,y=ypos[g]+r*8,y1=(y+7)>>3&63,n=px&7?5:4,x0=px>>3; y=y>>3&63;
    for(i=npfl[g]-1;i>=0;i--){ u16 *m=lmap[pfl[g][i]],*a=m+y*64,*b=m+y1*64; for(k=n-1;k>=0;k--){ u16 x=(x0+k)&63; if(cls[a[x]]!=1||cls[b[x]]!=1)break; } if(k<0)return 1; } }
  return 0;
}
static void sky_cells(void){                                          /* draw changed cells of the fixed layer, 4 at a time; hidden ones when there is time */
  u16 *v=VRAM+0x4008,*h=skyshadow,r,c,k,y,bank=TCTL[28]&7,spare=vmove?0:6;
  for(r=0;r<28;r++,v+=36,h+=36) for(c=0;c<36;c+=4) if(*(u32*)(v+c)!=*(u32*)(h+c)||*(u32*)(v+c+2)!=*(u32*)(h+c+2)){
    u32 px[4][8],*b[4],m; u16 l=ypos[1]+r*8,q=BANDS+(l>>4&backm),q2=BANDS+((l+7)>>4&backm),cut=16-(l&15); if(!newset&&covered(r,c)){ if(!spare)continue; spare--; }
    m=1UL<<(l>>3&(ROWS-1)); if(l&7)m|=1UL<<((l>>3)+1&(ROWS-1)); held=b; cdirty[0]|=m; cdirty[1]|=m; cdirty[2]|=m;
    for(k=0;k<4;k++){ u16 t=h[c+k]=v[c+k]; u8 cl=CLS[t]; nheld=k; if(!cl)b[k]=(u32*)no_tile; else if(cl==1&&q==q2)b[k]=tile_raw(q,t,bank); else { b[k]=px[k]; for(y=0;y<8;y++)px[k][y]=0; tile_planes(q,t,bank,px[k],cl);
        if(q!=q2){ u32 e[8]; for(y=0;y<8;y++)e[y]=0; tile_planes(q2,t,bank,e,cl); for(y=cut;y<8;y++)px[k][y]=e[y]; } } }
    nheld=0; put_cells(b,(u8*)SKYP+(u32)r*8*SKB*4+8+c,8,SKB); }
}
static void sky_poison(void){ u16 *v=VRAM+0x4008,*h=skyshadow,k=28*36; while(k--)*h++=~*v++; }
/* Fixed + far + middle layers -> back playfield. Every 16 pixels only what shows is brought in: a set of 1 fixed, 2 far,
   4 middle layer, drawn in this order; a wider set gives the same picture, so short pieces join their neighbours. */
static const u8 setcost[8]={0,2,2,6,2,4,4,10},setblits[8]={0,1,1,2,1,1,1,3};     /* clocks per word */
typedef struct { u8 op,x,n; } Span;
static u8 join(Span *z,u8 k,u16 oh){                                   /* oh: clocks lost per blit, for each line of the piece */
  u8 i,o=1; for(i=1;i<k;i++){ Span *a=z+o-1,*b=z+i; u8 u=a->op|b->op;
    if((s16)(setcost[u]*(a->n+b->n)-setcost[a->op]*a->n-setcost[b->op]*b->n)<=(s16)((setblits[a->op]+setblits[b->op]-setblits[u])*oh)){ a->op=u; a->n+=b->n; } else z[o++]=*b; }
  return o;
}
static __attribute__((noinline)) void merge_back(u8 b){               /* rows of the ring that show; r counts from the top of the screen */
  static u16 last[3][3]; static u32 ops[ROWS][5]; u16 org=((psx[1]-32+((32-psx[1])&31))&~31)-32,far=psx[2]-psx[1]+org,sk=64+org-psx[1],key=sky?psx[1]:psx[1]>>4;
  u16 fs=-far&15,ks=-sk&15,w0=(psx[1]-org)>>4,nw=w0>3?18:19,r,n,i,my=map_row(1),nr=fine[1]?29:28; u8 moved,f2=(fardy&7)!=0; u32 dirty;
  u32 mid=BACKP+w0*2+(org>>3),mms=MIDM+w0*2+(org>>3),fo=(((far+fs)>>4)+w0)*2,so=(((sk+ks)>>4)+w0)*2;
#define RR(r) (my+(r)&(ROWS-1))
#define DIRTY(r) (dirty>>RR(r)&1)
  if(!masks)far=org;                                                  /* a new origin moves everything */
  if(sky)sky_cells();
  moved=last[b][1]!=key||(sky&&last[b][2]!=ypos[1]); last[b][2]=ypos[1]; if(moved||last[b][0]!=far)cdirty[b]=CHANGED; dirty=cdirty[b]; last[b][0]=far; last[b][1]=key; if(!dirty)return;
  { static u16 was[2]; u16 k0=psx[1]>>4|(u16)(sky!=0)<<15,k1=sky?fo>>1|(u16)f2<<14|(u16)(fs!=0)<<15:0; if(was[0]!=k0||was[1]!=k1){ was[0]=k0; was[1]=k1; sdirty=CHANGED; } }
  for(i=0;i<nr;i++) if(sdirty>>(r=RR(i))&1){                          /* what each piece needs */
    u16 fr=(my+i)*8+fardy>>3,r2=fr&(ROWS-1),r3=fr+1&(ROWS-1),x=fo>>1; u32 *o=ops[r],*m=(u32*)(pst[1][r]+(psx[1]>>4)),*f=(u32*)(pst[2][r2]+x),*g=(u32*)(pst[2][r3]+x); u16 j;
    if(!masks)for(j=0;j<5;j++)o[j]=0x04040404;
    else for(j=0;j<5;j++,m++,f++,g++){ u32 a=*m,z=0x02020202,base;
      if(sky){ z=*f; if(fs)z&=*(u32*)((u8*)f-1); if(f2){ z&=*g; if(fs)z&=*(u32*)((u8*)g-1); } }
      base=~a>>1&0x01010101; o[j]=(~a&0x01010101)<<2|(base&~z)<<1|(base&~(z>>1)); }
    o[4]&=0xffffff00; sdirty&=~(1UL<<r); cdirty[0]|=1UL<<r; cdirty[1]|=1UL<<r; cdirty[2]|=1UL<<r; }
  for(r=0;r<nr;r+=n){ Span sp[20]; u16 r0=RR(r); u8 k=0,*o=(u8*)ops[r0]; s16 sy=(my+r)*8-ypos[1]; u16 l=r0*8,fl=(u16)((my+r)*8+fardy)&(RING-1),left; n=1; if(!DIRTY(r))continue;
    while(r+n<nr&&r0+n<ROWS&&DIRTY(r+n)){ u32 *p=ops[r0],*q=ops[r0+n]; if(p[0]!=q[0]||p[1]!=q[1]||p[2]!=q[2]||p[3]!=q[3]||p[4]!=q[4])break; n++; }
    for(i=0;i<n;i++)cdirty[b]&=~(1UL<<(r0+i));
    for(i=0;i<nw;){ u16 j=i+1; while(j<nw&&o[j]==o[i])j++; sp[k].op=o[i]; sp[k].x=i; sp[k++].n=j-i; i=j; }
    { static const u8 ohs[4]={0,8,4,3}; u8 oh=n<4?ohs[n]:n<9?2:1,q; do{ q=k; k=join(sp,k,oh); }while(k<q); }
    for(left=n*8;left;){ u16 nl=left,kk=k; u32 y=(u32)l*LINE,fy=(u32)fl*LINE-y,dst=COMP(b)+(u32)l*176+w0*2,skl=(s32)sy*SKB*4; if(npfl[2]&&fl+nl>RING)nl=RING-fl;      /* the far part starts again */
    while(kk--){                                                      /* right to left: a shifted piece spoils the word before it, which comes next */
      u16 x=sp[kk].x*2,w=sp[kk].n,op=sp[kk].op,h=(nl*4)<<6; u32 d=dst+x;
      if(op&1){ u16 e=ks?1:0,ww=w+e; u32 a=SKYP+skl+so+x-e*2;
        if(op==5){ blit(0x0fac,ks<<12,mms+y+x-e*2,RB-ww*2,a,SKB-ww*2,mid+y+x-e*2,RB-ww*2,d-e*2,44-ww*2,h|ww); continue; }
        blit(0x09f0|ks<<12,0,a,SKB-ww*2,0,0,0,0,d-e*2,44-ww*2,h|ww); }
      if(op&2){ u16 e=fs?1:0,ww=w+e; u32 a=y+fy+fo+x-e*2;
        if(op==6){ blit(0x0fac,fs<<12,mms+y+x-e*2,RB-ww*2,FARP+a,RB-ww*2,mid+y+x-e*2,RB-ww*2,d-e*2,44-ww*2,h|ww); continue; }
        if(op&1)blit(0x0fca|fs<<12,fs<<12,FARM+a,RB-ww*2,FARP+a,RB-ww*2,d-e*2,44-ww*2,d-e*2,44-ww*2,h|ww);
        else blit(0x09f0|fs<<12,0,FARP+a,RB-ww*2,0,0,0,0,d-e*2,44-ww*2,h|ww); }
      if(op==4)blit(0x09f0,0,mid+y+x,RB-w*2,0,0,0,0,d,44-w*2,h|w);
      else if(op&4)blit(0x0fca,0,mms+y+x,RB-w*2,mid+y+x,RB-w*2,d,44-w*2,d,44-w*2,h|w); }
    left-=nl; l+=nl; sy+=nl; fl=fl+nl&(RING-1); } }
#undef DIRTY
#undef RR
}
#ifdef CHECK                                                           /* bench only: compare with the plain way, visible pixels */
u32 chk[4];                                                           /* pictures, wrong ones, wrong words, last wrong row/word */
static u16 wd(u32 a,u32 bit){ return *(u32*)(a+(bit>>4)*2)<<(bit&15)>>16; }
void *memcpy(void *d,const void *s,unsigned long n){ u8 *a=d; const u8 *b=s; while(n--)*a++=*b++; return d; }      /* this build only fits with -Os, which calls it */
static void check(u8 b){
  u16 org=((psx[1]-32+((32-psx[1])&31))&~31)-32,far=psx[2]-psx[1]+org,sk=64+org-psx[1],y,p,x,w0=psx[1]-org; u32 bad=0; blit_wait();
  for(y=0;y<224;y++)for(p=0;p<4;p++)for(x=0;x<18;x++){ u32 X=w0+x*16; u16 v=0,m,yb=ypos[1]+y&(RING-1); u32 l=((u32)yb*4+p)*RB,lf=((u32)(ypos[1]+y+fardy&(RING-1))*4+p)*RB;
    if(sky)v=wd(SKYP+((u32)y*4+p)*SKB,sk+X);
    if(npfl[2]){ m=sky?wd(FARM+lf,far+X):0xffff; v=(v&~m)|(wd(FARP+lf,far+X)&m); }
    if(npfl[1]||!masks){ m=!masks?0xffff:wd(MIDM+l,org+X); v=(v&~m)|(wd(BACKP+l,org+X)&m); }
    if(v!=wd(COMP(b)+((u32)yb*4+p)*44,X)){ bad++; chk[3]=(u32)y<<16|p<<8|x; } }
  chk[0]++; if(bad){ chk[1]++; chk[2]+=bad; }
}
#endif
static __attribute__((noinline)) void restore(u8 b){
  Rect *r=dmg[b]; u16 n=ndmg[b];
  if(dmgfull[b]){ copy_ring(CLEAN+at[0],BUF(b)+at[0],19); dmgfull[b]=0; } else for(;n;n--,r++){ u32 o=(u32)r->off*2; blit_copy(CLEAN+o,BUF(b)+o,r->w,r->h); }
  ndmg[b]=0;
}

/* ---------- objects ---------- */
typedef struct { s16 x,y; u8 W,H,pri,hw; u16 a,b; u8 bank,ch; u32 sum; } Obj;      /* hw 2: 64x64 block of the rotation plane */
static Obj obj[164]; static u16 nobj; static u8 roz_native;
static s16 roza0,roza1;                                                /* columns of the plane in use */
static u8 sheet,sheeton,rozpri; static s16 rozu,rozv;                    /* plane pixel at the top left of the screen */
/* Big explosions cover the picture every other frame with blocks of one colour (codes 10a0-10bc) that fades: the eye
   sees a mixture. Here the palettes are mixed half and half with that colour, which looks the same at any speed.
   flashp: its pen, 0 when there is none. The pens of the status text stay as they are. */
#define SOLID(e) (((e)[1]&0x3fe0)==0x10a0&&(e)[0]&0x200&&(e)[3]>>10>47)
static u16 flashp,oflash,flashnew,flashage; static u32 flashc;
static void flash_scan(void){                                         /* every game frame, drawn or not; there are about 20 in a row */
  u16 *e=SPRAM+(GFXCTL&15)*512+28,i; if(flashage<100)flashage++;
  for(i=0;i<16;i++,e+=32) if(SOLID(e)){ flashnew=(e[3]>>4&15)<<8|(64+(e[1]>>2&7)); flashage=0; return; }
}
#define MIX(c) ((((c)>>1)&0x7f7f7f)+flashc)
static __attribute__((noinline)) void collect(void){
  u16 *e=SPRAM+(GFXCTL&15)*512,i; Obj *o=obj; nobj=0; oflash=flashp; flashp=flashage<4?flashnew:0; if(flashp)flashc=rgb_at(flashp)>>1&0x7f7f7f;
  for(i=0;i<128;i++,e+=4){ u16 a=e[0],c3=e[3],hh=a>>10,ww=c3>>10; s16 W,H;
    if(!hh||!ww)continue;
    o->y=(s16)(0x1ff-(a&0x1ff))-0x4e; o->x=(s16)(e[2]&0x7ff)-0x49; if(o->x>1024)o->x-=2048;
    if(SOLID(e))continue;
    W=a&0x200?ww+1:(ww+1)>>1; H=hh+1; if(W==33)W=32; if(H==33)H=32; if(W==17)W=16; if(H==17)H=16;
    if(o->y+H>512)o->y-=512; if(o->y>=224||o->y+H<=0||o->x>=288||o->x+W<=0)continue;
    o->W=W; o->H=H; o->pri=c3&7; o->a=a&0x200; o->b=e[1]; o->bank=c3>>4&15; o->hw=(W==H&&W==(a&0x200?32:16)); o++; nobj++; }
  sheet=0;
  if(roz_native){ s16 u=((s32)ROZCTL[4]<<12>>16)+38,v=(s32)ROZCTL[5]<<12>>16,x,y; u8 pr=GFXCTL>>12&7; rozu=u; rozv=v; rozpri=pr; for(i=0;i<npfl[0]&&(TCTL[16+pfl[0][i]]&7)<=pr;i++); if(i==npfl[0]){ sheet=1; return; } }
  if(roz_native){ s16 u=rozu,v=rozv,x,y; u8 pr=rozpri,wrap=((u16*)ROZCTL)[7]==0x4400;   /* unscaled: 1 plane pixel = 1 pixel */
    for(y=-(v&63);y<224;y+=64) for(x=-(u&63);x<288;x+=64){ s16 mx=(s16)(u+x)>>6,my=(s16)(v+y)>>6; u16 used=0,*m; u32 sum=0,*z; if(nobj>=164)return; if(wrap){ mx&=31;my&=31; } else if(mx<0||my<0||mx>31||my>31)continue;
      m=ROZRAM+my*2048+mx*8; for(i=0;i<8&&!used;i++,m+=248){ u16 j,c=0xffff; for(j=0;j<8;j++,m++) if(*m!=c){ c=*m; if(!roz_blank[c&0x1fff]){used=1;break;} } if(used)break; }
      if(!used)continue; z=(u32*)(ROZRAM+my*2048+mx*8); for(i=8;i;i--,z+=124){ u16 j; for(j=4;j;j--)sum=(sum<<5|sum>>27)+*z++; }      /* blocks are kept by what they show: wheels turn */
      o->x=x; o->y=y; o->W=o->H=64; o->pri=pr; o->a=0; o->sum=sum; o->b=my<<5|mx; o->bank=(GFXCTL>>8&15)|0x10; o->hw=2; o++; nobj++; } }
}
static inline u8 *objsrc(Obj *o){ u8 *g=OBJ+((u32)(o->b>>2&0x7ff)<<10); if(!o->a)g+=(o->b&2?512:0)+(o->b&1?16:0); return g; }

/* hardware sprites: objects are packed into 64-pixel blocks on 4 attached channels */
typedef struct { s16 x0,x1,y0,y1; u8 ch,n; u8 o[24]; } Block;
static Block blk[16]; static u16 nblk;
static u8 cand[164],ncand;
static u8 room(Block *me,u8 ch,s16 y0,s16 y1){ u16 i; for(i=0;i<nblk;i++) if(blk+i!=me&&blk[i].ch==ch&&y0<=blk[i].y1&&y1>=blk[i].y0)return 0; return 1; }
static __attribute__((noinline,optimize("Os"))) void pack(void){
  u16 i,j; nblk=0;
  for(i=0;i<nobj;i++){ Obj *o=obj+i; s16 x0=o->x,x1=x0+o->W,y0=o->y<0?0:o->y,y1=o->y+o->H>224?224:o->y+o->H; if(o->hw!=1)continue;
    for(j=0;j<nblk;j++){ Block *k=blk+j; s16 a=x0<k->x0?x0:k->x0,b=x1>k->x1?x1:k->x1,c=y0<k->y0?y0:k->y0,d=y1>k->y1?y1:k->y1;
      if(b-a<=64&&y0<=k->y1+8&&y1>=k->y0-8&&k->n<24&&room(k,k->ch,c,d)){ k->x0=a;k->x1=b;k->y0=c;k->y1=d;k->o[k->n++]=i; break; } }
    if(j<nblk)continue;
    { s16 ch=3; for(;ch>=0;ch--) if(nblk<16&&room(0,ch,y0,y1))break; if(ch<0){ o->hw=0; continue; }
      { Block *k=blk+nblk++; k->x0=x0;k->x1=x1;k->y0=y0;k->y1=y1;k->ch=ch;k->n=1;k->o[0]=i; } } }
  { u8 top=0,rear[16]; ncand=0;                                       /* which objects may have to hide others: see over() */
    for(i=0;i<nblk;i++){ Block *k=blk+i,*l=blk; rear[i]=0; for(j=0;j<k->n;j++)obj[k->o[j]].ch=k->ch<<4|i; for(j=nblk;j;j--,l++) if(l->ch<k->ch&&l->x0<k->x1&&l->x1>k->x0&&l->y0<k->y1&&l->y1>k->y0){ rear[i]=1; break; } }
    for(i=0;i<nobj;i++){ Obj *o=obj+i; if(o->hw==2)continue; if(o->pri<top||!o->hw||rear[o->ch&15])cand[ncand++]=i; if(o->pri>top)top=o->pri; } }
}
/* converted objects, two ways: slots 256.. (sets below HWB) and all the notes lie in the CPU renderer's lists, unused in this mode */
#define HWB 165
#define HWSLOT(n) ((u32*)((n)<256?HWCACHE+(u32)(n)*640:F(0x9d6400)+(u32)((n)-256)*640))
#define hwtag  ((u32*)F(0x9f3000))
#define hwtver ((u16*)F(0x9f3700))
#define hwlast ((u8*)F(0x9f3c00))                                         /* way used last */
extern u32 hw_strip(u8 *s,u32 *t,u8 *q,s32 step,u32 rows,u32 flip);
static __attribute__((noinline)) u32 *hw_image(Obj *o){                                         /* rows of mask,p0,p1,p2,p3 */
  u32 tag=(u32)o->b<<8|(o->a?0x10:0)|o->bank; u16 h=(o->b>>2^o->b<<5&0xe0^o->b>>13^o->bank<<4)&255,n=h; u32 *im; u16 z=o->a?32:16; u8 *g;
  if(hwtag[h]==tag&&hwtver[h]==hwver){ hwlast[h]=0; return HWSLOT(h); }
  if(h<HWB){ if(hwtag[h+256]==tag&&hwtver[h+256]==hwver){ hwlast[h]=1; return HWSLOT(h+256); }
    if(hwtver[h]==hwver&&(hwtver[h+256]!=hwver||!hwlast[h]))n=h+256; hwlast[h]=n!=h; }
  hwtag[n]=tag; hwtver[n]=hwver; g=objsrc(o); im=HWSLOT(n);
  { u32 *t=HWT+(o->bank<<8); u16 fl=o->b&0x4000,i,x,w=z>>3; u8 b15=o->bank==15; s16 step=32; t[255]=0; if(b15)t[254]=0;
    if(o->b&0x8000){ g+=(z-1)*32; step=-32; }
    if(w==2)fill8(im,0,10);
    for(i=0;i<w;i++){ u8 *s=g+(fl?z-8-i*8:i*8),*q=(u8*)im+i; u16 rows=z;
      while((x=hw_strip(s,t,q,step,rows,fl))){ s+=(s16)(rows-x)*step; q+=(rows-x)*20; rows=x;      /* pens without a colour */
        for(x=0;x<8;x++){ u8 c=s[x]; if(t[c]==NOPEN)map_pen(QHW,o->bank<<8|c); } } } }
  return im;
}
static u8 hudused[28];
static u8 roz_class(u16 code);
extern u32 cut_row(u16 *p,u16 *end,u32 n,u32 *q,u8 *shapes,u32 rows,s32 x);
static __attribute__((noinline)) u8 cut_map(Obj *o,u32 *cut,u8 any,u16 *map,u8 fixed,s16 sx,s16 sy){                    /* one layer; sx,sy: its pixel at the object's corner */
  s16 r=sy>>3,c0=sx>>3,c1=(sx+o->W-1)>>3,y=r*8-sy; if(fixed){ if(c0<0)c0=0; if(c1>35)c1=35; if(c1<c0)return any; }
  for(;y<o->H;r++,y+=8){ u16 *p,*end; s16 a=y<0?0:y,e=y+8>o->H?o->H:y+8; if(fixed){ if(r<0||r>27||(fixed==2&&!hudused[r]))continue; p=map+r*36+c0; end=0; } else { end=map+(r&63)*64; p=end+(c0&63); end+=64; }
    if(cut_row(p,end,c1-c0+1,cut+a,SHA+a-y,e-a,24+sx-c0*8))any=1; }
  return any;
}
/* What everything of a higher priority hides of an object: a long per row. from 0: all, for the hardware sprites, that are in
   front of both playfields. from 1: only the back playfield; for blitter objects the front one is seen to by hidden() and
   by the order of drawing. */
static __attribute__((noinline)) u8 behind(Obj *o,u32 *cut,u8 from){
  u16 i,k,g; u8 any=0; s16 r,c; fill8(cut,0,4);
  for(g=from;g<3;g++) for(i=0;i<npfl[g];i++){ u16 l=pfl[g][i]; if((TCTL[16+l]&7)>o->pri)any=cut_map(o,cut,any,lmap[l],0,psx[g]+o->x,ypos[g]+o->y); }
  if((TCTL[20]&7)>o->pri)any=cut_map(o,cut,any,VRAM+0x4008,1,o->x,o->y);
  if(from)return any;
  if((TCTL[21]&7)>o->pri)any=cut_map(o,cut,any,VRAM+0x4408,2,o->x,o->y);
  if(roz_native&&rozpri>o->pri){ u8 wrap=((u16*)ROZCTL)[7]==0x4400; s16 u=rozu+o->x,v=rozv+o->y;        /* and the plane (the truck) */
    for(r=v>>3;r<=(v+o->H-1)>>3;r++){ u16 *row=ROZRAM+(u32)(r&255)*256; if(!wrap&&(r<0||r>255))continue;
      for(c=u>>3;c<=(u+o->W-1)>>3;c++){ u16 code; u8 z,*g; s16 rx=c*8-u,a=r*8-v,e=a+8; u32 *q; if(!wrap&&(c<0||c>255))continue; code=row[c&255]&0x1fff; z=roz_class(code); if(!z)continue;
        any=1; g=ROZ+((u32)code<<6); if(a<0){ g-=a*8; a=0; } if(e>o->H)e=o->H; q=cut+a;
        for(;a<e;a++,g+=8){ u32 w; if(z==2)w=0xff000000UL; else for(w=0,k=0;k<8;k++) if(g[k]!=255)w|=0x80000000UL>>k; *q++|=rx>=0?w>>rx:w<<-rx; } } } }
  return any;
}
/* The last object of the list wins, wherever its priority puts it: one that is hidden itself still hides those before it.
   Adds what those after object i hide of the part o of it and is not seen to by the order of drawing. */
static __attribute__((noinline)) u8 over(Obj *o,u16 i,u32 *cut,u8 any){
  u16 k,y; for(k=0;k<ncand;k++){ Obj *p=obj+cand[k]; s16 dx,dy,y0,y1; if(cand[k]<=i)continue; dx=p->x-o->x; dy=p->y-o->y; if(dx>=o->W||dx+p->W<=0||dy>=o->H||dy+p->H<=0)continue;
    if(p->pri>=o->pri&&(o->hw!=1||(p->hw==1&&p->ch>>4<=o->ch>>4)))continue;
    if(!any){ any=1; for(y=0;y<32;y++)cut[y]=0; }
    y0=dy<0?0:dy; y1=dy+p->H>o->H?o->H:dy+p->H;
    if(p->hw){ u32 *im=hw_image(p)+(y0-dy)*5; for(;y0<y1;y0++,im+=5)cut[y0]|=dx>=0?*im>>dx:*im<<-dx; }
    else { u8 *g=objsrc(p),z=p->a?32:16,e=p->bank==15?254:255; u32 sx=((u32)z<<16)/p->W+1,sy=((u32)z<<16)/p->H+1; s16 x0=dx<0?0:dx,x1=dx+p->W>o->W?o->W:dx+p->W;
      for(;y0<y1;y0++){ u16 q=(u16)(y0-dy)*sy>>16; u8 *t; u32 a=(u16)(x0-dx)*sx,w=0,m=0x80000000UL>>x0; s16 x; if(p->b&0x8000)q=z-1-q; t=g+q*32;
        for(x=x0;x<x1;x++,a+=sx,m>>=1){ u16 h=a>>16; if(p->b&0x4000)h=z-1-h; if(t[h]<e)w|=m; } cut[y0]|=w; } } }
  return any;
}
static u32 *cut_image(u32 *im,u32 *cut,u16 rows){
  static u32 t[160]; u32 *q=t; for(;rows;rows--){ u32 w=~*cut++; *q++=*im++&w; *q++=*im++&w; *q++=*im++&w; *q++=*im++&w; *q++=*im++&w; } return t;
}
extern void compose(u32 *dst,u32 *im,u32 rows,u32 dx);                /* 64-pixel rows of 4 planes */
extern void compose_or(u32 *dst,u32 *im,u32 rows,u32 dx,u32 *cut);
extern void split8(u32 *s,u32 *d,u32 *e,u32 rows);
#define SIG(b,c,n) ((u32*)((b)<2?F(0x9d0000):F(0x9f0100)-2*64*46*4)+(((b)*4+(c))*16+(n))*46)            /* what each block of a sprite list holds: 46 longs */
#define CUTS ((u32*)F(0x9d5c00))                                         /* 16 objects of 32 rows */
static __attribute__((noinline)) void hw_sprites(u8 b){
  u32 *cb=(u32*)F(0x9a0000); u16 i,j,c; u8 order[16];
  for(i=0;i<nblk;i++){ for(j=i;j&&blk[order[j-1]].y0>blk[i].y0;j--)order[j]=order[j-1]; order[j]=i; }
  for(c=0;c<4;c++){ u32 *e0=(u32*)SPRP(b,c*2),*e=e0,*d=(u32*)SPRP(b,c*2+1); u16 seq=0;
    for(i=0;i<nblk;i++){ Block *k=blk+order[i]; u16 h=k->y1-k->y0,ncut=0; u32 pos,ctl,*sg; u8 cutn[24],same; if(k->ch!=c)continue;
      sg=SIG(b,c,seq); seq++; same=k->n<=21;
      if(same){ u32 *q=sg,v=(u32)h<<16|(u16)((u8*)e-(u8*)e0); if(q[0]!=v){ q[0]=v; same=0; } v=(u32)hwver<<16|k->n; if(q[1]!=v){ q[1]=v; same=0; } q+=2;
        for(j=0;j<k->n;j++,q+=2){ Obj *o=obj+k->o[j]; v=(u32)o->b<<16|o->bank<<8|(o->a?1:0); if(q[0]!=v){ q[0]=v; same=0; } v=(u32)(u16)(o->x-k->x0)<<16|(u16)(o->y-k->y0); if(q[1]!=v){ q[1]=v; same=0; } } }
      else sg[1]=0xffffffff;
      for(j=0;j<k->n;j++){ Obj *o=obj+k->o[j]; cutn[j]=255; u32 *ct=CUTS+(ncut<16?ncut:15)*32; if(over(o,k->o[j],ct,behind(o,ct,0))){ cutn[j]=ncut<15?ncut:15; ncut++; } }
      if(ncut>15){ same=0; sg[1]=0xffffffff; }
      else { u32 sum=0,*q=CUTS; u16 n=ncut*4; for(;n;n--){ sum=(sum<<5|sum>>27)+*q++; sum+=*q++; sum=(sum<<5|sum>>27)+*q++; sum+=*q++; sum=(sum<<5|sum>>27)+*q++; sum+=*q++; sum=(sum<<5|sum>>27)+*q++; sum+=*q++; } if(sg[45]!=sum){ sg[45]=sum; same=0; } }
      { u16 v=YTOP+k->y0,vs=YTOP+k->y1,x=0xa0+k->x0; pos=(u32)(v<<8|x>>1&255)<<16; ctl=(u32)((vs&255)<<8|0x80|(v>>8)<<2|(vs>>8)<<1|(x&1))<<16; }
      e[0]=d[0]=pos; e[1]=d[1]=0; e[2]=d[2]=ctl; e[3]=d[3]=0; e+=4; d+=4;
      if(!same&&h){ u16 v=hwver; fill8(cb,0,h);
        for(j=0;j<k->n;j++){ Obj *o=obj+k->o[j]; u32 *im=hw_image(o),*q=0,*t; s16 y=o->y,rows=o->H; u16 dx=o->x-k->x0,l,a=j<14;
          if(cutn[j]!=255){ q=CUTS+(u32)cutn[j]*32; if(ncut>15&&cutn[j]==15)over(o,k->o[j],q,behind(o,q,0)); }
          for(l=0;l<j&&a;l++){ Obj *p=obj+k->o[l]; if(p->x<o->x+o->W&&p->x+p->W>o->x&&p->y<y+rows&&p->y+p->H>y)a=0; }        /* on top of another? */
          if(q&&!a){ im=cut_image(im,q,rows); q=0; }
          if(y<0){ im-=y*5; if(q)q-=y; rows+=y; y=0; } if(y+rows>224)rows=224-y; t=cb+(y-k->y0)*8+(dx>>5);
          if(a)compose_or(t,im,rows,dx&31,q); else compose(t,im,rows,dx&31); }
        split8(cb,e,d,h); if(v!=hwver)sg[1]=0xffffffff; }
      e+=h*4; d+=h*4; }
    e[0]=e[1]=e[2]=e[3]=0; d[0]=d[1]=d[2]=d[3]=0; for(;seq<16;seq++)SIG(b,c,seq)[1]=0xffffffff; }      /* what lay further on may be overwritten */
}

/* blitter objects: planar images cached in chip RAM */
typedef struct { u32 k1,k2; u16 ver,used; u8 w; } Bob;
static Bob bobs[NSM+NLG];
#define ROZVER(i) ((u16*)F(0x9a5000)+(i)*8)                               /* and the colour versions they were drawn with */
#define ROZCODES(i) ((u16*)F(0x9a2000)+(i)*64)                           /* plane cells drawn in each large slot */
/* cells of the plane already converted, 8 rows of 4 plane bytes; a transparent pixel is 0 in all planes */
#define RZN 1024
#define rzc ((u32(*)[8])F(0x410000))
#define rztag ((u32(*)[2])F(0x418000))
static u8 same_everywhere(s16 y){ return fixpl&&fixband>>SLOT(y)&1&&fixband>>SLOT(y+7)&1; }       /* a row of cells */
static __attribute__((noinline)) void roz_conv(u16 code,u32 *d,u16 j,u16 j1,s16 y){        /* rows j..j1-1 (at least) of a cell at screen line y */
  u16 l=ypos[0]+y,q=l>>4&(BANDS-1),cut=16-(l&15),bank=planebk&7;
  if(same_everywhere(y)){ u8 *g=ROZ+((u32)code<<6); u16 k=j; u32 e; while((k=tile_conv(g,fixtab,d,SHA+((u32)code+0x2000)*8,k))<8) for(l=0;l<64;l++) if(g[l]!=255&&!fixtab[g[l]]){ u16 p=0x1000|bank<<8|g[l]; set_map(QPL,p,nearest(Q+QPL,target_rgb(p),&e)); } return; }
  for(;;){ u32 *t=TB(0,q)+(bank<<8); u16 k=j;
    while((k=tile_conv(ROZ+((u32)code<<6),t,d,SHA+((u32)code+0x2000)*8,k))<8)map_tile(q,code|0x2000,bank,t);
    if(cut>=j1)return; q=(q+1)&(BANDS-1); if(cut>j)j=cut; cut=99; }
}
#define PHASE(l) (((l)&15)>8?(l)&15:0)                                    /* a cell that lies in one band is the same anywhere in it */
static u32 *roz_cell(u16 code,s16 y,u16 ver){                   /* a cell at screen line y, from the cache */
  u16 l=ypos[0]+y,h; if(same_everywhere(y)){ l=0; ver=fixver; } h=(code^PHASE(l)<<5)&(RZN-1); u32 p=PHASE(l),t0=(u32)code<<16|p<<8|planebk|0x80;
  if(roz_blank[code])return (u32*)no_tile;
  if(rztag[h][0]!=t0||rztag[h][1]!=ver){ rztag[h][0]=t0; rztag[h][1]=ver; roz_conv(code,rzc[h],0,8,y); }
  return rzc[h];
}
static void roz_row(u16 *m,u16 *k,s16 y,s16 y0,s16 y1,u16 ver,u8 *a,u32 sz){             /* a whole row of 8 cells */
  u32 px[8][8],*b[8]; u16 c,j,j0=y<y0?y0-y:0,j1=y+8>y1?y1-y:8,last=0xffff; u8 part=j0||j1<8;
  if(j0>=j1)return;
  for(c=0;c<8;c++){ u16 code=k[c]=m[c]; code&=0x1fff; if(code==last){ b[c]=b[c-1]; continue; } last=code; b[c]=px[c]+j0;
    if(roz_blank[code])b[c]=(u32*)no_tile; else if(part)roz_conv(code,px[c],j0,j1,y); else { u32 *q=roz_cell(code,y,ver); for(j=0;j<8;j++)px[c][j]=q[j]; } }
  a+=(u32)(y+j0-y0)*40; put_cells(b,a,j1-j0,10); put_cells(b+4,a+4,j1-j0,10); a+=sz;
  for(j=0;j<j1-j0;j++){ u32 v=0,w=0; u16 p;
    for(c=0;c<4;c++){ u32 z=b[c][j]; z|=z>>16; v=v<<8|(u8)(z|z>>8); z=b[c+4][j]; z|=z>>16; w=w<<8|(u8)(z|z>>8); }
    for(p=0;p<4;p++,a+=10){ *(u32*)a=v; *(u32*)(a+4)=w; } }
}
static void roz_cells(Obj *o,u16 slot,s16 y0,s16 y1,u8 all){           /* (re)draw the rows of a plane block that changed */
  u16 *m=ROZRAM+(o->b>>5)*2048+(o->b&31)*8,*k=ROZCODES(slot),r; u8 *a=(u8*)BOBLG+(u32)slot*5120; u32 sz=(u32)(y1-y0)*40;
  for(r=0;r<8;r++,m+=256,k+=8){ s16 ya=o->y+r*8,yb=ya+7; u16 v; if(yb<0||ya>223)continue; if(ya<0)ya=0; if(yb>223)yb=223; v=bandver[SLOT(ya)]+bandver[SLOT(yb)]*3;
    if(all||v!=ROZVER(slot)[r]||first_diff((u32*)m,(u32*)k,4)!=4){ ROZVER(slot)[r]=v; roz_row(m,k,o->y+r*8,y0,y1,v,a,sz); } }
}
/* The plane when no tiles are in front of it (the truck of the first stage): the part on the screen is kept converted in
   a sheet of 512x256 pixels, a ring both ways. It is drawn in pieces as wide as they come: a plain copy where it is
   solid, twice as fast as masked blits. Works in units of 16 pixels of the plane ("words"). */
#define SHSLOTS 30                                                     /* large cache slots left when it is in use */
#define SHEET (BOBLG+SHSLOTS*5120L)                                      /* 64 bytes x 4 planes x 256, then its mask, 4 times */
#define SHMASK 0x10000
#define shc  ((u32(*)[32])F(0x41a000))                                  /* the two cells of each word */
#define shop ((u8(*)[64])F(0x41b000))                                  /* 0 empty, 1 mixed, 2 solid */
#define shrow ((u16*)F(0x41b800))
#define shver ((u16*)F(0x41b840))
static u8 roz_class(u16 code){                                        /* 0 empty, 1 mixed, 2 solid */
  static u8 *const cl=(u8*)FB+0x41c000; u8 v; code&=0x1fff; if(roz_blank[code])return 0; v=cl[code];
  if(!v){ u8 *g=ROZ+((u32)code<<6); u16 i; for(i=0;i<64&&g[i]!=255;i++); v=cl[code]=i==64?2:1; } return v;
}
static __attribute__((noinline)) void sheet_update(void){              /* nothing may be waiting for the blitter */
  static u32 out[2]={0xfffefffe,0xfffefffe}; s16 w0=(rozu>>4)-1,w1=(rozu+287)>>4,w,cv; u8 wrap=((u16*)ROZCTL)[7]==0x4400; u16 i;
  if(!sheeton){ sheeton=1; for(i=0;i<32;i++){ shrow[i]=0xffff; for(w=0;w<64;w++)shop[i][w]=1; } for(i=NSM+SHSLOTS;i<NSM+NLG;i++)bobs[i].k1=0xffffffff; }
  for(cv=rozv>>3;cv<=(rozv+223)>>3;cv++){ u16 rr=cv&31,ver; s16 y=cv*8-rozv; u32 *k=shc[rr],*m=(u32*)(ROZRAM+(u32)(cv&255)*256); u8 *op=shop[rr],in=wrap||(cv>=0&&cv<256);
    ver=(bandver[SLOT(y)]+bandver[SLOT(y+7)]*3)*16+PHASE(ypos[0]+y); if(same_everywhere(y))ver=fixver; if(shrow[rr]!=(u16)cv||shver[rr]!=ver){ shrow[rr]=cv; shver[rr]=ver; for(i=0;i<32;i++)k[i]=0xffffffff; }
    for(w=w0&~1;w<=w1;w+=2){ if(in&&(u16)w<128){ s16 n=32-(w&31),e; if(n>w1+1-w)n=w1+2-w&~1; if(n>128-w)n=128-w; e=first_diff(m+w,k+(w&31),n); if(e>=n){ w+=n-2; continue; } w+=e&~1; } u16 p=w&31,c,n,last=0xffff; u32 *v=in&&(wrap||(w>=0&&w<128))?m+(w&127):out,*b[4],px[4][8]; u8 *d,z[4],o0,o1,was;      /* 4 cells at a time */
      if(v[0]==k[p]&&v[1]==k[p+1])continue;
      k[p]=v[0]; k[p+1]=v[1]; was=op[p]&op[p+1]; for(c=0;c<4;c++)z[c]=v==out?0:roz_class(((u16*)v)[c]);
      o0=z[0]&z[1]&2?2:z[0]||z[1]; o1=z[2]&z[3]&2?2:z[2]||z[3]; if(!(o0|o1|op[p]|op[p+1]))continue;
      op[p]=op[p+32]=o0; op[p+1]=op[p+33]=o1; d=(u8*)SHEET+(u32)rr*8*256+p*2;
      if(!(o0|o1)){ u32 *q=(u32*)(d+SHMASK); for(i=0;i<32;i++,q+=16)*q=0; continue; }
      for(c=0;c<4;c++){ u16 t=((u16*)v)[c]&0x1fff; if(!z[c]){ b[c]=(u32*)no_tile; continue; } if(c&&t==last){ b[c]=b[c-1]; continue; } last=t;
        b[c]=roz_cell(t,y,ver); for(n=0;n<c;n++) if(b[n]==b[c]&&((((u16*)v)[n]^t)&0x1fff)){ u16 e; for(e=0;e<=c;e++) if(z[e]){ u32 *q=roz_cell(((u16*)v)[e]&0x1fff,y,ver),*x=px[e]; b[e]=x; for(i=0;i<8;i++)*x++=*q++; } break; } }      /* two in the same place of the cache */
      if(was&o0&o1&2){ put_cells(b,d,8,64); continue; }
      { static u32 t[32]; u32 *x=t,*q=(u32*)d,e; put_cells(b,(u8*)t,8,4);
        for(i=8;i;i--,q+=64){ e=q[0]=*x++; e|=q[16]=*x++; e|=q[32]=*x++; e|=q[48]=*x++; q[SHMASK/4]=q[SHMASK/4+16]=q[SHMASK/4+32]=q[SHMASK/4+48]=e; } } } }
}
static __attribute__((noinline,optimize("Os"))) void sheet_blit(u8 b,s16 w,u16 n,s16 y,u16 h,u8 solid){          /* n words from w on, lines y.. of the screen */
  s16 x=psx[0]+w*16-rozu; u16 sh=(x&15)<<12,l=ypos[0]+y&(RING-1),sl=rozv+y&255,p=w&31; u32 dx=(x>>4)*2;
  while(h){ u16 k=h; u32 a,d; if(l+k>RING)k=RING-l; if(sl+k>256)k=256-sl; a=SHEET+(u32)sl*256+p*2; d=BUF(b)+(u32)l*LINE+dx;
    if(solid)blit(0x09f0|sh,0,a,64-n*2,0,0,0,0,d,RB-n*2,(k*4)<<6|n);
    else { lwm=0; blit(0x0fca|sh,sh,a+SHMASK,62-n*2,a,62-n*2,d,RB-2-n*2,d,RB-2-n*2,(k*4)<<6|(n+1)); lwm=0xffff; }
    h-=k; l=l+k&(RING-1); sl=sl+k&255; }
}
static void sheet_ops(u32 *d,s16 cv,s16 w0,s16 nw){                    /* what the words of a row need, 24 bytes */
  u32 *z=(u32*)(shop[cv&31]+(w0&31)); u8 *o=(u8*)d; d[0]=z[0];d[1]=z[1];d[2]=z[2];d[3]=z[3];d[4]=z[4];d[5]=z[5]; for(;nw<24;nw++)o[nw]=0;
}
static __attribute__((noinline,optimize("Os"))) void sheet_draw(u8 b){
  s16 w0=(rozu>>4)-1,nw=((rozu+287)>>4)-w0+1,cv=rozv>>3,ce=(rozv+223)>>3,i; u32 last[6]; s16 dw0=((psx[0]+w0*16-rozu)>>4)-(psx[0]>>4);      /* first word, counted from the left of the screen */
  while(cv<=ce){ u8 *op=(u8*)last; s16 c1=cv,y,y1,lo=-1,hi=0; u32 cur[6];
    sheet_ops(last,cv,w0,nw); for(c1=cv+1;c1<=ce;c1++){ sheet_ops(cur,c1,w0,nw); if(cur[0]!=last[0]||cur[1]!=last[1]||cur[2]!=last[2]||cur[3]!=last[3]||cur[4]!=last[4]||cur[5]!=last[5])break; }
    y=cv*8-rozv; y1=c1*8-rozv; if(y<0)y=0; if(y1>224)y1=224; cv=c1;
    for(i=0;i<nw;i++) if(op[i]){ if(lo<0)lo=i; hi=i+1; }
    if(lo<0)continue;
    { u8 a[24]; for(i=0;i<nw;i++)a[i]=op[i]!=0;                         /* a: still to be drawn with a mask */
      for(i=lo;i<hi;){ s16 e=i,f,g; if(op[i]!=2){ i++; continue; } while(e<hi&&op[e]==2&&(e==i||(w0+e&31)))e++;            /* solid from i to e, not over the end of the ring */
        f=dw0+i<0?i:i+1; g=dw0+e>=(psx[0]&15?19:18)?e:e-1;                                /* its first and last word get their masks unless they are out of sight */
        if(g-f>=3){ s16 x; sheet_blit(b,w0+f,e-f,y,y1-y,1); for(x=f;x<g;x++)a[x]=0; }
        i=e; }
      for(i=lo;i<hi;){ s16 e=i; if(!a[i]){ i++; continue; } while(e<hi&&(a[e]||(e+1<hi&&a[e+1]&&!op[e]))&&(e==i||(w0+e&31)))e++; sheet_blit(b,w0+i,e-i,y,y1-y,0); i=e; } }
    { u16 l=ypos[0]+y&(RING-1),h=y1-y,k=l+h>RING?RING-l:h; s16 x=(psx[0]+(w0+lo)*16-rozu)>>4; damage(b,(u32)l*LINE+x*2,hi-lo+1,k*4); if(k<h)damage(b,x*2,hi-lo+1,(h-k)*4); } }
}
/* What the front tiles hide of a blitter object: one bit per pixel, 64 a row. 0 nothing, 1 a part, 2 all of it */
#define cov ((u32(*)[2])F(0x9a7b00))
static u32 maskp;
#define MASKS  0x1d9800                                                 /* masks of the objects cut in this picture */
#define MASKSE 0x1e1200
/* Blocks of the plane stand still in the scenery, and so does what hides them: their masks are kept, with a sum of the map
   cells over them. ret: as hidden() */
typedef struct { u32 k,sum,pos; u16 used; s16 t; u16 h,fw,n,st; u8 ret,made; } Cut;
#define NCUTS 10
static Cut cuts[NCUTS];
#define CUTMASK(i) (MASKSE+(u32)(i)*768)
static __attribute__((noinline,optimize("Os"))) u8 hidden(Obj *o,s16 y0,s16 y1){
  u16 *map[4],my=map_row(0),n=0,i,k,W=o->W; u8 *cls=CLS; s16 fy=fine[0],lr=fy?28:27,sx=psx[0]+o->x,r,c0=sx>>3,nc=((sx+W-1)>>3)-c0+1,yy; u8 sh=sx&7,any=0,all=1;
  for(i=npfl[0];i;i--){ u16 l=pfl[0][i-1]; if((TCTL[16+l]&7)>o->pri)map[n++]=lmap[l]; }
  if(!n)return 0;
  for(r=(y0+fy)>>3;r<=(y1-1+fy)>>3;r++){ u32 cm[18],*w,lb[8][3],o1=0,a1=0xffffffff; u16 row=((my+r)&63)*64,c,ex=0; s16 ya=r*8-fy-o->y,ka=y0-o->y-ya,kb=y1-o->y-ya; if(ka<0)ka=0; if(kb>8)kb=8;
    if(r<=lr) for(i=0;i<n;i++){ u16 *p=map[i]+row+(c0&63),*e=map[i]+row+64; for(c=nc,w=cm;c;c--,w+=2){ u16 code; u8 z; if(p==e)p-=64; code=*p++; z=cls[code]; if(!z)continue;
        if(!ex){ u16 q; ex=1; for(q=0;q<nc*2;q+=2)cm[q]=cm[q+1]=0; }
        if(z==1)w[0]=w[1]=0xffffffff; else { u32 *m=(u32*)(SHA+(u32)code*8); w[0]|=m[0]; w[1]|=m[1]; } } }
    if(!ex)a1=0; else for(c=nc,w=cm;c;c--,w+=2){ o1|=w[0]|w[1]; a1&=w[0]&w[1]; }
    if(!o1||a1==0xffffffff){ if(o1)any=1; else all=0; for(yy=ya+ka;yy<ya+kb;yy++)cov[yy][0]=cov[yy][1]=o1?a1:0; continue; }
    any=1; all=0;                                                        /* if nothing is left after all, bob_cut sees it */
    { u8 *q=(u8*)lb;
      for(c=nc,w=cm;c;c--,w+=2,q++){ u32 v=w[0]; q[36]=v; v>>=8; q[24]=v; v>>=8; q[12]=v; q[0]=v>>8; v=w[1]; q[84]=v; v>>=8; q[72]=v; v>>=8; q[60]=v; q[48]=v>>8; } }        /* what is past the object does not matter */
    { u32 *d=cov[ya+ka]; w=lb[ka]; k=kb-ka; if(!sh)for(;k;k--,w+=3){ *d++=w[0]; *d++=w[1]; }
      else if(W<=32)for(;k;k--,w+=3,d+=2)*d=w[0]<<sh|w[1]>>(32-sh);
      else for(;k;k--,w+=3){ u32 a=w[1]; *d++=w[0]<<sh|a>>(32-sh); *d++=a<<sh|w[2]>>(32-sh); } } }
  return any?all?2:1:0;
}
static __attribute__((noinline)) Cut *cut_find(Obj *o,s16 y0,s16 y1,u32 k){
  s16 x=psx[0]+o->x,y=ypos[0]+o->y; u16 my=map_row(0),i,r=(y0+fine[0])>>3,e=(y1-1+fine[0])>>3,c,nc=((x+63)>>3)-(x>>3)+1; u32 sum=y0-o->y<<8|y1-o->y,pos=(u32)x<<16|(u16)y; Cut *q=cuts,*f=q;
  for(i=npfl[0];i;i--){ u16 l=pfl[0][i-1],j; sum=sum*8+l; if((TCTL[16+l]&7)>o->pri) for(j=r;j<=e;j++){ u16 *a=lmap[l]+((my+j)&63)*64,*z=a+64,*p=a+(x>>3&63); for(c=nc;c;c--){ if(p==z)p=a; sum=(sum<<3|sum>>29)+*p++; } } }
  for(i=0;i<NCUTS;i++,q++){ if(q->k==k&&q->sum==sum&&q->pos==pos){ q->used=nframe; return q; } if((u16)(nframe-q->used)>(u16)(nframe-f->used))f=q; }
  if(f->used==nframe)return 0;
  f->k=k; f->sum=sum; f->pos=pos; f->used=nframe; f->made=0; f->ret=hidden(o,y0,y1); return f;
}
#ifndef CHECK
void *memcpy(void *d,const void *a,unsigned long n){ u16 *x=d; const u16 *y=a; for(n>>=1;n;n--)*x++=*y++; return d; }     /* the compiler asks for it: structs, of even size */
#endif
static __attribute__((noinline,optimize("Os"))) void bob_cut(Obj *o,u8 b,s16 y0,s16 y1,u16 wd,u32 a,u32 m,Cut *ct){       /* draw the part that is not hidden: own mask, a plane at a time */
  u16 rb=(wd+1)*2,h,fw,lw,n,st,p,x=psx[0]+o->x; s16 t=y1,e=0,yy; u32 o0=0,o1=0,*c,*q,d,mp; u8 *z=(u8*)m;
  if(ct&&ct->made){ if(!(h=ct->h))return; t=ct->t+o->y; fw=ct->fw; n=ct->n; st=ct->st; mp=CUTMASK(ct-cuts); goto put; }
  if(ct){ ct->made=1; ct->h=0; blit_wait(); }
  for(yy=y0,c=cov[y0-o->y];yy<y1;yy++,c+=2,z+=rb*4){ u32 u=((u32*)z)[0]&~c[0],v=wd>2?((u32*)z)[1]&~c[1]:0; c[0]=u; c[1]=v; if(u|v){ if(t==y1)t=yy; e=yy+1; o0|=u; o1|=v; } }
  if(!e)return; h=e-t;
  fw=o0?o0>>16?0:1:o1>>16?2:3; lw=o1?(u16)o1?3:2:(u16)o0?1:0; n=lw-fw+2; st=(n+1)>>1;
  if(ct){ mp=CUTMASK(ct-cuts); ct->h=h; ct->t=t-o->y; ct->fw=fw; ct->n=n; ct->st=st; }
  else { if(maskp+(u32)h*st*4>MASKSE){ blit_wait(); maskp=MASKS; } mp=maskp; maskp+=(u32)h*st*4; }
  q=(u32*)mp; c=cov[t-o->y]; for(p=h;p;p--,c+=2){ u32 u=c[0],v=c[1]; if(fw&2){u=v;v=0;} if(fw&1){u=u<<16|v>>16;v<<=16;} *q++=u; if(st>1)*q++=v; if(st>2)*q++=0; }
put:
  a+=(u32)(t-y0)*rb*4+fw*2; d=((s16)x>>4)*2+fw*2; x=(x&15)<<12;
  t=ypos[0]+t&(RING-1);
  while(h){ u16 k=h; u32 e=(u32)t*LINE+d; if(t+k>RING)k=RING-t;                 /* the ring starts again */
    for(p=0;p<4;p++) blit(0x0fca|x,x,mp,st*4-n*2,a+p*rb,rb*4-n*2,BUF(b)+e+p*RB,LINE-n*2,BUF(b)+e+p*RB,LINE-n*2,k<<6|n);
    damage(b,e,n,k*4); h-=k; t=0; mp+=(u32)k*st*4; a+=(u32)k*rb*4; }
}
static __attribute__((noinline,optimize("Os"))) void put_front(u8 b,u32 im,u32 mk,s16 y,u16 h,u16 x,u16 w,u16 sh){                        /* masked, at a screen line, byte column x of the buffer */
  u16 l=ypos[0]+y&(RING-1),k=l+h>RING?RING-l:h; u32 d=(u32)l*LINE+x,s=(u32)k*w*8;
  blit_bob(im,mk,BUF(b)+d,w,k*4,sh,0); damage(b,d,w,k*4);
  if(k<h){ blit_bob(im+s,mk+s,BUF(b)+x,w,(h-k)*4,sh,0); damage(b,x,w,(h-k)*4); }
}
extern u32 zoom_row(u8 *s,u8 *xs,u8 *t,u8 *d,u8 *m,u32 st,u32 W,u32 cut);
static __attribute__((noinline,optimize("Os"))) void bob_draw(Obj *o,u8 b){
  s16 y0=o->y<0?0:o->y,y1=o->y+o->H>224?224:o->y+o->H,yy; u16 h=y1-y0,wd=(o->W+15)>>4,i,lo,hi; u8 big=o->W>32||o->H>32; Bob *z,*f=0;
  u32 k1=(u32)o->b<<16|(u8)(ypos[0]+o->y)<<8|(o->hw==2?0x88|(o->bank&7):o->bank<<4|(o->a?1:0)),k2=(u32)(o->W<<8|o->H)<<16|(u8)(y0-o->y)<<8|(u8)(y1-o->y),a,m,d; u32 sz; u16 bobver=0; Cut *ct=0; u8 hid; if(o->hw==2)ct=cut_find(o,y0,y1,o->sum); hid=ct?ct->ret:hidden(o,y0,y1); if(hid==2)return;
  if(o->hw!=2){ static u32 cut[32]; u16 qx,qy; for(qy=0;qy<o->H;qy+=32)for(qx=0;qx<o->W;qx+=32){ Obj t=*o; t.x+=qx; t.y+=qy; t.W=o->W-qx>32?32:o->W-qx; t.H=o->H-qy>32?32:o->H-qy;      /* a square of 32 at a time */
      if(!over(&t,o-obj,cut,behind(&t,cut,1)))continue; if(!hid){ hid=1; for(yy=y0-o->y;yy<y1-o->y;yy++)cov[yy][0]=cov[yy][1]=0; } for(yy=0;yy<t.H;yy++)cov[qy+yy][qx>>5]|=cut[yy]; } }
  for(yy=y0-(ypos[0]+y0&15);yy<y1;yy+=16)bobver=bobver*7+bandver[SLOT(yy)];
  if(o->hw==2){ k1=(k1&0xffff)|o->sum<<16; k2=(k2&0xffff)|(o->sum&0xffff0000); }
  lo=big?NSM:0; hi=big?NSM+(sheet?SHSLOTS:NLG):NSM; if(!sheet)sheeton=0;
  for(i=lo;i<hi;i++){ z=bobs+i; if(z->k1==k1&&z->k2==k2&&(z->ver==bobver||o->hw==2))break; if(!f||(u16)(nframe-z->used)>(u16)(nframe-f->used))f=z; }
  if(i==hi){ u8 xs[72]; u8 *g=objsrc(o); u16 zz=o->a?32:16; u16 x,fl=o->b&0x4000; z=f; if((u16)(nframe-z->used)<2)return;       /* cache full this frame */
    z->k1=k1; z->k2=k2; z->ver=bobver; i=z-bobs; if(o->hw==2){ u16 n; u32 *q=(u32*)(BOBLG+(u32)(i-NSM)*5120+8); for(n=h*8;n;n--,q=(u32*)((u8*)q+10))*(u16*)q=0; roz_cells(o,i-NSM,y0,y1,1); goto ready; } a=big?BOBLG+(u32)(i-NSM)*5120:BOBSM+(u32)i*1536; sz=(u32)(wd+1)*8*h; m=a+sz;
    for(x=0;x<o->W;x++){ u16 q=x*zz/o->W; xs[x]=fl?zz-1-q:q; }
    for(yy=y0;yy<y1;yy++){ u16 q=(yy-o->y)*zz/o->H,band=SLOT(yy); u8 *s,*t=BOBT(band)+((o->bank&15)<<8); u16 *di=(u16*)(a+(u32)(yy-y0)*(wd+1)*8),*dm=(u16*)(m+(u32)(yy-y0)*(wd+1)*8);
      if(o->b&0x8000)q=zz-1-q; s=g+q*32;
      while((x=zoom_row(s,xs,t,(u8*)di,(u8*)dm,(wd+1)*2,o->W,o->bank==15?254:255))!=0xffff)map_pen(band,(o->bank&15)<<8|x); } }
  else if(z->ver!=bobver){ z->ver=bobver; roz_cells(o,i-NSM,y0,y1,0); }             /* a block of the plane in new colours */
ready:
  z->used=nframe; i=z-bobs; a=big?BOBLG+(u32)(i-NSM)*5120:BOBSM+(u32)i*1536; sz=(u32)(wd+1)*8*h; m=a+sz;
  if(hid){ bob_cut(o,b,y0,y1,wd,a,m,ct); return; }
  { u16 x=psx[0]+o->x; put_front(b,a,m,y0,h,(x>>4)*2,wd+1,x&15); }
}
/* status text: fixed layer 5. A text row is kept as a masked strip for each slot it has been over; where two bands meet
   inside it, the lines come from two strips. */
typedef struct { u16 key,ver,used,pens; u8 chg; u16 code[36]; } Strip;
static Strip strips[NHUD]; static u16 hudshadow[28*36];
static u16 strip(u16 r,u16 q,u16 *v){
  u16 i,j,c,y,key=r<<8|q|0x8000,bank=TCTL[29]&7; Strip *t=strips; u32 im,mk; u8 all=0;
  for(i=0;i<NHUD;i++) if(strips[i].key==key){ t=strips+i; break; }
  if(i==NHUD){ for(j=1;j<NHUD;j++) if((u16)(nframe-strips[j].used)>(u16)(nframe-t->used))t=strips+j; t->key=key; all=1; }
  i=t-strips; t->used=nframe; if(t->ver!=bandver[q])all=1; im=HUDP+(u32)i*2432; mk=im+1216;
  if(all||first_diff((u32*)v,(u32*)t->code,18)!=18) for(t->chg=1,c=0;c<36;c++) if(all||v[c]!=t->code[c]){ u32 px[8]; u16 code=v[c]; u8 cl=CLS[code],was=CLS[t->code[c]],*d=(u8*)im+c,*m=(u8*)mk+c; t->code[c]=code; if(!cl&&!was)continue;
      for(y=0;y<8;y++)px[y]=0; if(cl)tile_planes(q,code,bank,px,cl);
      for(y=0;y<8;y++){ u8 k=cl?SHA[(u32)code*8+y]:0; u32 p=px[y]; d[0]=p>>24;d[38]=p>>16;d[76]=p>>8;d[114]=p; m[0]=m[38]=m[76]=m[114]=k; d+=152;m+=152; } }
  t->ver=bandver[q]; return i;
}
static __attribute__((noinline)) void hud(u8 b){
  u16 *v=VRAM+0x4408,*s=hudshadow,r,c;
  for(r=0;r<28;r++,v+=36,s+=36){
    if(first_diff((u32*)v,(u32*)s,18)!=18){ hudused[r]=0; for(c=0;c<36;c++){ s[c]=v[c]; if(CLS[v[c]])hudused[r]=1; } }
    if(hudused[r]){ u16 l=ypos[0]+r*8,q=l>>4&(BANDS-1),cut=16-(l&15),x=(psx[0]>>4)*2; u32 im=HUDP+(u32)strip(r,q,v)*2432; if(cut>8)cut=8;
      put_front(b,im,im+1216,r*8,cut,x,19,psx[0]&15);
      if(cut<8){ im=HUDP+(u32)strip(r,(q+1)&(BANDS-1),v)*2432+cut*152; put_front(b,im,im+1216,r*8+cut,8-cut,x,19,psx[0]&15); } }
  }
}

/* ---------- choosing colours again when a band lost too much ---------- */
static s16 band_y(u16 q){ u8 pf=q>=BANDS; s16 y; if(pf&&flat)return 0; y=(bandmap[pf][q&(BANDS-1)]*16-ypos[pf]+16&511)-16; return y; }     /* screen line where it starts; 224 or more: out of sight */
static __attribute__((noinline,optimize("Os"))) void plane_pens(s16 sy,u16 h){                /* pens of the plane in h lines from sy on */
  u16 r,x; u8 wrap=((u16*)ROZCTL)[7]==0x4400; for(r=0;r<h;r+=2){ s16 l=rozv+sy+r,w=rozu>>3,v0=w,w1=w+36; u16 *m; if(!wrap){ if(roza0<w)w=roza0; if(roza1>w1)w1=roza1; } if(!wrap&&(l<0||l>2047))continue; m=ROZRAM+(u32)(l>>3&255)*256;
          for(;w<=w1;w++){ u16 t,bk; u8 *g; if(!wrap&&(w<0||w>255))continue; if((w<v0||w>v0+36)&&((w*2+r)&7))continue;       /* less of what is still to come */ t=m[w&255]&0x1fff; if(roz_blank[t])continue; g=ROZ+((u32)t<<6)+(l&7)*8; bk=0x1000|(planebk&7)<<8; for(x=r>>1&1;x<8;x+=2)if(g[x]!=255)count(bk|g[x],1); } }
}
static __attribute__((noinline,optimize("Os"))) void count_band(u16 q,u16 step){                        /* pens on the screen in the band of slot q */
  u16 i; { u8 pf=q>=BANDS; u16 mb=bandmap[pf][q&(BANDS-1)],r,c,x; s16 sy=band_y(q); u8 all=pf&&flat;
    { u8 g; for(g=pf;g<(pf?3:1);g++) for(i=0;i<npfl[g];i++){ u16 l=pfl[g][i],bk=lbank[l],l0=(all?ypos[1]:mb*16)+(g==2?fardy:0),my=l0>>3,n=all?29:l0&7?3:2;
      for(r=0;r<n;r++) for(c=step>1?r&1:0;c<38;c+=step>1?2:1){ u16 code=lmap[l][((my+r)&63)*64+(((psx[g]>>3)+c)&63)]; u8 z=CLS[code]; if(z)count_tile(0x1000|bk<<8,chrof(code),SHA+(u32)code*8,c&3,7,2,z==1); } } }
    if(sy>223)return;
    { s16 r0=sy<0?0:sy>>3,r1=(sy+15)>>3; if(r1>27||all)r1=27;
      if(pf&&sky){ u16 *v=VRAM+0x4008+r0*36,bk=TCTL[28]&7;
        for(c=0;c<(r1-r0+1)*36;c+=step) if(CLS[v[c]])count_tile(0x1000|bk<<8,chrof(v[c]),SHA+(u32)v[c]*8,c&3,7,2,0); }
      if(!pf){ u16 *v,bk=TCTL[29]&7; if(vmove){ r0=r0<2?0:r0-2; r1=r1>25?27:r1+2; } v=VRAM+0x4408+r0*36;             /* the text next to it will soon be over it */
        for(c=0;c<(r1-r0+1)*36;c++) if(CLS[v[c]])count_tile(0x1000|bk<<8,chrof(v[c]),SHA+(u32)v[c]*8,c&1,3,6,0);
        if(roz_native&&!fixpl)plane_pens(sy,16);
        for(i=0;i<nobj;i++){ Obj *o=obj+i;
          if(!o->hw&&o->y<sy+16&&o->y+o->H>sy){ u8 *g=objsrc(o); u16 z=o->a?32:16; for(r=0;r<z;r+=2)for(x=r>>1&1;x<z;x+=2){ u8 cc=g[r*32+x]; if(cc!=255)count(o->bank<<8|cc,1); } } } } }
    }
}
/* sprites of the last 3 frames, each once: things that blink count too */
static struct { u16 a,b,bank,t; } seen[96]; static u16 nseen;
static void see(void){
  u16 i,k,j,h=0,n=0; for(i=0;i<nseen;i++) if((u16)(nframe-seen[i].t)<3)seen[n++]=seen[i]; nseen=n;
  for(i=0;i<nobj;i++) if(obj[i].hw==1){ Obj *o=obj+i; for(j=nseen,k=h;j;j--,k++){ if(k>=nseen)k=0; if(seen[k].b==o->b&&seen[k].bank==o->bank&&seen[k].a==o->a)break; }          /* mostly in the order of the last picture */
    if(!j){ if(nseen==96)continue; k=nseen++; seen[k].a=o->a; seen[k].b=o->b; seen[k].bank=o->bank; } h=k+1; seen[k].t=nframe; }
}
static u8 palnew; static u16 todo;                                                       /* slot + 1 whose pens are counted, to be chosen in the next picture */
static __attribute__((noinline,optimize("Os"))) void recolour(u8 newb){              /* newb: bands have come in, enough work for this picture */
  static u16 next,look; u16 i,q; if(palnew)palnew--; for(i=palnew?0:3;i<4;i++){ look=look?look-1:QHW; stale(look); palchg[look]=1; }                 /* some colours are written without passing through hook_pal */ if(nframe==1)todo=0; if(todo){ q=todo-1; todo=0; if(choose(q,0)&&q<QHW)poison_band(q); return; }
  if(newb)return;
  for(i=0;i<QHW+1;i++){ if(Q[i].cool)Q[i].cool--; if(!(nframe&127)&&Q[i].runs)Q[i].runs--; }
  for(i=0;i<224;i+=208){ q=SLOT(i); if(Q[q].flag&&!Q[q].cool){ count_band(q,1); todo=q+1; return; } }      /* the status text first */
  if((vmove||roz_native)&&(nframe&(sheet?1:3))){ if(!Q[QHW].flag||Q[QHW].cool)return; next=QHW; }                                   /* its blocks are costly to redraw in new colours */
  for(i=0;i<QHW+1;i++){ q=next; next=next==QHW?0:next+1; if(Q[q].flag&&!Q[q].cool&&(q==QHW||(band_y(q)<224&&!(flat&&q>=BANDS&&(q>BANDS||vmove)))))break; } if(i==QHW+1)return;
  if(q==QHW){ for(i=0;i<nseen;i++){ Obj t,*o=&t; u8 *g; u16 x,y,z; t.a=seen[i].a; t.b=seen[i].b; t.bank=seen[i].bank; g=objsrc(o); z=t.a?32:16; for(y=0;y<z;y+=2)for(x=y>>1&1;x<z;x+=2){ u8 c=g[y*32+x]; if(c!=255)count(t.bank<<8|c,2); } } }
  else count_band(q,1);
  todo=q+1;
}

static __attribute__((noinline,optimize("Os"))) void plane_moves(void){       /* against the map, up or down? */
  static s16 was; static u8 n; s16 d=rozv-ypos[0]; if(!sheet||nframe<2){ fixpl=n=0; fixband=0; } else if(d!=was&&!fixpl&&++n>3){
    while(npl)hist[plist[--npl]]=0; todo=0; plane_pens(0,224); choose(QPL,1); fixpl=1; fixver=++bvgen|0x8000; } was=d;
}
static u8 new_bands(void){                                             /* bands of the map that come in need colours */
  u8 pf,n=0; u16 i; for(pf=0;pf<2;pf++) for(i=0;i<(ypos[pf]&15?15:14);i++){ u16 mb=((ypos[pf]>>4)+i)&31,q=mb&(BANDS-1); if(bandmap[pf][q]==mb)continue;
    bandmap[pf][q]=mb; if(pf&&flat){ if(!flatnew)continue; flatnew=0; q=0; } q+=pf?BANDS:0; if(todo){ todo=0; while(npl)hist[plist[--npl]]=0; }      /* that count is for another slot: later */
    count_band(q,3); Q[q].runs=0; choose(q,1); poison_band(q); n=1; }
  return n;
}

/* ---------- copper ---------- */
/* A list has: both playfields' first two palettes, then events at the lines where something changes (a band of either
   playfield starts, a ring starts again, the plain backdrop changes), all done between two lines, and palettes loaded
   into the free banks when there is time. Banks of 16 colours: 0 and 3 front, 1 and 2 back; BPLCON4 flips the bits of the
   front one's number and BPLCON3 gives the distance (16 or 32) to the back one. */
static u16 palw[BANDS*2+1][2][15]; static u8 palver[BANDS*2+1],lver[3][BANDS*2+1];           /* register values, high and low bits */
static u16 *cop_col[3][BANDS*2+1][2],*cop_scr[3],*cop_ptr[3],*cop_wrap[3][2]; static u32 bgrgb[BANDS]; static u8 bgused;
#ifdef METER                                                           /* border shows 14 bits: frames drawn, game steps per second */
static u16 *cop_dbg[3][14]; extern volatile u32 ticks; u16 m_steps; static u16 m_drawn,m_val; static u32 m_t;
static void meter(u8 b){ u16 i; m_drawn++; { u16 el=ticks-m_t; if(el>=60){ m_val=(m_drawn*60+el/2)/el<<7|(m_steps*60+el/2)/el; m_drawn=m_steps=0; m_t+=el; } } for(i=0;i<14;i++)*cop_dbg[b][i]=m_val>>(13-i)&1?0xfff:0x00f; }
#define BLNK 0
#else
#define meter(b)
#define BLNK 0x20                         /* border stays black whatever colour 0 is */
#endif
#define HI(c) (((c)>>12&0xf00)|((c)>>8&0xf0)|((c)>>4&15))
#define LO(c) (((c)>>8&0xf00)|((c)>>4&0xf0)|((c)&15))
static __attribute__((noinline,optimize("Os"))) u16 *load_bank(u16 *c,u8 b,u16 q,u16 bank,u16 of,u32 bg){       /* 15 colours of slot q; of: BPLCON3 bits in use; bg: colour 0 of a front bank */
  u16 h,i,*p; u16 r=0x180+(bank&1)*32; for(h=0;h<2;h++){ M(0x106,(bank>>1)<<13|of|h<<9) if(q<BANDS&&(BLNK||bank)){ M(r,h?LO(bg):HI(bg)) } cop_col[b][q][h]=c+1; p=palw[q][h]; for(i=1;i<16;i++){ M(r+i*2,*p++) } } lver[b][q]=palver[q]; return c;
}
static __attribute__((noinline,optimize("Os"))) void native_copper(u8 b){
  static const u8 bank[2][2]={{0,3},{1,2}}; u16 *c=NCOP(b),i,h,y,of; u16 nx[2],k[2]={0,0},wrap[2],pq[2],np=0,late=0; u8 pb[2],pp[2];
  cop_wrap[b][0]=cop_wrap[b][1]=0;
  M(0x1fc,0x000d) M(0x100,0x0611) M(0x104,0x0224) M(0x10c,0x00ff) M(0x106,0x1000|BLNK)
  M(0x092,0x38) M(0x094,0xc8) M(0x08e,YTOP<<8&0xff00|0xa1) M(0x090,((YTOP+224)&255)<<8|0xc1) M(0x1e4,0x2000|((YTOP+224)>>8)<<8|YTOP>>8) M(0x108,LINE-40) M(0x10a,176-40)
  cop_scr[b]=c+1; M(0x102,0)
  cop_ptr[b]=c+1; for(i=0;i<16;i++){ M(0xe0+i*2,0) }
  for(i=0;i<8;i++){ u32 a=SPRP(b,i); M(0x120+i*4,a>>16) M(0x122+i*4,a) }
  of=0x1000|BLNK;
  for(h=0;h<2;h++){ u16 *p=palw[QHW][h]; M(0x106,0xe000|of|h<<9) cop_col[b][QHW][h]=c+1; for(i=17;i<32;i++){M(0x180+i*2,*p++)} } lver[b][QHW]=palver[QHW];
  for(i=0;i<4;i++) for(h=0;h<2;h++){ M(0x106,i<<13|of|h<<9) M(0x180,0) }
  for(i=0;i<2;i++){ u16 q0=ypos[i]>>4; nx[i]=16-(ypos[i]&15); wrap[i]=RING-(ypos[i]&(RING-1)); if(i&&flat)nx[1]=1000; for(h=0;h<(i&&flat?1:2);h++)c=load_bank(c,b,(i?BANDS:0)+(q0+h&(i?backm:BANDS-1)),bank[i][h],of,bgrgb[h&&nx[0]>15]); }
  if(BLNK){ M(0x106,of) M(0x180,HI(bgrgb[0])) M(0x106,of|0x200) M(0x180,LO(bgrgb[0])) } M(0x106,of)
#ifdef METER
  M((YTOP-1)<<8|0xd9,0xfffe) cop_dbg[b][0]=c+1; M(0x180,0)
#endif
  for(y=0;;){ u16 n,nb=y+16&~15; u8 sw=0,bk0;
    n=nx[0]<nx[1]?nx[0]:nx[1]; if(flat&&wrap[1]>y&&wrap[1]<n)n=wrap[1]; if((bgused||!BLNK)&&nb<n)n=nb; if(n>224)n=224; if(y<256-YTOP&&n>256-YTOP)n=256-YTOP;      /* always a stop at the end of line 255: the wait for it must not come late */
    while(np&&n-y>=2+late*2){ c=load_bank(c,b,pq[0],pb[0],of,pp[0]<14?bgrgb[pp[0]]:0); late++; pq[0]=pq[1]; pb[0]=pb[1]; pp[0]=pp[1]; np--; }
    if(n>=224)break;
    M(((YTOP+n-1)&255)<<8|0xe1,0xfffe) y=n; late=0;
    for(i=0;i<2;i++) if(y==wrap[i]){ cop_wrap[b][i]=c+1; if(!i){ for(h=0;h<8;h++){ M(0xe0+(h>>1)*8+(h&1)*2,0) } } else for(h=0;h<4;h++){ M(0xe6+h*8,0) } }
    for(i=0;i<2;i++) if(y==nx[i]){ k[i]++; nx[i]+=16; sw=1; if(nx[i]<224){ pq[np]=(i?BANDS:0)+((ypos[i]>>4)+k[i]+1&(BANDS-1)); pb[np]=bank[i][k[i]+1&1]; pp[np++]=nx[i]>>4; } }
    bk0=bank[0][k[0]&1]; of=(bk0^bank[1][k[1]&1])==1?0x1000|BLNK:0x1400|BLNK;
    if(sw){ M(0x10c,(bk0<<12)|0xff) M(0x106,of) }
    if(!(y&15)){
#ifdef METER
      M(0x106,of) cop_dbg[b][y>>4]=c+1; M(0x180,0)
#endif
      if(bgused&&(BLNK||bk0)){ u16 r=bk0?0x1a0:0x180; M(0x106,(bk0>>1)<<13|of) M(r,HI(bgrgb[y>>4])) M(0x106,(bk0>>1)<<13|of|0x200) M(r,LO(bgrgb[y>>4])) M(0x106,of) } } }
  M(0xffff,0xfffe) M(0xffff,0xfffe)
}
#undef M
static __attribute__((noinline,optimize("Os"))) u16 textpens(u16 q){                                           /* the pens that the text over a slot uses */
  u16 y,x,j,i,all=0; Strip *t=strips; for(j=0;j<NHUD;j++,t++) if((t->key&0x80ff)==(0x8000|q)&&t->used==nframe){
    if(t->chg){ u16 used=0; t->chg=0; for(y=0;y<8;y++){ u16 *p=(u16*)(HUDP+(u32)j*2432+y*152);
      for(x=0;x<19;x++,p++){ u16 m=p[608],p0=p[0],p1=p[19],p2=p[38],p3=p[57],k; if(!m)continue;
        for(i=1;i<16;i++) if(!(used>>i&1)){ k=m&(i&1?p0:~p0)&(i&2?p1:~p1)&(i&4?p2:~p2)&(i&8?p3:~p3); if(k)used|=1<<i; } } } t->pens=used; }
    all|=t->pens; }
  return all;
}
static __attribute__((noinline,optimize("Os"))) void native_palette(void){           /* new colours of the slots -> register values */
  u16 q,i; for(q=0;q<=QHW;q++) if(palchg[q]||flashp||oflash){ u16 *h=palw[q][0],*l=palw[q][1],keep=flashp&&q<BANDS?textpens(q):0; Quant *z=Q+q; u8 ch=0; palchg[q]=0;
    for(i=1;i<=z->n;i++,h++,l++){ u32 c=z->rep[i]==GONE?z->rgb[i]:rgb_at(realpen(z->rep[i])); u16 a,d; if(flashp&&!(keep>>i&1))c=MIX(c); a=HI(c); d=LO(c); if(a!=*h||d!=*l){ *h=a; *l=d; ch=1; } } palver[q]+=ch; }
}
static __attribute__((noinline)) void show_copper(u8 b){              /* the list for this picture: made again when the lines change */
  static u32 key[3],bgs[3][BANDS]; static u8 seen[3]; u32 k=(u32)ypos[0]<<16|(u16)hz60<<12|ypos[1]<<2|flat<<1|bgused; u16 i,h,q; u8 same=seen[b]&&key[b]==k&&nframe>3;
  for(i=0;i<14;i++) if(bgs[b][i]!=bgrgb[i]){ bgs[b][i]=bgrgb[i]; same=0; }
  if(!same){ for(i=0;i<=QHW;i++)cop_col[b][i][0]=0; native_copper(b); key[b]=k; seen[b]=1; }
  else for(q=0;q<=QHW;q++) if(lver[b][q]!=palver[q]&&cop_col[b][q][0]){ lver[b][q]=palver[q]; for(h=0;h<2;h++){ u16 *d=cop_col[b][q][h],*s=palw[q][h]; for(i=0;i<15;i++,d+=2)*d=*s++; } }
}
/* the fixed layer behind everything is a plain sky: one colour per band */
static __attribute__((noinline,optimize("Os"))) void backdrop(void){
  static u16 code[BANDS][4],pen[BANDS][4]; u16 i,k,bk=0x1000|(TCTL[28]&7)<<8; bgused=0;
  for(i=0;i<14;i++){ u16 *v=VRAM+0x4008+i*72; u16 r=0,g=0,l=0,n=0; u32 c;
    for(k=0;k<4;k++){ u16 t=v[4+k*9+(k&1)*36]; if(t!=code[i][k]||nframe==1){ u16 y=k*2+1; code[i][k]=t; pen[i][k]=SHA[(u32)t*8+y]&0x10?chrof(t)[y*8+3]|0x100:0; } if(pen[i][k]){ c=rgb_at(bk|(pen[i][k]&255)); r+=c>>16&255; g+=c>>8&255; l+=c&255; n++; } }
    if(n==4&&!sky){ r>>=2;g>>=2;l>>=2; } else r=g=l=0;
    c=(u32)r<<16|(u32)g<<8|l; if(flashp)c=MIX(c); if(c)bgused=1; bgrgb[i]=c; }
}
static void native_scroll(u8 b){
  u16 i,con=0; for(i=0;i<2;i++){ u16 sx=psx[i],d=(32-sx)&31; u32 a=i?COMP(b)+4:BUF(b)+((sx-32+d)>>3),t=a+(u32)(ypos[i]&(RING-1))*(i?176:LINE); u16 *p=cop_ptr[b]+i*4,*w=cop_wrap[b][i],k; con|=(i?(d&15)<<4|(d&16)<<10:(d&15)|(d&16)<<6);
    for(k=0;k<4;k++,t+=i?44:RB,p+=8){ p[0]=t>>16; p[2]=t; }
    if(w)for(k=0;k<4;k++,a+=i?44:RB){ if(!i){ *w=a>>16; w+=2; } *w=a; w+=2; } }
  *cop_scr[b]=con;
}

/* ---------- control ---------- */
static s16 row_scan=256;
static __attribute__((noinline,optimize("Os"))) u8 roz_needs_cpu(void){                                        /* also decides whether the plane is shown as blocks */
  static s16 b0,b1; u16 p=GFXCTL>>12&7; s16 r,x; s16 *c=ROZCTL; s32 u,v; roz_native=0;
  planelay=0; if(p<2)return 0;                                        /* hidden behind the playfields */
  if(!roz_blank_done)blank_table();
  if(roz_dirty||nframe==1){ roz_dirty=0; roz_rescan=1; row_scan=0; roza0=b0=999; roza1=b1=-1; }
  if(row_scan<256){ u16 *m=ROZRAM+row_scan*256; for(r=0;r<2;r++,row_scan++) for(x=0;x<256;x++) if(!roz_blank[*m++&0x1fff]){ if(x<roza0)roza0=x; if(x>roza1)roza1=x; if(row_scan<b0)b0=row_scan; if(row_scan>b1)b1=row_scan; } }
  if(c[0]!=0x100||c[1]||c[2]||c[3]!=0x100)return row_scan<256||roza1>=0;
  if(row_scan>=256){ if(roza1<0)return 0; u=((s32)c[4]<<12>>16)+38; v=(s32)c[5]<<12>>16; if(((u16*)c)[7]!=0x4400&&(u>roza1*8+7||u+288<=roza0*8||v>b1*8+7||v+224<=b0*8))return 0; }
  if(p==2){ planelay=1; return 0; }
  roz_native=1; return 0;
}
static u8 was;
static void plane_map(void){                                           /* the window of the plane as cells of layer 0 */
  static s16 ox,oy; static u8 third; u8 all; s16 *c=ROZCTL,x,y,n,x0,x1,u=((s32)c[4]<<12>>16)+38,v=(s32)c[5]<<12>>16; u8 wrap=((u16*)c)[7]==0x4400; lx[0]=u&511; ly[0]=v&511; u>>=3; v>>=3;
  if(!was){ u32 *t=(u32*)rztag; u16 n=RZN*2; while(n--)*t++=0; }
  x0=u&~1; x1=x0+42; third=third==2?0:third+1; all=!was||v!=oy||x0-ox>=42||ox-x0>=42; was=1;      /* the screens in it move all the time: a third of the rows at a time */
  { s16 a=x0,b=x1; if(x0>=ox)a=ox+42; else b=ox; ox=x0; oy=v;
    for(y=v;y<v+30;y++){ u16 *d=PMAP+(y&63)*64,*q=ROZRAM+(u32)(y&255)*256; u8 in=wrap||!(y&~255); if(all||(u16)(y+768)%3==third){ x=x0; n=x1; } else { x=a; n=b; }
      for(;x<n;x+=2)*(u32*)(d+(x&62))=in&&(wrap||!(x&~255))?*(u32*)(q+(x&254))&0x1fff1fff|0x20002000:0x10001000; } }
}
static u8 layer_used(u16 l){ if(!l&&planelay)return 1;                                          /* has the map layer any tile at all? */
  static u16 hit[4]; static u8 st[4]; u16 *m=VRAM+((u32)l<<12),n,i=hit[l]; if(CLS[m[i]]){ st[l]=1; return 1; }
  for(n=st[l]?4096:64;n;n--){ i=(i+1)&4095; if(CLS[m[i]]){ hit[l]=i; return st[l]=1; } } hit[l]=i; return st[l]=0;
}
static void sky_visible(void){                                        /* is the fixed layer seen through the others? two rows per frame */
  static u16 row,seen,clean; u16 c,k; if(nframe==1){ row=seen=clean=0; }
  for(k=0;k<2;k++,row++){ u16 *v=VRAM+0x4008+row*36; if(row==28)break;
    for(c=k;c<36;c+=2){ u16 t=v[c]; u8 *g; s16 i; u32 q; if(!CLS[t])continue;
      for(i=3;i>=0;i--) if(CLS[lmap[i][(((ly[i]>>3)+row)&63)*64+(((lx[i]+4>>3)+c)&63)]]==1)break;
      if(i>=0)continue; g=chrof(t); q=target_rgb(0x1000|(TCTL[28]&7)<<8|g[27]); if((q>>16&255)>=24||(q>>8&255)>=24||(q&255)>=24)seen++; } }
  if(row>=28){ if(seen>5){ sky=1; clean=0; } else if(++clean>20)sky=0; row=seen=0; }
}
static void clear_back(void){ u32 *p=(u32*)BACKP,n=RING*LINE/4; while(n--)*p++=0; }
static __attribute__((noinline,optimize("Os"))) u8 in_order(u8 *rank,u8 used){
  s16 last=9,k; u16 i; for(i=0;i<3;i++)for(k=npfl[i]-1;k>=0;k--){ u8 v=pfl[i][k]; if(!(used>>v&1))continue; if(rank[v]>last)return 0; last=rank[v]; } return 1; }
/* A layer that begins to show joins one that moves with it: only its own cells are drawn. */
static __attribute__((noinline,optimize("Os"))) u8 join_layer(u8 v,u8 *rank,u8 used,u32 *pos){
  u16 i,r,c; s16 k,m; for(i=0;i<3;i++){ u8 n=npfl[i]; if(!n||n>3)continue; for(k=0;k<n;k++)if(pos[pfl[i][k]]!=pos[v])break; if(k<n)continue;
    for(k=n;k>=0;k--){ for(m=n;m>k;m--)pfl[i][m]=pfl[i][m-1]; pfl[i][k]=v; npfl[i]=n+1; if(in_order(rank,used))goto in; for(m=k;m<n;m++)pfl[i][m]=pfl[i][m+1]; npfl[i]=n; } }
  return 0;
in: for(r=0;r<ROWS;r++){ u16 y=rowmap[i][r],*a,*q; if(y==255)continue; a=lmap[v]+y*64; q=SHADOW+SHROW(v,y); for(c=64;c;c--){ u16 t=*a++; *q++=CLS[t]?~t:t; } }
  return 1;
}
static __attribute__((noinline,optimize("Os"))) u8 native_setup(void){                                         /* can this frame be shown natively? */
  u8 ord[4]={0,1,2,3}; u16 i; s16 k; u8 n=0,used,l[3][4],c[3]={0,0,0}; u8 *g=PALRAM+0xb001;
  if((TCTL[20]&15)!=1||(TCTL[21]&15)!=7)return 0;                      /* one layer fixed behind, the text in front, four between */
  for(i=0;i<4;i++){ u16 v=TCTL[16+i]&15; if(v<2||v>6)return 0; for(k=i;k&&(TCTL[16+ord[k-1]]&7)>v;k--)ord[k]=ord[k-1]; ord[k]=i; }
  if((g[0]<<8|g[2])!=0x4a||(g[4]<<8|g[6])!=0x16a||(g[7]<<8|g[9])!=0x21||(g[11]<<8|g[13])!=0x101)return 0;
  { u8 cpu=roz_needs_cpu(),b=0; for(i=0;i<6;i++)b|=1<<(TCTL[24+i]&7); planebk=255; if(cpu)return 0;
    static u8 had=255; static u16 was; if(planelay|roz_native){ u16 k; for(i=0;b>>i&1;i++); planebk=0x10|i; k=GFXCTL&0xf00|planebk; if(k!=was||nframe<2){ was=k; for(k=0;k<BANDS*2;k++)fill8(TB(0,k)+(i<<8),0,32); } }
    if(planebk!=had){ if(had!=255)plane_gone(had); if(planebk==255)was=0; had=planebk; } }
  { static const u8 adj[4]={4,2,1,0}; u32 pos[4]; u8 keep=native==2,g; used=0;
    for(k=0;k<4;k++){ lmap[k]=VRAM+((u32)k<<12); lbank[k]=TCTL[24+k]&7; lx[k]=TCTL[k*4+1]+44+adj[k]&511; ly[k]=TCTL[k*4+3]+24&511; }
    if(planelay){ lmap[0]=PMAP; lbank[0]=planebk&7; plane_map(); } else was=0;
    for(k=0;k<4;k++){ u16 x=lx[k],y=ly[k]; if(layer_used(k))used|=1<<k; pos[k]=(u32)y<<16|x; }
    { u8 in=0,rank[4]; for(k=0;k<4;k++)rank[ord[k]]=k;                /* only the layers that show count: moving one means drawing everything again */
      for(i=0;i<3;i++)for(k=0;k<npfl[i];k++)in|=1<<pfl[i][k];
      if(keep) for(g=0;g<4;g++) if((used&~in)>>g&1){ in|=1<<g; keep=join_layer(g,rank,used,pos); if(!keep)break; }
      if(!in_order(rank,used))keep=0; }
    if(keep) for(i=0;i<3;i++){ s16 m=0; u32 at0=0; u8 got=0;            /* keep the current split while it holds; an empty layer that goes its own way just leaves it */
      for(k=0;k<npfl[i];k++) if(!k||(!got&&used>>pfl[i][k]&1)){ at0=pos[pfl[i][k]]; got=used>>pfl[i][k]&1; }
      for(k=0;k<npfl[i];k++){ u8 v=pfl[i][k]; if(pos[v]==at0)pfl[i][m++]=v; else if(used>>v&1){ keep=0; pfl[i][m++]=v; } }
      npfl[i]=m; }
    if(keep) for(i=0;i<3;i++){ c[i]=npfl[i]; for(k=0;k<c[i];k++)l[i][k]=pfl[i][c[i]-1-k]; }
    else { s16 j; for(j=3;j>=0;j--) if(used>>(k=ord[j])&1){ if(n&&(n==3||pos[k]==pos[l[n-1][0]])&&(j||n>1)) l[n-1][c[n-1]++]=k; else { l[n][0]=k; c[n]=1; n++; } } }
    for(g=0;g<3;g++){ s16 x=c[g]?pos[l[g][0]]&511:64; psx[g]=x<64?x+512:x; } }
  sky_visible();
  { static u8 osky; u8 same=osky==sky; osky=sky; front0=1; for(i=0;i<3;i++){ u8 eq=npfl[i]==c[i]; npfl[i]=c[i]; for(k=0;k<c[i];k++){ u8 v=l[i][c[i]-1-k]; if(pfl[i][k]!=v)eq=0; pfl[i][k]=v; } if(!eq){ same=0; if(!i)front0=0; } }
    { static u8 bk[4]; static u16 goal[3]; static u8 still[3]; for(i=0;i<4;i++){ u8 v=lbank[i]|(i?0:planelay<<3); if(v!=bk[i]&&used>>i&1){ same=0; front0=0; } bk[i]=v; } masks=c[2]||sky;
      for(i=0;i<3;i++){ u16 m=c[i]?ly[pfl[i][0]]:0; if(m!=goal[i]){ goal[i]=m; still[i]=0; } else if(still[i]<255)still[i]++; }
      { u8 f=sky&&(flat||goal[1]!=24); if(f!=flat){ flat=f; flatnew=1; same=0; backm=f?0:BANDS-1; for(i=0;i<BANDS;i++)bandmap[1][i]=255; } }
      vmove=still[0]<6; ypos[0]=goal[0];
      { s16 d=(goal[1]-ypos[1])&511; if(d>255)d-=512;                 /* over the fixed layer by whole bands: its colours change places too */
        if(!sky||flat||native!=2||!same||d>79||d<-79||(d&&still[1]>10)){ if(d&&sky&&!flat)sky_poison(); ypos[1]=goal[1]; } else if(d>8||d<-8){ ypos[1]=ypos[1]+(d>0?(d+7)&~15:-((7-d)&~15))&511; sky_poison(); } }
      if(c[2]){ s16 d=(goal[2]-ypos[1])&511,e; if(d>255)d-=512; e=d-fardy;                                                /* and they share these colours */
        if(e&&(native!=2||!same||e>8||e<-8||(still[1]>10&&still[2]>10))){ fardy=d; full[2]=1; } } else fardy=0;
      ypos[2]=(ypos[1]+fardy)&511; for(i=0;i<3;i++)fine[i]=ypos[i]&7; }
    same0=same; if(!same)newset=1; if(!same&&native==2){ idle_flip(); blit_wait(); if(sky)sky_poison(); if(!c[1])clear_back(); if(!front0){ if(!c[0])dmgfull[0]=dmgfull[1]=dmgfull[2]=1; poison(0); } poison(1); poison(2); } }
  return 1;
}
static __attribute__((noinline,optimize("Os"))) void native_enter(void){ was=0;
  u32 *p,n; u16 i; Rect *r;
  idle_flip(); blit_wait(); COPPER[5]=0x0201;
  p=(u32*)BACKP; n=2*RING*LINE/4; while(n--)*p++=0;
  p=(u32*)F(0x920000); n=0x84000/4; while(n--)*p++=0; p=HWT; n=0x5000/4; while(n--)*p++=0; fill8(HWT,NOPEN,512); p=(u32*)BOBT(15); n=0x1000/4; while(n--)*p++=0;
  full[0]=full[1]=full[2]=0; flatnew=1; for(i=0;i<BANDS;i++)bandmap[0][i]=bandmap[1][i]=255;
  for(i=0;i<=QHW;i++){ palchg[i]=1; bandver[i<BANDS?i:0]=++bvgen; Q[i].n=0; Q[i].flag=0; Q[i].cool=8; Q[i].runs=0; Q[i].tol=3000; }
  for(i=0;i<256+HWB;i++){ hwtag[i]=0xffffffff; hwtver[i]=hwver; } for(i=0;i<256;i++)hwlast[i]=0; { u32 *q=SIG(0,0,0); for(i=0;i<128*46;i++)*q++=0xffffffff; q=SIG(2,0,0); for(i=0;i<64*46;i++)*q++=0xffffffff; } for(i=0;i<NSM+NLG;i++){ bobs[i].k1=0xffffffff; bobs[i].used=nframe-1000; }
  sheeton=0; p=(u32*)F(0x41c000); n=0x2000/4; while(n--)*p++=0;
  p=(u32*)rztag; n=RZN*2; while(n--)*p++=0;
  { s16 k; for(k=-255;k<256;k++)sqr[k]=(s32)k*k; } p=TTG; n=4096; while(n--)*p++=0xffffffff;
  p=(u32*)HUDP; n=NHUD*2432/4; while(n--)*p++=0;
  for(i=0;i<28*36;i++)hudshadow[i]=0xffff; for(i=0;i<NHUD;i++){ strips[i].key=0; strips[i].used=nframe-1000; }
  CUSTL(0x44)=0xffffffff; CUST(0x9c)=0x0040; CUST(0x9a)=0x8040;
  dmgfull[0]=dmgfull[1]=dmgfull[2]=1; ndmg[0]=ndmg[1]=ndmg[2]=0;
  poison(0); poison(1); poison(2); sky_poison(); newset=1; front0=0; native=2;
}
static __attribute__((noinline,optimize("Os"))) void native_leave(void){ u8 *q=(u8*)chg; u16 k=sizeof chg; idle_flip(); blit_wait(); show=disp=0; CUST(0x9a)=0x0040; CUST(0x96)=0x0020; make_copper(); COPPER[5]=0x0201; CUSTL(0x80)=(u32)COPPER; CUST(0x88)=0; while(k--)*q++=1; { u32 *p=(u32*)F(0x9a8000),n=0x28000/4; while(n--)*p++=0; p=(u32*)SCR(0); n=2*0x12000/4; while(n--)*p++=0; } flush_colors(); make_copper(); set_screen(0); native=0; }
static void render_native(u8 b){
  u16 i,p; nframe++;
  if(pal_dirty){ pal_dirty=0; palnew=30; for(i=0;i<=QHW;i++)palchg[i]=1; }
#ifdef DBG
  dbg[0]=dbg[1]=dbg[2]=0; dbg[3]=full[0]<<12|full[1]<<8|same0<<4|(ypos[0]&15);
#endif
  collect(); plane_moves(); pack(); see(); recolour(new_bands());
  window(1,newset); window(0,newset&&!front0); window(2,newset); newset=0; blit_wait(); if(sheet)sheet_update(); update_cells(1);
  update_cells(2); merge_back(b);
#ifdef CHECK
  check(b);
#endif
  update_cells(0); restore(b);
  { u16 any=0; for(i=0;i<nobj;i++) if(!obj[i].hw)any|=1<<obj[i].pri;
  maskp=MASKS; for(p=0;p<8;p++){       /* the plane goes under the objects of its own priority */
    if(sheet&&p==rozpri)sheet_draw(b); else if(roz_native&&p==rozpri) for(i=0;i<nobj;i++) if(obj[i].hw==2)bob_draw(obj+i,b);
    if(any>>p&1) for(i=0;i<nobj;i++) if(!obj[i].hw&&obj[i].pri==p)bob_draw(obj+i,b); } }
  hud(b); hw_sprites(b); native_palette(); backdrop(); show_copper(b); native_scroll(b); meter(b);
}
