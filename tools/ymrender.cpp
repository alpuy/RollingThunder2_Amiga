// ymrender LOG SECONDS OUT : renders each YM2151 channel of a tools/snd.sh log on its own (needs ymfm).
// OUT = 8 interleaved signed 16-bit streams (one per channel, mono) at 3579545/64 Hz.
#include "ymfm_opm.h"
#include <cstdio>
#include <cstdlib>
#include <vector>
struct Host:ymfm::ymfm_interface{};
int main(int c,char**v){ struct W{double t;int r,d;}; std::vector<W> w; FILE*f=fopen(v[1],"r"); double t;char k;int r,d; if(!f||c<4)return 1;
  while(fscanf(f,"%lf %c %x %x",&t,&k,&r,&d)==4)if(k=='Y')w.push_back({t,r,d}); fclose(f);
  double rate=3579545/64.0; long n=long(atof(v[2])*rate); std::vector<short> o(n*8);
  for(int ch=0;ch<8;ch++){ Host h; ymfm::ym2151 y(h); y.reset(); size_t i=0; ymfm::ym2151::output_data s;
    for(long j=0;j<n;j++){ while(i<w.size()&&w[i].t*rate<=j){ if(w[i].r!=8||(w[i].d&7)==ch){ y.write_address(w[i].r); y.write_data(w[i].d);} i++; }
      y.generate(&s); int m=(s.data[0]+s.data[1])/2; o[j*8+ch]=m>32767?32767:m<-32768?-32768:m; } }
  f=fopen(v[3],"wb"); fwrite(o.data(),2,o.size(),f); fclose(f); }
