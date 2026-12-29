#define _start boot_entry
#include "../boot/init.c"
#undef _start
static void toggle(void){
    handle((struct event){.type=1,.code=330,.value=1});
    handle((struct event){.type=3,.code=MT_X,.value=2944});
    handle((struct event){.type=3,.code=MT_Y,.value=256});
    handle((struct event){.type=0});
    handle((struct event){.type=1,.code=330,.value=0});
}
void _start(void){
    serial_fd=open_serial("/proc/self/fd/0");
    touch=1;
    int stage=0;
    for(int i=0;i<200;i++){
        pump_usb(i%20==0);
        if(!stage && remote && !active_voice && !listen_requested){
            toggle();stage=1;
        }else if(stage==1 && active_voice && listen_requested==16){
            listen_requested=0;
            send_line("VOICE LISTENING\nVOICE WAIT\n");
            stage=2;
        }else if(stage==2 && keep_listening){
            toggle();stage=3;
        }else if(stage==3 && stop_mic && !active_voice){
            send_line("VOICE SILENCE\n");
            sys(93,0,0,0);
        }
        long ts[]={0,10000000};
        sys(101,ts,0,0);
    }
    sys(93,1,0,0);
}
