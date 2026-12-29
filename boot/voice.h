#include "../audio/pcm.h"

#include "mic_meter.h"

static int meter_fd,levels[BARS],next_ping;
static void draw_meter(const struct endpoint *e){draw_mic_meter(BUTTON_Y,e,levels,1);}
static int voice_feedback(struct endpoint *e){
    receive();
    read_inputs();
    if(stop_mic || quit_requested)return 0;
    if(vol_up && vol_down)return -1;
    // Keep ALSA open through silence only while the host renews the wait.
    if(active_voice && e->wait_seconds && !e->speaking){
        int elapsed=(e->frames+e->skipped)/RATE;
        if(elapsed>=next_ping){
            send_line("VOICE WAIT\n");
            next_ping=elapsed+5;
        }
        if(keep_listening){
            keep_listening=0;
            e->wait_seconds=elapsed+15;
            if(e->wait_seconds>wake_budget)e->wait_seconds=wake_budget;
        }
    }
    draw_meter(e);
    return sys(29,meter_fd,0x4606,var)<0?-2:1;
}

// Send 120 mono samples per line. Recording is complete and the ALSA
// controls are restored before the first sample crosses the USB link.
static int stream_voice(int fd,int frames){
    if(!frames)return write_all(fd,"VOICE SILENCE\n",14,millis()+1000);
    char header[]="VOICE BEGIN 000000\n";
    for(int i=17,n=frames;i>=12;i--,n/=10)header[i]='0'+n%10;
    static char chunk[487]="VOICE ";
    long deadline=millis()+5000;
    if(!write_all(fd,header,sizeof(header)-1,deadline))return 0;
    for(int i=0;i<frames;i+=120){
        for(int j=0;j<120;j++){
            unsigned short sample=samples[(i+j)*2];
            for(int k=0;k<4;k++)
                chunk[6+j*4+k]="0123456789ABCDEF"[(sample>>(12-4*k))&15];
        }
        chunk[486]='\n';
        if(!write_all(fd,chunk,sizeof chunk,deadline))return 0;
    }
    return write_all(fd,"VOICE END\n",10,deadline);
}
static void voice_record(int fd){
    meter_fd=fd;
    keep_listening=0;
    next_ping=5;
    for(int i=0;i<BARS;i++)levels[i]=4;
    draw_meter(&(struct endpoint){.wait_seconds=wake_seconds});
    if(sys(29,fd,0x4606,var)<0){send_line("ERR MIC DISPLAY\n");return;}
    send_line("VOICE LISTENING\n");
    int ok=run_capture();
    rect(BUTTON_X,BUTTON_Y,BUTTON_W,BUTTON_H,dim);
    text(180,1980,8,ink,!ok?"MIC ERROR":voice_frames?"MIC OFF / USB":"NO SPEECH");
    sys(29,fd,0x4606,var);
    if(!ok){
        send_line("ERR MIC ");
        output[used]=0;
        send_line(output);
        send_line("\n");
    }else if(!stream_voice(serial_fd,voice_frames))send_line("\nERR MIC USB\n");
    for(usize i=0;i<FRAMES*2;i++)((volatile short*)samples)[i]=0;
}
