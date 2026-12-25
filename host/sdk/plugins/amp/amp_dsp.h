/* Original fixed-point input strip; no TE algorithm or artwork. GPL-3.0-or-later with OP-1 permission. */
#ifndef AMP_DSP_H
#define AMP_DSP_H
#include <stdint.h>
#include "amp_voices.h"
#include "amp_cabs.h"
#include "amp_ua.h"
#include "woof/wf_dsp.h"
/* xh: pre-drive input ring, clipped (2x interpolation); dh: the same unclipped (dry delay); wo/we: shaped odd/even 2x samples;
 * lx/ly/le, bx/by/be: the voice's low cuts and biquads, int16 history plus the rounding remainder (error feedback). */
typedef struct { int32_t dc_x,dc_y,low,env,gain,volume,tilt,drive;uint32_t rate;int fade;
 int32_t gate,hold,open,sag;unsigned pos;int32_t blk[64],dh[8];int16_t xh[8],wo[8],we[4];
 int16_t lx[2],ly[2];uint16_t le[2];int16_t bx[3][2],by[3][2];uint16_t be[3];
 int32_t pre[2],hs[4],ls[4];int16_t dx[2],dy[2];uint16_t de;   /* cascade voices: pre-EQ and per-stage one-pole states (Q8) */
 int32_t eqs[3];int16_t eqk[3];
 int16_t qx[AMP_PV_BQ][2],qy[AMP_PV_BQ][2];uint16_t qe[AMP_PV_BQ];   /* CLEAN CRUNCH FUZZ (amp_pv_pass): the chain's biquads */
 int16_t tx[AMP_ST_BQ][2],ty[AMP_ST_BQ][2];uint16_t te[AMP_ST_BQ];int32_t sd[AMP_ST_STAGES],ss[AMP_ST_STAGES],sl[AMP_ST_STAGES],ps[2];   /* LEAD BASS METAL (amp_st_pass): biquads, stages' one-poles (Q14), METAL's pre-gain shelves (Q14) */
 int gate_sel,char_sel;
 int32_t uvol;   /* VOL (2 x word 0, Q15: 32768 at 50 %), smoothed; the last stage of amp_dsp_process (amp_vol) */
 int32_t tss[2];   /* METAL's Tube Screamer: high-pass and low-pass states (Q14) */
 int32_t lam;   /* the voice's output level on Drive (amp_level, Q15), set a block; the passes put it on the wet after the knee */
 int32_t lg,lm;   /* lam split around the knee (amp_lam_split): lg in front of it, lm after; lg x lm = lam */
 int32_t cwet;   /* CAB: the voice's own make-up on the wet path, in front of the pass's knee (Q15, 32768 = none; amp_dsp_process) */
 int32_t crisp,crlp;   /* TONE's top (amp_crisp): the shelf's amount now (Q15, 0 = skipped) and its low-pass state */
 amp_st cw;int32_t cpos,cbuilt,csag,senv,sslow,kin,kout,kin0,kout0;int16_t cdyn[AMP_CHAR_DYN];int cvi;
 /* CAB (amp_cab_*): cab = the IR to play (AMP_CAB_TAPS Q15 taps, 0: VOICE), set by the owner before each block;
  * cab_cur the one playing; the speaker-less working rows; the FIR's input history (amp_fir) */
 const int16_t *cab,*cab_cur;amp_pv cpv;amp_st cst;amp_voice cv;
 amp_ua uw,cua;int32_t upos,ubuilt,us[5];   /* AMP_UA: CHAR's working row, its position (Q12, -1: snap) and the built one, the cab copy; the 2x chain's states */
 wf_state wf;int wfm;int16_t wdry[16];unsigned wdi;int16_t wlast;   /* GROWL, WHINE (amp_woof_pass): Woof's state, its model (-1: none yet), the dry delay, 22,050's last input */
 int16_t fir[AMP_CAB_TAPS+64+2] __attribute__((aligned(4))); } amp_dsp;   /* kin/kout: METAL's sag at the power amp's knee (Q15, this block's target; kin0/kout0 the last block's) */   /* CHAR (METAL): the working row, position (Q12, -1: snap), the row's position and sag */   /* GATE: 0 the voice's own, 1 off, 2.. a threshold (amp_gate_thr); amp.c sets it from the sound's record */   /* BASS MID TREBLE: the split's one-pole states (Q8), the bands' gains now (Q12) */
#define AMP_METAL 6         /* METAL's voice index (CHAR, its sag, its own pass) */
#define AMP_CHAR_STEPS 21   /* CHAR (Shift + green, the sound's record value 1): 0 .. 100 in steps of 5 */
static inline int32_t amp_clip(int32_t x){return x>32767?32767:x< -32768?-32768:x;}
static inline int32_t amp_abs(int32_t x){return x<0?-x:x;}
/* Operands bounded to |a|<=131072 and nonnegative b<=8*32768. No 64-bit helper in audio. */
static inline int32_t amp_mul(int32_t a,int32_t b){return a*(b>>15)+(a>>15)*(b&32767)+(((a&32767)*(b&32767)+16384)>>15);}
/* One 16x16 multiply (a single Blackfin MAC). Sums use uint32 so partial sums may wrap; the final results fit. */
static inline uint32_t amp_m16(int16_t a,int16_t b){return (uint32_t)((int32_t)a*b);}
/* Host probe (-DAMP_PROBE, test/vol_check.py): per stage the peak |x| and the samples over the stage's limit; nothing
 * in a build. 0 front end, 1 the pass's knee input, 2 the pass's output (before its 16-bit clip), 3 VOL's product (the
 * last stage; over: past full scale, into amp_oknee), 4 the IR's sum, 5 the knee after the IR, 6 the EQ's tube input,
 * 7 the output at full scale. */
#ifdef AMP_PROBE
extern int32_t amp_probe_pk[8];extern uint32_t amp_probe_over[8];
#define AMP_PR(i,v,lim) do{int32_t a_=(v)<0?-(v):(v);if(a_>amp_probe_pk[i])amp_probe_pk[i]=a_;if(a_>(lim))amp_probe_over[i]++;}while(0)
#else
#define AMP_PR(i,v,lim) ((void)0)
#endif
static inline int32_t amp_soft(int32_t x){x=amp_clip(x);int32_t x2=(x*x)>>15;return (3*x-((x2*x)>>15))>>1;}
/* The voice word (blue page 2, word 5). Until 3.4 it turned in 5 steps (CLEAN CRUNCH LEAD BASS FUZZ) and saved the
 * steps' centres; from 2026-11-17 in 8 steps (seven voices, the top step METAL again); from 2026-11-30 in 10 (eight
 * voices, KOBZA appended; the two top steps played it); since 2026-12-05 in AMP_STEPS = 12 in the turn order amp_turn
 * (ten voices, GROWL and WHINE added; the two top steps repeat BASS). The voice index (the tables' row) stays the order
 * the voices were added in; only the turn moved. A saved 5-, 8- or 10-step centre still reads as the voice it played
 * (the three tables; the 8-step top step is METAL, the 10-step top two KOBZA); no 12-step centre equals one of them (an
 * odd count would put a centre at 16384, the 5-step LEAD; 14 one at 8192, the 10-step LEAD; 16 one at 2048, the 8-step
 * CLEAN); any other word reads as amp_turn[(word * 12) >> 15]. Unset (<= 0, old patches): CRUNCH. */
#define AMP_STEPS 12
#define AMP_UA 7            /* the voice appended 2026-11-30 (gen_ua.py): two pedals, CHAR morphs between them */
#define AMP_GROWL 8         /* 2026-12-05, from Woof (amp_woof.h): its TUBE */
#define AMP_WHINE 9         /* 2026-12-05, from Woof (amp_woof.h): its WHINE */
/* the turn: CLEAN CRUNCH GROWL LEAD FUZZ HIGH GAIN METAL WHINE KOBZA BASS (BASS BASS) */
static const int8_t amp_turn[AMP_STEPS]={0,1,AMP_GROWL,2,4,5,AMP_METAL,AMP_WHINE,AMP_UA,3,3,3};
static const int16_t amp_old_words[AMP_OLD_VOICES]={3276,9830,16384,22937,29491};
static const int16_t amp_old8_words[8]={2048,6144,10240,14336,18432,22528,26624,30720};   /* 8-step centres: voices 0..6, then METAL */
static const int16_t amp_old10_words[10]={1638,4915,8192,11468,14745,18022,21299,24576,27852,31129};   /* 10-step: voices 0..7, then KOBZA */
static inline int amp_old_index(int16_t w){   /* -> the voice a 5-, 8- or 10-step centre played, -1 for any other word */
 for(int i=0;i<AMP_OLD_VOICES;i++)if(w==amp_old_words[i])return i;
 for(int i=0;i<8;i++)if(w==amp_old8_words[i])return i<AMP_METAL?i:AMP_METAL;
 for(int i=0;i<10;i++)if(w==amp_old10_words[i])return i<AMP_UA?i:AMP_UA;
 return -1;
}
static inline int amp_voice_index(int16_t w){
 if(w<=0)return 1;
 int o=amp_old_index(w);if(o>=0)return o;
 int i=(w*AMP_STEPS)>>15;return amp_turn[i<AMP_STEPS?i:AMP_STEPS-1];
}
/* -> the 12-step centre of the first step that plays voice i */
static inline int16_t amp_voice_word(int i){int k=0;while(k<AMP_STEPS-1&&amp_turn[k]!=i)k++;return (int16_t)(((2*k+1)*32768)/(2*AMP_STEPS));}
/* An old word (or unset) as the 12-step centre of the same voice, so the core's stepped turn
 * ((word * 12) >> 15 +- 1, kn_step_turn) moves from the voice shown; any other word unchanged. */
