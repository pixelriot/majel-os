// Shared by PID 1 and the lab display, each built as one freestanding unit.
#ifndef LAB_BOOT_H
#define LAB_BOOT_H
#include "../design/warpcore/warpcore.c"
static void boot_rect(void *unused,int x,int y,int w,int h,uint32_t rgb){
    (void)unused;
    rect(x,y,w,h,pixel(rgb));
}
static void boot_frame(long elapsed,int phase){
    const warpcore_canvas canvas={1440,2560,0,boot_rect};
    warpcore_draw(&canvas,elapsed<0?0:(uint64_t)elapsed,phase);
}
#endif
