// Hero2lte recovery capture. Restore the mixer before returning PCM to ADB.
#ifndef AUDIO_TEST
#define _start unused_boot
#include "../boot/init.c"
#undef _start
#endif
#include "pcm.h"
#ifndef AUDIO_TEST
void _start(void){
    // Defer terminal hangup and interrupts while temporary mixer settings are active.
    usize signals=1UL|2UL|(1UL<<14);
    if(call(135,0,(long)&signals,0,8,0,0)<0)sys(93,1,0,0);
    int ok=run_capture();
    string(ok?" PCM\n":" ERROR\n");
    long deadline=millis()+5000;
    if(!write_all(1,output,used,deadline))sys(93,1,0,0);
    if(ok)ok=write_all(1,(char*)samples,sizeof samples,deadline);
    sys(93,!ok,0,0);
}
#endif
