#define GALAXY_MIC
#define _start boot_entry
#include "../boot/init.c"
#undef _start
static void check(int ok){if(!ok)sys(93,1,0,0);}
// Simulate ALSA reads straddling both 20 ms windows and the old 5 s boundary.
static void attempt(int first,int second,int end){
    struct endpoint e={.wait_seconds=15};
    long pos=0;
    for(int i=0;i<20*RATE;){
        for(int j=0;j<1024;j++,i++){
            int loud=first && ((i>=first && i<first+RATE/2) || (i>=second && i<second+RATE));
            samples[pos/2]=loud?(i%2?400:-400):0;
            pos+=4;
        }
        int count=endpoint_update(&e,pos/4);
        if(count>=0){
            check(e.frames+e.skipped==end);
            if(!first){check(count==0);return;}
            check(count==e.frames && first-e.skipped>RATE/2);
            for(int j=0;j<count;j++){
                int k=j+e.skipped;
                int loud=(k>=first && k<first+RATE/2) || (k>=second && k<second+RATE);
                check(samples[j*2]==(loud?(k%2?400:-400):0));
            }
            return;
        }
        pos=compact_wait(&e,pos);
    }
    check(0);
}
void _start(void){
    command("DEV");
    check(mode_hit(1000,150) && !mode_hit(1000,275));
    command("ACTIVE"); check(active_voice);
    command("KEEP"); check(keep_listening);
    command("PASSIVE"); check(!active_voice);
    command("WAKE 16"); check(!listen_requested);
    command("WAKE 15"); check(listen_requested==16);
    command("STOPMIC"); check(stop_mic);
    command("LISTEN"); check(!stop_mic && listen_requested==1);
    attempt(0,0,15*RATE);
    attempt(248*WINDOW,333*WINDOW,428*WINDOW);
    attempt(748*WINDOW,30*RATE,848*WINDOW);
    sys(93,0,0,0);
}
