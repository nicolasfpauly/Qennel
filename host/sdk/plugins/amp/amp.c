/* Optional Amp input instrument, original design inspired by Field's workflow.
 * GPL-3.0-or-later with OP-1 firmware permission. */
#include "../../op1_input.h"
#include "../../sampletools/st_pitch.h"
#include "../../seq/seq_text.h"
#include "amp_dsp.h"
#include "amp_ua_art.h"
#define BARRIER() __asm__ volatile("" ::: "memory")
#include "amp_ucab.h"
/* R246's PmSynth keeps its frame pointer in M1 across the call this hook replaces (0xFFA02896: P1 = M1), and
 * GCC treats M1 as scratch. Reserve it for this whole file, so the audio path (reset, process and everything they
 * call) never writes it. A linear scan of the caller up to its RTS finds no other I/M/B/L register read first. */
#ifdef __bfin__
register int32_t amp_keep_m1 __asm__("M1");
#endif
static amp_dsp dsp;
extern const op1_input_engine_t ENGINE_amp;
static struct { int16_t x[ST_PITCH_N];volatile uint32_t state,epoch,rate; } capture[2];
static volatile uint32_t epoch,enabled,result_epoch,display;
static volatile int32_t input_peak,output_peak;
static uint32_t capture_pos,capture_which;
static st_pitch_work work;
static int job=-1;
static int tuning;
static uint32_t job_epoch;
static int amp_slot=-1;
static uint32_t amp_owner;   /* the key of Amp's records (GATE: value 0, CHAR: value 1, CAB: value 2) */
/* CAB (the record's value 2, orange on orange's page): 0 VOICE (the voice's own fitted speaker), 1 .. AMP_CABS the built-in IRs
 * (amp_cabs.h), then the workshop's own files by name (amp_ucab.h: scanned on the first main-loop pass, the name saved
 * in the record beside the step). A value with no table (a sound saved with a file cab that is gone, or out of range)
 * plays VOICE. */
