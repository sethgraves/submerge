/* SPDX-License-Identifier: MPL-2.0
 * The port (app/dsp/sub.c), offline: c_render OUT.f32 SECONDS key=value ... (the sketch's names; L0 L1 L2: the layers)
 * cc -O2 -DPLAT_HOST -I base/include -I app/dsp app/sketch/c_render.c -lm -o build/c_render */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sub.c"
uint32_t plat_ticks24(void){return 0;}
int main(int argc,char**argv){
 const char*out=argv[1];double secs=atof(argv[2]);
 for(int a=3;a<argc;a++){char k[32];float v;if(sscanf(argv[a],"%31[^=]=%f",k,&v)!=2)continue;
  volatile sb_cfg_t*c=&sb_cfg;
#define F(n) if(!strcmp(k,#n))c->n=v;
  F(filter)F(water)F(echo)F(pressure)F(res)F(len)F(lfilter)F(noise)F(nsend)F(kick)F(tail)F(kdrive)F(ksend)F(dark)F(wow)F(motion)F(hats)F(pings)F(hiss)F(master)F(swing)F(tempo)F(grit)F(slevel)F(ssend)F(sgrit)F(sspeed)F(spitch)F(density)F(clap)F(cfilter)F(ctail)F(csend)
  if(!strcmp(k,"root"))c->root=v; if(!strcmp(k,"shape"))c->shape=v; if(!strcmp(k,"oct"))c->oct=v; if(!strcmp(k,"pattern"))c->pattern=v; if(!strcmp(k,"etime"))c->etime=v; if(!strcmp(k,"cplace"))c->cplace=v+1; if(!strcmp(k,"clapoff"))c->cplace=0;
  if(!strcmp(k,"L0"))c->layer[0]=v; if(!strcmp(k,"L1"))c->layer[1]=v; if(!strcmp(k,"L2"))c->layer[2]=v; if(!strcmp(k,"kickon"))c->kick_on=v;}
 sb_init();sb_cfg.run=1;
 for(int a=3;a<argc;a++){int m;if(sscanf(argv[a],"siren=%d",&m)==1){sb_render((int32_t[512]){0},1,0.5f);sb_siren(m,1);}}
 long N=(long)(secs*44100);FILE*f=fopen(out,"wb");static int32_t b[512];
 for(long i=0;i<N;i+=256){int n=N-i<256?N-i:256;sb_render(b,n,0.5f);for(int j=0;j<2*n;j++){float x=b[j]/8388000.0f*2.0f;fwrite(&x,4,1,f);}}
 fclose(f);fprintf(stderr,"bad %u limited %u kicks %u\n",sb_bad,sb_limited,sb_kicks);}