static inline int16_t amp_word_migrate(int16_t w){
 if(w>0&&amp_old_index(w)<0)return w;
 return amp_voice_word(amp_voice_index(w));
}
static inline void amp_dsp_reset(amp_dsp *s,uint32_t rate){
 s->crisp=s->crlp=0;s->uvol=32768;s->cwet=32768;s->lam=32768;s->lg=s->lm=32768;
 s->dc_x=s->dc_y=s->low=s->env=0;s->gain=32768;s->volume=32768;s->tilt=s->drive=0;s->rate=rate;s->fade=0;
 s->gate=32768;s->hold=s->open=0;s->sag=32768;s->pos=0;
 for(int i=0;i<8;i++){s->xh[i]=s->wo[i]=0;s->dh[i]=0;}
 for(int i=0;i<4;i++)s->we[i]=0;
 for(int i=0;i<2;i++){s->lx[i]=s->ly[i]=0;s->le[i]=0;}
 for(int i=0;i<3;i++){s->bx[i][0]=s->bx[i][1]=s->by[i][0]=s->by[i][1]=0;s->be[i]=0;}
 s->pre[0]=s->pre[1]=0;for(int i=0;i<4;i++)s->hs[i]=s->ls[i]=0;
 s->dx[0]=s->dx[1]=s->dy[0]=s->dy[1]=0;s->de=0;
 s->eqs[0]=s->eqs[1]=s->eqs[2]=0;for(int i=0;i<3;i++)s->eqk[i]=0;s->gate_sel=0;
 for(int i=0;i<AMP_PV_BQ;i++){s->qx[i][0]=s->qx[i][1]=s->qy[i][0]=s->qy[i][1]=0;s->qe[i]=0;}
 for(int i=0;i<AMP_ST_BQ;i++){s->tx[i][0]=s->tx[i][1]=s->ty[i][0]=s->ty[i][1]=0;s->te[i]=0;}
 for(int i=0;i<AMP_ST_STAGES;i++)s->sd[i]=s->ss[i]=s->sl[i]=0;
 s->ps[0]=s->ps[1]=0;s->tss[0]=s->tss[1]=0;
 s->char_sel=0;s->cpos=s->cbuilt=-1;s->cvi=-1;s->senv=s->sslow=0;s->kin=s->kout=s->kin0=s->kout0=32768;
 s->upos=s->ubuilt=-1;for(int i=0;i<5;i++)s->us[i]=0;
 s->wfm=-1;s->wdi=0;s->wlast=0;for(int i=0;i<16;i++)s->wdry[i]=0;
 s->cab_cur=0;   /* (s->cab is the owner's; the history is cleared when a cab starts, amp_cab_switch) */
}
/* Voice cascade: two first-order low cuts (1-z^-1)/(1-p z^-1) with Q15 poles (the first is the tone stack's lowest
 * pole with its zero at DC, the post-drive DC block), then three Q14 biquads (the rest of the Bassman stack, presence,
 * roll-off). DF1 with first-order error feedback, so silence decays to exact zero. */
static inline int32_t amp_cascade(amp_dsp *s,const amp_voice *v,int32_t x){
 for(int k=0;k<2;k++){
  uint32_t a=(uint32_t)(x-s->lx[k])*32768u+amp_m16(s->ly[k],v->low[k])+s->le[k];
  int32_t y=(int32_t)a>>15;s->le[k]=(uint16_t)(a&32767);s->lx[k]=(int16_t)x;
  y=amp_clip(y);s->ly[k]=(int16_t)y;x=y;
 }
 for(int k=0;k<3;k++){
  const int16_t *c=v->bq[k];
  uint32_t a=amp_m16(x,c[0])+amp_m16(s->bx[k][0],c[1])+amp_m16(s->bx[k][1],c[2])-amp_m16(s->by[k][0],c[3])-amp_m16(s->by[k][1],c[4])+s->be[k];
  int32_t y=(int32_t)a>>14;s->be[k]=(uint16_t)(a&16383);
  s->bx[k][1]=s->bx[k][0];s->bx[k][0]=(int16_t)x;y=amp_clip(y);s->by[k][1]=s->by[k][0];s->by[k][0]=(int16_t)y;x=y;
 }
 return x;
}
/* Half-band pair sums around a ring position: taps c[0..3] at distances 1, 3, 5, 7 (2x samples). */
static inline uint32_t amp_hb_pairs(const int16_t *r,unsigned n){
 const int16_t *c=amp_hb;
 return amp_m16(c[0],r[(n-4)&7])+amp_m16(c[0],r[(n-3)&7])+amp_m16(c[1],r[(n-5)&7])+amp_m16(c[1],r[(n-2)&7])
  +amp_m16(c[2],r[(n-6)&7])+amp_m16(c[2],r[(n-1)&7])+amp_m16(c[3],r[(n-7)&7])+amp_m16(c[3],r[n&7]);
}
/* One-pole low-pass, Q8 state: y += (x - y) * c (c Q15); the step is clipped to 16 bits (one 16x16 multiply), which
 * only slows a full-scale jump inside one sample. */
static inline int32_t amp_lp1(int32_t *st,int32_t x,int16_t c){
 int32_t d=amp_clip(x-(*st>>8));*st+=(int32_t)amp_m16((int16_t)d,c)>>7;return *st>>8;
}
/* The power amp (push-pull: symmetric): identity to 15360, then amp_tube's positive knee on both sides (ceiling
 * 31744, -0.3 dBFS), so a loud note's peaks round off instead of clipping at full scale. */
static inline int32_t amp_knee(int32_t x){
 int32_t a=amp_abs(x);if(a<=15360)return x;
 int32_t d=a-15360;if(d>32768)d=32768;d=15360+d-((d*d)>>16);return x<0?-d:d;
}
static inline int32_t amp_isqrt(uint32_t x){uint32_t r=0,b=1u<<30;while(b>x)b>>=2;while(b){if(x>=r+b){x-=r+b;r=(r>>1)+b;}else r>>=1;b>>=2;}return (int32_t)r;}
/* The output level split around the knee (2026-12-05, a guitarist again: "sounds compressed, like through a compressor"):
 * with the whole level after the knee, every voice from about Drive 40 ran its pass into the knee's flat top and the
 * level then put that ceiling at -7.5 dBFS, so each pick's attack came out flattened. Now g = sqrt(lam) goes in front of
 * the knee and m = lam / g after it (the product is lam): the knee sees the wave g lower and rounds less of it. Once a
 * block (a division); lam at unity: g = m = 1, the bytes as before. AMP_LEVEL_TABLE is fitted with the split in place.
 * CLEAN, CRUNCH, LEAD, BASS, FUZZ and KOBZA (amp_dsp_process). */
static inline void amp_lam_split(int32_t lam,int32_t *g,int32_t *m){
 if(lam>=32768){*g=*m=32768;return;}
 int32_t q=amp_isqrt((uint32_t)lam<<15);if(q<1024)q=1024;*g=q;*m=(int32_t)(((uint32_t)lam<<15)/(uint32_t)q);
}
/* Cascade voices' gain stages at 2x: asymmetric soft clip (gain, bias), then a one-pole high-pass (the coupling cap:
 * removes the bias's offset, tightens the lows before the next stage) and a one-pole low-pass (fizz). g: stage 1's gain
 * (Drive, with sag); gs: the later stages' (set once a block from Drive squared). */
#ifndef AMP_HG_TRIM0
#define AMP_HG_TRIM0 8192   /* Q15 output at Drive 0 (x0.25); full Drive x1 */
#endif
static inline int32_t amp_hg_chain(amp_dsp *s,const amp_hg *h,int32_t x,int32_t g,const int32_t *gs){
 for(int k=0;k<h->stages;k++){
  int32_t gk=k?gs[k]:g;
  x=amp_soft(((x*gk)>>8)+h->bias[k]);
  x-=amp_lp1(&s->hs[k],x,h->hp[k]);
  x=amp_lp1(&s->ls[k],amp_clip(x),h->lp[k]);
 }
 return x;
}
/* The second pass for a cascade voice (HIGH GAIN, METAL): tight boost at the input rate, the stages at 2x (half-band
 * up, decimated as the other voices are), then the voice's stack and cabinet. Drive sets every stage's gain
 * (on Drive squared, so the low half stays a crunch) and an output trim; the clean blend and the voice fade in over the first quarter. */
static __attribute__((noinline)) void amp_hg_pass(amp_dsp *s,const amp_voice *v,const amp_hg *h,int16_t *out,int32_t vol,int32_t drive){
 int32_t amp_on=drive||s->drive;
#ifdef AMP_HG_1X
 const amp_hg *h1=amp_hg_22050+(h-amp_hg_44100);   /* host alias check at 44,100 only: the chain at 1x */
#endif
 int32_t gs[4],db2=(s->drive*s->drive)>>15;
 for(int k=1;k<4;k++)gs[k]=256+(((h->gain[k]-256)*db2)>>15);
 for(int i=0;i<64;i++){
  s->volume+=(vol-s->volume)>>6;s->drive+=(drive-s->drive)>>6;
  int32_t x=s->blk[i],c=amp_clip(x);
  /* tight boost: the lows below pre_hp down to pre_floor, then the low-pass: a mid hump into the first stage */
  int32_t t=c-amp_lp1(&s->pre[0],c,h->pre_hp)+((c*h->pre_floor)>>15);
  t=amp_lp1(&s->pre[1],amp_clip(t),h->pre_lp);
  unsigned n=s->pos=(s->pos+1)&7;
  int16_t *hh=s->xh;hh[n]=(int16_t)amp_clip(t);s->dh[n]=x;
  int32_t dry=s->dh[(n+1)&7];
  if(amp_on){
   int32_t d=s->drive,d2=(d*d)>>15;
   int32_t g=256+(((v->gain-256)*d2)>>15);g=(g*s->sag)>>15;
#ifdef AMP_HG_1X
   int32_t wet=amp_hg_chain(s,h1,hh[(n-7)&7],g,gs);
#else
   int32_t odd=(int32_t)amp_hb_pairs(hh,n)>>14;
   s->we[n&3]=(int16_t)amp_hg_chain(s,h,hh[(n-4)&7],g,gs);
   s->wo[n]=(int16_t)amp_hg_chain(s,h,odd,g,gs);
   int32_t wet=(int32_t)((uint32_t)s->we[(n-3)&3]*16384u+amp_hb_pairs(s->wo,n))>>15;
#endif
   int32_t cm=d<8192?4*d:32768;
   /* depth (a low peak after the gain, 12 dB down like the cascade), then the stack and cabinet */
   int32_t z=amp_clip(dry+amp_mul(wet-dry,cm))>>2;
   {const int16_t *c=h->depth;
    uint32_t a=amp_m16(z,c[0])+amp_m16(s->dx[0],c[1])+amp_m16(s->dx[1],c[2])-amp_m16(s->dy[0],c[3])-amp_m16(s->dy[1],c[4])+s->de;
    int32_t q=(int32_t)a>>14;s->de=(uint16_t)(a&16383);s->dx[1]=s->dx[0];s->dx[0]=(int16_t)z;q=amp_clip(q);s->dy[1]=s->dy[0];s->dy[0]=(int16_t)q;z=q;}
   int32_t y=(amp_cascade(s,v,z)*v->out)>>10;if(s->lg!=32768)y=amp_mul(y,s->lg);AMP_PR(1,y,48128);y=amp_knee(y);   /* the knee (was a 16-bit clip, 2026-12-03) */
   /* level trim on Drive (a saturated cascade is about as loud at any gain): low Drive sits near the other voices' */
   y=amp_mul(y,amp_mul(AMP_HG_TRIM0+(((32768-AMP_HG_TRIM0)*d)>>15),s->lm));
   x=dry+amp_mul(y-dry,cm);
  }else x=dry;
  AMP_PR(2,x,32767);x=amp_mul(x,s->volume);
  if(s->fade<64)s->fade++;
  out[i]=(int16_t)amp_clip((x*s->fade)>>6);
 }
}
/* CLEAN, CRUNCH, FUZZ (round 2, 2026-11-21; gen_voices.py PV): each models one amp (CLEAN a Deluxe Reverb AB763 into a
 * C12N, CRUNCH a cranked 5F6-A Bassman into P10Rs, FUZZ a starved two-transistor fuzz into CLEAN's clean chain).
 * Biquads bq[k0..k1), DF1 with first-order error feedback as amp_cascade (x within int16). */