static void reset(int slot,uint32_t rate){
 enabled=slot>=0;amp_slot=slot;if(!amp_owner)amp_owner=op1_engine_rec_owner("amp");epoch++;capture_pos=0;input_peak=output_peak=0;
 /* Only audio writes FREE buffers; never reset a READY/BUSY worker-owned window. */
 amp_dsp_reset(&dsp,rate);
}
static void process(const int16_t *in,int16_t *out,const int16_t *p,uint32_t rate){
 if(dsp.rate!=rate)reset(amp_slot<0?0:amp_slot,rate);
 {const int16_t *rec=amp_slot>=0?op1_engine_record(amp_slot,amp_owner):0;int g=rec?rec[0]:0,c=rec?rec[1]:0;
  dsp.gate_sel=g<0||g>=AMP_GATE_STEPS?0:g;dsp.char_sel=c<0?0:c>=AMP_CHAR_STEPS?AMP_CHAR_STEPS-1:c;dsp.cab=amp_cab_resolve(rec);}
 amp_dsp_process(&dsp,in,out,p);
 int32_t ip=0,op=0;for(int i=0;i<64;i++){int32_t a=amp_abs(in[i]),b=amp_abs(out[i]);if(a>ip)ip=a;if(b>op)op=b;}
 input_peak=ip;output_peak=op;
 int requested=op1_input_tuner_active();
 if(tuning!=requested){tuning=requested;epoch++;capture_pos=0;}
 if(!tuning)return;
 unsigned b=capture_which;
 if(capture[b].state){b^=1;capture_which=b;capture_pos=0;}
 if(!capture[b].state){
  if(!capture_pos){capture[b].epoch=epoch;capture[b].rate=rate;}
  for(unsigned i=0;i<64;i++)capture[b].x[capture_pos+i]=in[i];
  capture_pos+=64;
  if(capture_pos==ST_PITCH_N){BARRIER();capture[b].state=1;capture_which^=1;capture_pos=0;}
 }
}
static void service(void){
 if(amp_ucab_service())op1_engine_page_record(&ENGINE_amp.voice,3,amp_cab_steps(),2);   /* the files are known: CAB turns through them too */
 if(job<0){
  for(int b=0;b<2;b++)if(capture[b].state==1){
   BARRIER();if(!enabled||capture[b].epoch!=epoch){capture[b].state=0;continue;}
   capture[b].state=2;job=b;job_epoch=capture[b].epoch;
   st_pitch_begin_rate(&work,capture[b].x,0,ST_PITCH_N,capture[b].rate);break;
  }
 }
 if(job<0)return;
 if(!st_pitch_step(&work,4)){
  st_pitch_result r;st_pitch_result_get(&work,&r);
  if(enabled&&job_epoch==epoch){display=(r.valid?0x10000u:0)|((uint32_t)(uint8_t)r.cents<<8)|r.note;BARRIER();result_epoch=job_epoch;}
  BARRIER();capture[job].state=0;job=-1;
 }
}
static void voice_on(void *self,const int16_t *p){(void)self;(void)p;}
static void voice_render(void *self,int16_t *out,const int16_t *p){(void)self;(void)p;for(int i=0;i<128;i++)out[i]=0;}
static void voice_off(void *self){(void)self;}
static const uint8_t colors[4][4]={{105,142,255,255},{0,237,149,255},{245,245,245,255},{255,82,75,255}};
static const uint8_t grey[4]={160,166,174,255};
static void text(void *r,int x,int y,int scale,const char *s,const uint8_t *c){sq_text(r,x<<10,y<<10,scale, s,900,c);}
static int32_t text_width(const char *t,int scale){int32_t w=0;for(;*t;t++)w+=(*t=='1'||*t=='.'?4:6)*scale;return w-2*scale;}
static void *dials[4],*wave,*box_n,*box_h,*icons[AMP_VOICES];
static void init(void *s){
 const char *names[4]={"dial0","dial1","dial2","dial3"};
 for(int i=0;i<4;i++)dials[i]=op1_find_node(s,names[i]);
 wave=op1_find_node(s,"input_wave");box_n=op1_find_node(s,"box_n");box_h=op1_find_node(s,"box_h");
 for(int i=0;i<AMP_VOICES;i++){char id[7]={'i','c','o','n',(char)('0'+i),0};icons[i]=op1_find_node(s,id);}
 /* Blue's page 2: blue VOICE (word 5), green BASS (word 6), white MID and red TREBLE (word 7's fields).
  * Orange's page (2026-12-03, the tester's mockup, owner-approved; the core's page flag 3): blue GATE, green CHAR,
  * orange CAB (the sound's record values 0, 1 and 2, unchanged), white does nothing; the gate pedal left of the amp, the
  * cab right of it. Push orange again to leave. It replaces the Shift layer (GATE / CHAR / CAB) and the gate view
  * (orange turning GATE): Shift + a knob does nothing on Amp's page now (left free, owner). */
 if(!amp_owner)amp_owner=op1_engine_rec_owner("amp");
 op1_engine_page_record(&ENGINE_amp.voice,0,AMP_GATE_STEPS,0|OP1_PAGE_OF(3));
 op1_engine_page_record(&ENGINE_amp.voice,1,AMP_CHAR_STEPS,1|OP1_PAGE_OF(3));
 op1_engine_page_record(&ENGINE_amp.voice,2,2,OP1_PAGE_OF(3)|OP1_PAGE_TAKEN);
 op1_engine_page_record(&ENGINE_amp.voice,3,amp_cab_steps(),2);
 for(int k=1;k<4;k++)op1_engine_page_field(&ENGINE_amp.voice,k,AMP_EQ_STEPS);
 op1_engine_record_fix(&ENGINE_amp.voice,amp_cab_fix);
 for(int k=0;k<4;k++)op1_engine_shift_off(&ENGINE_amp.voice,k);
}
/* GATE's value as shown: AUTO, OFF, -72 DB .. -36 DB */
static void gate_text(char *g,int gs){char *o=g;g[0]=0;if(gs<2)sq_cat(g,gs?"OFF":"AUTO");else{*o++='-';sq_cat(sq_num(o,(uint32_t)(72-4*(gs-2)),1)," DB");}}
/* Orange's page: the gate pedal left of the amp, where page 2's voice box is (the tester's mockup): a blue frame, a stomp
 * box with its threshold knob (pointer from -135 to +135 degrees over the steps), an LED (lit unless OFF), a footswitch
 * and two jacks; the threshold under it in blue. Lines only, inside x 8..76, y 62..136 (screen units). */
