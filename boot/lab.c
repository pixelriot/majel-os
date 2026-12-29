// USB development service. Only a signed package may replace the RAM program.
#include "glyphs.h"
#include "lab_home_states.h"
#include "lab_power.h"
#ifdef LAB_APP
#include "lab_app_ui.h"
#endif
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/sha.h>
#include <poll.h>
#include <signal.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#ifdef LAB_TEST
#define APP "./program"
#else
#define APP "/run/program"
#endif
static int screen_off;                 // 2.39: display switched off with the power key
// LAB_RENDER (tests/m11_flow.c) keeps the simulated storage and network of
// LAB_TEST but links the real renderer with its touch, wake word and audio
// state machines instead of the stand-ins below.
#if defined(LAB_TEST) && !defined(LAB_RENDER)
static int lab_init(void){return 0;}
static int lab_serial(void){return dup(0);}
static int lab_input(void){
    static int fd=-1;
    if(fd<0)fd=open("touch-test",O_RDONLY|O_NONBLOCK);
    unsigned char c;
    if(fd<0 || read(fd,&c,1)!=1)return 0;
    // 'stop-race': the instruction completes in the same pass as STOP.
    if((c==TAP_LISTEN_STOP || c==TAP_SETTINGS_OPEN) && !access("stop-race",F_OK)){
        int clip=open("wake-clip",O_WRONLY|O_CREAT,0600);
        if(clip>=0)close(clip);
    }
    return c;
}
static void lab_idle(void){}
static void lab_render(void){}
static int lab_row(char *line){return !strcmp(line,"SHOW");}
// Record each voice transition in a file so the PTY test can check the gating.
// Screen texts go to a second file, one line each.
static int voice_test,mock_mode,mock_ready;
static void voice_mark(char c){
    int fd=open("voice-test",O_WRONLY|O_CREAT|O_APPEND,0600);
    if(fd>=0){if(write(fd,&c,1)){}close(fd);}
}
static void screen_line(const char *kind,const char *text){
    FILE *f=fopen("screen-test","a");
    if(f){fprintf(f,"%s %s\n",kind,text);fclose(f);}
}
static int lab_voice_active(void){return voice_test;}
static int lab_voice_listening(void){return voice_test;}
static int lab_voice_start(void){if(voice_test)return 0;voice_test=1;mock_mode=mock_ready=0;voice_mark('+');return 1;}
static int lab_voice_begin(int cloud){
    if(!lab_voice_start())return 0;
    mock_mode=cloud;return 1;
}
static int lab_voice_cloud(void){return mock_mode;}
static void lab_voice_step(void){
    if(voice_test && mock_mode && !access("finish-clip",F_OK)){
        unlink("finish-clip");voice_test=0;mock_ready=1;
    }
}
// M12: end of speech at the clock of the service, 900 ms of pause, nothing
// trimmed. A file 'clip-cut' stands for a sentence cut by the time limit.
static void lab_voice_handoff(long *ended,int *pause,int *trimmed,int *cut){
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC,&t);
    *ended=t.tv_sec*1000+t.tv_nsec/1000000;*pause=900;*trimmed=0;*cut=!access("clip-cut",F_OK);
}
static void lab_voice_lead(int out[5]){for(int i=0;i<5;i++)out[i]=100+i;}
static int lab_take_clip(unsigned char *dst,int capacity){
    if(!mock_ready || capacity<320044)return 0;
    mock_ready=0;
    // M09: 'clip.wav' stands for a real recording, e.g. synthetic speech.
    int fd=open("clip.wav",O_RDONLY);
    if(fd>=0){
        ssize_t n=read(fd,dst,320044);
        close(fd);
        return n>0?(int)n:0;
    }
    memset(dst,0,320044);memcpy(dst,"RIFF",4);
    return 320044;
}
static void lab_transcript(const char *text){voice_mark(!strcmp(text,"HALLO MAJEL")?'T':'?');}
// M09: a local transcript, its time and whether it was meant as a command.
static void lab_local_text(const char *text,int tenths,int ask){
    voice_mark(ask?'k':'t');screen_line(ask?"LOCAL-ASK":"LOCAL",text);
}
// M10c: INTELLIGENCE OFF/OPENAI as one screen line on each change.
static void lab_intelligence(int on){
    static int prev=-1;
    if(prev!=on)screen_line("INTELLIGENCE",on?"OPENAI":"OFF");
    prev=on;
}
static int test_speech=-1;
static void lab_speech(int local,int model){
    int now=local|model<<1;
    if(now!=test_speech){char line[16];snprintf(line,sizeof line,"%d %d",local,model);screen_line("MODE",line);}
    test_speech=now;
}
static void lab_answer(const char *text){screen_line("ANSWER",text);}
static int lab_reading(void){return 0;}
static void lab_log_ask(const char *text){screen_line("DELETE?",text);}
static int lab_logbook(int on){if(on && !screen_off)screen_line("LOGBOOK","SENT");return on && !screen_off;}
static void lab_qa(const char *text){voice_mark('Q');screen_line("QA",text);}
static void lab_asking(const char *text,int follow){voice_mark('A');screen_line(follow?"FOLLOW-UP":"ASKING",text);}
// M10a: the composition as the renderer gets it: state record and the
// stopwatch time at the service's clock. Notes are separate lines.
struct lab_state;
static void lab_workspace(const struct lab_state *state,long long now);
static void lab_note(const char *text){voice_mark('N');screen_line("NOTE",text);}
static int lab_clock_visible(void){return 0;}
static void lab_voice_secondary(void){if(voice_test){voice_test=0;voice_mark('.');}}
static void lab_voice_abort(void){if(voice_test){voice_test=0;voice_mark('-');}}
// Active listening: W on, L teach, H held for a command, R listening again,
// w off. A file 'wake-clip' stands for "Computer" plus an instruction.
static int wake_test,wake_held,wake_word,wake_spoken;
// M11: page, one-shot, INPUT and local engine as the renderer gets them.
// In a file of their own: 'screen-test' keeps what a person can read.
static void panel_line(const char *kind,int value){
    int fd=open("panel-test",O_WRONLY|O_CREAT|O_APPEND|O_CLOEXEC,0600);
    if(fd<0)return;
    dprintf(fd,"%s %d\n",kind,value);close(fd);
}
static void lab_shell_reset(void){screen_line("SHELL","HOME");}
static void lab_page(int page){panel_line("PAGE",page);}
static void lab_run(int run){panel_line("RUN",run);}
static void lab_input_mode(int on){panel_line("AUTO",on);}
static void lab_engine(int engine,int installed,int percent){
    static int prev=-1;
    int now=(engine&1)|installed<<1|(engine>>1)<<4;
    (void)percent;
    if(now!=prev)panel_line("ENGINE",now);      // bit 0: Parakeet selected, 1: installed, 3: tinyasr usable, 4: selected
    prev=now;
}
static void lab_online(int value){(void)value;}
static void lab_wifi_meta(int error,int have){(void)error;(void)have;}
static void lab_wifi_name(const char *name){(void)name;}
static void lab_camera_view(const unsigned char *gray){(void)gray;}
static void lab_scan_hint(const char *text){screen_line("SCAN",text);}
static void lab_scan_found(void){screen_line("SCAN","FOUND");}
// A file 'unblank-fail' stands for a driver that does not light the panel.
static int lab_screen(int on){
    if(on && !access("unblank-fail",F_OK))return 0;
    screen_line("SCREEN",on?"ON":"OFF");return 1;
}
// Areas, a gradient and noise: every kind of row for the screenshot.
static void picture_test(unsigned *to){
    for(int y=0;y<2560;y++)for(int x=0;x<1440;x++)
        to[y*1440+x]=y<1000?0x102030:y<1100?(unsigned)(x+y):y<1110?(unsigned)(x*2654435761u>>8):x<700?0xff0000:0x0000ff;
}
// A file 'picture' with raw pixels stands for a display that changes.
static void lab_shot_rows(unsigned *to,int first,int last){
    int fd=open("picture",O_RDONLY|O_CLOEXEC);
    size_t row=1440*4;
    if(fd>=0){
        if(pread(fd,to,(last-first)*row,first*row)!=(ssize_t)((last-first)*row))_exit(1);
        close(fd);return;
    }
    static unsigned all[1440*2560];
    picture_test(all);
    memcpy(to,all+first*1440,(last-first)*row);
}
static unsigned lab_shot_color(unsigned value){return value;}
static void lab_shot(unsigned *to){lab_shot_rows(to,0,2560);}
struct mirror;
static struct mirror *mirror_test;
static void lab_mirror(struct mirror *m){mirror_test=m;}
static void lab_live(int on){screen_line("LIVE",on?"ON":"OFF");}
// M13: first picture on or off, loading model, POWER page and closing screen.
static void lab_boot(int on){panel_line("BOOT",on);}
static void lab_loading(int percent){
    static int prev=-1;
    if((percent>=0)!=(prev>=0))panel_line("LOADING",percent>=0);
    prev=percent;
}
static void lab_power(int wish,int closing){panel_line("POWER",wish|closing<<4);}
static void lab_start_info(long first,long ready,int failed){(void)first;(void)ready;panel_line("REFUSED",failed);}
static int lab_wake_on(void){return wake_test;}
static int lab_wake_busy(void){return wake_test && !wake_held;}
static int lab_wake_fd(void){return -1;}
static int lab_wake_static(void){return 0;}
static int lab_wake_trained(void){return wake_word;}
static int lab_wake_replies(void){return wake_spoken;}
static void lab_wake_set_replies(int on){wake_spoken=on;voice_mark(on?'S':'s');}
static void lab_wake_start(void){if(!wake_test && wake_word){wake_test=1;wake_held=0;voice_mark('W');}}
static int lab_wake_learned(void){return wake_word;}
static int lab_wake_word(unsigned char *to,int size){if(wake_word)memset(to,'w',size);return wake_word;}
static int lab_wake_word_set(const unsigned char *from,int size){return wake_word=from[0]=='w' && from[size-1]=='w';}
static void lab_wake_retrain(void){wake_word=1;voice_mark('l');}
static void lab_wake_teach(void){wake_test=0;wake_word=1;voice_mark('L');lab_wake_start();}
static void lab_wake_stop(void){if(wake_test){wake_test=wake_held=0;voice_mark('w');}}
static void lab_wake_hold(void){if(wake_test)wake_held=1;}
static void lab_wake_resume(void){if(wake_test && wake_held){wake_held=0;voice_mark('R');}}
static int lab_wake_step(void){
    if(!wake_test || wake_held || access("wake-clip",F_OK))return 0;
    unlink("wake-clip");
    wake_held=1;mock_mode=2;mock_ready=1;voice_mark('H');
    return 1;
}
// Spoken replies: the screen file gets SPEAK <bytes> <first bytes> and the
// end of each playback. 'speak-end' ends the sound, 'speaker-fail' fails it.
static int speak_test;
static int lab_speak_busy(void){return speak_test;}
static void lab_speak_wait(int state){
    if(state>0){lab_wake_hold();speak_test=1;screen_line("SPEECH","WAIT");}
    else if(speak_test==1){speak_test=0;screen_line("SPEECH",state<0?"FAILED":"CANCELLED");}
}
static int lab_speak(const unsigned char *pcm,int bytes){
    char line[32];
    snprintf(line,sizeof line,"%d %02x%02x",bytes,pcm[0],pcm[1]);
    screen_line("SPEAK",line);
    if(!access("speaker-fail",F_OK)){speak_test=0;screen_line("SPEECH","SPEAKER FAILED");lab_wake_stop();return 0;}
    lab_wake_hold();speak_test=2;
    return 1;
}
static void lab_speak_step(void){
    if(speak_test!=2 || access("speak-end",F_OK))return;
    unlink("speak-end");
    speak_test=0;screen_line("SPEECH","DONE");lab_wake_resume();
}
static void lab_speak_stop(void){
    if(!speak_test)return;
    screen_line("SPEECH",speak_test==2?"STOPPED":"CANCELLED");
    speak_test=0;lab_wake_resume();
}
#else
extern int lab_init(void),lab_serial(void),lab_input(void),lab_row(char *);
extern void lab_idle(void),lab_render(void);
// Local microphone capture inside the renderer, see lab_voice.h.
extern int lab_voice_active(void),lab_voice_listening(void),lab_voice_start(void);
extern int lab_voice_begin(int),lab_take_clip(unsigned char *,int),lab_voice_cloud(void);
extern void lab_voice_handoff(long *ended,int *pause,int *trimmed,int *cut);
extern void lab_voice_lead(int out[5]);
extern void lab_transcript(const char *),lab_asking(const char *,int);
// M09: selection LOCAL/OPENAI and the state of the local model for drawing.
extern void lab_speech(int local,int model);
extern void lab_intelligence(int on);
extern void lab_shell_reset(void),lab_online(int),lab_wifi_meta(int,int),lab_wifi_name(const char *);
extern void lab_camera_view(const unsigned char *),lab_scan_hint(const char *),lab_scan_found(void),lab_shot(unsigned *);
struct mirror;
extern unsigned lab_shot_color(unsigned);
extern void lab_shot_rows(unsigned *,int,int),lab_mirror(struct mirror *),lab_live(int);
extern int lab_screen(int);
// M11: the settings page, a one-shot's own view, the wanted INPUT and the
// local engine (selected, Parakeet installed, load progress).
// M13: the first picture, the model that is still loading (percent or -1), the
// POWER pages, and what PID 1 reported at start.
extern void lab_boot(int on),lab_loading(int percent),lab_power(int wish,int closing);
extern void lab_start_info(long first,long ready,int failed);
extern void lab_page(int),lab_run(int),lab_input_mode(int),lab_engine(int,int,int);
extern int lab_wake_learned(void);
extern int lab_wake_word(unsigned char *,int),lab_wake_word_set(const unsigned char *,int);
extern void lab_wake_retrain(void);
// M10: draws a copy of the composition and stopwatch, a short note, and
// says whether a running stopwatch is on screen (redraw every second).
struct lab_state;
extern void lab_workspace(const struct lab_state *,long long now),lab_note(const char *);
extern int lab_clock_visible(void),lab_reading(void);
extern int lab_logbook(int on);
extern void lab_log_ask(const char *text);
extern void lab_voice_step(void),lab_voice_secondary(void),lab_voice_abort(void);
// M07 active listening and M08 spoken replies, see lab_wake.h and lab_speak.h.
extern int lab_wake_on(void),lab_wake_busy(void),lab_wake_trained(void),lab_wake_replies(void);
extern int lab_wake_fd(void),lab_wake_static(void);
extern int lab_wake_step(void);
extern void lab_wake_start(void),lab_wake_teach(void),lab_wake_stop(void),lab_wake_hold(void);
extern void lab_wake_resume(void),lab_wake_set_replies(int);
extern int lab_speak(const unsigned char *,int),lab_speak_busy(void);
extern void lab_speak_wait(int),lab_speak_step(void),lab_speak_stop(void);
#endif
static const unsigned char public_key[]={
#include "lab-key.inc"
};
static unsigned char nonce[32],packet[32+5+1024*1024],signature[64];
static int usb=-1,channel=-1,used,shown;
static pid_t child;
#ifdef LAB_CLOCK
extern long LAB_CLOCK(void);
static long now(void){return LAB_CLOCK();}
#else
static long now(void){
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC,&t);
    return t.tv_sec*1000+t.tv_nsec/1000000;
}
#endif
static int live_reply(const char *s);
static void reply(const char *s){
    if(usb>=0 && !live_reply(s))write(usb,s,strlen(s));
}
#include "lab_assistant.h"
#include "lab_storage.h"
// The Parakeet loader lets go of USERDATA before a fork: an inherited file
// would keep the partition mounted.
static void stt_b_pause(void);
// The WI-FI page reads the SSID while an automatic connect is still starting.
// Declared here because the network and profile headers run before `page`.
static void wifi_begin(const unsigned char *data,size_t size);
static void wifi_connected(void);
static void wifi_dropped(void);
static void wifi_failed(void);
static void wifi_profile(void);
#include "lab_network.h"
#include "lab_profile.h"
#if defined(LAB_TEST) && !defined(LAB_RENDER)
static void lab_workspace(const struct lab_state *state,long long now){
    char line[WS_STATE_MAX+24];
    int n=ws_state_record(&state->ws,state->sw.state,line);
    if(n>0)snprintf(line+n,sizeof line-n," %lld",sw_elapsed(&state->sw,now));
    voice_mark('V');screen_line("WORKSPACE",n>0?line:"BAD");
}
#endif
static void stop(void);
#ifdef LAB_APP
static void app_end(void);
static int app_alone(void);
static void trial_begin(void);
#endif
#include "lab_home.h"
// M10: touch keys and the desktop time value run the stopwatch handler.
static void stopwatch_key(int action){
    struct tool_call c;
    tool_init(&c,TOOL_STOPWATCH);
    c.action=action;
    tool_apply(&c,NULL);
}
// M10c: no recording for the model: offer the local stopwatch instead.
static void offer_stopwatch(const char *note){
#ifdef LAB_APP
    if(app_alone()){lab_note(note);return;}
#endif
    ws_show_watch(&lab_st.ws);
    state_show();
    lab_note(note);
}
// M11: the service owns the settings page, the wanted INPUT and the real state
// of the microphone. auto_on is only a wish: it opens the microphone after
// the user returned to the normal screen, never on a settings page, during a
// one-shot, or by itself after a lock, setup, program or error. The one
// exception is a stored AUTO after a start, see auto_restore().
static int auto_on,page,run,run_quit;
static int auto_pending;        // settings closed with AUTO, start when possible
static int auto_stored;         // AUTO came from the file and has not listened yet
// The choices of a person for the file: 0 none, else 1+value.
enum { ROUTE_LOCAL=1, ROUTE_OPENAI, AI_OFF=1, AI_OPENAI };
static int set_route,set_ai;
static int settings_save(void);
static void page_show(int to){page=to;lab_page(to);}
// Microphone closed, buffered audio wiped, activation and restart dropped.
// The taught word stays.
static void mic_off(void){
    lab_voice_abort();
    lab_wake_stop();
    auto_pending=auto_stored=speak_pending=0;
}
static void settings_open(int to){
    mic_off();
    if(run){run=run_quit=0;lab_run(RUN_NONE);}
    page_show(to);
}
// Lock, setup, recovery and programs leave pages and one-shots silently.
static void input_reset(void){
    if(run)lab_run(RUN_NONE);
    if(page)lab_page(PAGE_NONE);
    page=run=run_quit=auto_pending=0;
}
// Why AUTO cannot listen now, or NULL. Short notes for the display.
static const char *auto_blocked(void){
    int s=home_state();
    if(!intelligence)return "AUTO NEEDS INTELLIGENCE";
    if(s==HOME_EMPTY)return "AUTO NEEDS WI-FI SETUP";
    if(s==HOME_OFFLINE)return "AUTO NEEDS WI-FI";
    if(s==HOME_NO_KEY || s==HOME_LOCKED_AI)return "AUTO NEEDS API KEY";
    if(speech_local && !engine_ready())
        return engine_state()==STT_MEMORY?"PARAKEET NEEDS MORE MEMORY":"LOCAL MODEL NOT READY";
    return s==HOME_READY?NULL:"BUSY / MIC OFF";
}
static void auto_start(void){
    turn_fix();
    auto_stored=0;
    if(!settings_save())lab_note("SETTINGS NOT SAVED");     // not possible while listening
    if(lab_wake_trained())lab_wake_start();
    else lab_wake_teach();
}
// The wish AUTO after closing the settings: once, as soon as a job or the
// model copy that is still running has ended.
static void auto_step(void){
    if(!auto_pending || worker || connecting || lab_voice_active() || lab_speak_busy())return;
    if(speech_local && engine_state()==STT_LOADING && intelligence)return;
    auto_pending=0;
    const char *why=auto_blocked();
    if(why)lab_note(why);
    else auto_start();
}
// After a start with a stored AUTO: listen once, as after closing the settings.
// Only behind the PIN, online, with the model loaded, the taught word there and
// the messages of the start read. A tap for something else, a setup or a
// program ends it, then the footer says TAP TO LISTEN.
static void auto_restore(int quiet){
    if(!auto_stored || locked)return;
    if(child || stage_until || !auto_on || !intelligence || !lab_wake_trained()){auto_stored=0;return;}
    if(!quiet || page || run || home_state()!=HOME_READY)return;
    if(speech_local && engine_state()==STT_LOADING)return;
    auto_stored=0;auto_pending=1;
}
static void settings_close(void){
    page_show(PAGE_NONE);
    auto_pending=auto_on;
}
// WI-FI page. settings_open()/mic_off() would forget a stored AUTO, so this
// path only closes the microphone and puts the two AUTO flags back.
// wifi_from: PAGE_NONE from the symbol, PAGE_MAIN from the settings row.
// wifi_resume: AUTO was actually listening and the symbol opened the page.
static int wifi_from,wifi_resume;
static char wifi_pending[33],wifi_live[33];
static void wifi_push(void){lab_wifi_name(wifi_live);}
static void wifi_clear_all(void){
    OPENSSL_cleanse(wifi_pending,sizeof wifi_pending);
    OPENSSL_cleanse(wifi_live,sizeof wifi_live);
    wifi_push();
}
// One display cell per SSID byte. a-z become capitals, supported umlauts stay
// one cell, space stays space, and every missing glyph becomes '?'. The
// buffer is not a C string: a NUL inside the name is a cell, and the extra
// NUL is only there because next_cell() reads ahead.
static void ssid_cells(const unsigned char *bytes,int n,char *out){
    unsigned char tmp[33];
    if(n<0)n=0;
    if(n>32)n=32;
    for(int i=0;i<n;i++)tmp[i]=bytes[i];
    tmp[n]=0;
    const unsigned char *p=tmp;
    int i=0;
    while(p<tmp+n && i<32){
        int c=next_cell(&p);
        if(c>='a' && c<='z')c-='a'-'A';
        if(c==' ' || c==GL_AE || c==GL_OE || c==GL_UE || c==GL_SHARP_S ||
           (c>='A' && c<='Z') || (c>='0' && c<='9')){}
        else switch(c){
        case '%':case '.':case '/':case '+':case '-':case '>':case ',':case '?':case '!':case ':':break;
        default:c='?';
        }
        out[i++]=(char)c;
    }
    while(i<33)out[i++]=0;
}
static int wifi_hex(unsigned char c){return c>='0' && c<='9'?c-'0':c>='a' && c<='f'?c-'a'+10:-1;}
// AUTO <ssid hex> <64 hex key>, same grammar as join_parse. The key is only
// checked in place and never copied. A bad record leaves the name empty.
static void wifi_begin(const unsigned char *data,size_t size){
    wifi_clear_all();
    if(size<5+2+1+64 || size>5+64+1+64 || memcmp(data,"AUTO ",5))return;
    const unsigned char *hex=data+5;
    size_t rest=size-5,n=0;
    while(n<rest && wifi_hex(hex[n])>=0)n++;
    if(n<2 || n>64 || n%2 || n+1+64!=rest || hex[n]!=' ')return;
    for(int i=0;i<64;i++)if(wifi_hex(hex[n+1+i])<0)return;
    unsigned char raw[32];
    int bytes=(int)(n/2);
    for(int i=0;i<bytes;i++)raw[i]=(unsigned char)(wifi_hex(hex[i*2])<<4|wifi_hex(hex[i*2+1]));
    ssid_cells(raw,bytes,wifi_pending);
    OPENSSL_cleanse(raw,sizeof raw);
}
static void wifi_connected(void){
    memcpy(wifi_live,wifi_pending,sizeof wifi_live);
    OPENSSL_cleanse(wifi_pending,sizeof wifi_pending);
    lab_online(1);
    wifi_push();
    if(page==PAGE_WIFI)lab_render();
}
static void wifi_dropped(void){
    wifi_clear_all();
    lab_online(0);
    if(page==PAGE_WIFI)lab_render();
}
static void wifi_failed(void){
    wifi_clear_all();
    if(page==PAGE_WIFI)lab_render();
}
static void wifi_profile(void){
    wifi_clear_all();
    if(page==PAGE_WIFI)lab_render();
}
static void wifi_quiet(void){
    int stored=auto_stored,pending=auto_pending;
    lab_voice_abort();
    lab_wake_stop();
    speak_pending=0;
    auto_stored=stored;
    auto_pending=pending;
}
static void wifi_open(int from){
    if(worker || lab_speak_busy() || connecting || stage_until || locked || child)return;
    if(from==PAGE_NONE){if(page)return;}
    else if(page!=PAGE_MAIN)return;
    int listening=lab_wake_on() || lab_wake_busy() || lab_voice_listening();
    wifi_quiet();
    if(run){run=run_quit=0;lab_run(RUN_NONE);}
    wifi_from=from;
    wifi_resume=from==PAGE_NONE && listening && auto_on;
    page_show(PAGE_WIFI);
}
static void wifi_back(void){
    int from=wifi_from,resume=wifi_resume;
    wifi_resume=0;
    page_show(from);
    if(from==PAGE_NONE && resume)auto_pending=auto_on;
}
// Explicit one-shots: first their own view with the microphone still closed,
// then the start. They end on the settings page they came from.
static void run_end(void){
    int back=run==RUN_TEACH?PAGE_SPEECH:PAGE_TESTS;
    int learned=run==RUN_TEACH && lab_wake_learned() && !run_quit;
    settings_open(back);
    if(learned)lab_note("WORD LEARNED");
}
static void run_start(int kind){
    if(child || locked || stage_until || worker || lab_voice_listening() || lab_wake_on() || lab_wake_busy() || lab_speak_busy())return;
    if(kind==RUN_TEXT && !(speech_local?local_ready():home_state()==HOME_READY)){
        lab_answer(speech_local?(engine_state()==STT_LOADING?engine_why():"LOCAL MODEL NOT READY"):"TRANSCRIPTION NEEDS WIFI AND API KEY");
        return;
    }
    mic_off();
    if(page)page_show(PAGE_NONE);
    run=kind;run_quit=0;
    lab_run(kind);
    turn_fix();
    if(kind==RUN_TEACH)lab_wake_retrain();
    else if(!(kind==RUN_TEXT?lab_voice_begin(1):lab_voice_start()))run_quit=1;
}
static void run_step(int event){
    if(!run)return;
    if(event==TAP_VOICE_BACK || event==TAP_CANCEL_TRANSCRIPTION || event==TAP_LISTEN_STOP)run_quit=1;
    if(worker || lab_voice_listening() || lab_wake_busy())return;
    // Results and errors stay until they are dismissed.
    if(run_quit || (run==RUN_TEACH && lab_wake_learned()))run_end();
}
#include "lab_settings.h"
static int power_closing;
#include "lab_camera.h"
#include "lab_power_menu.h"
// Taps on the settings pages and the gear. They come before the next audio
// read, so opening the settings also wins against a clip that would be
// complete in the same pass.
static void page_event(int event){
    switch(event){
    case TAP_SETTINGS_OPEN:
#ifdef LAB_APP
        // A program may take the model a minute. The settings stay reachable meanwhile.
        if(app_asking && !page){settings_open(PAGE_MAIN);break;}
#endif
        if(page || worker || lab_speak_busy())return;   // as before: not while a job runs
        settings_open(run==RUN_TEXT || run==RUN_MIC?PAGE_TESTS:run==RUN_TEACH?PAGE_SPEECH:PAGE_MAIN);
        break;
    case TAP_SETTINGS_CLOSE:if(page==PAGE_MAIN)settings_close();break;
    case TAP_PAGE_SPEECH:if(page==PAGE_MAIN)page_show(PAGE_SPEECH);break;
    case TAP_PAGE_TESTS:if(page==PAGE_SPEECH)page_show(PAGE_TESTS);break;
#ifdef LAB_APP
    case TAP_APP_PAGE:if(page==PAGE_TESTS)page_show(PAGE_APP);break;
    case TAP_APP_START:trial_begin();break;
#endif
    case TAP_PAGE_HARDWARE:if(page==PAGE_TESTS)page_show(PAGE_HARDWARE);break;
    case TAP_PAGE_BACK:
        if(page==PAGE_WIFI)wifi_back();
        else if(page==PAGE_SCAN)page_show(PAGE_WIFI);
#ifdef LAB_APP
        else if(page==PAGE_APP)page_show(PAGE_TESTS);
#endif
        else if(page>PAGE_MAIN)page_show(page==PAGE_HARDWARE?PAGE_TESTS:page==PAGE_TESTS?PAGE_SPEECH:
            page==PAGE_CONFIRM?PAGE_POWER:PAGE_MAIN);
        break;
    case TAP_WIFI_OPEN:wifi_open(PAGE_NONE);break;
    case TAP_PAGE_WIFI:wifi_open(PAGE_MAIN);break;
    case TAP_WIFI_UNLOCK:
        if(page==PAGE_WIFI && !worker && home_state()==HOME_OFFLINE){page_show(PAGE_NONE);wifi_connect();}
        break;
    case TAP_WIFI_SCAN:scan_start();break;
    case TAP_INPUT:if(page==PAGE_MAIN){auto_on=!auto_on;lab_input_mode(auto_on);}break;
    case TAP_ENGINE:
        if(page!=PAGE_SPEECH || worker)break;
        context_clear();
        OPENSSL_cleanse(speak_text,sizeof speak_text);
        if(engine_next()==stt_engine)lab_note(stt_b_broken?"PARAKEET INCOMPLETE":"PARAKEET NOT INSTALLED");
        else if(engine_select(engine_next()))set_engine=1+stt_engine;
        break;
    case TAP_RUN_DONE:if(run && !worker && !lab_voice_listening() && !lab_wake_busy())run_end();break;
    default:power_event(event);
    }
}
// 2.39: with a dark display nothing records. A running recording is dropped and
// wiped, a scan ends, AUTO pauses. A request on its way finishes, its answer
// waits. When the light comes back AUTO listens again, a single recording not.
// 2.40: a panel that does not light up stays OFF here as well, until the next
// press of the key or USB command. A screenshot being sent ends in the dark.
static void shot_drop(void);
static void screen_set(int on){
    if(on==!screen_off)return;
    if(on){
        if(lab_screen(1))screen_off=0;
        return;
    }
    if(page==PAGE_SCAN)page_event(TAP_PAGE_BACK);
    if(lab_voice_listening()){lab_voice_abort();if(run)run_quit=1;}
    if(lab_wake_on()){
        if(lab_wake_busy()){lab_wake_hold();lab_wake_resume();}
    }else if(lab_wake_busy()){
        lab_wake_stop();
        if(run)run_quit=1;else auto_pending=auto_on;
    }
    shot_drop();
    screen_off=1;
    lab_screen(0);
}
// Home: before the next audio read, even at the end of a clip. Ends a voice
// interaction and a running request. M10: clears the composition and the
// conversation; the stopwatch keeps running and stays on the desktop.
static void home_tap(void){
    // Leaving the settings or a one-shot for the normal screen applies INPUT.
    int leave=page || run;
#ifdef LAB_APP
    app_end();
#endif
    if(leave)mic_off();
    lab_voice_abort();
    if(lab_wake_on())lab_wake_hold();
    else if(lab_wake_busy())lab_wake_stop();
    lab_speak_stop();
    speak_pending=0;
    context_clear();
    OPENSSL_cleanse(speak_text,sizeof speak_text);
    if(worker && (transcribing || speaking || touch_request
#ifdef LAB_APP
                  || app_asking
#endif
                  )){
        home_cancel=user_cancel=speak_cancelled=1;
        finish_job(1);
    }
    if(!home_cancel)lab_wake_resume();
    ws_clear(&lab_st.ws);lab_st.ask_reset=log_offer=0;
    lab_shell_reset();
    page=run=run_quit=0;
    if(leave)auto_pending=auto_on;
    state_show();
}
static void stop(void){
#ifdef LAB_APP
    app_end();
#endif
    lab_voice_abort();
    lab_wake_stop();
    lab_speak_stop();
    input_reset();
    if(child){
        kill(-child,SIGKILL);
        kill(child,SIGKILL);
        while(waitpid(child,NULL,0)<0 && errno==EINTR){}
        child=0;
    }
    if(channel>=0)close(channel);
    channel=-1;used=shown=0;
    unlink(APP);
    lab_idle();
    lab_render();
}
static int launch(unsigned char *data,size_t size){
#ifndef LAB_TEST
    if(size<64 || memcmp(data,"\177ELF\2\1",6) || data[18]!=183 || data[19])return 0;
#endif
    stop();
    int fd=open(APP,O_CREAT|O_EXCL|O_WRONLY,0555);
    if(fd<0)return 0;
    ssize_t n=write(fd,data,size);
    close(fd);
    int pair[2];
    if(n!=size || socketpair(AF_UNIX,SOCK_STREAM,0,pair))return 0;
    stt_b_pause();
    pid_t pid=fork();
    if(!pid){
        if(setpgid(0,0) || dup2(pair[1],0)<0 || dup2(pair[1],1)<0)_exit(125);
        for(int i=3;i<256;i++)close(i);
#ifndef LAB_TEST
        struct rlimit mem={128*1024*1024,128*1024*1024},procs={1,1};
        if(setrlimit(RLIMIT_AS,&mem) || setrlimit(RLIMIT_NPROC,&procs) ||
           setgroups(0,NULL) || setgid(65534) || setuid(65534) ||
           prctl(PR_SET_NO_NEW_PRIVS,1,0,0,0))_exit(126);
#endif
#ifdef LAB_QEMU
        execl("/usr/bin/qemu-aarch64-static","qemu-aarch64-static",APP,(char*)0);
#else
        execl(APP,APP,(char*)0);
#endif
        _exit(127);
    }
    close(pair[1]);
    if(pid<0){close(pair[0]);return 0;}
    child=pid;channel=pair[0];
    setpgid(pid,pid);
    return 1;
}
static void output(void){
    static char line[272];
    char block[2048];
    ssize_t n=recv(channel,block,sizeof block,MSG_DONTWAIT);
    if(n<0 && (errno==EAGAIN || errno==EINTR))return;
    if(n<=0){reply("LAB EXIT\n");stop();return;}
    for(int i=0;i<n;i++){
        unsigned char c=block[i];
        if(c=='\n'){
            line[used]=0;used=0;
            if(display_cells(line)<0)goto bad;
            int rc=lab_row(line);
            if(rc<0)goto bad;
            if(rc){lab_render();shown=1;reply("LAB SHOW\n");}
        }else if(c<32 || c==127 || used>=sizeof line-1)goto bad;
        else line[used++]=c;
    }
    return;
bad:
    reply("LAB BAD VIEW\n");stop();
}
#include "lab_shot.h"
static int boot_on;
#include "lab_live.h"
#ifdef LAB_APP
#include "lab_app.h"
#endif
// The power key over USB, for tests. ? asks only.
static void screen_job(const unsigned char *data,size_t size){
    char want=size==1?data[0]:0;
    if((want!='0' && want!='1' && want!='?') || boot_on || power_closing){reply("LAB ERROR\n");return;}
    if(want!='?')screen_set(want=='1');
    reply(screen_off?"LAB SCREEN OFF\n":"LAB SCREEN ON\n");
}
static int verify(size_t length){
    EVP_PKEY *key=EVP_PKEY_new_raw_public_key(EVP_PKEY_ED25519,NULL,public_key,sizeof public_key);
    EVP_MD_CTX *ctx=EVP_MD_CTX_new();
    int ok=key && ctx && EVP_DigestVerifyInit(ctx,NULL,NULL,NULL,key)==1 &&
        EVP_DigestVerify(ctx,signature,sizeof signature,packet,length)==1;
    EVP_MD_CTX_free(ctx);EVP_PKEY_free(key);
    return ok;
}
static size_t pos,need;
static long expires;
static int challenge;
static void reset(void){
    if(pos>69)OPENSSL_cleanse(packet+37,pos-69);
    pos=need=challenge=0;
}
static void hello(void){
    reset();
    if(RAND_bytes(nonce,sizeof nonce)!=1)return;
    char msg[100];
    int n=snprintf(msg,sizeof msg,"TP-LAB 5 %s ",child?(shown?"LIVE":"RUNNING"):"READY");
    for(int i=0;i<32;i++)snprintf(msg+n+i*2,3,"%02x",nonce[i]);
    strcpy(msg+n+64,"\n");
    reply(msg);
    challenge=1;expires=now()+12000;
}
// '?' requests a fresh challenge. '!' starts one signed binary transaction.
static int ingest(unsigned char c){
    if(!need){
        if(c=='?')hello();
        else if(c=='~')live_seen=now();                  // only keeps up what a signed command began
        else if(c=='.')live_end("LAB LIVE OFF\n");
        else if(c=='!' && challenge){
            challenge=0;
            memcpy(packet,nonce,32);
            need=5+64;pos=0;
        }
        return 0;
    }
    if(pos<5)packet[32+pos]=c;
    else if(pos<69)signature[pos-5]=c;
    else packet[37+pos-69]=c;
    if(++pos==5){
        uint32_t size;
        memcpy(&size,packet+33,4);
        size=ntohl(size);
        if(size>sizeof packet-37){reset();reply("LAB SIZE\n");return 0;}
        need+=size;
    }
    if(pos!=need)return 0;
    size_t size=need-69;
    if(!verify(37+size)){reset();reply("LAB DENIED\n");return 0;}
    stt_b_pause();          // the operation may need USERDATA itself
    if(transcribing && (packet[32]=='R' || packet[32]=='S')){
        reset();reply("LAB BUSY\n");return 0;
    }
    switch(packet[32]){
        case 'T':case 'A':case 'K':case 'E':assistant_job(packet[32],packet+37,size);break;
        case 'P':case 'W':case 'O':case 'F':case 'J':profile_job(packet[32],packet+37,size);break;
        case 'D':case 'I':
            if(size || worker)reply("LAB ERROR\n");
            else storage_job(packet[32]=='I');
            break;
        case 'U':
            // Hundreds of blocking writes would tear an open recording.
            if(size && strchr("BNCO",packet[37]) && packet[37] &&
               (lab_voice_listening() || lab_wake_busy() || lab_speak_busy()))reply("LAB BUSY\n");
            else stt_upload_job(packet+37,size);
            break;
        case 'Q':stt_status_job(packet+37,size);break;
        case 'N':if(locked || lab_voice_listening())reply("LAB BUSY\n");else network_job(packet+37,size,0);break;
        case 'R':reply(launch(packet+37,size)?"LAB START\n":"LAB ERROR\n");break;
        case 'C':camera_job(packet+37,size);break;
        case 'L':live_job(packet+37,size);break;
        case 'V':shot_job(packet+37,size);break;
        case 'B':screen_job(packet+37,size);break;
#ifdef LAB_APP
        case 'G':app_job(packet+37,size);break;
#endif
        case 'S':stop();reply("LAB STOP\n");break;
        case 'X':reset();reply("LAB RECOVERY\n");return 1;
        default:reply("LAB ERROR\n");
    }
    reset();
    return 0;
}
// M13: LOCAL is the default as soon as any part of a model is there, usable or
// not. Only a device without one starts with OPENAI. A damaged, incomplete or
// unreadable model never turns the selection to OPENAI: LOCAL stays selected
// and unavailable, INTELLIGENCE stays OFF, the cause is shown once (start_due)
// and only the person's own tap in the settings changes the route. Since 2.26
// a stored choice of a person comes before these defaults.
static int start_waits,start_due;
static void start_speech(void){
    speech_local=stt_state!=STT_MISSING || stt_ram[0] || stt_ram[1] || stt_b_installed || stt_b_broken ||
        stt_c_state!=STT_MISSING || stt_unreadable;
    // M10c: INTELLIGENCE starts OFF with a local model, as RULES did before.
    intelligence=set_ai?set_ai==AI_OPENAI:!speech_local;
    if(set_route)speech_local=set_route==ROUTE_LOCAL;
    start_waits=stt_state==STT_LOADING || stt_c_state==STT_LOADING;
    lab_intelligence(intelligence);
}
// The engine chosen before the restart cannot be used, the other one can.
static int start_whisper_bad(void){return stt_b_installed && stt_engine==ENGINE_WHISPER && !stt_ready();}
static int start_model_bad(void){return stt_engine==ENGINE_TINY?!engine_ready():start_whisper_bad() || (!stt_b_installed && (!stt_ready() || stt_b_broken));}
// Cause and way out. NULL when a usable model was installed meanwhile.
static const char *start_model(void){
    if(!start_model_bad())return NULL;
    if(stt_engine==ENGINE_TINY)return "TINYASR COULD NOT BE LOADED. CHOOSE ANOTHER ENGINE IN SETTINGS OR INSTALL IT AGAIN VIA USB.";
    if(start_whisper_bad())return "WHISPER BASE COULD NOT BE LOADED. CHOOSE PARAKEET IN SETTINGS OR INSTALL WHISPER AGAIN VIA USB.";
    if(stt_ready())return "PARAKEET INCOMPLETE OR DAMAGED. WHISPER BASE IS USED. INSTALL PARAKEET AGAIN VIA USB.";
    if(engine_tiny())return "WHISPER BASE COULD NOT BE LOADED. CHOOSE TINYASR IN SETTINGS OR INSTALL WHISPER AGAIN VIA USB.";
    if(stt_state==STT_STORAGE || stt_unreadable)
        return speech_local?"LOCAL MODEL COULD NOT BE LOADED. RESTART, INSTALL IT AGAIN VIA USB OR CHOOSE OPENAI IN SETTINGS.":
            "LOCAL MODEL COULD NOT BE LOADED. RESTART OR INSTALL IT AGAIN VIA USB.";
    return speech_local?"LOCAL MODEL INCOMPLETE OR DAMAGED. INSTALL IT AGAIN VIA USB OR CHOOSE OPENAI IN SETTINGS.":
        "LOCAL MODEL INCOMPLETE OR DAMAGED. INSTALL IT AGAIN VIA USB.";
}
// Whether the start found something to report: a refused restart or power off
// first, then a profile that cannot be read. Shown once, never over the keypad.
static const char *start_notice(int refused){
    static char line[151];
    if(refused==POWER_RESTART || refused==POWER_OFF)
        snprintf(line,sizeof line,"%s FAILED. MAJEL IS STILL RUNNING. TRY AGAIN IN SETTINGS OR HOLD BOTH VOLUME KEYS FOR RECOVERY.",
            refused==POWER_OFF?"POWER OFF":"RESTART");
    else if(profile_why && !strcmp(profile_why,"PROFILE"))
        return "WIFI PROFILE DAMAGED. WORKS OFFLINE. SCAN THE CODE AGAIN: TAP THE WI-FI SYMBOL.";
    else if(profile_why)
        snprintf(line,sizeof line,"STORAGE ERROR %s. NO WIFI PROFILE, NO MODELS. RESTART OR RECOVERY IN SETTINGS / POWER.",profile_why);
    else return NULL;
    return line;
}
// M13: WARPCORE fills the display while the models are copied, about 2.5 s on
// the Galaxy. Any touch leaves it at once and does nothing else, both volume
// keys and USB work as always. It ends by itself when loading has ended, well
// or not, and after BOOT_LIMIT in any case. ONLINE only with a usable model.
enum { BOOT_FRAME=80, BOOT_ONLINE=500, BOOT_LIMIT=15000 };
static int boot_on;
static long boot_since,boot_online;
static void boot_leave(long first,int refused){
    boot_on=0;
    lab_start_info(first,now(),refused);
    lab_boot(0);
}
static void boot_step(long first,int refused,int event){
    long t=now();
    if(event || child || stage_until || t-boot_since>BOOT_LIMIT){boot_leave(first,refused);return;}
    if(boot_online){if(t-boot_online>=BOOT_ONLINE)boot_leave(first,refused);return;}
    if(stt_state==STT_LOADING || engine_state()==STT_LOADING)return;
    if(!engine_ready()){boot_leave(first,refused);return;}
    boot_online=t;
    lab_boot(2);
}
int main(void){
    signal(SIGPIPE,SIG_IGN);
    if(lab_init())return 1;
    // From PID 1. Not passed on to workers and programs.
    const char *since=getenv("MAJEL_START"),*said=getenv("MAJEL_POWER");
    long first=since?atol(since):-1;
    int refused=said?atoi(said):0;
    unsetenv("MAJEL_START");unsetenv("MAJEL_POWER");
    lab_start_info(first,-1,refused);
    lab_boot(1);
    stop();
    // Joins below the picture, see join_step(). An old profile asks for its PIN.
    if(profile_file('J',NULL))join_tries=3;
    const char *notice=start_notice(refused);
    if(!settings_load() && !notice)notice="SAVED SETTINGS DAMAGED. DEFAULTS ARE USED.";
    // M09: verified local model into RAM, M13: next to the keypad as well.
    // The first step finds out whether there is a file at all. 3 MiB are about
    // 15 ms on the Galaxy and cover the small files of the tests at any load.
    stt_load_begin(&stt_a);
    stt_load_step(&stt_a,3*STT_MIB);
    stt_load_begin(&stt_c);
    stt_load_step(&stt_c,0);
    // M12: an installed Parakeet is preferred. The main loop copies and checks
    // it in short steps next to the PIN dialog, touch and USB; until then and
    // after an error LOCAL waits and nothing is sent instead. Without it
    // Whisper Base stays. Loading never opens the microphone.
    stt_b_drop(STT_MISSING);
    stt_b_scan();
    // tinyasr only by a choice before the restart, or if nothing else is there.
    // A choice of Whisper Base before the restart counts while it is there.
    if(set_engine==1+ENGINE_TINY && engine_select(ENGINE_TINY)){}
    else if(stt_b_installed && (set_engine!=1+ENGINE_WHISPER || stt_state==STT_MISSING))engine_select(ENGINE_PARAKEET);
    else if(stt_state==STT_MISSING)engine_select(ENGINE_TINY);
    lab_input_mode(auto_on);
    auto_stored=auto_on;
    start_speech();
    start_due=!start_waits && speech_local && start_model_bad();
    long tick=now(),retry=0,notice_until=0;
    int leave=POWER_RECOVERY;            // volume keys and USB
    // A refused wish is named at once.
    boot_on=1;boot_since=now();
    if(refused)boot_leave(first,refused);
    for(;;){
        long t=now();
        static int previous=-2;
        if(stage_until && t>=stage_until){stage_until=0;keypad(0);lab_answer("SETUP EXPIRED");}
        int state=child?HOME_NONE:home_state();
        lab_speech(speech_local,engine_state());
        lab_engine(stt_engine,(stt_b_installed?1:stt_b_broken?2:0)|engine_tiny()<<2,engine_loaded());
        lab_loading(!speech_local || engine_state()!=STT_LOADING?-1:engine_loaded());
        lab_online(resident!=0);
        lab_wifi_meta(profile_why && !profile_size,profile_size!=0);
        if(t>=tick || previous!=state){
            lab_home(state);
            if(previous!=state || !lab_wake_static())lab_render();
            previous=state;tick=t+(boot_on?BOOT_FRAME:1000);
            // A running stopwatch on screen changes with each full second.
            if(lab_clock_visible())tick=t+1005-sw_elapsed(&lab_st.sw,boot_ms())%1000;
        }
        int event=lab_input();
        if(event<0)break;
        if(event==TAP_SCREEN){
            if(!boot_on && !power_closing){screen_set(screen_off);previous=-2;continue;}
            event=0;
        }
        if(boot_on){boot_step(first,refused,event);event=0;previous=boot_on?previous:-2;}
        camera_step();
#ifdef LAB_APP
        app_step();
#endif
        // M13: a confirmed wish. Nothing new starts, touches are ignored.
        if(power_closing){
            if(power_step()){leave=power_wish;goto done;}
            previous=-2;
            poll(NULL,0,10);
            continue;
        }
        if(page==PAGE_CONFIRM && t-power_since>POWER_ASK)power_leave();
        if(power_settling())event=0;
        if(event==TAP_HOME && !locked && !stage_until && !child){
            home_tap();
            previous=-2;
            continue;
        }
        if((page || run || auto_pending) && (child || locked || stage_until)){input_reset();lab_render();}
#ifdef LAB_APP
        if(event==TAP_APP_PAGE || event==TAP_APP_START){
            if(!locked && !stage_until && !child)page_event(event);
            previous=-2;
            continue;
        }
#endif
        if((event>=TAP_SETTINGS_OPEN && event<=TAP_POWER_CANCEL) || (event>=TAP_WIFI_OPEN && event<=TAP_PAGE_SPEECH)){
            if(!locked && !stage_until && !child)page_event(event);
            previous=-2;
            continue;
        }
        // On a settings page nothing may record, listen, ask or speak. Only
        // the explicit one-shots leave the page, through run_start().
        if(page && (event==TAP_TRANSCRIBE || event==TAP_ASK_VOICE || event==TAP_LISTEN || event==TAP_READ_ALOUD ||
           (event==TAP_ASK_FACT && home_state()!=HOME_OFFLINE)))event=0;
        // A new turn or listening replaces the result of a finished one-shot.
        if(run && !worker && !lab_voice_listening() && !lab_wake_busy() &&
           (event==TAP_TRANSCRIBE || event==TAP_ASK_VOICE || event==TAP_LISTEN)){run=run_quit=0;lab_run(RUN_NONE);}
        if(event==TAP_TEXT_ONLY || event==TAP_SPEAK || event==TAP_TEACH){
            run_start(event==TAP_TEXT_ONLY?RUN_TEXT:event==TAP_SPEAK?RUN_MIC:RUN_TEACH);
            event=0;
        }
        if(lab_voice_active() && (child || locked || stage_until)){lab_voice_abort();lab_render();}
        // Lock, setup and a program end listening and spoken replies.
        if((lab_wake_on() || lab_wake_busy() || lab_speak_busy()) && (child || locked || stage_until)){
            if(speaking && worker){speak_cancelled=1;finish_job(1);}
            lab_wake_stop();lab_speak_stop();lab_render();
        }
        if(locked)OPENSSL_cleanse(speak_text,sizeof speak_text);
        // M09: lock, setup and a program end a local transcription at once.
        if(local_job && worker && (child || locked || stage_until)){
            request_error="TRANSCRIPTION CANCELLED";user_cancel=1;finish_job(1);
        }
        // STOP wins over audio that completes in this pass: the microphone
        // closes and the buffer is wiped before an upload could start.
        if(event==TAP_LISTEN_STOP){
            lab_wake_stop();
            // STOP on the normal screen ends AUTO: INPUT is ACTIVE again.
            if(!run && auto_on){auto_on=0;lab_input_mode(0);}
            if(local_job && worker){request_error="TRANSCRIPTION CANCELLED";user_cancel=1;finish_job(1);}
        }
        // CANCEL wins even when the next read would complete the utterance.
        if(event==TAP_VOICE_BACK)lab_voice_secondary();
        else if(lab_voice_listening()){
            lab_voice_step();
            if(!lab_voice_listening())start_upload();
        }
        if(lab_wake_on() || lab_wake_busy()){
            if(lab_wake_step())start_upload();
        }
        lab_speak_step();
        if(event==TAP_CANCEL_TRANSCRIPTION && transcribing){request_error="TRANSCRIPTION CANCELLED";user_cancel=1;finish_job(1);}
        if(event==TAP_CANCEL_QUESTION && voice_asking && worker){request_error="QUESTION CANCELLED";user_cancel=1;finish_job(1);}
#ifdef LAB_APP
        if(event==TAP_CANCEL_QUESTION && app_asking && worker){request_error="CANCELLED";user_cancel=1;finish_job(1);}
#endif
        if(event==TAP_SPEECH_STOP){
            if(speaking && worker){speak_cancelled=1;finish_job(1);}
            else lab_speak_stop();
        }
        // Spoken replies need OpenAI. Without intelligence there are no model answers.
        if(event==TAP_REPLIES && intelligence && !worker && !locked && !child)
            lab_wake_set_replies(!lab_wake_replies());
        if((event==TAP_MODE_LOCAL || event==TAP_MODE_OPENAI) && !child && !locked && !worker && !stage_until &&
           !lab_voice_active() && !lab_wake_on() && !lab_wake_busy() && !lab_speak_busy()){
            context_clear();
            OPENSSL_cleanse(speak_text,sizeof speak_text);
            if(event==TAP_MODE_OPENAI){speech_local=0;set_route=ROUTE_OPENAI;}
            // M11: INTELLIGENCE is independent and keeps its value.
            else if(engine_ready()){speech_local=1;set_route=ROUTE_LOCAL;}
            else lab_answer(engine_why());
            lab_speech(speech_local,engine_state());
            lab_render();
        }
        // M10c: switching on is an explicit tap between turns. Switching off
        // ends AUTO, closes the microphone and forgets the conversation.
        if(event==TAP_INTELLIGENCE && !child && !locked && !worker && !stage_until){
            if(intelligence){
                lab_voice_abort();lab_wake_stop();lab_speak_stop();
                speak_pending=0;intelligence=0;
            }else if(!lab_voice_active() && !lab_wake_on() && !lab_wake_busy() && !lab_speak_busy())intelligence=1;
            set_ai=intelligence?AI_OPENAI:AI_OFF;
            context_clear();
            OPENSSL_cleanse(speak_text,sizeof speak_text);
            lab_intelligence(intelligence);
            lab_render();
        }
        if(event>=TAP_SW_START && event<=TAP_SW_RESET && !child && !locked)stopwatch_key(event-TAP_SW_START+SW_START);
        if(event==TAP_LOG_DELETE && !child && !locked && !worker)log_delete();
        if(event==TAP_SW_OPEN && !child && !locked)stopwatch_key(SW_SHOW);
        // AUTO records instructions for the model: it needs INTELLIGENCE.
        if(event==TAP_LISTEN && !intelligence && !child && !locked){
            lab_note("AUTO NEEDS INTELLIGENCE");event=0;
        }
        if(event==TAP_ASK_VOICE && !child && !locked && !worker && !lab_voice_listening() && !lab_wake_on() && !lab_wake_busy()){
            if(!intelligence){offer_stopwatch("INTELLIGENCE OFF / USE KEYS");event=0;}
            else if((speech_local && !local_ready()) || home_state()!=HOME_READY){offer_stopwatch("NEEDS WIFI AND API KEY");event=0;}
        }
        if(event==TAP_LISTEN && !child && !locked && !worker && !lab_voice_active() && !lab_wake_on() && !lab_wake_busy()){
            if((speech_local && !local_ready()) || home_state()!=HOME_READY)lab_answer("LISTENING NEEDS WIFI AND API KEY");
            else{
                if(!auto_on){auto_on=1;lab_input_mode(1);}
                auto_pending=0;
                auto_start();
            }
        }
        if(event==TAP_READ_ALOUD && !speaking && !lab_speak_busy()){
            if(home_state()==HOME_READY)speak_pending=1;
            else lab_speak_wait(-1);
        }
        if(speak_pending && !worker && !child){speak_pending=0;if(locked)lab_speak_wait(-1);else speak_job();}
        if((event==TAP_TRANSCRIBE || event==TAP_ASK_VOICE) && !child && !locked && !worker && !lab_voice_listening() &&
           !lab_wake_on() && !lab_wake_busy()){
            if(speech_local?local_ready():home_state()==HOME_READY){
                turn_fix();
                auto_pending=auto_stored=0;
                lab_voice_begin(event==TAP_ASK_VOICE?2:1);
            }else lab_answer(event==TAP_ASK_VOICE?"ASK BY VOICE NEEDS WIFI AND API KEY":"TRANSCRIPTION NEEDS WIFI AND API KEY");
        }
        if(locked){
            if(retry_at && t>=retry_at){retry_at=0;keypad(1);}
            if(digits[0] && t-last_digit>30000)keypad(1);
            if(event>=10 && event<=22){stt_b_pause();pin_key(event-10);}
            event=0;
        }
        if(event==TAP_ASK_FACT && !child)home_button();
        scan_step();
        join_step();
        run_step(event);
        auto_restore(!boot_on && !notice && !start_waits && !start_due && t>=notice_until);
        if(!page && !run && !child && !locked && !stage_until && !screen_off)auto_step();
        // Copy Parakeet in short steps, never while sound is recorded or played
        // or a program runs. USERDATA is released for that time.
        if(child || lab_voice_listening() || lab_wake_busy() || lab_speak_busy())stt_b_pause();
        else if(stt_state==STT_LOADING)stt_load_step(&stt_a,0);
        else if(stt_c_state==STT_LOADING)stt_load_step(&stt_c,0);
        else stt_b_step();
        if(!boot_on)settings_step();
        if(start_waits && stt_state!=STT_LOADING && stt_c_state!=STT_LOADING){
            start_waits=0;
            start_due=start_model_bad();
        }
        // One after the other: what the start found, then the model. Neither
        // takes the place of an answer that is being read or just came.
        if(notice_until && t<notice_until+8000 && (worker || lab_voice_active() || lab_wake_busy() || lab_speak_busy()))notice_until=t+8000;
        if((notice || (start_due && t>=notice_until)) && !lab_reading() && !boot_on && !child && !locked && !stage_until && !worker && !page && !run &&
           !lab_voice_active() && !lab_wake_busy() && !lab_speak_busy()){
            if(!notice){start_due=0;notice=start_model();}
            if(notice){lab_answer(notice);notice=NULL;notice_until=t+8000;}
        }
        // A failed copy is named once, as soon as nothing else is on screen.
        if(stt_b_notice && !notice && !lab_reading() && !boot_on && t>=notice_until && !child && !locked && !stage_until && !worker && !run && !lab_voice_active() &&
           !lab_wake_busy() && !lab_speak_busy()){stt_b_notice=0;lab_answer(stt_b_why());}
        if(event && channel>=0)send(channel,"TAP\n",4,MSG_DONTWAIT|MSG_NOSIGNAL);
        if((challenge || need) && t>expires)reset();
        shot_step();
        live_step();
        if(usb<0 && t>=retry){usb=lab_serial();retry=t+300;}
        check_wifi();
        if(locked && context_count)context_clear();
        if(locked){log_lock();log_offer=0;}
        if(((transcribing && !local_job) || voice_asking || speaking) && !resident){request_error="WIFI DISCONNECTED";finish_job(1);}
#ifdef LAB_APP
        if(app_asking && worker && !resident){request_error="WIFI DISCONNECTED";finish_job(1);}
        if(app_asking && worker && t>netlimit)request_error="NO ANSWER IN TIME";
#endif
        // Active listening sends its instructions to the model over Wi-Fi,
        // also after a local transcription: no session, no mode.
        if(lab_wake_on() && !worker && (!resident || !device_key[0])){
            lab_wake_stop();lab_answer("WIFI DISCONNECTED / LISTENING OFF");
        }
        if(worker && t>netlimit){
            if(touch_request || transcribing)request_error="NO RESPONSE IN TIME";
            finish_job(1);
        }
        // Wake the loop as soon as the next ALSA period is readable.
        struct pollfd fds[]={{usb,POLLIN,0},{channel,POLLIN,0},{netfd,POLLIN,0},{upload_fd,POLLOUT,0},
                             {lab_wake_fd(),POLLIN,0},{-1,POLLIN,0}};
        // The live picture waits either for its process or for USB.
        if(live_fd>=0 && live_at<live_n)fds[0].events|=POLLOUT;
        else fds[5].fd=live_fd;
        int wait=(stt_b_state==STT_LOADING || stt_state==STT_LOADING || stt_c_state==STT_LOADING) && !lab_wake_busy()?1:30;
#ifdef LAB_APP
        struct pollfd all[6+APP_POLL];
        memcpy(all,fds,sizeof fds);
        wait=app_poll(all+6,wait);
        int ready=poll(all,6+APP_POLL,wait);
        memcpy(fds,all,sizeof fds);
        if(ready<=0)continue;
#else
        if(poll(fds,6,wait)<=0)continue;
#endif
        if(upload_fd>=0 && fds[3].revents)upload_pump();
        if(netfd>=0 && fds[2].revents)network_output();
        if(channel>=0 && fds[1].revents)output();
        if(live_fd>=0 && ((fds[0].revents&POLLOUT) || fds[5].revents))live_pump();
        if(usb>=0 && (fds[0].revents&~POLLOUT)){
            unsigned char buf[8192];
            ssize_t n=read(usb,buf,sizeof buf);
            if(n<=0){close(usb);usb=-1;reset();retry=now()+300;continue;}
            for(int i=0;i<n;i++)if(ingest(buf[i]))goto done;
            OPENSSL_cleanse(buf,n);
        }
    }
done:
    live_end(NULL);
    screen_set(1);                       // PID 1 shows what comes next
    camera_end();
    // A change of the last half second, whatever ends the service. After a
    // confirmed wish it is already on the disk and this writes nothing.
    if(!child)settings_save();
    stt_b_pause();
    log_lock();
    forget_session();
    clear_upload();
    OPENSSL_cleanse(heard_text,sizeof heard_text);
    context_clear();
    OPENSSL_cleanse(transcript_line,sizeof transcript_line);
    OPENSSL_cleanse(speak_text,sizeof speak_text);
    finish_job(1);
    OPENSSL_cleanse(speech,sizeof speech);
    disconnect_wifi();
    stop();
    if(leave==POWER_RECOVERY)usleep(200000);
    return power_exit(leave);
}