static inline int32_t amp_pv_bqs(amp_dsp *s,const amp_pv *pv,int k0,int k1,int32_t x){
 for(int k=k0;k<k1;k++){
  const int16_t *c=pv->bq[k];
  uint32_t a=amp_m16(x,c[0])+amp_m16(s->qx[k][0],c[1])+amp_m16(s->qx[k][1],c[2])-amp_m16(s->qy[k][0],c[3])-amp_m16(s->qy[k][1],c[4])+s->qe[k];
  int32_t y=(int32_t)a>>14;s->qe[k]=(uint16_t)(a&16383);
  s->qx[k][1]=s->qx[k][0];s->qx[k][0]=(int16_t)x;y=amp_clip(y);s->qy[k][1]=s->qy[k][0];s->qy[k][0]=(int16_t)y;x=y;
 }
 return x;
}
/* The fuzz (kind 1): a dead zone (the starved bias: a note decaying into it sputters, then gates) and rails that clip
 * the two sides at different levels, rounded by amp_soft. The positive edge also rides on the level (tp: dz[0] plus
 * starve x the gained follower, set per block, as the input cap's charge shifts a fuzz's bias): the two halves keep
 * uneven widths at any level (even harmonics), and the positive half drops out first as a note decays. u: the gained
 * input, |u| < 2^24. */
static inline int32_t amp_fuzz(int32_t u,int32_t tp,const amp_pv *pv){
 if(u>tp)u-=tp;else if(u< -pv->dz[1])u+=pv->dz[1];else u=0;
 if(u>pv->rail[0])u=pv->rail[0];else if(u< -pv->rail[1])u=-pv->rail[1];
 return amp_soft(u);
}
static inline int32_t amp_pv_shape(int32_t h,int32_t g,int32_t bias,int32_t tp,const amp_pv *pv){
 return pv->kind?amp_fuzz((h*g)>>8,tp,pv):amp_soft(((h*g)>>8)+bias);
}
/* pre chain (CLEAN: stack and bright cap) at the input rate into the 2x ring, the shaper at 2x (Drive x the voice's gain,
 * with sag), decimation, Drive's blend of the pre chain's output and the shaped one, then the post chain (speaker; stack
 * and speaker) 12 dB down, the Q12 output and the power amp's knee (amp_knee). Drive 0 is the dry input; the voice fades in over the first quarter. */
static __attribute__((noinline)) void amp_pv_pass(amp_dsp *s,const amp_voice *v,const amp_pv *pv,int16_t *out,int32_t vol,int32_t drive){
 int32_t amp_on=drive||s->drive,bias=v->bias,np=pv->npre,nt=np+pv->npost;
 int32_t ge=256+(((v->gain-256)*s->drive)>>15),tp=pv->dz[0]+amp_mul((s->env*ge)>>8,pv->starve);   /* the fuzz's edge, a block */
 int32_t cw=s->cwet,lg=s->lg,lm=s->lm;
 for(int i=0;i<64;i++){
  s->volume+=(vol-s->volume)>>6;s->drive+=(drive-s->drive)>>6;
  int32_t x=s->blk[i];
  unsigned n=s->pos=(s->pos+1)&7;
  int16_t *h=s->xh;s->dh[n]=x;x=amp_clip(x);
  h[n]=(int16_t)(np?amp_clip((amp_pv_bqs(s,pv,0,np,x)*pv->pre_gain)>>10):x);
  int32_t dry=s->dh[(n+1)&7];
  if(amp_on){
   int32_t odd=(int32_t)amp_hb_pairs(h,n)>>14;
   int32_t g=256+(((v->gain-256)*s->drive)>>15);g=(g*s->sag)>>15;
   s->we[n&3]=(int16_t)amp_clip(amp_pv_shape(h[(n-4)&7],g,bias,tp,pv));
   s->wo[n]=(int16_t)amp_clip(amp_pv_shape(odd,g,bias,tp,pv));
   int32_t wet=(int32_t)((uint32_t)s->we[(n-3)&3]*16384u+amp_hb_pairs(s->wo,n))>>15;
   int32_t driven=amp_mul(h[(n+1)&7],32768-s->drive)+amp_mul(wet,s->drive);
   int32_t y=(amp_pv_bqs(s,pv,np,nt,amp_clip(driven)>>2)*pv->out)>>10;if(cw!=32768)y=amp_mul(y,cw);if(lg!=32768)y=amp_mul(y,lg);AMP_PR(1,y,48128);y=amp_knee(y);if(lm!=32768)y=amp_mul(y,lm);
   int32_t cm=s->drive<8192?4*s->drive:32768;
   x=dry+amp_mul(y-dry,cm);
  }else x=dry;
  AMP_PR(2,x,32767);x=amp_mul(x,s->volume);
  if(s->fade<64)s->fade++;
  out[i]=(int16_t)amp_clip((x*s->fade)>>6);
 }
}
/* LEAD, BASS, METAL (round 3, 2026-11-21; gen_voices.py ST): LEAD a Mesa/Boogie Mark IIC+ lead channel into an EVM-12L,
 * BASS an Ampeg SVT into an SVT-810E, METAL a Peavey 5150 lead channel into Celestion V30s. Biquads as amp_pv_bqs. */
static inline int32_t amp_st_bqs(amp_dsp *s,const amp_st *t,int k0,int k1,int32_t x){
 for(int k=k0;k<k1;k++){
  const int16_t *c=t->bq[k];
  uint32_t a=amp_m16(x,c[0])+amp_m16(s->tx[k][0],c[1])+amp_m16(s->tx[k][1],c[2])-amp_m16(s->ty[k][0],c[3])-amp_m16(s->ty[k][1],c[4])+s->te[k];
  int32_t y=(int32_t)a>>14;s->te[k]=(uint16_t)(a&16383);
  s->tx[k][1]=s->tx[k][0];s->tx[k][0]=(int16_t)x;y=amp_clip(y);s->ty[k][1]=s->ty[k][0];s->ty[k][0]=(int16_t)y;x=y;
 }
 return x;
}
/* The triode cascade at 2x: per stage amp_soft (gain, bias), the coupling cap (a one-pole high-pass, the bias's offset
 * out), the next stage's cathode-bypass or divider shelf (x - shk * lp(x): the lows down to 1 - shk) and a one-pole
 * low-pass (plate or Miller capacitance). g: stage 1's gain (Drive, with sag); gs: the later stages' (a block). */
/* One-pole low-pass as amp_lp1 with a Q14 state: a small step still moves it (amp_lp1's Q8 state ignores a step
 * below 128 / c, 3 LSB for the 20 Hz coupling pole at 2x), so the stages' high-passes and shelves stay linear when quiet. */
static inline int32_t amp_lp1q(int32_t *st,int32_t x,int16_t c){
 int32_t d=amp_clip(x-(*st>>14));*st+=(int32_t)amp_m16((int16_t)d,c)>>1;return *st>>14;
}
static inline int32_t amp_st_chain(amp_dsp *s,const amp_st *t,int32_t x,int32_t g,const int32_t *gs){
 for(int k=0;k<t->stages;k++){
  int32_t gk=k?gs[k]:g;
  x=amp_soft(((x*gk)>>8)+t->bias[k]);
  x-=amp_lp1q(&s->sd[k],x,t->dc);
  x-=(amp_lp1q(&s->ss[k],x,t->sh[k])*t->shk[k])>>15;
  x=amp_lp1q(&s->sl[k],amp_clip(x),t->lp[k]);
 }
 return x;
}
/* pre chain (LEAD: V1A's shelf and the Mark stack) at the input rate into the 2x ring, the cascade at 2x (gains on
 * Drive squared, as amp_hg_pass), the decimation, the post chain 12 dB down (METAL: the 5150 stack; LEAD: the graphic
 * EQ; then the speaker), the Q12 output, the power amp's knee, an output trim on Drive (t->trim0 at Drive 0, x1 at full).
 * Drive 0 is the dry input; the voice fades in over Drive's first quarter. */
