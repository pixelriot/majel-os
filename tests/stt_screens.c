// M09 screens in the real renderer code on ARM64 under QEMU: the selector
// LOCAL | OPENAI, LOCAL from offline home states, the local recording,
// transcription, transcript with time and listening screens. Six RGBA frames
// on stdout. No device access.
#include "../boot/lab_display.c"
static u32 screen[1440*2560];
static void check(int ok){if(!ok)sys(93,1,0,0);}
static u32 at(int x,int y){return screen[y*1440+x];}
static void frame(void){lab_render();check(sys(64,1,mem,sizeof screen)==sizeof screen);}
enum { BAND=110 };
void _start(void){
    mem=(unsigned char*)screen;stride=5760;
    lab_idle();
    // No model, OPENAI, offline: LOCAL is shown as unavailable, nothing to record.
    lab_speech(0,0);lab_home(HOME_OFFLINE);frame();
    check(at(130,570)==dim && at(740,570)==accent);
    check(home_hit(720,ASK_Y+BAND)==TAP_OTHER && home_hit(720,TRANSCRIBE_Y+BAND)==TAP_OTHER);
    check(home_hit(300,640)==TAP_MODE_LOCAL && home_hit(1000,640)==TAP_MODE_OPENAI);
    check(home_hit(720,MIC_Y+BAND)==TAP_SPEAK && home_hit(720,BUTTON_Y+BAND)==TAP_ASK_FACT);
    // LOCAL with model: every plain home state offers listening, asking and dictation.
    lab_speech(1,1);
    int states[]={HOME_EMPTY,HOME_OFFLINE,HOME_NO_KEY,HOME_READY,HOME_LOCKED_AI};
    for(int i=0;i<5;i++){
        lab_home(states[i]);lab_render();
        check(home_hit(720,BUTTON_Y+BAND)==(states[i]==HOME_OFFLINE?TAP_ASK_FACT:TAP_OTHER));
        check(at(130,570)==accent && at(740,570)==dim && at(140,ASK_Y+10)==accent);
        check(home_hit(720,LISTEN_Y+BAND)==TAP_LISTEN && home_hit(720,ASK_Y+BAND)==TAP_ASK_VOICE);
        check(home_hit(720,TRANSCRIBE_Y+BAND)==TAP_TRANSCRIBE && home_hit(720,MIC_Y+BAND)==TAP_SPEAK);
    }
    lab_home(HOME_OFFLINE);frame();
    // A cloud job or setup: no local start, no selector during setup.
    lab_home(HOME_THINKING);lab_render();
    check(home_hit(720,ASK_Y+BAND)==TAP_OTHER && at(140,ASK_Y+10)==dim);
    lab_home(HOME_SETUP);lab_render();
    check(home_hit(300,640)==TAP_OTHER);
    // Local recording for a command.
    lab_home(HOME_OFFLINE);
    voice_phase=VOICE_LISTENING;cloud_capture=2;capture_local=1;
    frame();
    check(home_hit(720,BUTTON_Y+BAND)==TAP_VOICE_BACK && home_hit(300,640)==TAP_OTHER);
    voice_phase=VOICE_IDLE;
    // Local transcription: CANCEL only, the selector is gone.
    lab_home(HOME_TRANSCRIBING);frame();
    check(home_hit(720,BUTTON_Y+BAND)==TAP_CANCEL_TRANSCRIPTION && home_hit(300,640)==TAP_OTHER);
    // Local text with its time from the end of speech, no command matched.
    lab_home(HOME_OFFLINE);
    lab_local_text("WIE SP\xc4T IST ES IN TOKIO?",18,1);
    frame();
    check(transcript && local_tenths==18 && local_ask && answer_text[0]);
    lab_transcript("HALLO");check(local_tenths<0);
    answer_dismiss();
    // Listening in LOCAL: REPLIES is fixed to text, STOP stays.
    wake_mode=WAKE_LISTEN;capture_local=1;
    frame();
    check(home_hit(720,ASK_Y+BAND)==TAP_OTHER && home_hit(720,BUTTON_Y+BAND)==TAP_LISTEN_STOP);
    capture_local=0;lab_render();
    check(home_hit(720,ASK_Y+BAND)==TAP_REPLIES);
    wake_mode=WAKE_OFF;
    sys(93,0,0,0);
    __builtin_unreachable();
}