static const uint8_t pd_body[4]={58,58,68,255},pd_edge[4]={160,166,174,255},pd_led[4]={0,237,149,255},pd_dark[4]={40,44,48,255};
static void pd_ring(void *r,int32_t cx,int32_t cy,int32_t rad,int32_t w,const uint8_t *c){   /* rad Q10, 16 chords */
 for(int i=0;i<16;i++){int a=i*512,b=a+512;
  sq_line(r,cx+((OP1_SINE_TABLE[(a+2048)&8191]*rad)>>15),cy+((OP1_SINE_TABLE[a&8191]*rad)>>15),
          cx+((OP1_SINE_TABLE[(b+2048)&8191]*rad)>>15),cy+((OP1_SINE_TABLE[b&8191]*rad)>>15),w,c);}
}
#define PD_DX (-236)   /* the pedal's drawing below is centred on x 278; it sits on x 42 */
static void gate_pedal(void *r,int gs){
 const uint8_t *o=colors[0];
 int32_t x0=10<<10,x1=74<<10,y0=62<<10,y1=124<<10,k=5<<10;
 sq_line(r,x0+k,y0,x1-k,y0,2048,o);sq_line(r,x1-k,y0,x1,y0+k,2048,o);sq_line(r,x1,y0+k,x1,y1-k,2048,o);sq_line(r,x1,y1-k,x1-k,y1,2048,o);
 sq_line(r,x1-k,y1,x0+k,y1,2048,o);sq_line(r,x0+k,y1,x0,y1-k,2048,o);sq_line(r,x0,y1-k,x0,y0+k,2048,o);sq_line(r,x0,y0+k,x0+k,y0,2048,o);
 for(int y=70;y<=114;y+=2)sq_line(r,(264+PD_DX)<<10,y<<10,(292+PD_DX)<<10,y<<10,2560,pd_body);   /* the box */
 sq_line(r,(263+PD_DX)<<10,69<<10,(293+PD_DX)<<10,69<<10,1024,pd_edge);sq_line(r,(293+PD_DX)<<10,69<<10,(293+PD_DX)<<10,115<<10,1024,pd_edge);
 sq_line(r,(293+PD_DX)<<10,115<<10,(263+PD_DX)<<10,115<<10,1024,pd_edge);sq_line(r,(263+PD_DX)<<10,115<<10,(263+PD_DX)<<10,69<<10,1024,pd_edge);
 sq_line(r,(256+PD_DX)<<10,98<<10,(263+PD_DX)<<10,98<<10,2048,pd_edge);sq_line(r,(293+PD_DX)<<10,98<<10,(300+PD_DX)<<10,98<<10,2048,pd_edge);   /* jacks */
 int32_t kx=(278+PD_DX)<<10,ky=79<<10;pd_ring(r,kx,ky,5<<10,1280,pd_edge);       /* the threshold knob */
 int a=gs<2?(gs?-1536:0):-1536+(3072*(gs-2))/(AMP_GATE_STEPS-3);         /* AUTO up, OFF and -72 at the left, -36 right */
 a-=2048;sq_line(r,kx,ky,kx+((OP1_SINE_TABLE[(a+2048)&8191]*(4<<10))>>15),ky+((OP1_SINE_TABLE[a&8191]*(4<<10))>>15),1280,colors[3]);
 sq_line(r,((288+PD_DX)<<10)-512,72<<10,((288+PD_DX)<<10)+512,72<<10,2048,gs==1?pd_dark:pd_led);   /* the LED */
 sq_text(r,((278+PD_DX)<<10)-text_width("GATE",640)/2,89<<10,640,"GATE",800,pd_edge);
 pd_ring(r,(278+PD_DX)<<10,105<<10,4<<10,1536,pd_edge);pd_ring(r,(278+PD_DX)<<10,105<<10,2<<10,1280,pd_edge);   /* the footswitch */
 char g[10];gate_text(g,gs);
 sq_text(r,((278+PD_DX)<<10)-text_width(g,1024)/2,128<<10,1024,g,900,o);
}
/* The cab view (orange's page, where CAB turns; until 2026-12-03 the Shift layer; owner's pick B "cloth and piping", 2026-11-30): a speaker cabinet right of
 * the amp in the amp's own drawing style (246..310 x 56..112; the gate pedal sits left of the amp on the same page).
 * Per cab: tolex body, grille cloth (weave per cab), cream piping, the cones as rings through the cloth that swell with
 * the output, a cream badge with the name on the cab's front (VOICE: a bare driver and its name under it), the cable from
 * the amp's jack. The amp gets the same cream-grey piping inside its outline (amp_refine). Lines only, no cache (the
 * page draws through op1_screen_draw; ~12 lines live would be the rings, the rest could move to the cache later).
 * Shape: a handle = a combo (PRINCETON, AC30 open-back; BASSMAN 4x10), a straight 4x12 = MESA 57, the tall box = 1X15. */
#define CBQ(v) ((int32_t)(v)<<10)
static const uint8_t CB_PUR[4]={120,85,119,255},CB_DASH[4]={76,62,82,255},CB_CREAM[4]={244,234,216,255},
 CB_BLACK[4]={0,0,0,255},CB_WHITE[4]={245,245,245,255};
/* One axis (x 278) and one baseline (y 110) for every cab: boxes are symmetric about the axis, share the bottom, and
 * the cloth (box inset 4, down to y 98, every size even) holds cols x rows cones centred in equal cells. */
typedef struct{int16_t x0,y0,x1,y1;uint8_t cols,rows,handle;} cb_spec_t;
static const cb_spec_t CB_SPEC[8]={   /* 0 VOICE has no box (a bare driver); 7: a file of the workshop's */
 {0,0,0,0,1,1,0},
 {252,64,304,110,1,1,1},    /* PRINCETON */
 {246,66,310,110,2,1,1},    /* AC30 */
 {246,56,310,110,2,2,0},    /* MESA 57 */
 {246,60,310,110,2,2,0},    /* BG412 V30 */
 {256,56,300,110,1,1,0},    /* 1X15 */
 {246,66,310,110,2,2,1},   /* BASSMAN */
 {246,60,310,110,2,2,0}};   /* a user file: a plain 4x12 */