static __attribute__((noinline)) void amp_st_pass(amp_dsp *s,const amp_voice *v,const amp_st *t,int16_t *out,int32_t vol,int32_t drive){
 int32_t amp_on=drive||s->drive,np=t->npre,nt=np+t->npost;
#ifdef AMP_HG_1X
 const amp_st *t1=amp_st_22050+(t-amp_st_44100);   /* host alias check at 44,100 only: the cascade at 1x */
#endif
 int32_t gs[4],db2=(s->drive*s->drive)>>15;
 for(int k=1;k<4;k++)gs[k]=256+(((t->gain[k]-256)*db2)>>15);
 /* METAL's sag at the knee (round 6): y = kout x knee(kin x y), both ramped over the block from the last block's values;
  * 32768 (every other voice, and METAL at CHAR 0) takes the plain knee */
 int32_t ks=(s->kin0^32768)|(s->kin^32768)|(s->kout0^32768)|(s->kout^32768);
 int32_t ki=s->kin0,ko=s->kout0,dki=(s->kin-s->kin0)>>6,dko=(s->kout-s->kout0)>>6;
 for(int i=0;i<64;i++){
  s->volume+=(vol-s->volume)>>6;s->drive+=(drive-s->drive)>>6;
  int32_t x=s->blk[i];
  unsigned n=s->pos=(s->pos+1)&7;
  int16_t *h=s->xh;s->dh[n]=x;x=amp_clip(x);
  if(t->psh[0]){   /* METAL: the pre-gain shelves, x - pshk * lp(x), one-poles (a CHAR move can't step them as a biquad's LSBs did) */
   x-=(amp_lp1q(&s->ps[0],x,t->psh[0])*t->pshk[0])>>15;
   x-=(amp_lp1q(&s->ps[1],x,t->psh[1])*t->pshk[1])>>15;
   h[n]=(int16_t)amp_clip((x*t->pre_gain)>>10);
  }else h[n]=(int16_t)(np?amp_clip((amp_st_bqs(s,t,0,np,x)*t->pre_gain)>>10):x);
  int32_t dry=s->dh[(n+1)&7];
  if(amp_on){
   int32_t d=s->drive,d2=(d*d)>>15;
   int32_t g=256+(((v->gain-256)*d2)>>15);g=(g*s->sag)>>15;
#ifdef AMP_HG_1X
   int32_t wet=amp_st_chain(s,t1,h[(n-7)&7],g,gs);
#else
   int32_t odd=(int32_t)amp_hb_pairs(h,n)>>14;
   s->we[n&3]=(int16_t)amp_clip(amp_st_chain(s,t,h[(n-4)&7],g,gs));
   s->wo[n]=(int16_t)amp_clip(amp_st_chain(s,t,odd,g,gs));
   int32_t wet=(int32_t)((uint32_t)s->we[(n-3)&3]*16384u+amp_hb_pairs(s->wo,n))>>15;
#endif
   int32_t y=(amp_st_bqs(s,t,np,nt,amp_clip(wet)>>2)*t->out)>>10;if(s->lg!=32768)y=amp_mul(y,s->lg);
   AMP_PR(1,ks?amp_mul(y,ki+dki):y,48128);
   if(ks){ki+=dki;ko+=dko;y=amp_mul(amp_knee(amp_mul(y,ki)),ko);}else y=amp_knee(y);
   y=amp_mul(y,amp_mul(t->trim0+(((32768-t->trim0)*d)>>15),s->lm));
   int32_t cm=d<8192?4*d:32768;
   x=dry+amp_mul(y-dry,cm);
  }else x=dry;
  AMP_PR(2,x,32767);x=amp_mul(x,s->volume);
  if(s->fade<64)s->fade++;
  out[i]=(int16_t)amp_clip((x*s->fade)>>6);
 }
}
/* The Drive trim split around the power amp's knee (2026-12-03, METAL and KOBZA: the knee flattened peaks at Drive 10,
 * because the whole trim, x0.02 .. x1 on Drive, came after it): g = sqrt(trim) goes in front of the knee and m = trim / g
 * (with the per-sample trim) after it, so the knee sees a level that falls with Drive and the product is the trim as
 * before. Set once a block from the smoothed Drive; at Drive 100 (the target) g = m = 1: the bytes as before. */
static inline void amp_trim_split(int32_t trim0,int32_t d,int32_t tgt,int32_t *g,int32_t *m){
 if(tgt>=32767){*g=*m=32768;return;}
 int32_t t=trim0+(((32768-trim0)*d)>>15);
 *g=amp_isqrt((uint32_t)t<<15);if(*g<1024)*g=1024;*m=(int32_t)((32768u<<15)/(uint32_t)*g);   /* a division a block */
}
/* METAL (round 7, 2026-11-21): a Tube Screamer in front of the cascade, at 2x: y = x + clip(g x HP(x)) (the TS808's clipping
 * stage: only the high-passed part is gained and clipped, by amp_soft at the diode level t->ts[2]; the input itself passes at
 * unity, so the lows reach the amp clean and break up last), its low-pass (the tone stage) and level, then amp_st_chain.
 * Its own pass (a copy of amp_st_pass with this chain), so LEAD and BASS run their code unchanged. */
static inline int32_t amp_mt_chain(amp_dsp *s,const amp_st *t,int32_t x,int32_t g,const int32_t *gs){
 int32_t hp=x-amp_lp1q(&s->tss[0],x,t->ts[0]);
 int32_t y=x+amp_mul(amp_soft((hp*t->ts[1])>>8),t->ts[2]);
 y=amp_lp1q(&s->tss[1],amp_clip((y*t->ts[4])>>12),t->ts[3]);
 return amp_st_chain(s,t,y,g,gs);
}
static __attribute__((noinline)) void amp_mt_pass(amp_dsp *s,const amp_voice *v,const amp_st *t,int16_t *out,int32_t vol,int32_t drive){
 int32_t amp_on=drive||s->drive,np=t->npre,nt=np+t->npost;
 int32_t tg,tm;amp_trim_split(t->trim0,s->drive,drive,&tg,&tm);tm=amp_mul(tm,s->lm);if(s->lg!=32768)tg=amp_mul(tg,s->lg);
#ifdef AMP_HG_1X
 const amp_st *t1=amp_st_22050+(t-amp_st_44100);   /* host alias check at 44,100 only: the cascade at 1x */
#endif
 int32_t gs[AMP_ST_STAGES],db2=(s->drive*s->drive)>>15;
 for(int k=1;k<AMP_ST_STAGES;k++)gs[k]=256+(((t->gain[k]-256)*db2)>>15);
 /* METAL's sag at the knee (round 6): y = kout x knee(kin x y), both ramped over the block from the last block's values;
  * 32768 (every other voice, and METAL at CHAR 0) takes the plain knee */
 int32_t ks=(s->kin0^32768)|(s->kin^32768)|(s->kout0^32768)|(s->kout^32768);
 int32_t ki=s->kin0,ko=s->kout0,dki=(s->kin-s->kin0)>>6,dko=(s->kout-s->kout0)>>6;
 for(int i=0;i<64;i++){
  s->volume+=(vol-s->volume)>>6;s->drive+=(drive-s->drive)>>6;
  int32_t x=s->blk[i];
  unsigned n=s->pos=(s->pos+1)&7;
  int16_t *h=s->xh;s->dh[n]=x;x=amp_clip(x);
  if(t->psh[0]){   /* METAL: the pre-gain shelves, x - pshk * lp(x), one-poles (a CHAR move can't step them as a biquad's LSBs did) */
   x-=(amp_lp1q(&s->ps[0],x,t->psh[0])*t->pshk[0])>>15;
   x-=(amp_lp1q(&s->ps[1],x,t->psh[1])*t->pshk[1])>>15;
   h[n]=(int16_t)amp_clip((x*t->pre_gain)>>10);
  }else h[n]=(int16_t)(np?amp_clip((amp_st_bqs(s,t,0,np,x)*t->pre_gain)>>10):x);
  int32_t dry=s->dh[(n+1)&7];
  if(amp_on){
   int32_t d=s->drive,d2=(d*d)>>15;
   int32_t g=256+(((v->gain-256)*d2)>>15);g=(g*s->sag)>>15;
#ifdef AMP_HG_1X
   int32_t wet=amp_mt_chain(s,t1,h[(n-7)&7],g,gs);
#else
   int32_t odd=(int32_t)amp_hb_pairs(h,n)>>14;
   s->we[n&3]=(int16_t)amp_clip(amp_mt_chain(s,t,h[(n-4)&7],g,gs));
   s->wo[n]=(int16_t)amp_clip(amp_mt_chain(s,t,odd,g,gs));
   int32_t wet=(int32_t)((uint32_t)s->we[(n-3)&3]*16384u+amp_hb_pairs(s->wo,n))>>15;
#endif
   int32_t y=amp_mul((amp_st_bqs(s,t,np,nt,amp_clip(wet)>>2)*t->out)>>10,tg);
   AMP_PR(1,ks?amp_mul(y,ki+dki):y,48128);
   if(ks){ki+=dki;ko+=dko;y=amp_mul(amp_knee(amp_mul(y,ki)),ko);}else y=amp_knee(y);
   y=amp_mul(y,amp_mul(t->trim0+(((32768-t->trim0)*d)>>15),tm));
   int32_t cm=d<8192?4*d:32768;
   x=dry+amp_mul(y-dry,cm);
  }else x=dry;
  AMP_PR(2,x,32767);x=amp_mul(x,s->volume);
  if(s->fade<64)s->fade++;
  out[i]=(int16_t)amp_clip((x*s->fade)>>6);
 }
}
/* BASS MID TREBLE (Shift + green, white, red: op1_engine_shift): BASS is word 6 in AMP_EQ_STEPS steps, MID and TREBLE
 * the 7-bit fields of word 7 (bits 0..6, 8..14), step AMP_EQ_STEPS / 2 = 0 dB. Bit 7 of word 7 (AMP_EQ_SET) says the
 * three are set: a sound from before (words 6 and 7 zero) plays them at centre, and the screen moves such a sound's
 * words to the centre steps with the bit when Shift is held, before the first turn (amp.c). */
#define AMP_EQ_SET 0x80
static inline int amp_eq_step(const int16_t *p,int band){
 if(!(p[7]&AMP_EQ_SET))return AMP_EQ_STEPS/2;
 int v=band==0?(p[6]<=0?0:(p[6]*AMP_EQ_STEPS)>>15):band==1?p[7]&127:(p[7]>>8)&127;
 return v<AMP_EQ_STEPS?v:AMP_EQ_STEPS-1;
}
/* A sound without the three (bit 7 of word 7 clear): words 6 and 7 to the centre steps with the bit, so a Shift turn
 * moves from 0 dB (the core starts an unset field at step 0, -12 dB). The sound plays the same. -> 1 when changed */
static inline int amp_eq_migrate(int16_t *w){
 if(w[7]&AMP_EQ_SET)return 0;
 w[6]=(int16_t)(((AMP_EQ_STEPS|1)*32768)/(2*AMP_EQ_STEPS));
 w[7]=(int16_t)(AMP_EQ_SET|AMP_EQ_STEPS/2|(AMP_EQ_STEPS/2)<<8);
 return 1;
}
/* After the voice: low = lp1, mid = lp2 - lp1, high = x - lp2 (the three sum to x), y = x + kb low + km mid + kt high.
 * A turn moves the gains over about four blocks; all three at 0 dB (and settled): no pass, the voice's own output. */
