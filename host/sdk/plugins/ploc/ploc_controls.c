/* PLOC 0.6: FLOW / SIZE / SPRAY / RIPPLE, three momentary Shift controls.
 * Stored words retain the 0.4 ABI, so existing presets need no re-import.
 * 0.7: the engine's own input on its T1 page (op1_engine_ext2_t "engine_input", kennel 3.4 SDK, plugin API 2), formerly
 * the PLOCCTRL feature file: the core calls it only while the current synth slot's sound is PLOC on the synth screen
 * (not in drum mode), and op1_engine_word_set saves a word with the sound as R246's own knob turn does.
 * GPL-3.0-or-later with the OP-1 firmware permission, see NOTICE. */
#include "op1_plugin.h"
#include "ploc6_link.h"
extern const op1_engine_ext2_t ENGINE_ploc;
volatile uint8_t ploc_shift_mark;
static int accumulator[4],was_shift[4],last_slot=-1;
static void clear_state(void) {for(int k=0;k<4;k++){accumulator[k]=0;was_shift[k]=0;}}
static void save_words(const int16_t *raw,const int16_t *words) {
    for(int j=0;j<8;j++)if(j!=4&&words[j]!=raw[j])op1_engine_word_set(&ENGINE_ploc.ext.voice,j,words[j]);
}
int ploc_input(int page,int ev,int a,int b) {
    /* Turns only: the pushes and T1..T4 keys stay R246's, as they were beside PLOCCTRL. */
    if(page!=OP1_ENG_T1||ev!=OP1_ENG_TURN||a<0||a>3)return 0;
    int slot=op1_current_slot();const int16_t *raw=op1_synth_knobs(slot);
    if(!ploc4_is(raw))return 0;   /* 0.2..0.3 sounds keep R246's own knob turns */
    if(last_slot!=slot){ploc_shift_mark=0;clear_state();last_slot=slot;}
    int k=a,shift=op1_shift_held()!=0;int16_t words[8];
    if(!shift)ploc_shift_mark=0;
    for(int j=0;j<8;j++)words[j]=raw[j];
    if(was_shift[k]!=shift){accumulator[k]=0;was_shift[k]=shift;}
    /* Consume the unused blue Shift gesture so the core cannot turn SIZE. */
    if(shift&&k==0){ploc_shift_mark=0;accumulator[0]=0;return 1;}
    if(shift)ploc_shift_mark=(uint8_t)(0x80|k);
    if((shift&&(k==1||k==3))||(!shift&&k==2)) {
        int extra=k==1?P4_POUIC:(k==3?P4_IMPACT:P4_SPRAY);
        accumulator[k]+=b;int steps=accumulator[k]/1024;
        if(!steps)return 1;accumulator[k]-=steps*1024;
        int old=(int)ploc4_get(raw,extra),value=old+steps;
        if(value<0)value=0;if(value>15)value=15;
        if(value==old)return 1;
        ploc4_set(words,extra,(unsigned)value);
    }else {
        /* Shift+white addresses the old VISC word, now called QUALITY. */
        static const uint8_t main_word[4]={3,0,2,1};
        int idx=main_word[k],old=raw[idx],value=old+b;
        if(value<0)value=0;if(value>32767)value=32767;
        if(value==old)return 1;words[idx]=(int16_t)value;
    }
    save_words(raw,words);return 1;
}
