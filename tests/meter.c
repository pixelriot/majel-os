#define GALAXY_MIC
#define _start boot_entry
#include "../boot/init.c"
#undef _start
static u32 screen[1440*2560];
static void snapshot(void){
    if(sys(64,1,mem+BUTTON_Y*stride,BUTTON_H*stride)!=BUTTON_H*stride)sys(93,1,0,0);
}
void _start(void){
    mem=(unsigned char*)screen;
    stride=5760;
    var[8]=16;var[11]=8;
    struct endpoint e={0};
    for(int i=0;i<BARS;i++)levels[i]=4;
    draw_meter(&e);
    snapshot();
    e.speaking=1;
    for(int i=0;i<BARS;i++){
        e.frames+=4*WINDOW;
        e.peak=i%9<2?1:(i*i%211);
        draw_meter(&e);
    }
    snapshot();
    for(int i=0;i<6;i++){
        e.frames+=4*WINDOW;
        e.quiet+=4;
        e.peak=0;
        draw_meter(&e);
    }
    snapshot();
    sys(93,0,0,0);
}