/* Tube-like saturation for the EQ's output (2026-11-21, owner: "can we have a tube-like clip?"): identity up to a knee,
 * then a quadratic knee y = T + d - d^2 / 65536 (d = |x| - T) that meets its ceiling T + 16384 with zero slope at
 * d = 32768 and stays there. The knees differ (T 15360 positive, 12288 negative; ceilings -0.3 and -1.2 dBFS), so a boost
 * that runs into it saturates smoothly and asymmetrically (even harmonics) instead of clipping flat at full scale. */
static inline int32_t amp_tube(int32_t x){
 if(x>15360){int32_t d=x-15360;if(d>32768)d=32768;return 15360+d-((d*d)>>16);}
 if(x< -12288){int32_t d=-12288-x;if(d>32768)d=32768;return -12288-d+((d*d)>>16);}
 return x;
}
static __attribute__((noinline)) void amp_eq_pass(amp_dsp *s,const amp_eq *q,int16_t *out){
 int32_t kb=s->eqk[0],km=s->eqk[1],kt=s->eqk[2],any=0;
 for(int i=0;i<64;i++){
  int32_t x=out[i],l=amp_lp1(&s->eqs[0],x,q->c[0]),h=amp_lp1(&s->eqs[1],x,q->c[1]);
  /* the asymmetry's offset (the slow part of what the knee takes off, followed at ~10 Hz: a coupling cap) shifts the
   * input of the knee, so the output keeps no offset and never leaves the ceilings; r = 0 below the knees */
  int32_t t=x+((l*kb)>>12)+(((h-l)*km)>>12)+(((x-h)*kt)>>12)-(s->eqs[2]>>8),y=amp_tube(t),r=y-t;AMP_PR(6,t,48128);
  amp_lp1(&s->eqs[2],r,q->c[2]);any|=r;out[i]=(int16_t)amp_clip(y);
 }
 if(!any&&s->eqs[2]>-768&&s->eqs[2]<768)s->eqs[2]=0;   /* below the knees again: the last LSBs of the offset go to exact 0 */
}
static inline void amp_eq_block(amp_dsp *s,const int16_t *p,int16_t *out){
 const amp_eq *q=s->rate==44100?&amp_eq_44100:&amp_eq_22050;
 int on=s->eqk[0]|s->eqk[1]|s->eqk[2];
 for(int b=0;b<3;b++){
  int32_t t=q->k[b][amp_eq_step(p,b)],d=t-s->eqk[b];
  on|=t;s->eqk[b]=(int16_t)(d>-16&&d<16?t:s->eqk[b]+(d>>2));
 }
 if(!on){s->eqs[0]=s->eqs[1]=s->eqs[2]=0;return;}   /* bypassed: the split starts from rest when a band leaves 0 dB */
 amp_eq_pass(s,q,out);
}
/* CHAR (round 4, 2026-11-21; Shift + green, the sound's record value 1): METAL from the Peavey 5150 (0) to a Mesa/Boogie
 * Dual Rectifier (100). gen_voices.py designs five rows of the same amp_st structure (CHAR 0, 25, 50, 75, 100: each a
 * real circuit between the two); the row at a position between two of them is the element-wise linear mix of the pair
 * (built once a block while CHAR moves, never per sample), each numerator's b1 from the mixed sum (a DC zero stays exact:
 * a rounded b0 + b1 one LSB off put a +9 dB low shelf under the 20 Hz pole). The mix of two stable biquads is stable (the stability
 * triangle of a1, a2 is convex; the test checks every step); the one-poles and gains are mixed the same way. */
static __attribute__((noinline)) void amp_char_build(amp_dsp *s,const amp_st *a,int32_t pos){
 int32_t q=pos*(AMP_CHAR_ANCHORS-1);int i=q>>12,f=q&4095;if(i>=AMP_CHAR_ANCHORS-1){i=AMP_CHAR_ANCHORS-2;f=4096;}
 const int16_t *x=(const int16_t *)(a+i),*y=(const int16_t *)(a+i+1);int16_t *o=(int16_t *)&s->cw;
 for(unsigned k=0;k<sizeof(amp_st)/2;k++)o[k]=(int16_t)(x[k]+(((y[k]-x[k])*f)>>12));
 /* b1 from the mixed numerator sum b0 + b1 + b2, so a zero at DC (the sum 0 in both rows: the low cuts) stays exact */
 for(int k=0;k<s->cw.npre+s->cw.npost;k++){
  const int16_t *bx=a[i].bq[k],*by=a[i+1].bq[k];int32_t sx=bx[0]+bx[1]+bx[2],sy=by[0]+by[1]+by[2];
  s->cw.bq[k][1]=(int16_t)(sx+(((sy-sx)*f)>>12)-s->cw.bq[k][0]-s->cw.bq[k][2]);
  /* and a1 from the mixed a1 + a2 (round 5): for a pole pair near z = 1 that sum is a few LSB, and mixing a1 and a2
   * apart moved it by one LSB back and forth as CHAR glided (block-rate lines) */
  int32_t ax=a[i].bq[k][3]+a[i].bq[k][4],ay=a[i+1].bq[k][3]+a[i+1].bq[k][4];
  s->cw.bq[k][3]=(int16_t)(ax+(((ay-ax)*f)>>12)-s->cw.bq[k][4]);
 }
 s->csag=amp_char_sag[i]+(((amp_char_sag[i+1]-amp_char_sag[i])*f)>>12);s->cbuilt=pos;
 {const int16_t (*dy)[AMP_CHAR_DYN]=s->rate==44100?amp_char_dyn_44100:amp_char_dyn_22050;
  for(int k=0;k<AMP_CHAR_DYN;k++)s->cdyn[k]=(int16_t)(dy[i][k]+(((dy[i+1][k]-dy[i][k])*f)>>12));}
}
/* CHAR's position follows the record's step by at most AMP_CHAR_GLIDE a block (a turn glides; one step of 5 takes
 * about 6 blocks); it snaps on the first block after a reset and when the voice becomes METAL. -> the row to play. */
#define AMP_CHAR_GLIDE 16
static inline const amp_st *amp_char_row(amp_dsp *s,const amp_st *rom,const amp_st *anchors,int vi){
 int32_t t=(s->char_sel*4096+(AMP_CHAR_STEPS-1)/2)/(AMP_CHAR_STEPS-1),d=t-s->cpos;   /* a division a block */
 if(s->cpos<0||s->cvi!=vi)s->cpos=t;else s->cpos+=d>AMP_CHAR_GLIDE?AMP_CHAR_GLIDE:d< -AMP_CHAR_GLIDE?-AMP_CHAR_GLIDE:d;
 s->cvi=vi;
 if(!s->cpos)return rom;
 if(s->cpos!=s->cbuilt)amp_char_build(s,anchors,s->cpos);
 return &s->cw;
}
/* AMP_UA (2026-11-30; gen_ua.py, amp_ua.h): two distortion pedals into a 4x12, CHAR morphing between them. CHAR 0: a
 * valve pedal (an ECC83 run at a high plate voltage: two soft, asymmetric triode stages, Miller low-passes); CHAR 100: a
 * RAT-style op-amp pedal (the op-amp's gain with its bandwidth and slew limit, then two diodes to ground: a hard,
 * symmetric clip, then the FILTER control's low-pass). One chain at 2x carries both: stage 1 amp_soft (gain g1 on Drive
 * squared, bias b1: triode / op-amp rails), a one-pole low-pass (Miller / the op-amp's bandwidth), the slew limit (the
 * largest step a 2x sample, Q15 of full scale; 32767 none), the coupling high-pass; stage 2 (gain g2, bias b2) mixes
 * amp_soft and a hard clip of the same small-signal slope by `hard` (Q15), then a one-pole low-pass and the coupling cap.
 * CHAR mixes the anchor rows element-wise (amp_ua_build, once a block while it moves), as METAL's CHAR does. */
static inline int32_t amp_ua_bqs(amp_dsp *s,const amp_ua *u,int k0,int k1,int32_t x){
 for(int k=k0;k<k1;k++){
  const int16_t *c=u->bq[k];
  uint32_t a=amp_m16(x,c[0])+amp_m16(s->tx[k][0],c[1])+amp_m16(s->tx[k][1],c[2])-amp_m16(s->ty[k][0],c[3])-amp_m16(s->ty[k][1],c[4])+s->te[k];
  int32_t y=(int32_t)a>>14;s->te[k]=(uint16_t)(a&16383);
  s->tx[k][1]=s->tx[k][0];s->tx[k][0]=(int16_t)x;y=amp_clip(y);s->ty[k][1]=s->ty[k][0];s->ty[k][0]=(int16_t)y;x=y;
 }
 return x;
}
static inline int32_t amp_ua_chain(amp_dsp *s,const amp_ua *u,int32_t x,int32_t g,int32_t g2){
 int32_t a=amp_soft(((x*g)>>8)+u->b1);
 a=amp_lp1q(&s->us[0],a,u->lp1);
 int32_t d=a-s->us[1];if(d>u->slew)d=u->slew;else if(d< -u->slew)d=-u->slew;a=s->us[1]+=d;
 a-=amp_lp1q(&s->us[2],a,u->dc);
 int32_t v=((amp_clip(a)*g2)>>8)+u->b2,ys=amp_soft(v),yh=amp_clip((3*amp_clip(v))>>1);
 int32_t y=ys+(((yh-ys)*u->hard)>>15);
 y=amp_lp1q(&s->us[3],y,u->lp2);
 return y-amp_lp1q(&s->us[4],y,u->dc);
}
static __attribute__((noinline)) void amp_ua_pass(amp_dsp *s,const amp_voice *v,const amp_ua *u,int16_t *out,int32_t vol,int32_t drive){
 int32_t amp_on=drive||s->drive,np=u->npre,nt=np+u->npost;
 int32_t tg,tm;amp_trim_split(u->trim0,s->drive,drive,&tg,&tm);tm=amp_mul(tm,s->lm);if(s->lg!=32768)tg=amp_mul(tg,s->lg);
 int32_t db2=(s->drive*s->drive)>>15,g2=256+(((u->g2-256)*db2)>>15);
 for(int i=0;i<64;i++){
  s->volume+=(vol-s->volume)>>6;s->drive+=(drive-s->drive)>>6;
  int32_t x=s->blk[i];
  unsigned n=s->pos=(s->pos+1)&7;
  int16_t *h=s->xh;s->dh[n]=x;x=amp_clip(x);
  h[n]=(int16_t)(np?amp_clip((amp_ua_bqs(s,u,0,np,x)*u->pre_gain)>>10):x);
  int32_t dry=s->dh[(n+1)&7];
  if(amp_on){
   int32_t d=s->drive,d2=(d*d)>>15;
   int32_t g=256+(((u->g1-256)*d2)>>15);g=(g*s->sag)>>15;
   int32_t odd=(int32_t)amp_hb_pairs(h,n)>>14;
   s->we[n&3]=(int16_t)amp_clip(amp_ua_chain(s,u,h[(n-4)&7],g,g2));
   s->wo[n]=(int16_t)amp_clip(amp_ua_chain(s,u,odd,g,g2));
   int32_t wet=(int32_t)((uint32_t)s->we[(n-3)&3]*16384u+amp_hb_pairs(s->wo,n))>>15;
#ifdef AMP_UA_RAW
   int32_t y=amp_clip(wet);(void)nt;(void)tg;tm=32768;   /* host check only (run/amp-ir-2026-11-30/voice/harm.py): the clipper's own output */
#else
   int32_t y=amp_mul((amp_ua_bqs(s,u,np,nt,amp_clip(wet)>>2)*u->out)>>10,amp_mul(tg,s->cwet));AMP_PR(1,y,48128);y=amp_knee(y);
#endif
   y=amp_mul(y,amp_mul(u->trim0+(((32768-u->trim0)*d)>>15),tm));
   int32_t cm=d<8192?4*d:32768;
   x=dry+amp_mul(y-dry,cm);
  }else x=dry;
  AMP_PR(2,x,32767);x=amp_mul(x,s->volume);
  if(s->fade<64)s->fade++;
  out[i]=(int16_t)amp_clip((x*s->fade)>>6);
 }
}
/* the row at CHAR position pos (Q12): the element-wise mix of the two anchors around it; each biquad's b1 from the mixed
 * numerator sum and a1 from the mixed a1 + a2, so a zero at DC stays exact and a pole pair near z = 1 moves smoothly */
