// Approximate one-note audition only. No firmware or sequencer is executed.
#include "op1_plugin.h"
#include <math.h>
static double phase, age, tone;
static void model(void *self,int16_t *out,const int16_t *k){
 double a=k[0]/32767.,b=k[1]/32767.,c=k[2]/32767.,d=k[3]/32767.;
 for(int i=0;i<128;i++){
  phase+=2*M_PI*host_pitch_inc[i]/4294967296.;
  age+=1./88200;
#ifdef LAB_MODEL
  // Iter: odd harmonics with a decaying bright attack.
  double strike=c*exp(-age*(3+44*d));
  double f=phase+a*.012*sin(phase*2);
  double y=sin(f)*(1-.52*c)+b*(.48*sin(3*f)+.23*sin(5*f)+.13*sin(7*f))
   +strike*(.53*sin(2*f)+.3*sin(4*f)+.22*sin(9*f));
#else
  // Yokai: use a plucked test voice to illustrate space, echo, warmth and wind.
  static double line[65536];static unsigned pos,randState=1;
  randState=1664525u*randState+1013904223u;
  double air=((randState>>8)/8388608.-1)*d;
  double y=exp(-3*age)*(sin(phase)+.38*sin(2.002*phase)+.27*sin(3.01*phase))
           +.10*air*(.8+.2*sin(9*age));
  double early=line[(pos-3587)&65535]*.36+line[(pos-6261)&65535]*.27;
  double echo=line[(pos-19741)&65535];
  tone+=(y+a*early+.7*b*echo-tone)*(.86-.81*c);
  line[pos++&65535]=tone*.76;
  y=tone;
#endif
  out[i]=lrint(13000*tanh(y));
 }
}
const op1_engine_t ENGINE={0,model,0,{0}};