static void cb_ln(void *r,int x0,int y0,int x1,int y1,int w,const uint8_t *c){sq_line(r,CBQ(x0),CBQ(y0),CBQ(x1),CBQ(y1),w,c);}
static void cb_rc(void *r,int x0,int y0,int x1,int y1,const uint8_t *c){sq_vbar(r,CBQ(x0),CBQ(y0),CBQ(x1),CBQ(y1),c);}
static void cb_ring(void *r,int cx,int cy,int rad,int n,int w,const uint8_t *c){   /* n chords */
 for(int i=0;i<n;i++){int a=i*8192/n,b=(i+1)*8192/n;
  sq_line(r,CBQ(cx)+((OP1_SINE_TABLE[(a+2048)&8191]*CBQ(rad))>>15),CBQ(cy)+((OP1_SINE_TABLE[a&8191]*CBQ(rad))>>15),
          CBQ(cx)+((OP1_SINE_TABLE[(b+2048)&8191]*CBQ(rad))>>15),CBQ(cy)+((OP1_SINE_TABLE[b&8191]*CBQ(rad))>>15),w,c);}
}
/* rounded box outline (chamfer k), the amp's 2 px purple */
static void cb_box(void *r,int x0,int y0,int x1,int y1,int k,int w,const uint8_t *c){
 cb_ln(r,x0+k,y0,x1-k,y0,w,c);cb_ln(r,x1-k,y0,x1,y0+k,w,c);cb_ln(r,x1,y0+k,x1,y1-k,w,c);cb_ln(r,x1,y1-k,x1-k,y1,w,c);
 cb_ln(r,x1-k,y1,x0+k,y1,w,c);cb_ln(r,x0+k,y1,x0,y1-k,w,c);cb_ln(r,x0,y1-k,x0,y0+k,w,c);cb_ln(r,x0,y0+k,x0+k,y0,w,c);
}
static void cb_handle(void *r,int cx,int y,const uint8_t *c){   /* the amp's carrying handle, smaller */
 cb_ln(r,cx-9,y,cx-6,y-4,2048,c);cb_ln(r,cx-6,y-4,cx+6,y-4,2048,c);cb_ln(r,cx+6,y-4,cx+9,y,2048,c);
 cb_ln(r,cx-10,y,cx-10,y-2,2048,c);cb_ln(r,cx+10,y,cx+10,y-2,2048,c);
}
/* the cable from the amp's right wall (x 231, y 98) to a jack at x jx, y 98; the plug as the input cable's at the amp */
static void cb_cable(void *r,int jx,const uint8_t *tip){   /* straight at y 98: the amp's jack (229, 98) to the cab's, plug body then tip */
 cb_rc(r,231,96,234,100,CB_PUR);cb_ln(r,234,98,jx-10,98,2048,CB_PUR);
 cb_rc(r,jx-10,95,jx-4,101,CB_PUR);cb_rc(r,jx-4,97,jx,99,tip);
}
/* B "CLOTH AND PIPING": a cab you could pick out of a catalogue: tolex body in the amp's purple outline, a grille cloth
 * with a woven pattern per cab (tweed, silver-blue sparkle, black basket weave, red cloth, ...), cream piping, cones
 * seen faintly through the cloth as rings that swell with the sound, and a cream badge on the cab's own front with the
 * name on it (nothing under the cab). Cable plugs into a jack plate on the cab's left side. Refine: the amp gets the
 * same cream piping and a badge-shaped jack plate, so both are one rig. */
static void amp_refine(void *r){
 cb_box(r,93,22,227,134,3,1024,CB_DASH);
 cb_rc(r,226,92,231,104,CB_CREAM);cb_ring(r,229,98,3,6,1280,CB_PUR);
}
static const uint8_t B_TOL[8][4]={{0,0,0,255},{40,44,52,255},{70,50,30,255},{24,24,28,255},{50,20,26,255},{34,38,30,255},{62,42,28,255},{30,32,38,255}};
static const uint8_t B_CL1[8][4]={{0,0,0,255},{36,46,64,255},{150,118,64,255},{26,26,30,255},{96,30,36,255},{66,60,40,255},{110,78,52,255},{44,52,62,255}};
static const uint8_t B_CL2[8][4]={{0,0,0,255},{70,84,108,255},{190,160,98,255},{52,52,58,255},{140,56,60,255},{100,92,66,255},{150,112,80,255},{92,106,124,255}};
/* Grille cloths (owner's pick, variant 1): crisp 1 px lines on whole device pixels, low contrast, per cab; the cones show
 * faintly as rings through the cloth. cl_* convert panel pixels back to screen units (sq_unit) so lines land on pixels. */
