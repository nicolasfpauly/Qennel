#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#define CAPTURE_TEST
#define OP1_EV_SERVICE 1
static int live;
static uint16_t fb[400][256];
static unsigned panel;
#define op1_raster_live(r) live
#define op1_panel_rows(r) panel
static void op1_midi_send(uint8_t *msg,int n){fwrite(msg,1,n,stdout);}
#include "capture.c"
static void cmd(unsigned v){
    uint8_t a[]={174,127,124}, b[]={174,v>>7,v&127};
    receive(a,3);receive(b,3);event(1,0);
}
int main(int argc,char **argv){
    panel=atoi(argv[1]);
    struct {void *ptr; uint32_t stride,rows;} r={fb,512,panel};
    assert(sizeof(void*)==8);
    for(unsigned y=0;y<panel/2;y++)for(unsigned x=0;x<panel;x++)
        fb[panel-1-x][y]=(panel!=400 && x%8)?0:((x*1237+y*73)&65535);
    cmd(START);overlay(&r,0);assert(!ready);
    live=1;overlay(&r,0);assert(ready);
    cmd(0);cmd(1);cmd(1);
    while(offset<panel*panel/2)cmd(seq+1);
    cmd(FIN);assert(!ready);
}
