/* Amp: KOBZA's art on the amp's grille (2026-11-30; the owner picked concept 2 of three, SUNFLOWER: a sunflower between
 * two wheat ears on the grille, its slots dimmed blue). Drawn by amp.c when KOBZA is the voice, on every page (main,
 * page 2, the Shift layer with the cab to the right). Live lines (sq_line) over the drawn page, inside the amp's grille
 * (x 93..227, y 57..121, screen units; above the OLED's safe edge, y 138); no state emblems, nothing military. Drawn each
 * frame, not in the art cache (Amp's page draws through op1_screen_draw).
 * GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef AMP_UA_ART_H
#define AMP_UA_ART_H
static const uint8_t ua_yellow[4]={255,213,0,255},ua_black[4]={0,0,0,255},
 ua_brown[4]={110,62,24,255},ua_dim[4]={18,44,90,255},ua_wheat[4]={226,176,70,255};
#define UA_Q(v) ((int32_t)(v)<<10)
static void ua_seg(void *r,int32_t x0,int32_t y0,int32_t x1,int32_t y1,int32_t w,const uint8_t *c){sq_line(r,x0,y0,x1,y1,w,c);}
/* a point at angle a (8192 a turn, 0 = right, y down) and radius rad (Q10) from (cx, cy) (Q10) */
static int32_t ua_px(int32_t cx,int a,int32_t rad){return cx+((OP1_SINE_TABLE[(a+2048)&8191]*rad)>>15);}
static int32_t ua_py(int32_t cy,int a,int32_t rad){return cy+((OP1_SINE_TABLE[a&8191]*rad)>>15);}
static void ua_arc(void *r,int32_t cx,int32_t cy,int32_t rad,int a0,int a1,int n,int32_t w,const uint8_t *c){
 for(int i=0;i<n;i++){int a=a0+(a1-a0)*i/n,b=a0+(a1-a0)*(i+1)/n;ua_seg(r,ua_px(cx,a,rad),ua_py(cy,a,rad),ua_px(cx,b,rad),ua_py(cy,b,rad),w,c);}
}
static void ua_disc(void *r,int32_t cx,int32_t cy,int rad,const uint8_t *c){for(int k=1;k<=rad;k++)ua_arc(r,cx,cy,UA_Q(k),0,8192,16,1536,c);ua_seg(r,cx-512,cy,cx+512,cy,1536,c);}
/* black over the grille (its slots and the logo), then the slots again, dimmed blue */
static void ua_grille(void *r){
 for(int y=58;y<=120;y+=2)ua_seg(r,UA_Q(93),UA_Q(y),UA_Q(227),UA_Q(y),2560,ua_black);
 for(int row=0;row<7;row++){int y=64+8*row,x0=row&1?100:97;
  for(int x=x0;x+8<=224;x+=14)ua_seg(r,UA_Q(x),UA_Q(y)+1536,UA_Q(x+8),UA_Q(y)+1536,UA_Q(3),ua_dim);}
}
static void ua_ear(void *r,int x,int y,int dir){   /* a wheat ear leaning out (dir -1 left, +1 right): stem and grains */
 ua_seg(r,UA_Q(x),UA_Q(y+30),UA_Q(x+dir*4),UA_Q(y),1280,ua_wheat);
 for(int k=0;k<6;k++){int yy=y+4+k*4,xx=x+dir*4-(dir*k*2)/3;
  ua_seg(r,UA_Q(xx),UA_Q(yy),UA_Q(xx-4),UA_Q(yy-4),1792,ua_wheat);ua_seg(r,UA_Q(xx),UA_Q(yy),UA_Q(xx+4),UA_Q(yy-4),1792,ua_wheat);}
 ua_seg(r,UA_Q(x+dir*4),UA_Q(y),UA_Q(x+dir*5),UA_Q(y-6),768,ua_wheat);
}
static void amp_ua_art(void *r){
 ua_grille(r);
 int32_t cx=UA_Q(160),cy=UA_Q(89);
 for(int i=0;i<20;i++){int a=i*8192/20;ua_seg(r,ua_px(cx,a,UA_Q(11)),ua_py(cy,a,UA_Q(11)),ua_px(cx,a,UA_Q(25)),ua_py(cy,a,UA_Q(25)),UA_Q(3),ua_yellow);}
 for(int i=0;i<20;i++){int a=i*8192/20+205;ua_seg(r,ua_px(cx,a,UA_Q(10)),ua_py(cy,a,UA_Q(10)),ua_px(cx,a,UA_Q(19)),ua_py(cy,a,UA_Q(19)),UA_Q(2),ua_wheat);}
 ua_disc(r,cx,cy,11,ua_brown);
 for(int k=2;k<=9;k+=3)for(int i=0;i<k*2;i++){int a=i*8192/(k*2)+k*300;ua_seg(r,ua_px(cx,a,UA_Q(k))-384,ua_py(cy,a,UA_Q(k)),ua_px(cx,a,UA_Q(k))+384,ua_py(cy,a,UA_Q(k)),1024,ua_black);}
 ua_ear(r,112,72,-1);ua_ear(r,208,72,1);
}
#endif