static int32_t cl_pu(int p,int xa){return sq_unit(p<<10,xa);}
static int cl_px(int u,int xa){return ((int32_t)(u<<10)*op1_dev_scale()/1024+(xa?op1_dev_xoff():0))>>10;}
static void cl_h(void *r,int x0,int x1,int y,const uint8_t *c){sq_linemin(r,cl_pu(x0,1),sq_unit((y<<10)+512,0),cl_pu(x1,1),sq_unit((y<<10)+512,0),1024,c,1);}
static void cl_v(void *r,int x,int y0,int y1,const uint8_t *c){sq_linemin(r,sq_unit((x<<10)+512,1),cl_pu(y0,0),sq_unit((x<<10)+512,1),cl_pu(y1,0),1024,c,1);}
static void cl_ring(void *r,int cx,int cy,int rad,int n,const uint8_t *c){
 for(int i=0;i<n;i++){int a=i*8192/n,b=(i+1)*8192/n;
  sq_linemin(r,CBQ(cx)+((OP1_SINE_TABLE[(a+2048)&8191]*CBQ(rad))>>15),CBQ(cy)+((OP1_SINE_TABLE[a&8191]*CBQ(rad))>>15),
          CBQ(cx)+((OP1_SINE_TABLE[(b+2048)&8191]*CBQ(rad))>>15),CBQ(cy)+((OP1_SINE_TABLE[b&8191]*CBQ(rad))>>15),1024,c,1);}
}
static void cl_mix(uint8_t *o,const uint8_t *a,const uint8_t *b,int k){for(int i=0;i<3;i++)o[i]=(uint8_t)(a[i]+((b[i]-a[i])*k>>3));o[3]=255;}
static void cb_cloth(void *r,int cb,int ux0,int uy0,int ux1,int uy1,int pk,int ncone,const int16_t *cx,const int16_t *cy,int rad){
 uint8_t base[4],lo[4],mid[4],hi[4],dk[4],blk[4]={0,0,0,255};
 for(int i=0;i<4;i++)base[i]=B_CL1[cb][i];
 cl_mix(lo,B_CL1[cb],B_CL2[cb],2);cl_mix(mid,B_CL1[cb],B_CL2[cb],3);cl_mix(hi,B_CL1[cb],B_CL2[cb],5);cl_mix(dk,B_CL1[cb],blk,3);
 int x0=cl_px(ux0,1),x1=cl_px(ux1,1),y0=cl_px(uy0,0),y1=cl_px(uy1,0);
 cb_rc(r,ux0,uy0,ux1,uy1,base);
 if(cb==1){for(int y=y0+1,i=0;y<y1;y+=3,i++)cl_h(r,x0,x1,y,i%3==2?hi:mid);}
 else if(cb==2){for(int y=y0+1;y<y1;y+=4)cl_h(r,x0,x1,y,mid);for(int x=x0+2;x<x1;x+=4)cl_v(r,x,y0,y1,lo);}
 else if(cb==3){for(int y=y0+1;y<y1;y+=3)cl_h(r,x0,x1,y,lo);for(int x=x0+1;x<x1;x+=3)cl_v(r,x,y0,y1,lo);}
 else if(cb==4){for(int y=y0+1;y<y1;y+=2)cl_h(r,x0,x1,y,lo);for(int x=x0+2;x<x1;x+=6)cl_v(r,x,y0,y1,mid);}
 else if(cb==5){for(int x=x0+1,i=0;x<x1;x+=4,i++)for(int y=y0+(i&1)*4;y<y1;y+=8)cl_v(r,x,y,y+4>y1?y1:y+4,lo);for(int y=y0+3;y<y1;y+=4)cl_h(r,x0,x1,y,dk);}
 else {for(int y=y0+1;y<y1;y+=3)cl_h(r,x0,x1,y,mid);for(int y=y0+2;y<y1;y+=6)cl_h(r,x0,x1,y,dk);}
 for(int k=0;k<ncone;k++){
  cl_ring(r,cx[k],cy[k],rad,rad>12?12:8,hi);cl_ring(r,cx[k],cy[k],rad/2+pk/2,8,mid);cb_rc(r,cx[k]-2,cy[k]-2,cx[k]+2,cy[k]+2,mid);
 }
}
static void cb_badge(void *r,int cy,const char *cn){   /* the cream name plate on the axis, y 101..108 (a baseline row shared by every cab) */
 int32_t tw=text_width(cn,640);int wp=((tw*op1_dev_scale())>>20)+1,bw=wp+7;   /* text and plate widths, device px */
 int ax=(278*op1_dev_scale()+op1_dev_xoff()+512)>>10,l=ax-bw/2;                /* the axis, rounded to a pixel edge */
 sq_vbar(r,sq_unit(l<<10,1),CBQ(cy),sq_unit((l+bw)<<10,1),CBQ(cy+7),CB_CREAM);
 sq_text(r,sq_unit((l+(bw-wp)/2+1)<<10,1),CBQ(cy+1)+512,640,cn,700,CB_BLACK);
}
static void cab_draw(void *r,int cb,const char *cn,const uint8_t *eg,int pk){
 const cb_spec_t *s=&CB_SPEC[cb];
 int16_t cx[4],cy[4];int rad,n=s->cols*s->rows;
 if(cb==0){   /* the bare driver on the axis, a frame 58..100, its name on the shared badge row */
  cb_box(r,255,58,301,100,8,2048,CB_PUR);
  cb_ring(r,278,79,17,12,1280,CB_CREAM);cb_ring(r,278,79,10+pk/2,10,1280,CB_DASH);cb_rc(r,275,76,281,82,CB_PUR);
  cb_ln(r,260,63,262,65,1536,CB_DASH);cb_ln(r,296,63,294,65,1536,CB_DASH);cb_ln(r,260,95,262,93,1536,CB_DASH);cb_ln(r,296,95,294,93,1536,CB_DASH);
  cb_rc(r,252,93,255,103,CB_DASH);cb_cable(r,252,CB_CREAM);cb_badge(r,101,cn);return;}
 int gy1=s->y1-12,cw=(s->x1-4-(s->x0+4))/s->cols,ch=(gy1-(s->y0+4))/s->rows;
 rad=(cw<ch?cw:ch)/2-2;
 for(int j=0;j<s->rows;j++)for(int i=0;i<s->cols;i++){cx[j*s->cols+i]=(int16_t)(s->x0+4+cw*i+cw/2);cy[j*s->cols+i]=(int16_t)(s->y0+4+ch*j+ch/2);}
 cb_box(r,s->x0,s->y0,s->x1,s->y1,3,2048,eg);cb_rc(r,s->x0+1,s->y0+1,s->x1-1,s->y1-1,B_TOL[cb]);
 if(s->handle)cb_handle(r,278,s->y0,CB_PUR);
 cb_cloth(r,cb,s->x0+4,s->y0+4,s->x1-4,gy1,pk,n,cx,cy,rad);
 cb_box(r,s->x0+3,s->y0+3,s->x1-3,gy1+1,0,1024,CB_CREAM);                        /* piping */
 cb_badge(r,101,cn);
 cb_rc(r,s->x0-3,93,s->x0,103,CB_DASH);
 cb_cable(r,s->x0-3,CB_CREAM);
}
/* A hint dot: a ring with a smaller ring inside (a filled push), centre x, y 15, in the plugin's own pixels. */
static void hint_dot(void *r,int x,const uint8_t *c){pd_ring(r,x<<10,15<<10,4<<10,1280,c);pd_ring(r,x<<10,15<<10,2<<10,1536,c);}
static int cb_prev=-1,cb_flash;
static int pg_last0;   /* blue's page flag last frame: blue's page 2 and orange's page take turns */
static void update(void *s,int dt){
 int16_t k[4];op1_synth_knobs_live(OP1_SCREEN_SLOT,k);
 /* Blue pressed: page 2, blue picks the voice (word 5, saved with the sound). Orange pressed: GATE / CHAR / CAB. The two
  * pages take turns: the one pushed last stays, the other closes (both on would put two meanings on green). */
 int voice_page=op1_engine_page_get(0)&1,cg=op1_engine_page_get(3)&1;
 if(voice_page&&cg){if(!pg_last0){op1_engine_page_set(3,0);cg=0;}else{op1_engine_page_set(0,0);voice_page=0;}}
 pg_last0=voice_page;
 int16_t vw=op1_synth_knobs(OP1_SCREEN_SLOT)[5];
 /* A sound saved with an older voice word (5, 8 or 10 steps): on page 2 (before blue turns), the same voice's 12-step
  * word, so the core's stepped turn starts from the voice shown (amp_word_migrate; the meaning is unchanged either way). */
 /* A sound from before BASS MID TREBLE gets their centre steps (amp_eq_migrate) as page 2 opens, before the first turn
  * (the core starts an unset field at step 0, -12 dB); it plays the same. */
 if(voice_page){int16_t *w=(int16_t *)op1_synth_knobs(OP1_SCREEN_SLOT),m=amp_word_migrate(vw);if(m!=vw)w[5]=vw=m;amp_eq_migrate(w);
  k[0]=vw<0?0:vw;for(int b=0;b<3;b++)k[b+1]=(int16_t)(amp_eq_step(w,b)*32767/(AMP_EQ_STEPS-1));}
 if(wave){int scale=256+(input_peak*768>>15);int32_t m[9]={1024,0,0,0,scale,0,0,43*(1024-scale),1024};op1_node_set_transform(wave,m);}
 /* Voice box (left, below the cable): only on page 2 (blue pushed), the voice's icon and name; blue steps the voice. */
 int vi=amp_voice_index(vw);
 /* Orange's page: GATE and CHAR on blue and green (their steps), CAB on orange; white does nothing (a grey dial). The gate
  * pedal left with GATE's value under it, the cab right with CHAR's value under it. CHAR moves METAL and AMP_UA only:
  * grey on another voice. */
 int gs=0,cs=0,cb=0,cstep=0;char cabn[16];cabn[0]=0;
 if(cg){
  const int16_t *rec=op1_engine_record(OP1_SCREEN_SLOT,amp_owner);gs=rec?rec[0]:0;cs=rec?rec[1]:0;amp_cab_view(rec,&cb,&cstep,cabn);
  if(gs<0||gs>=AMP_GATE_STEPS)gs=0;if(cs<0)cs=0;if(cs>=AMP_CHAR_STEPS)cs=AMP_CHAR_STEPS-1;
  k[0]=(int16_t)(gs*32767/(AMP_GATE_STEPS-1));k[1]=(int16_t)(cs*32767/(AMP_CHAR_STEPS-1));k[3]=(int16_t)(cstep*32767/(amp_cab_steps()-1));
 }
 for(int i=0;i<4;i++)if(dials[i])op1_node_set_visible(dials[i],!cg||i!=2);
 for(int i=0;i<4;i++)if(dials[i]){int a=-3072+(k[i]*6144>>15);op1_node_rotate(dials[i],(112+31*i)<<10,43<<10,OP1_SINE_TABLE[a&8191],OP1_SINE_TABLE[(a+2048)&8191]);}
 if(box_n)op1_node_set_visible(box_n,0);if(box_h)op1_node_set_visible(box_h,voice_page);
 for(int i=0;i<AMP_VOICES;i++)if(icons[i])op1_node_set_visible(icons[i],voice_page&&i==vi);
 op1_screen_draw(s,dt);void *r=op1_raster();
 if(vi==AMP_UA)amp_ua_art(r);   /* KOBZA's sunflower on the grille (amp_ua_art.h), on every page */
 /* Labels only (nothing below y 138, the OLED's safe edge): the dials show the values. */
 const char *labels[4]={"VOL","COMP","TONE","DRIVE"};
 if(voice_page){labels[0]="VOICE";labels[1]="BASS";labels[2]="MID";labels[3]="TREBLE";}
 if(cg){labels[0]="GATE";labels[1]="CHAR";labels[2]="";labels[3]="CAB";}
 int metal=vi==AMP_METAL||vi==AMP_UA;const uint8_t *cc=cg&&!metal?grey:colors[1];
 for(int i=0;i<4;i++)text(r,103+31*i,26,768,labels[i],i==1?cc:colors[i]);
 if(cg){
  static const uint8_t dk[4]={70,74,80,255};   /* white's dial, unused here: grey, pointer up */
  for(int i=0;i<7;i++)sq_line(r,(167+i*2)<<10,(37+(i==0||i==6))<<10,(167+i*2)<<10,(49-(i==0||i==6))<<10,2048,dk);
  pd_ring(r,174<<10,43<<10,7<<10,1280,grey);sq_line(r,174<<10,43<<10,174<<10,38<<10,1536,pd_dark);
  char c[6];const char *ct=c;if(metal)sq_num(c,(uint32_t)(cs*100/(AMP_CHAR_STEPS-1)),1);else ct="NOT USED";
  sq_text(r,(278<<10)-text_width(ct,1024)/2,128<<10,1024,ct,900,cc);
  if(cstep!=cb_prev){if(cb_prev>=0)cb_flash=10;cb_prev=cstep;}
  amp_refine(r);cab_draw(r,cb,cabn,cb_flash?CB_WHITE:colors[3],output_peak>>13);if(cb_flash)cb_flash--;
  gate_pedal(r,gs);}
 else{cb_prev=-1;if(voice_page){const char *nm=amp_voice_names[vi];sq_text(r,(42<<10)-text_width(nm,1024)/2,128<<10,1024,nm,900,colors[0]);}}
 /* Push hints in the top corners (the tester's mockups): blue's dot left, orange's right; the page that is open names
  * BACK on its own colour and the other page by name. The T2 tuner has no hint (it stays on T2). */
 hint_dot(r,23,colors[0]);hint_dot(r,272,colors[3]);
 text(r,34,11,896,voice_page?"BACK":"AMP",colors[2]);
 text(r,282,11,896,cg?"BACK":"CAB",colors[2]);
}
/* Needle-arc tuner (T2): a flattened half ring of ticks from -50 to +50 cents around a pivot at the bottom centre,
 * red flat side, green centre (+-6), blue sharp side, a white needle eased towards the reading once per frame.
 * Layout inside y 14..138 (screen-art.md): title y14..23, ring top y29, pivot ring to y129, end labels to y136. */
