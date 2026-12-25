#include "op1_plugin.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
int16_t host_sine[8192],host_voice_vel[6],host_voice_env[128],host_knobs[8][8],host_accel[3];
int32_t host_pitch_inc[128];
uint8_t host_voice_mem[216],host_shift;
int host_slot;
const uint8_t *host_sample_buffer[8];
volatile uint8_t op1_fx_page[3][4],op1_eng_page[4];
int16_t host_fx_knobs[3][8],host_fx_meter[3];
void *host_fx_scratch[3];
#include "op1_input.h"
int16_t host_t2[8];
#ifdef INPUT
extern const op1_input_engine_t ENGINE;
#define VOICE ENGINE.voice
#elif defined(SUM)
extern const op1_engine_sum_t ENGINE;
#define VOICE ENGINE.voice
#else
extern const op1_engine_t ENGINE;
#define VOICE ENGINE
#endif
#ifdef VOX
extern int16_t vox_host_carrier[64];
#endif
static int16_t buffer[88200], sample[267000];
static double sq(double x){return x*x;}
static int16_t source(double t,double hz){
 double a=2*M_PI*hz*t, env=(1-exp(-200*t))*(.25+.75*exp(-4*t));
 return (int16_t)(env*(10500*sin(a)+4200*sin(2*a)+2800*sin(3*a)+1800*sin(5*a)+900*sin(7*a)));
}
int main(int argc,char **argv){
 if(argc<14)return 2;
 if(argc>14){
  int n=atoi(argv[14]);
  if(n<1||n>OP1_ENGINE_DATA_MAX||argc<15+(n*8+14)/15)return 3;
  unsigned char data[OP1_ENGINE_DATA_MAX];
  for(int i=0;i<n;i++){
   int word=15+i*8/15,shift=i*8%15;
   unsigned v=atoi(argv[word])>>shift;
   if(shift>7)v|=atoi(argv[word+1])<<(15-shift);
   data[i]=v;
  }
  op1_engine_data_store(0,"infekt",data,n);
 }
 int16_t *k=host_knobs[0];
 for(int i=0;i<8;i++)k[i]=atoi(argv[1+i]);
 for(int i=0;i<4;i++)host_t2[i]=atoi(argv[9+i]);
 double hz=ldexp(261.6255653,atoi(argv[13]));
 for(int i=0;i<8192;i++)host_sine[i]=lrint(32767*sin(2*M_PI*i/8192));
 for(int i=0;i<128;i++){host_pitch_inc[i]=llround(4294967296.*hz/88200);host_voice_env[i]=32767;}
 host_voice_vel[0]=127<<8;
#ifdef GRAIN
 host_sample_buffer[0]=(uint8_t*)sample;
 for(int i=0;i<88200;i++){sample[2088+i]=source(i/44100.,261.6255653);sample[2+i/256]=16000;}
#endif
#ifdef INPUT
 ENGINE.reset(0,44100);
#endif
 const double attack=180+42000*sq(host_t2[0]/32767.),decay=240+66000*sq(host_t2[1]/32767.);
 const double sustain=host_t2[2]/32767.,release=500+31000*sqrt(host_t2[3]/32767.);
 double held=0,prev=0;
 void *id=OP1_VOICE(0);
 if(VOICE.note_on)VOICE.note_on(id,k);
 const int gate=882*64;
 for(int start=0;start<88200;start+=64){
  if(start==gate&&VOICE.note_off)VOICE.note_off(id);
  int16_t block[128]={0},bus[64]={0},input[64]={0};
  if(VOICE.render)VOICE.render(id,block,k);
  for(int i=0;i<64;i++){
   int t=start+i;
   if(t<gate)held=t<attack?t/attack:sustain+(1-sustain)*exp(-4*(t-attack)/decay);
   double gain=held;
   if(t>=gate)gain*=sq(fmax(0,1-(t-gate)/release));
#ifdef OWN
   gain=1;
#endif
   bus[i]=lrint(gain*(prev+2.*block[2*i]+block[2*i+1])*.25);
   prev=block[2*i+1];
#ifdef INPUT
#ifdef SNAP_TEST_INPUT
   // Gently drift through a semitone so correction speed and strength are audible.
   double sec=t/44100.;
   input[i]=source(sec,hz*.5*(1.027+.013*sin(5*sec)));
#else
   input[i]=source(t/44100.,hz*.5);
#endif
#endif
  }
#ifdef SUM
  if(ENGINE.block)ENGINE.block(bus,start==0);
#endif
#ifdef VOX
  memcpy(vox_host_carrier,bus,sizeof(bus));
#endif
#ifdef INPUT
  ENGINE.process(input,bus,k,44100);
#endif
  for(int i=0;i<64 && start+i<88200;i++){
    int t=start+i;
    buffer[t]=lrint(bus[i]*fmin(1,fmin(t/100.,(88199-t)/4400.)));
  }
 }
 int peak=1;
 for(int i=0;i<88200;i++)if(abs(buffer[i])>peak)peak=abs(buffer[i]);
 double level=fmin(5.,8700./peak);
 for(int i=0;i<88200;i++)buffer[i]=lrint(buffer[i]*level);
 return fwrite(buffer,sizeof(buffer),1,stdout)==1?0:1;
}