static __attribute__((noinline)) void amp_ua_build(amp_dsp *s,const amp_ua *a,int32_t pos){
 int32_t q=pos*(AMP_UA_ANCHORS-1);int i=q>>12,f=q&4095;if(i>=AMP_UA_ANCHORS-1){i=AMP_UA_ANCHORS-2;f=4096;}
 const int16_t *x=(const int16_t *)(a+i),*y=(const int16_t *)(a+i+1);int16_t *o=(int16_t *)&s->uw;
 for(unsigned k=0;k<sizeof(amp_ua)/2;k++)o[k]=(int16_t)(x[k]+(((y[k]-x[k])*f)>>12));
 for(int k=0;k<s->uw.npre+s->uw.npost;k++){
  const int16_t *bx=a[i].bq[k],*by=a[i+1].bq[k];int32_t sx=bx[0]+bx[1]+bx[2],sy=by[0]+by[1]+by[2];
  s->uw.bq[k][1]=(int16_t)(sx+(((sy-sx)*f)>>12)-s->uw.bq[k][0]-s->uw.bq[k][2]);
  int32_t ax=bx[3]+bx[4],ay=by[3]+by[4];
  s->uw.bq[k][3]=(int16_t)(ax+(((ay-ax)*f)>>12)-s->uw.bq[k][4]);
 }
 s->ubuilt=pos;
}
/* CHAR glides as METAL's (AMP_CHAR_GLIDE a block); it snaps on the first block after a reset and when the voice becomes
 * AMP_UA. -> the row to play (the anchor itself at CHAR 0 and 100) */
static inline const amp_ua *amp_ua_row(amp_dsp *s,const amp_ua *anchors,int vi){
 int32_t t=(s->char_sel*4096+(AMP_CHAR_STEPS-1)/2)/(AMP_CHAR_STEPS-1),d=t-s->upos;   /* a division a block */
 if(s->upos<0||s->cvi!=vi)s->upos=t;else s->upos+=d>AMP_CHAR_GLIDE?AMP_CHAR_GLIDE:d< -AMP_CHAR_GLIDE?-AMP_CHAR_GLIDE:d;
 s->cvi=vi;
 if(!s->upos)return anchors;
 if(s->upos>=4096)return anchors+AMP_UA_ANCHORS-1;
 if(s->upos!=s->ubuilt)amp_ua_build(s,anchors,s->upos);
 return &s->uw;
}
/* TONE's top (2026-11-24, users: more clarity and bite at TONE max). Above the knee (75 %) a high shelf after the
 * whole chain adds the part above about 2.5 kHz (the output minus its one-pole low-pass) back on top, up to +1x (+6 dB)
 * at TONE 100 %, smoothed per sample (>> 6, as the tilt). At and below the knee with the amount at 0 the stage is
 * skipped: those sounds play the same bytes as before it (harness/amp_tone_test.c). Integers, no division. */
#define AMP_CRISP_KNEE 24576
static inline void amp_crisp(amp_dsp *s,const int16_t *p,int16_t *out){
 int32_t t=p[2]-AMP_CRISP_KNEE,tgt=t>0?t<<2:0;   /* 0 .. 32764 */
 if(!tgt&&!s->crisp)return;
 int32_t a=s->rate==44100?9830:16700;   /* 1 - exp(-2 pi 2.5 kHz / rate), Q15 */
 if(!s->crisp)s->crlp=out[0];   /* from rest: no step into the shelf */
 for(int i=0;i<64;i++){
  s->crisp+=(tgt-s->crisp)>>6;
  int32_t x=out[i];s->crlp+=((x-s->crlp)*a)>>15;
  out[i]=(int16_t)amp_clip(x+(((x-s->crlp)*s->crisp)>>15));
 }
}
/* CAB (2026-11-30; gen_cabs.py, amp_cabs.h): a cabinet IR in place of the voice's speaker fit. With a cab the voice
 * plays a copy of its row with the speaker biquads taken out (amp_cab_spk: where they sit, the level trims; HIGH GAIN:
 * its presence and roll-off made pass-through), and the whole block then runs through the IR (amp_fir: direct form,
 * AMP_CAB_TAPS taps, zero latency), after the power amp's knee as a speaker is, then the knee once more (its peaks),
 * before BASS MID TREBLE and TONE's top.
 * Below Drive 25 % (the dry blend) and at Drive 0 the dry input goes through the IR too: a DI into the cab. VOICE (cab
 * 0) runs none of it: the same code and bytes as before. 44,100 Hz only (the tables' rate): at 22,050 a cab plays as
 * VOICE. Changing the cab (or to or from VOICE) clears the post biquads' states and the IR's history and fades the
 * block in (s->fade), so no stale state rings through other coefficients. */
#ifdef __bfin__
void amp_fir_bf(int16_t *hist,const int16_t *taps,int16_t *io,int n);   /* amp_fir.S, the same arithmetic */
#endif
/* io -> hist[n ..]; out[i] = sat16((16384 + sum_k taps[k] hist[n + i - k]) >> 15); hist keeps the last n samples */
static inline void amp_fir(int16_t *hist,const int16_t *taps,int16_t *io,int n){
#ifdef __bfin__
 amp_fir_bf(hist,taps,io,n);
#else
 for(int i=0;i<64;i++)hist[n+i]=io[i];
 for(int i=0;i<64;i++){
  int64_t a=16384;const int16_t *x=hist+n+i;
  for(int k=0;k<n;k++)a+=(int32_t)taps[k]*x[-k];
  a>>=15;AMP_PR(4,(int32_t)a,32767);io[i]=(int16_t)(a>32767?32767:a< -32768?-32768:a);
 }
 for(int i=0;i<n;i++)hist[i]=hist[i+64];
#endif
}
static __attribute__((noinline)) void amp_cab_switch(amp_dsp *s,const int16_t *cab){
 for(int i=0;i<3;i++){s->bx[i][0]=s->bx[i][1]=s->by[i][0]=s->by[i][1]=0;s->be[i]=0;}
 for(int i=0;i<AMP_PV_BQ;i++){s->qx[i][0]=s->qx[i][1]=s->qy[i][0]=s->qy[i][1]=0;s->qe[i]=0;}
 for(int i=0;i<AMP_ST_BQ;i++){s->tx[i][0]=s->tx[i][1]=s->ty[i][0]=s->ty[i][1]=0;s->te[i]=0;}
 for(int i=0;i<AMP_CAB_TAPS+64+2;i++)s->fir[i]=0;
 s->fade=0;s->cab_cur=cab;
}
/* rows[first .. first + count) out of a biquad list of n rows (the rest move down; the freed rows zero) */
static inline void amp_cab_cut(int16_t (*bq)[5],int first,int count,int n){
 for(int k=first;k<n;k++)for(int j=0;j<5;j++)bq[k][j]=k+count<n?bq[k+count][j]:0;
}
/* VOL (2026-12-03, tester: "clipping inside the VOL block"): the output level, the very last stage, after the cab, BASS MID
 * TREBLE and TONE's top, so no stage sees it: 0 mutes, 50 % unity, 100 % x2 (+6 dB). Smoothed per sample as before
 * (>> 6), snapped to the target in its last 64 LSB so it can settle exactly on unity (then no multiply: the bytes as
 * before). Before, VOL was multiplied in each pass and clipped to 16 bits there, ahead of the IR. The voices' levels
 * (amp_level) keep a -10 dBFS input's peaks near -6 dBFS at VOL 50, so VOL 100 fits; what still goes past (a hotter
 * input, an EQ boost) runs into a soft knee instead of the 16-bit clip (amp_oknee, at every VOL: VOL 51 is never
 * quieter than 50): identity up to AMP_OK_T (-2.6 dBFS), then y = T + d - d^2 / 32768, which meets its ceiling
 * T + 8192 (32640, -0.03 dBFS) with zero slope at d = 16384 (+1.9 dB over full scale) and stays there. */
