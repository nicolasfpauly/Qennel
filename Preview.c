#include "Preview.h"
#include <math.h>
#include <string.h>
uint32_t engine_host_pitch[128];
#define DECL(e) void e##_note_on(void*,const int16_t*); void e##_render(void*,int16_t*,const int16_t*); void e##_note_off(void*,const int16_t*)
DECL(wavetable); DECL(taffy); DECL(pew); DECL(elg); DECL(reactor);
typedef struct {
 void (*on)(void*,const int16_t*);
 void (*render)(void*,int16_t*,const int16_t*);
 void (*off)(void*,const int16_t*);
} Voice;
#define V(e) { e##_note_on,e##_render,e##_note_off }
static const Voice voices[]={V(wavetable),V(taffy),V(pew),V(elg),V(reactor)};
static double curve(int x){double f=x/32767.;return f*f;}
void q_render(int engine,const int16_t *k,const int16_t *env,int octave,int16_t *out){
 const int frames=88200,gate=882*64;
 memset(out,0,sizeof(*out)*frames);
 if(engine<0||engine>=5||octave < -4||octave>4)return;
 Voice voice=voices[engine];
 // SDK voice zero is identified by its address. Host engines never dereference this token.
 void *id=(void*)(uintptr_t)0xffb00000;
 for(int i=0;i<128;i++)engine_host_pitch[i]=llround(4294967296.*ldexp(261.6255653,octave)/88200.);
 const double attack=180+42000*curve(env[0]),decay=240+66000*curve(env[1]);
 const double sustain=env[2]/32767.,release=500+31000*sqrt(env[3]/32767.);
 double held=0,prev=0;
 int16_t block[128];
 voice.on(id,k);
 for(int start=0;start<frames;start+=64){
  if(start==gate)voice.off(id,k);
  voice.render(id,block,k);
  for(int i=0;i<64 && start+i<frames;i++){
   int t=start+i;
   // Approximate stock ADSR and low-pass before decimation to 44.1 kHz.
   if(t<gate)held=t<attack?t/attack:sustain+(1-sustain)*exp(-4*(t-attack)/decay);
   double gain=held;
   if(t>=gate){double x=fmax(0,1-(t-gate)/release);gain*=x*x;}
   double sample=(prev+2.*block[2*i]+block[2*i+1])*.25;
   prev=block[2*i+1];
   out[t]=(int16_t)lrint(sample*gain*.38);
  }
 }
}
