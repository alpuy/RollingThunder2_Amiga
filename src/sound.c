/* Sound: replaces the 6809 program. Plays the sequences made by tools/sndconv.py on the four Paula channels.
   Samples stay in fast RAM; every channel loops over a small chip ring that sound_tick refills ahead of the play position.
   Requests use the arcade protocol in DPRAM: flag bit 6 = start, 0x80 = playing, 0 = free, bit 1 = fade out, bit 0 = quiet. */
#define SDIR   ((u32*)F(0x462000))                 /* 'RT2S', samples, then {pointer,length,loop}, then [bank][group][code] */
#define RING(c) ((u8*)0x24800+(c)*RLEN)
#define RLEN   2048
#define AUD(c,r) CUST(0xa0+(c)*16+(r))
typedef struct{ const s8 *d; u32 len,loop,pos; s32 lead,tail; u32 rem; u16 wr,per; u8 on,vol,own,start; } Voice;
typedef struct{ const u8 *p; u8 wait,on,chan,pend; volatile u16 *flag; } Player;    /* 0 music, 1 and 2 effects */
static Voice vo[4]; static Player pl[3]; static u32 *sdir,*scmd; static u16 snd_e; static u16 fade,oldper; static u8 dmaoff;
static u16 eclock(void){ u8 h,l; do{ h=*(volatile u8*)0xbfd500; l=*(volatile u8*)0xbfd400; }while(h!=*(volatile u8*)0xbfd500); return h<<8|l; }
static void set_vol(u16 c){ u16 v=vo[c].vol; if(!vo[c].own&&fade) v=v*(256-fade)>>8; AUD(c,8)=v; }
static void quiet(u16 c){ vo[c].on=0; AUD(c,8)=0; CUST(0x96)=1<<c; }
static void put(Voice *v,u16 c,u16 n){                    /* appends n samples to the ring */
  u8 *r=RING(c);
  v->lead+=n;
  while(n){
    u32 k=n,m; u8 *q=r+v->wr;
    m=RLEN-v->wr; if(k>m)k=m;
    if(v->pos<v->len){ const u8 *s=(const u8*)v->d+v->pos; m=v->len-v->pos; if(k>m)k=m; v->pos+=k; m=k>>5; while(m--){ u32 *x=(u32*)q; const u32 *y=(const u32*)s; *x++=*y++; *x++=*y++; *x++=*y++; *x++=*y++; *x++=*y++; *x++=*y++; *x++=*y++; *x++=*y++; q=(u8*)x; s=(const u8*)y; } m=k>>2&7; while(m--){ *(u32*)q=*(u32*)s; q+=4; s+=4; } m=k&3; while(m--)*q++=*s++;
      if(v->pos==v->len&&v->loop!=0xffffffff) v->pos=v->loop; }
    else { if(v->tail<0) v->tail=v->lead-n; m=k>>2; while(m--){ *(u32*)q=0; q+=4; } m=k&3; while(m--)*q++=0; }
    v->wr=(v->wr+k)&(RLEN-1); n-=k;
  }
}
static __attribute__((noinline,optimize("Os"))) void note(Voice *v,u16 c,u16 s,u16 per,u16 vol,u16 own){
  u32 *e=sdir+4+s*3;
  if(v->on&&!v->start&&v->per>oldper) oldper=v->per;
  v->d=(const s8*)F(e[0]); v->len=e[1]; v->loop=e[2]; v->pos=0; v->lead=0; v->tail=-1; v->rem=0; v->wr=0; v->per=per; v->vol=vol; v->own=own; v->on=1; v->start=1;
  dmaoff|=1<<c;
}
static __attribute__((noinline,optimize("Os"))) void stop(Player *p,u16 n){ u16 c; for(c=0;c<4;c++) if(vo[c].own==n&&vo[c].on){ quiet(c); vo[c].own=0; vo[c].start=0; dmaoff&=~(1<<c); } if(p->on){ p->on=0; *p->flag=0; } }
static __attribute__((noinline,optimize("Os"))) void play(Player *p,u16 n){
  const u8 *q; if(!p->on) return; if(p->wait){ p->wait--; return; }
  q=p->p;
  for(;;){ u8 b=*q++; u16 c=b&3; Voice *v;
    if(b<0x80){ p->wait=b; break; }
    if(b==0xc0){ q-=q[0]<<24|q[1]<<16|q[2]<<8|q[3]; continue; }      /* the distance counts from the byte after 0xc0 */
    if(b==0xc1){ p->on=0; *p->flag=0; break; }
    if(n) c=p->chan;
    v=&vo[c]; { u8 mine=v->own==n||!v->on||n; b&=0xf0;
      if(b==0x80){ if(mine) note(v,c,q[0],q[1]<<8|q[2],q[3],n); q+=4; }
      else if(b==0x90){ if(v->on&&v->own==n){ v->per=q[0]<<8|q[1]; AUD(c,6)=v->per; } q+=2; }
      else if(b==0xa0){ if(v->on&&v->own==n){ v->vol=*q; if(!v->start) set_vol(c); } q++; }
      else if(v->on&&v->own==n){ quiet(c); v->start=0; dmaoff&=~(1<<c); } }
  }
  p->p=q;
}
static __attribute__((noinline,optimize("Os"))) void request(u16 g,u16 s,volatile u16 *f){          /* g: 0 = $200, 1 = $400, 2 = $800 */
  u8 code=f[-1]; u32 *t=scmd+g*0x60; u32 a; u16 n; Player *p;
  if(*(volatile u16*)F(0x460ff2)&0x80) t+=3*0x60;
  a=code<0x60?t[code]:0; n=g==1&&s<5||g==0&&s==7?0:(s==4||s==5)?1:2; p=&pl[n];
  if(n==0&&g==0&&p->on&&p->flag!=f){ *f=0; return; }
  stop(p,n);
  if(!a){ *f=0; return; }
  p->p=(const u8*)F(a); p->wait=0; p->on=1; p->chan=n==1?3:2; p->flag=f; *f=0x80; if(!n) fade=0;
}
void sound_tick(void){
  u16 e,d,c,i; u32 cck; Voice *v;
#ifdef NOSOUND
  return;
#endif
  if(!sdir) return;
  e=eclock(); d=snd_e-e; snd_e=e; cck=(u32)d*5; oldper=0; dmaoff=0;
  for(c=0,v=vo;c<4;c++,v++) if(v->on){ u32 k; v->rem+=cck; k=v->rem/v->per; v->rem-=k*v->per; v->lead-=k; if(v->tail>=0){ v->tail-=k; if(v->tail<0){ quiet(c); v->own=0; continue; } }
    if(v->lead<0){ v->wr=(v->wr-v->lead)&(RLEN-1); v->lead=0; } }              /* late: go on from the play position */
  { static const u16 base[3]={0x200,0x400,0x800}; for(i=0;i<3;i++){ volatile u16 *f=(volatile u16*)(F(0x460022)+base[i]); for(c=0;c<8;c++,f+=2) if(*f&0x40) request(i,c,f); } }
  for(i=0;i<3;i++) if(pl[i].on&&!(*pl[i].flag&0xc0)) stop(&pl[i],i);
  if(pl[0].on){ u16 f=*pl[0].flag,o=fade; if(f&2){ if(++fade>=256) { stop(&pl[0],0); fade=0; } } else fade=f&1?192:0; if(fade!=o) for(c=0;c<4;c++) if(vo[c].on) set_vol(c); }
  for(i=0;i<3;i++) play(&pl[i],i);
  if(dmaoff) CUST(0x96)=dmaoff;
  e=eclock();
  for(c=0,v=vo;c<4;c++,v++) if(v->on){ s32 need=((59605UL*3)/v->per+19&~3)-v->lead; if(need>RLEN-16-v->lead)need=RLEN-16-v->lead; if(need>=4) put(v,c,need&~3); }
  if(dmaoff){
#ifndef NOWAIT
    if(oldper) while((u16)(e-eclock())<oldper*2/5+4);                           /* let the old note's DMA finish */
#endif
    for(c=0,v=vo;c<4;c++,v++) if(v->start){ v->start=0; CUSTL(0xa0+c*16)=(u32)RING(c); AUD(c,4)=RLEN/2; AUD(c,6)=v->per; set_vol(c); }
    CUST(0x96)=0x8200|dmaoff;
  }
}
void sound_init(void){
  u16 c; for(c=0;c<4;c++) AUD(c,8)=0; CUST(0x96)=0xf; CUST(0x9e)=0xff;
  *(volatile u8*)0xbfde00=0; *(volatile u8*)0xbfd400=0xff; *(volatile u8*)0xbfd500=0xff; *(volatile u8*)0xbfde00=0x11;  /* CIA-B timer A runs free */
  if(SDIR[0]==0x52543253){ sdir=SDIR; scmd=SDIR+4+SDIR[1]*3; } snd_e=eclock();
}