#ifndef AMP_OK_T
#define AMP_OK_T 24448
#endif
static inline int32_t amp_oknee(int32_t x){
 int32_t a=amp_abs(x);if(a<=AMP_OK_T)return x;
 int32_t d=a-AMP_OK_T;d=AMP_OK_T+(d>=16384?8192:d-((d*d)>>15));return x<0?-d:d;
}
static inline void amp_vol(amp_dsp *s,const int16_t *p,int16_t *out){
 int32_t t=2*(p[0]<0?0:p[0]),u=s->uvol;
 if(u==32768&&t==32768){for(int i=0;i<64;i++){int32_t x=out[i];AMP_PR(3,x,32767);if(x>AMP_OK_T||x< -AMP_OK_T)out[i]=(int16_t)amp_oknee(x);}return;}
 for(int i=0;i<64;i++){
  int32_t d=t-u;u=d>-64&&d<64?t:u+(d>>6);
  int32_t y=amp_mul(out[i],u);AMP_PR(3,y,32767);out[i]=(int16_t)amp_oknee(y);
 }
 s->uvol=u;
}
/* GROWL and WHINE (2026-12-05): Woof's TUBE and WHINE models (woof/, lessavyfav's WOOF a329439, its sources unchanged;
 * PROVENANCE.md), Woof's DRIVE on Drive and TONE on TONE (Amp's input tilt is off for them), Woof's MIX full and its
 * cuts, comp and output stage neutral, so what comes back is Woof's level-matched wet. TUBE: a 40 Hz high-pass, sag
 * (the gain falls by a quarter of the envelope), the bias riding the envelope (+12 %), its curve with first-order ADAA at
 * 2x (31-tap half-band), a 5.5 kHz low-pass and TONE's tilt about 1 kHz. WHINE (1x, not WF_WHINE_2X): auto-gain, a
 * loop through three resonant modes (TONE tunes them) into a soft stage with duck, gate and pump / choke, the folder,
 * the torn cone, TONE's resonance and the input's own lows under it. Woof's filters are tuned for 44,100: at 22,050
 * the block is doubled by linear interpolation, rendered as two Woof blocks and halved by a pair average. Then Amp's
 * chain as for every voice: the dry blend over Drive's first quarter (the dry delayed to Woof's 15 samples), the level
 * (amp_level, split around the knee), the knee, VOL's ramp; CAB, BASS MID TREBLE, TONE's top and VOL follow. */
#include "woof/wf_dsp.c"
#ifndef AMP_GROWL_MAKEUP
#define AMP_GROWL_MAKEUP 10240   /* Q12 on Woof's wet (x2.5): its level match sits ~7 dB under Amp's voices; amp_level trims from there */
#endif
#ifndef AMP_WHINE_MAKEUP
#define AMP_WHINE_MAKEUP 6144   /* Q12 (x1.5): its peaks sit ~2 dB under the others at unity */
#endif
#undef K
#undef SV
static __attribute__((noinline)) void amp_woof_pass(amp_dsp *s,int vi,const int16_t *p,int16_t *out,int32_t vol,int32_t drive){
 int m=vi==AMP_GROWL?WF_M_TUBE:WF_M_WHINE,r=s->rate==44100,dl=r?15:8;
 int32_t mk=vi==AMP_GROWL?AMP_GROWL_MAKEUP:AMP_WHINE_MAKEUP;
 int32_t amp_on=drive||s->drive,lg=s->lg,lm=s->lm,cw=s->cwet;
 int16_t w[64];
 if(amp_on){
  if(s->wfm!=m){wf_init(&s->wf);s->wfm=m;}
  wf_params wp={m,drive,p[2]<0?0:p[2],32767,0,WF_HC_OFF,0,WF_OUT_0DB,0,0};
  if(r){for(int i=0;i<64;i++)w[i]=(int16_t)amp_clip(s->blk[i]);wf_render(&s->wf,&wp,w);}
  else{
   int16_t u[2][64];int32_t a=s->wlast;
   for(int i=0;i<64;i++){int32_t b=amp_clip(s->blk[i]);u[i>>5][(2*i)&63]=(int16_t)((a+b)>>1);u[i>>5][(2*i+1)&63]=(int16_t)b;a=b;}
   s->wlast=(int16_t)a;wf_render(&s->wf,&wp,u[0]);wf_render(&s->wf,&wp,u[1]);
   for(int i=0;i<64;i++)w[i]=(int16_t)((u[i>>5][(2*i)&63]+u[i>>5][(2*i+1)&63])>>1);
  }
 }else s->wlast=(int16_t)amp_clip(s->blk[63]);
 for(int i=0;i<64;i++){
  s->volume+=(vol-s->volume)>>6;s->drive+=(drive-s->drive)>>6;
  int32_t x=s->blk[i];unsigned n=s->wdi=(s->wdi+1)&15;s->wdry[n]=(int16_t)amp_clip(x);
  int32_t dry=s->wdry[(n-dl)&15];
  if(amp_on){
   int32_t y=(w[i]*mk)>>12;if(cw!=32768)y=amp_mul(y,cw);if(lg!=32768)y=amp_mul(y,lg);AMP_PR(1,y,48128);y=amp_knee(y);if(lm!=32768)y=amp_mul(y,lm);
   int32_t cm=s->drive<8192?4*s->drive:32768;
   x=dry+amp_mul(y-dry,cm);
  }else x=dry;
  AMP_PR(2,x,32767);x=amp_mul(x,s->volume);
  if(s->fade<64)s->fade++;
  out[i]=(int16_t)amp_clip((x*s->fade)>>6);
 }
}
#ifndef AMP_CAB_WET
#define AMP_CAB_WET 10240   /* the wet's make-up at most (Q12, x2.5, +8 dB): FUZZ's x6.8 put its knee 25 dB into its flat */
#endif
/* The voices' output level on Drive (2026-12-03, a tester: hot voices clipped at the output above VOL 50, the voice
 * already at full scale there). Q15 at Drive 0, 12.5, 25, .. 100 (linear between), per voice, VOICE and with a cab: each
 * point puts the voice's peak at about -7.5 dBFS (VOL 50) on the -10 dBFS plucked input (test/vol_check.py), so VOL's
 * +6 dB at 100 stays inside full scale; it goes on the wet after the pass's knee, ahead of the IR and its knee (which
 * no longer reach their flat tops). 32768: unchanged. Measured with test/level_fit.py. */
#ifndef AMP_LEVEL_TABLE   /* {VOICE, with a cab} x Drive 0, 12.5 .. 100; 32767 = unity */
#define AMP_LEVEL_TABLE {/* CLEAN */ {{32767,30549,18462,15886,13789,11593,10093,9046,8259},{32767,32767,15070,12104,10014,8194,6876,5838,5046}},\
 /* CRUNCH */ {{32767,32767,23657,17180,13179,10779,9139,7953,7178},{32767,32767,32767,23158,16582,12453,9755,7942,6669}},\
 /* LEAD */ {{32767,32767,32767,25863,20713,17310,14947,13093,11634},{32767,32767,22568,15982,12919,11064,9849,8615,7542}},\
 /* BASS */ {{32767,32767,32767,27018,21198,18511,15559,14279,13702},{32767,32767,21108,17278,12747,9801,8007,7065,6423}},\
 /* FUZZ */ {{32767,20397,10376,8584,7503,6801,6365,6289,6289},{32767,29110,11183,7625,6022,5095,4475,3822,3346}},\
 /* HIGH GAIN */ {{32767,32767,32767,31378,25187,21280,18243,16082,14492},{32767,32767,28673,18046,12140,9614,8031,6990,6102}},\
 /* METAL */ {{32767,32767,28617,23022,20011,17963,16415,15009,14291},{32767,32767,13462,9746,7735,6675,5918,5390,5041}},\
 /* KOBZA */ {{32767,32767,16889,11814,10037,8641,7357,6503,6308},{32767,25078,9736,7783,6510,5739,5191,5031,4871}},\
 /* GROWL */ {{32767,22925,17925,19785,21987,24774,27114,27807,27744},{32767,19207,15467,15501,14677,13833,13029,12465,12063}},\
 /* WHINE */ {{32767,32767,25865,26517,26902,28049,29728,31479,27641},{32767,20421,16463,20264,22170,22858,24260,22758,22676}}}
