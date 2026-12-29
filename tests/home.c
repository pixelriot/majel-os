#include "../boot/lab_display.c"
static u32 screen[1440*2560];
static void check(int ok){if(!ok)sys(93,1,0,0);}
void _start(void){
    mem=(unsigned char*)screen;stride=5760;
    lab_idle();
    lab_home(HOME_NONE);
    lab_render();
    check(screen[(MIC_Y+10)*1440+140]!=ink && screen[1910*1440+140]!=accent);
    for(int state=0;state<HOME_STATE_COUNT;state++){
        lab_home(state);
        lab_render();
        if(state==HOME_TRANSCRIBING || state==HOME_ASKING){
            check(home_hit(720,2000)==(state==HOME_ASKING?TAP_CANCEL_QUESTION:TAP_CANCEL_TRANSCRIPTION));
            check(home_hit(720,1700)==1 && home_hit(720,1100)==1);
            continue;
        }
        // SPEAK is offered offline too, but not while busy or in setup.
        int speak=state!=HOME_JOINING && state!=HOME_THINKING && state!=HOME_SETUP;
        check(screen[(MIC_Y+10)*1440+140]==(speak?ink:state==HOME_SETUP?black:dim));
        if(state==HOME_READY){
            check(home_hit(720,1400)==TAP_TRANSCRIBE && home_hit(720,1100)==TAP_ASK_VOICE);
            check(screen[(ASK_Y+10)*1440+140]==accent);
            check(screen[1910*1440+140]==accent);
            check(sys(64,1,mem,sizeof screen)==sizeof screen);
        }
        if(state==HOME_THINKING)check(screen[1910*1440+140]==mid && home_hit(720,1100)==1 &&
                                      screen[(ASK_Y+10)*1440+140]==dim);
        if(state==HOME_SETUP){
            lab_pad(2,0,0);
            lab_render();
            check(sys(64,1,mem,sizeof screen)==sizeof screen);
            lab_pad(-1,0,0);
        }
    }
    sys(93,0,0,0);
    __builtin_unreachable();
}
