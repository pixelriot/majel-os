// The home screen is part of the trusted renderer. A loaded RAM program
// receives taps only and can never submit an API request with the stored key.
#include "lab_home_states.h"
#if defined(LAB_TEST) && !defined(LAB_RENDER)
static void lab_home(int state){}
#else
extern void lab_home(int state);
#endif
static int home_state(void){
    if(transcribing)return HOME_TRANSCRIBING;
    if(voice_asking && worker)return HOME_ASKING;
#ifdef LAB_APP
    if(app_asking)return HOME_ASKING;
#endif
    if(stage_until)return HOME_SETUP;
    if(connecting)return HOME_JOINING;      // a scanned network has no profile yet
    if(!profile_size)return HOME_EMPTY;
    if(!resident)return HOME_OFFLINE;
    if(!device_key[0])return profile_size==FULL_SIZE?HOME_LOCKED_AI:HOME_NO_KEY;
    return worker?HOME_THINKING:HOME_READY;
}
// M09: LOCAL is selected, the model is in RAM and the screen is a plain home
// state. Needs neither Wi-Fi, key nor clock.
static int local_ready(void){
    int s=home_state();
    return speech_local && engine_ready() && !locked && !stage_until && !worker &&
        (s==HOME_EMPTY || s==HOME_OFFLINE || s==HOME_NO_KEY || s==HOME_READY || s==HOME_LOCKED_AI);
}
static void assistant_job(int op,const unsigned char *data,size_t size){
    if(op=='K'?(size!=AI_SIZE || memcmp(data,"MAJELAI",8)):size!=0){
        reply("LAB ERROR\n");return;
    }
    if(op=='T'){report_clock();return;}
    if(op=='A'){
        reply(stage_until?"LAB AI PENDING\n":profile_size!=FULL_SIZE?"LAB AI EMPTY\n":
              device_key[0] && resident?"LAB AI READY\n":"LAB AI LOCKED\n");
        return;
    }
    if(worker){reply("LAB BUSY\n");return;}
    if(!profile_size || memcmp(profile,"MAJEL02",8)){reply("LAB AI PROFILE\n");return;}
    if(op=='E'){
        if(profile_size==FULL_SIZE && !profile_file('E',NULL)){reply("LAB ERROR\n");return;}
        stage_until=0;
        forget_session();
        reply("LAB AI EMPTY\n");
        return;
    }
    if(profile_size==FULL_SIZE){reply("LAB AI EXISTS\n");return;}
    stop();
    disconnect_wifi();
    forget_session();
    memcpy(staged,data,AI_SIZE);
    stage_until=now()+180000;
    join_tries=0;
    wifi_connect();
    reply("LAB AI PENDING\n");
}
static void home_button(void){
    static long earliest;
    if(child || locked || worker || lab_voice_active() || now()<earliest)return;
    if(home_state()==HOME_OFFLINE){wifi_connect();return;}
    if(speech_local || home_state()!=HOME_READY)return;
    long utc=utc_now();
    if(!utc){lab_answer("CLOCK ERROR / CHECK DEVICE TIME");return;}
    unsigned char request[768];
    int n=snprintf((char*)request,sizeof request,"ASK2 %ld\n%s\n"
        "Tell me one surprising fact about space in one short sentence.",utc,device_key);
    earliest=now()+1500;
    if(n>0 && n<sizeof request)network_job(request,n,0);
    OPENSSL_cleanse(request,sizeof request);
    if(worker)touch_request=1;
    else lab_answer("REQUEST FAILED");
}