#endif
static const int16_t amp_level_tab[AMP_VOICES][2][9]=AMP_LEVEL_TABLE;
static inline int32_t amp_level(int vi,int cab,int32_t drive){
 const int16_t *l=amp_level_tab[vi][cab?1:0];int32_t q=drive*8,i=q>>15,f=q&32767;
 if(i>=8)return l[8]==32767?32768:l[8];
 int32_t r=l[i]+(((l[i+1]-l[i])*f)>>15);return r>=32767?32768:r;
}
static inline int16_t amp_cab_out(int32_t out,int32_t trim){int32_t o=(out*trim+2048)>>12;return (int16_t)(o>32767?32767:o);}
static inline void amp_dsp_process(amp_dsp *s,const int16_t *in,int16_t *out,const int16_t *p){
 /* vol: the passes' own level (METAL's droop and make-up; unity otherwise). VOL itself is the last stage (amp_vol). */
 int32_t vol=32768,amt=p[1]<0?0:p[1],tilt=p[2]-16384,drive=p[3]<0?0:p[3];
 int32_t pole=s->rate==44100?32724:32680,lp=s->rate==44100?3353:6083,r=s->rate==44100;
 int vi=amp_voice_index(p[5]);
 int woof=vi>=AMP_GROWL;   /* GROWL, WHINE: amp_woof_pass */
 if(woof)tilt=0;   /* TONE is Woof's own (amp_woof_pass) */
 const amp_voice *v=(r?amp_voices_44100:amp_voices_22050)+vi;
 const amp_hg *hg=vi>=AMP_OLD_VOICES&&vi!=AMP_UA&&!woof?(r?amp_hg_44100:amp_hg_22050)+(vi-AMP_OLD_VOICES):0;
 const amp_dyn *dy=hg?0:vi==AMP_UA?(r?&amp_ua_dyn_44100:&amp_ua_dyn_22050):(r?amp_dyn_44100:amp_dyn_22050)+(woof?1:vi);   /* GROWL, WHINE: CRUNCH's gate and Comp */
 /* Comp: above a threshold from 0dBFS (Comp 0) down to about -18dBFS (full), the voice's ratio (the cascade voices
  * 4:1), set per block; the gain follows over the voice's speed (the cascade voices 0.36 ms, the others about 3 ms). */
 int32_t threshold=28000-((amt*24000)>>15),target=32768,gsh=dy?dy->speed:4;
 if(amt&&s->env>threshold){int32_t over=s->env-threshold,desired=threshold+(dy?(over*dy->ratio)>>15:over>>2);target=(desired<<15)/s->env;}
 /* Gate only with Drive, the voice's own: it opens at thr0 + Drive x thr1 (follower units), closes at half that after
  * the hold, over the close shift. GATE (the sound's record) can turn it off or set the threshold. */
 int32_t thr,hold,cls,gsel=s->gate_sel;
 if(hg){thr=hg->thr0+((drive*hg->thr1)>>15);hold=hg->hold;cls=hg->close;}
 else{thr=dy->thr0+((drive*dy->thr1)>>15);hold=dy->hold;cls=dy->close;}
 if(gsel>=2&&gsel<AMP_GATE_STEPS)thr=amp_gate_thr[gsel-2];
 int32_t gated=drive&&gsel!=1;
 /* Sag: loud playing lowers the drive gain by up to the voice's amount (follower at -6dBFS or above) and it
  * recovers with the follower's release. Set per block, smoothed. METAL: CHAR's row and sag. */
 const amp_st *st=0;int32_t vsag=v->sag;
 const amp_ua *ua=vi==AMP_UA?amp_ua_row(s,r?amp_ua_44100:amp_ua_22050,vi):0;
 if(ua);else if(amp_st_index[vi]>=0){
  st=(r?amp_st_44100:amp_st_22050)+amp_st_index[vi];
  if(vi==AMP_METAL){st=amp_char_row(s,st,r?amp_char_44100:amp_char_22050,vi);if(s->cpos)vsag=s->csag;}else s->cvi=vi;
 }else s->cvi=vi;
 int32_t e=s->env>16384?16384:s->env,ki=32768,ko=32768;
 if(st&&vi==AMP_METAL){
  /* METAL's sag (round 5): the follower x the sensitivity into a state with its own attack and release (Q15 a block),
   * and the output droop. CHAR 0's anchor (x1, 32768, 32768, 0) leaves it the follower itself, as round 4. */
  const int16_t *cd=s->cpos?s->cdyn:(r?amp_char_dyn_44100:amp_char_dyn_22050)[0];
  /* round 6 (cd[7] set): what moves B+ is the change in current, the follower over its own slow average (the reservoir
   * recharging, cd[7] Q15 a block): a hard pick pulls it down, it comes back under a held chord (the bloom) */
  int32_t ein=s->env,de;
  if(cd[7]){s->sslow+=amp_mul(s->env-s->sslow,cd[7]);ein-=s->sslow;if(ein<0)ein=0;}
  ein=(ein*cd[0])>>12;if(ein>16384)ein=16384;
  de=ein-s->senv;s->senv+=amp_mul(de,(de>0?cd[1]:cd[2])+1);e=s->senv;   /* +1: the anchor's 32767 is x1 exactly */
  if(cd[3])vol-=amp_mul(vol,(((cd[3]*e)>>14)*(drive>>3))>>12);   /* the droop after the cascade, faded in with Drive */
  /* round 6: the power amp's headroom. B+ sags with e (x Drive): the knee's ceiling drops by cd[4] at full sag (kout)
   * and what reaches it by cd[5] (the preamp's own headroom, kin = that / kout: more of the wave runs into the knee),
   * then a fixed make-up cd[6] (Q12, faded in with Drive) for the average loss. Stage 1's drive moves with csag. */
  if(cd[4]|cd[5]){int32_t ed=(e*(drive<16384?drive>>2:4096))>>12;   /* full from Drive 50: the power amp is in its knee by then */
   ko=32768-((cd[4]*ed)>>14);ki=((32768-((cd[5]*ed)>>14))<<15)/ko;   /* a division a block */
   vol=(vol*(4096+(((cd[6]-4096)*(drive>>3))>>12)))>>12;}
 }
 s->kin0=s->kin;s->kout0=s->kout;s->kin=ki;s->kout=ko;
 int32_t sag=32768-((vsag*e)>>14);
 s->sag+=(sag-s->sag)>>2;
 for(int i=0;i<64;i++){
  s->tilt+=(tilt-s->tilt)>>6;s->gain+=(target-s->gain)>>gsh;
  int32_t x=in[i],dc=x-s->dc_x+((s->dc_y*pole+16384)>>15);s->dc_x=x;s->dc_y=amp_clip(dc);x=s->dc_y;
  int32_t a=amp_abs(x);s->env+=(a-s->env)>>(a>s->env?4+(s->rate==44100):11+(s->rate==44100));
  if(gated){if(s->env>thr){s->open=1;s->hold=hold;}else if(s->env<(thr>>1)){if(s->hold)s->hold--;else s->open=0;}}else s->open=1;
  if(s->open)s->gate+=(32768-s->gate+(7<<r)+r)>>(3+r);else s->gate+=(0-s->gate)>>cls;
  x=(x*s->gate)>>15;
  x=(x*s->gain)>>15;s->low+=((x-s->low)*lp)>>15;
  /* complementary low/high tilt, centre unity, bounded intermediate */
  int32_t gl=32768-s->tilt,gh=32768+s->tilt;
  s->blk[i]=amp_mul(s->low,gl)+amp_mul(x-s->low,gh);AMP_PR(0,s->blk[i],32767);
 }
 const int16_t *cab=r?s->cab:0;
 if(cab!=s->cab_cur)amp_cab_switch(s,cab);
 const amp_pv *pv=hg||st||ua||woof?0:(r?amp_pv_44100:amp_pv_22050)+amp_pv_index[vi];
 int32_t post=4096;s->cwet=32768;s->lam=amp_level(vi,cab!=0,drive);
 /* HIGH GAIN and METAL keep the whole level after the knee: their cascades compress by design (the split moved their
  * envelope range by under 1 dB and cost 5 dB of loudness); KOBZA with a cab too (its cabs fell 12..14 dB under its
  * VOICE level, amp_cab_test's bound) */
 if(hg||vi==AMP_METAL||(vi==AMP_UA&&cab)){s->lg=32768;s->lm=s->lam;}else amp_lam_split(s->lam,&s->lg,&s->lm);
 if(cab){   /* the voice's row without its speaker (amp_cab_spk), at the trimmed level */
  const amp_cab_spk *cs=amp_cab_spk_44100+vi;int32_t pre=cs->pre;post=cs->post;
  if(ua){
   {int32_t q=s->upos*(AMP_UA_ANCHORS-1);int i=q>>12,f=q&4095;if(i>=AMP_UA_ANCHORS-1){i=AMP_UA_ANCHORS-2;f=4096;}   /* the trims per CHAR anchor */
    const int16_t (*ct)[2]=amp_ua_cab_trim_44100;pre=ct[i][0]+(((ct[i+1][0]-ct[i][0])*f)>>12);post=ct[i][1]+(((ct[i+1][1]-ct[i][1])*f)>>12);}
   s->cua=*ua;amp_cab_cut(s->cua.bq,cs->first,cs->count,s->cua.npre+s->cua.npost);s->cua.npost-=cs->count;
   s->cua.out=amp_cab_out(s->cua.out,pre);ua=&s->cua;
  }else if(st){
   if(vi==AMP_METAL&&s->cpos>0){int32_t q=s->cpos*(AMP_CHAR_ANCHORS-1);int i=q>>12,f=q&4095;if(i>=AMP_CHAR_ANCHORS-1){i=AMP_CHAR_ANCHORS-2;f=4096;}
    const int16_t (*ct)[2]=amp_cab_char_trim_44100;pre=ct[i][0]+(((ct[i+1][0]-ct[i][0])*f)>>12);post=ct[i][1]+(((ct[i+1][1]-ct[i][1])*f)>>12);}
   s->cst=*st;amp_cab_cut(s->cst.bq,cs->first,cs->count,s->cst.npre+s->cst.npost);s->cst.npost-=cs->count;
   s->cst.out=amp_cab_out(s->cst.out,pre);st=&s->cst;
  }else if(hg){
   s->cv=*v;for(int k=cs->first;k<cs->first+cs->count;k++){s->cv.bq[k][0]=16384;for(int j=1;j<5;j++)s->cv.bq[k][j]=0;}
   s->cv.out=amp_cab_out(s->cv.out,pre);v=&s->cv;
  }else if(woof);   /* no speaker fit to take out, unity trims */
  else{
   s->cpv=*pv;amp_cab_cut(s->cpv.bq,cs->first,cs->count,s->cpv.npre+s->cpv.npost);s->cpv.npost-=cs->count;
   s->cpv.out=amp_cab_out(s->cpv.out,pre);pv=&s->cpv;
  }
  /* post above x1 (FUZZ: its row's out x pre tops out at 32767; KOBZA at CHAR 0) went after the IR until 2026-12-03, on the
   * dry blend too: FUZZ + a cab at Drive 0 played the DI x6.8 into the knee. It is the wet's own now, before the pass's
   * knee (pv and AMP_UA passes; the others' post is x1), and the IR's make-up after it is the same x4 for every voice. */
  if(post!=4096)s->cwet=(post<AMP_CAB_WET?post:AMP_CAB_WET)<<3;
 }
 if(woof)amp_woof_pass(s,vi,p,out,vol,drive);
 else if(ua)amp_ua_pass(s,v,ua,out,vol,drive);
 else if(st){if(vi==AMP_METAL)amp_mt_pass(s,v,st,out,vol,drive);else amp_st_pass(s,v,st,out,vol,drive);}
 else if(hg)amp_hg_pass(s,v,hg,out,vol,drive);
 else amp_pv_pass(s,v,pv,out,vol,drive);
 if(cab){
  /* the IR 12 dB down (2026-12-03): its box resonance and presence peaks gain up to ~2.5x, and at full level its 16-bit
   * sum saturated (a flat clip after the speaker, 15 % of METAL's samples at Drive 100); the x4 make-up after it */
  for(int i=0;i<64;i++)out[i]=(int16_t)((out[i]+2)>>2);
  amp_fir(s->fir,cab,out,AMP_CAB_TAPS);
  /* the power amp's knee after the IR (amp_knee): the speaker fit sat before the knee, which rounded its peaks; an IR
   * after the pass would otherwise clip flat on loud low notes (its box resonance and presence peaks) */
  for(int i=0;i<64;i++){int32_t y=out[i]*4;AMP_PR(5,y,48128);out[i]=(int16_t)amp_clip(amp_knee(y));}
 }
 amp_eq_block(s,p,out);
 if(s->crisp||p[2]>AMP_CRISP_KNEE)amp_crisp(s,p,out);   /* (the test inline: below the knee nothing more runs) */
 amp_vol(s,p,out);
}
#endif
