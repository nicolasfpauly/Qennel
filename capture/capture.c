/* One live frame, served in bounded, retryable blocks. No flash or audio access. */
#ifndef CAPTURE_TEST
#include "op1_plugin.h"
#include "op1_feature.h"
#endif
#define MAGIC 16383
#define START 16382
#define FIN 16381
#define KEY 16380
static uint16_t frame[400*200], block[12];
static volatile int armed,ready,request;
static unsigned width,offset,seq;
static int key;
static void receive(const uint8_t *m,int len){
    if(len!=3||m[0]!=0xae)return;
    int v=(m[1]<<7)|m[2];
    if(v==KEY){key=1;return;}
    if(key && v==START){request=0;ready=0;armed=1;}
    else if(key && v==FIN){armed=ready=request=0;}
    else if(key && ready && v<14000)request=v+1;
    key=0;
}
static void overlay(void *r,int32_t screen){
    (void)screen;
    if(!armed||!r||!op1_raster_live(r))return;
    unsigned w=op1_panel_rows(r);
    const uint16_t *pix=*(const uint16_t**)r;
    if(!pix||(w!=320&&w!=376&&w!=400)||w>((uint32_t*)r)[3]||((uint32_t*)r)[2]!=512)return;
    unsigned j=0;
    for(unsigned x=w;x>0;x--){
        const uint16_t *p=pix+(x-1)*256;
        for(unsigned y=0;y<w/2;y++)frame[j++]=p[y];
    }
    width=w;offset=seq=0;
    block[0]=w;block[1]=0x153;for(int i=2;i<12;i++)block[i]=0;
    __asm__ volatile("" ::: "memory");
    if(armed){armed=0;ready=1;}
}
static void sendword(unsigned v){
    uint8_t msg[]={0xaf,(uint8_t)(v>>7),(uint8_t)(v&127)};
    op1_midi_send(msg,3);
}
static void event(int id,int32_t arg){
    (void)arg;
    if(id!=OP1_EV_SERVICE||!ready||!request)return;
    unsigned n=request-1;request=0;
    if(n==seq+1){
        unsigned end=width*width/2;
        if(offset>=end)return;
        unsigned i=0;
        while(i<12&&offset<end){
            unsigned p=frame[offset];
            if(!p){
                unsigned start=offset++;
                while(offset<end&&offset-start<1024&&!frame[offset])offset++;
                block[i++]=offset-start;
            }else{
                if(i==11)break;
                block[i++]=8192+(p>>8);block[i++]=p&255;offset++;
            }
        }
        while(i<12)block[i++]=0;
        seq=n;
    }
    if(n!=seq)return;
    sendword(MAGIC);sendword(seq);
    unsigned c=seq+31;
    for(int i=0;i<12;i++){sendword(block[i]);c=(c*33+block[i])&16383;}
    sendword(c%16383);
}
#ifndef CAPTURE_TEST
const op1_feature_t FEATURE_capture={.api=OP1_FEATURE_API,.priority=65000,.name="capture",.overlay=overlay,.event=event,.midi_raw=receive};
#endif
