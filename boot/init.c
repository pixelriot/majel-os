// Freestanding ARM64 Linux PID 1. No block devices or persistent writes.
typedef unsigned int u32;
typedef unsigned long usize;
#ifdef INIT_CALL
// tests/m13_init.c: every system call of PID 1 goes to the simulation.
extern long INIT_CALL(long n,long a,long b,long c,long d,long e,long f);
#define call INIT_CALL
#else
static long call(long n,long a,long b,long c,long d,long e,long f) {
#ifdef __wasm__
    // The desktop preview owns a framebuffer, never a syscall interface.
    return -1;
#else
    register long x0 asm("x0")=a, x1 asm("x1")=b, x2 asm("x2")=c;
    register long x3 asm("x3")=d, x4 asm("x4")=e, x5 asm("x5")=f, x8 asm("x8")=n;
    asm volatile("svc 0":"+r"(x0):"r"(x1),"r"(x2),"r"(x3),"r"(x4),"r"(x5),"r"(x8):"memory","cc");
    return x0;
#endif
}
#endif
#define sys(n,a,b,c) call(n,(long)(a),(long)(b),(long)(c),0,0,0)
static void sleep1(void) { long ts[]={1,0}; sys(101,ts,0,0); }
static int open_rw(const char *path) { return sys(56,-100,path,2); }
static u32 var[64],fix[64];
static unsigned char *mem;
static u32 stride,bytes;
static int display(void) {
    int fd=open_rw("/dev/graphics/fb0");
    if(fd<0) fd=open_rw("/dev/fb0");
    if(fd<0 || sys(29,fd,0x4600,var) || sys(29,fd,0x4602,fix)) return 0;
    // fb_fix_screeninfo on ARM64: smem_len @24, line_length @48.
    stride=fix[12]; bytes=var[6]/8;
    if((bytes!=2 && bytes!=4) || var[0]<720 || var[1]<1280 || var[0]>4096 ||
       var[1]>4096 || var[4]>4096 || var[5]>16384 || stride>65536 ||
       stride<(var[4]+var[0])*bytes || (var[5]+var[1])*stride>fix[6]) return 0;
    long p=call(222,0,fix[6],3,1,fd,0);
    if(p<0) return 0;
    mem=(unsigned char*)p+var[5]*stride+var[4]*bytes;
    return fd+1;
}
#include "console.h"
#ifdef GALAXY_LAB
#include "lab_power_init.h"
#endif
void _start(void) {
    if(sys(172,0,0,0)!=1) {
        sys(64,1,"ARM64 init: PID 1 required\n",27);
        sys(93,0,0,0);
    }
    call(40,(long)"devtmpfs",(long)"/dev",(long)"devtmpfs",0,0,0);
    call(40,(long)"proc",(long)"/proc",(long)"proc",0,0,0);
    int fb=0;
#ifdef GALAXY_LAB
    // As early as possible: look ten times a second, for 8 s as before.
    for(int i=0;i<80 && !fb;i++){fb=display(); if(!fb)power_pause(100);}
    // Like lab_init(), validate the fixed-size renderer before its first write.
    if(fb && (var[0]!=1440 || var[1]!=2560 || var[6]!=32 || stride!=5760))fb=0;
#else
    for(int i=0;i<8 && !fb;i++){fb=display(); if(!fb)sleep1();}
#endif
    if(fb){
#ifdef GALAXY_LAB
        // The picture first, then the light: nothing old lights up.
        long start=millis();
        boot_frame(0,WARP_POWERING);
        sys(29,fb-1,0x4606,var);
#endif
        sys(29,fb-1,0x4611,0);
        // Recovery used panel brightness 128. Cold boot may leave it off.
        if(!call(40,(long)"sysfs",(long)"/sys",(long)"sysfs",0,0,0)){
            int light=sys(56,-100,"/sys/class/backlight/panel/brightness",1);
            if(light>=0){sys(64,light,"128\n",4);sys(57,light,0,0);}
        }
#ifdef GALAXY_LAB
        // PID 1 remains the recovery fallback even if the development service exits.
        (void)console;
        power_run(fb-1,start);
#else
        console(fb-1,0);
#endif
    }
    for(;;){
        call(142,0xfee1dead,672274793,0xa1b2c3d4,(long)"recovery",0,0);
        sleep1();
    }
}