#define TU_PX 160
#define TU_PY 124
#define TU_RX 132
#define TU_RY 94
static const uint8_t tu_red[4]={255,58,93,255},tu_green[4]={0,237,149,255},tu_blue[4]={105,142,255,255},
 tu_grey[4]={101,101,121,255},tu_white[4]={245,245,245,255};
static const int8_t tu_ring[9][2]={{4,0},{3,3},{0,4},{-3,3},{-4,0},{-3,-3},{0,-4},{3,-3},{4,0}};   /* pivot ring, r 4 */
static int16_t tu_dir[101][2];   /* per cent: unit direction on the ring, Q14 (x = sin, y = -cos), from the firmware sine table */
static int32_t tu_needle;        /* cents, Q8, eased */
static void tuner_init(void *s){
 (void)s;
 for(int c=-50;c<=50;c++){int a=(c*2048+(c<0?-25:25))/50;tu_dir[c+50][0]=(int16_t)(OP1_SINE_TABLE[a&8191]>>1);tu_dir[c+50][1]=(int16_t)(-(OP1_SINE_TABLE[(a+2048)&8191]>>1));}
}
/* ring point at fraction f (Q10) of the radius along direction d (Q14) -> Q10 screen coordinates */
static int32_t tu_x(const int16_t *d,int32_t f){return (TU_PX<<10)+((((int32_t)d[0]*TU_RX)>>4)*f>>10);}
static int32_t tu_y(const int16_t *d,int32_t f){return (TU_PY<<10)+((((int32_t)d[1]*TU_RY)>>4)*f>>10);}
static void tuner_update(void *s,int dt){
 op1_screen_draw(s,dt);void *r=op1_raster();text(r,18,14,1536,"AMP TUNER",tu_white);
 /* INPUT GAIN (blue turns it, kennel/kn_input.c; per source, not saved with the sound): top right, clear of the ring */
 {char g[12],*o=g;int db=op1_input_gain_db();if(db>0)*o++='+';if(db<0){*o++='-';db=-db;}sq_cat(sq_num(o,(uint32_t)db,1)," DB");
  int32_t x=(302<<10)-text_width(g,1280);
  sq_text(r,x,15<<10,1280,g,1000,tu_white);sq_text(r,x-9*1280-text_width("GAIN",1280),15<<10,1280,"GAIN",1000,tu_blue);}
 for(int c=-50;c<=50;c+=2){
  const int16_t *d=tu_dir[c+50];int big=c%10==0;int32_t in=big?840:922;
  const uint8_t *col=c<-6?tu_red:c>6?tu_blue:tu_green;
  sq_line(r,tu_x(d,in),tu_y(d,in),tu_x(d,1024),tu_y(d,1024),big?2560:1536,col);
 }
 sq_text(r,24<<10,128<<10,1280,"-50",1000,tu_red);sq_text(r,(296<<10)-text_width("+50",1280),128<<10,1280,"+50",1000,tu_blue);
 uint32_t d=display;int valid=enabled&&result_epoch==epoch&&(d&0x10000);int c=valid?(int8_t)(d>>8):0;
 if(c<-50)c=-50;if(c>50)c=50;
 tu_needle+=((c<<8)-tu_needle)>>2;
 /* needle: the per-cent directions interpolated at the eased Q8 position (it eases back to centre without a note) */
 int32_t p=tu_needle+(50<<8);if(p<0)p=0;if(p>100<<8)p=100<<8;int i=p>>8,f=p&255;if(i==100){i=99;f=256;}
 int16_t nd[2];for(int k=0;k<2;k++)nd[k]=(int16_t)(tu_dir[i][k]+(((tu_dir[i+1][k]-tu_dir[i][k])*f)>>8));
 if(valid)sq_line(r,tu_x(nd,62),tu_y(nd,62),tu_x(nd,800),tu_y(nd,800),1280,tu_white);   /* no signal: no needle, grey pivot */
 for(int k=0;k<8;k++)sq_line(r,(TU_PX+tu_ring[k][0])<<10,(TU_PY+tu_ring[k][1])<<10,(TU_PX+tu_ring[k+1][0])<<10,(TU_PY+tu_ring[k+1][1])<<10,1280,valid?tu_white:tu_grey);
 char name[8],cents[12];
 if(valid){
  st_pitch_name(d&255,name);if(name[0]>='a'&&name[0]<='g')name[0]-='a'-'A';
  char *o=cents;*o++=c<0?'-':'+';sq_num(o,c<0?-c:c,1);
  sq_text(r,(160<<10)-text_width(name,4096)/2,56<<10,4096,name,1400,tu_green);
  int32_t w=text_width(cents,1536)+7*1024+text_width("CENTS",1024),x=(160<<10)-w/2;
  /* the readout sits on a black bar, so the needle never runs through its digits */
  static const uint8_t black[4]={0,0,0,255};sq_line(r,x-3*1024,(94<<10)+512,x+w+3*1024,(94<<10)+512,13*1024,black);
  x=sq_text(r,x,90<<10,1536,cents,1000,tu_white);sq_text(r,x+4*1024,(90<<10)+3*1024,1024,"CENTS",900,tu_grey);
 }else{
  sq_text(r,(160<<10)-text_width("--",4096)/2,56<<10,4096,"--",1400,tu_grey);
  sq_text(r,(160<<10)-text_width("PLAY ONE NOTE",1024)/2,92<<10,1024,"PLAY ONE NOTE",900,tu_grey);
 }
}
const op1_screen_t SCREEN_amp={init,update};
static const op1_screen_t tuner={tuner_init,tuner_update};
const op1_input_engine_t ENGINE_amp={{voice_on,voice_render,voice_off,{OP1_PRESS_PAGE_STEPS(AMP_STEPS),0,0,OP1_PRESS_PAGE}},reset,process,service,&tuner};
