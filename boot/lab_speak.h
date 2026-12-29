// Spoken replies in the renderer. Include after lab_wake.h.
//
// The service synthesises the reply (see wifi/api.h, mode tts) and hands over
// 24 kHz mono PCM. The text stays on screen. Any tap stops the sound at once.
// The microphone is closed before the earpiece opens and reopens only
// afterwards, and only while active listening is still on. Failures leave
// the text usable and end active listening.
#include "../audio/playback.h"
enum { SPEAK_IDLE, SPEAK_WAIT, SPEAK_PLAY };
enum { SPEAK_OK, SPEAK_SYNTH_FAILED, SPEAK_SPEAKER_FAILED };
enum { SPEAK_MAX=24000*40, SPEAK_X=840, SPEAK_Y=330, SPEAK_W=480, SPEAK_H=150 };
static short speak_pcm[SPEAK_MAX];
static int speak_phase,speak_result,speak_samples;
static int synth_code;
static int speak_hit(int x,int y){
    return x>=SPEAK_X && x<SPEAK_X+SPEAK_W && y>=SPEAK_Y && y<SPEAK_Y+SPEAK_H;
}
static void speak_wipe(void){
    for(int i=0;i<speak_samples;i++)((volatile short*)speak_pcm)[i]=0;
    speak_samples=0;
}
int lab_speak_busy(void){return speak_phase!=SPEAK_IDLE;}
// 1: synthesis started, 0: it ended without audio, -1: it failed.
void lab_speak_wait(int state){
    if(state>0){
        lab_wake_hold();
        speak_phase=SPEAK_WAIT;speak_result=SPEAK_OK;
    }else if(speak_phase==SPEAK_WAIT || (state<0 && speak_phase==SPEAK_IDLE)){
        speak_phase=SPEAK_IDLE;
        if(state<0){speak_result=SPEAK_SYNTH_FAILED;synth_code=-state;}
    }
    lab_render();
}
static void speak_finish(int failed){
    int restored=play_close();
    speak_wipe();
    speak_phase=SPEAK_IDLE;
    speak_result=failed || !restored?SPEAK_SPEAKER_FAILED:SPEAK_OK;
    if(speak_result!=SPEAK_OK){if(lab_wake_on())lab_wake_stop();}
    else lab_wake_resume();
    lab_render();
}
// Copies the PCM (S16_LE, 24 kHz mono) and starts playback. Returns 0 on
// failure; the caller wipes its own copy in any case.
int lab_speak(const unsigned char *pcm,int bytes){
    if(voice_phase==VOICE_LISTENING || wake_mode==WAKE_TEACH || bytes<2){
        speak_phase=SPEAK_IDLE;speak_result=SPEAK_SPEAKER_FAILED;lab_render();return 0;
    }
    lab_wake_hold();
    if(bytes>2*SPEAK_MAX)bytes=2*SPEAK_MAX;
    speak_samples=bytes/2;
    for(int i=0;i<speak_samples;i++)speak_pcm[i]=(short)(pcm[2*i] | pcm[2*i+1]<<8);
    speak_phase=SPEAK_PLAY;speak_result=SPEAK_OK;
    if(!play_open(speak_pcm,speak_samples)){speak_finish(1);return 0;}
    lab_render();
    return 1;
}
// Bounded work per call.
void lab_speak_step(void){
    if(speak_phase!=SPEAK_PLAY)return;
    int status=PLAY_MORE;
    for(int i=0;i<8 && status==PLAY_MORE;i++)status=play_pump();
    if(status==PLAY_DONE)speak_finish(0);
    else if(status==PLAY_FAIL)speak_finish(1);
}
// A tap while speaking: silence at once, then listen again if still active.
void lab_speak_stop(void){
    if(speak_phase==SPEAK_PLAY)speak_finish(0);
    else if(speak_phase==SPEAK_WAIT){speak_phase=SPEAK_IDLE;lab_wake_resume();lab_render();}
}
// The button above a spoken answer. ready: Wi-Fi, key and no other job.
static void draw_speak_button(int ready){
    u32 red=pixel(0xff4242);
    const char *label=speak_phase==SPEAK_PLAY?"STOP":speak_phase==SPEAK_WAIT?"WAIT / STOP":
        speak_result==SPEAK_SPEAKER_FAILED?"AUDIO FAIL":
        speak_result==SPEAK_SYNTH_FAILED?"TTS":"READ ALOUD";
    int live=speak_phase!=SPEAK_IDLE || (ready && speak_result==SPEAK_OK);
    rect(SPEAK_X,SPEAK_Y,SPEAK_W,SPEAK_H,speak_phase==SPEAK_PLAY?red:live?accent:dim);
    text(SPEAK_X+40,SPEAK_Y+54,6,live?black:mid,label);
    if(speak_phase==SPEAK_IDLE && speak_result==SPEAK_SYNTH_FAILED)
        num(SPEAK_X+220,SPEAK_Y+54,6,mid,synth_code);
}
