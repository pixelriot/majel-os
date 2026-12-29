#define _start unused_start
#define LAB_RENDERER
static int taps;
#include "init.c"
#undef _start
#include "lab_home_states.h"
#include "lab_power.h"
#include "lab_boot.h"
#include "mirror.h"
static int boot_view;                   // see lab_boot()
#ifdef LAB_AUDIO_MOCK
#undef sys
static long mock(long n,long a,long b,long c);
#define sys(n,a,b,c) mock(n,(long)(a),(long)(b),(long)(c))
#endif
#define LAB_VOICE
#include "../audio/pcm.h"
#include "mic_meter.h"

static int fb;
static long held=-1,last_input;
static int dimmed;
// 2.39: the panel is switched off. Nothing is drawn or shown then, and AUTO does
// not open the microphone again, see lab_wake_step().
static int screen_off,panel_off;       // panel_off: the driver did switch it off
static int pan_shown;         // the driver took the last picture, see lab_logbook()
// The live picture on the computer: who reads along, and the mark in the header.
static struct mirror *mirror;
static int live_on;
void lab_mirror(struct mirror *m){mirror=m;}
static void pan_rows(int from,int to){pan_shown=!screen_off && sys(29,fb-1,0x4606,var)>=0;mirror_end(mirror,from,to);}
static void pan(void){pan_rows(0,2560);}
enum { ANSWER_MAX=400 };
static char answer_text[ANSWER_MAX+1];
static int log_asks;           // 2.30: the answer is the entry DELETE would delete
static int logbook_sent;       // M14: entries go along with this request, see lab_logbook()
static int transcript;
// The recognised question stays visible until its answer is dismissed.
static char asked_text[151];
static int asked_follow,answer_follow;
static long answer_at;
// Last valid live view, kept in RAM while the service runs.
static int view_on,view_metrics=VIEW_ALL,view_color=COLOR_GREEN;
static void view_close(void);
static int pad_count=-1,pad_wait,pad_step;
// M13, all set by the service: a model still loading (percent, -1 none), the
// chosen power action, a refused one from the start, and the times of the
// first picture and of the first moment touches were accepted.
static int loading_percent=-1,power_view,power_closing,pad_refused;
static long start_first=-1,start_ready=-1;
// M09: selection LOCAL (1) or OPENAI (0) and the local model state from the
// service (0 missing, 1 ready, 2 damaged, 3 storage error). capture_local is
// fixed when a recording or listening session starts.
static int speech_local,speech_model,capture_local;
// M11: selected local engine, whether Parakeet is installed, load progress in
// percent, the wanted INPUT and the running one-shot, all set by the service.
static int engine,engine_b,engine_broken,engine_c,engine_percent,auto_on,run_view;
// installed: 0 no Parakeet, 1 complete, 2 files there but unusable. 4 more
// with tinyasr.
void lab_engine(int selected,int installed,int percent){engine=selected;engine_b=(installed&3)==1;engine_broken=(installed&3)==2;engine_c=installed>>2&1;engine_percent=percent;}
// M10c: INTELLIGENCE OFF (0) or OPENAI (1), set by the service.
static int intelligence;
void lab_intelligence(int value){intelligence=value;}
// M10a: copy of the service's composition and stopwatch for drawing only.
// The service owns the state; the renderer never changes it.
#include "lab_tools.h"
static struct lab_state shown;
static char note_text[32];
static long note_until;
int lab_clock_visible(void);
#ifndef WS_CLOCK
// Same clock as the service: CLOCK_BOOTTIME, includes suspend.
static long long ws_clock(void){
    long t[2]={0,0};
    sys(113,7,t,0);
    return t[0]*1000LL+t[1]/1000000;
}
#define WS_CLOCK ws_clock()
#endif
// Time from the end of speech to the local text in tenths of a second, -1 none.
static int local_tenths=-1,local_ask;
void lab_speech(int local,int model){speech_local=local;speech_model=model;}
static void wake_display(void){
    if(dimmed)attr("/sys/class/backlight/panel/brightness","128");
    dimmed=0;
    last_input=millis();
}
// Hardware and simulator start the shell. The original renderer remains
// available for low-level display diagnostics without lab_init().
static int shell_enabled;
static void shell_footer(int shift);
static void shell_clear(void);
static int page_message(const char *text);
#include "lab_voice.h"
#ifdef LAB_APP
#include "lab_app_ui.h"
#include "lab_app_view.h"
#define read_inputs app_inputs          // also movement and release of the finger
#endif

int lab_init(void){
    shell_enabled=1;
    fb=display();
    if(!fb || var[0]!=1440 || var[1]!=2560 || var[6]!=32 || stride!=5760)return -1;
    discover(0);
    if(!keys || configure_usb())return -1;
    return 0;
}
int lab_serial(void){return open_serial("/dev/ttyGS0");}
static int home=HOME_NONE;
void lab_home(int state){home=state;}
enum { LISTEN_Y=760, ASK_Y=1020, TRANSCRIBE_Y=1320 };
static int band_hit(int y0,int x,int y){
    return x>=BUTTON_X && x<BUTTON_X+BUTTON_W && y>=y0 && y<y0+BUTTON_H;
}
static void band(int y,u32 fill,u32 ink_color,const char *label,int arrow){
    rect(BUTTON_X,y,BUTTON_W,BUTTON_H,fill);
    text(180,y+80,8,ink_color,label);
    if(arrow)text(1220,y+80,8,ink_color,">");
}
// Word wrap in rows of at most cols cells. Returns the y below the last row.
static int wrap(int y,int step,int size,u32 color,const char *p,int rows,int cols){
    for(int r=0;*p && r<rows;r++,y+=step){
        char row[40]={0};
        int n=0,space=0;
        while(p[n] && n<cols){if(p[n]==' ')space=n;n++;}
        if(p[n] && p[n]!=' ' && space)n=space;
        for(int j=0;j<n;j++)row[j]=p[j];
        text(104,y,size,color,row);
        p+=n;
        while(*p==' ')p++;
    }
    return y;
}
#include "lab_wake.h"
#include "lab_speak.h"
// LOCAL can run from this home state: no Wi-Fi, key or clock needed.
static int local_on(void){
    return speech_local && speech_model==1 && (home==HOME_EMPTY || home==HOME_OFFLINE ||
        home==HOME_NO_KEY || home==HOME_READY || home==HOME_LOCKED_AI);
}
// Selector at the top of the home screen. Each half names its own state.
enum { SEL_Y=560, SEL_H=170, SEL_W=590, SEL_SPLIT=720 };
static int mode_shown(void){
    return home==HOME_EMPTY || home==HOME_OFFLINE || home==HOME_NO_KEY || home==HOME_READY ||
        home==HOME_THINKING || home==HOME_LOCKED_AI || home==HOME_JOINING;
}
static int sel_hit(int x,int y){
    if(!mode_shown() || y<SEL_Y || y>=SEL_Y+SEL_H || x<120 || x>=1320)return 0;
    return x<SEL_SPLIT?TAP_MODE_LOCAL:TAP_MODE_OPENAI;
}
static void draw_mode(void){
    static const char *const model[STT_STATES]={"NO MODEL","ON THIS DEVICE","MODEL DAMAGED","STORAGE ERROR","LOADING","LOW MEMORY","NOT LOADED","TOO SLOW"};
    const char *cloud=home==HOME_READY || home==HOME_THINKING?"PAID / 1-2 CALLS":home==HOME_OFFLINE?"OFFLINE":
        home==HOME_EMPTY?"NO WIFI SETUP":home==HOME_NO_KEY?"NO API KEY":home==HOME_LOCKED_AI?"AI LOCKED":"CONNECTING";
    int ok=speech_model==1;
    u32 lf=speech_local?accent:dim,lt=speech_local?black:ok?ink:mid;
    u32 rf=speech_local?dim:accent,rt=speech_local?ink:black;
    rect(120,SEL_Y,SEL_W,SEL_H,lf);
    text(150,SEL_Y+30,8,lt,"LOCAL");
    text(150,SEL_Y+110,5,lt,model[speech_model>=0 && speech_model<STT_STATES?speech_model:0]);
    rect(730,SEL_Y,SEL_W,SEL_H,rf);
    text(760,SEL_Y+30,8,rt,"OPENAI");
    text(760,SEL_Y+110,5,rt,cloud);
}
static int mic_ready(void){
    return !answer_text[0] && (home==HOME_EMPTY || home==HOME_OFFLINE || home==HOME_NO_KEY ||
        home==HOME_READY || home==HOME_LOCKED_AI);
}
static void draw_home(void){
    if(home==HOME_NONE)return;
    int busy=voice_phase!=VOICE_IDLE || home==HOME_TRANSCRIBING || home==HOME_ASKING;
    // Active listening keeps the panel of a live view and offers STOP there.
    if(view_on && !busy && wake_mode!=WAKE_OFF && wake_mode!=WAKE_TEACH){
        band(MIC_Y,pixel(0xff4242),black,"STOP LISTENING",0);
        band(BUTTON_Y,dim,ink,"BACK",0);
        return;
    }
    // A live view keeps the panel and adds ASK BY VOICE and BACK.
    if(view_on && !busy && wake_mode==WAKE_OFF){
        int ready=(home==HOME_READY || local_on()) && !answer_text[0];
        band(MIC_Y,ready?accent:dim,ready?black:mid,ready?"ASK BY VOICE":"ASK BY VOICE / OFFLINE",ready);
        band(BUTTON_Y,dim,ink,"BACK",0);
        return;
    }
    rect(0,520,1440,1640,black);
    if(voice_phase!=VOICE_IDLE){draw_voice();return;}
    if(wake_mode!=WAKE_OFF && !busy){draw_wake();return;}
    if(mode_shown())draw_mode();
    else text(120,600,8,accent,home==HOME_TRANSCRIBING?(capture_local?"LOCAL / ON THIS DEVICE":"OPENAI / AUDIO"):
        home==HOME_ASKING?"OPENAI / ANSWER":"COMPUTER READY");
    const char *button=0;
    if(home==HOME_TRANSCRIBING){
        text(120,920,10,ink,"TRANSCRIBING ...");
        text(120,1100,8,mid,cloud_capture==2?(capture_local?"THEN A LOCAL COMMAND":"THEN ASKS THE AI"):"WAITING FOR TEXT");
        text(120,1400,7,mid,capture_local?"NOTHING LEAVES THE DEVICE":"AUDIO MAY ALREADY BE SENT");
        button="CANCEL";
    }else if(home==HOME_ASKING){
        text(120,760,7,mid,asked_follow?"FOLLOW-UP / WITH LAST ANSWERS":"YOU ASKED");
        wrap(860,110,8,ink,asked_text,5,25);
        text(120,1480,7,mid,"WAITING FOR THE ANSWER");
        button="CANCEL";
    }else if(home==HOME_READY || home==HOME_THINKING || local_on()){
        int ready=home==HOME_READY || local_on();
        band(LISTEN_Y,ready?ink:dim,black,lab_wake_trained()?"LISTEN FOR COMPUTER":"TEACH WORD: COMPUTER",ready);
        band(ASK_Y,ready?accent:dim,black,"ASK BY VOICE",ready);
        band(TRANSCRIBE_Y,ready?ink:dim,black,local_on()?"TRANSCRIBE / LOCAL":"TRANSCRIBE / OPENAI",ready);
        button=home==HOME_READY && !speech_local?"ASK COMPUTER":home==HOME_THINKING?"THINKING ...":home==HOME_OFFLINE?"CONNECT WIFI":0;
    }else if(home==HOME_OFFLINE){
        text(120,920,8,mid,"OFFLINE");
        button="CONNECT WIFI";
    }else{
        const char *msg=home==HOME_EMPTY?"TAP WI-FI TO SET UP":home==HOME_JOINING?"CONNECTING ...":
            home==HOME_LOCKED_AI?"AI PROFILE LOCKED":home==HOME_SETUP?"CONFIRM ON DEVICE":"SET UP AI VIA USB";
        text(120,920,8,mid,msg);
    }
    // CANCEL looks the same in every phase: grey, no arrow.
    if(button && (home==HOME_TRANSCRIBING || home==HOME_ASKING))band(BUTTON_Y,dim,ink,button,0);
    else if(button){
        rect(BUTTON_X,BUTTON_Y,BUTTON_W,BUTTON_H,home==HOME_THINKING?mid:accent);
        text(180,1980,8,black,button);
        if(home!=HOME_THINKING)text(1220,1980,8,black,">");
    }
    if(home!=HOME_SETUP && home!=HOME_TRANSCRIBING && home!=HOME_ASKING){
        int ready=mic_ready();
        rect(BUTTON_X,MIC_Y,BUTTON_W,BUTTON_H,ready?ink:dim);
        text(180,MIC_Y+80,8,ready?black:mid,ready?"MIC TEST / NO TEXT":"MIC TEST / BUSY");
        if(ready)text(1220,MIC_Y+80,8,black,">");
    }
}
// 2 asks the AI, 3 starts or repeats a recording, 4 cancels or goes back,
// 1 is any other tap. Fresh voice screens ignore taps to absorb double taps.
static int home_hit(int x,int y){
    if(home==HOME_NONE)return 1;
    int settled=PCM_CLOCK-voice_since>=VOICE_GUARD;
    if(voice_phase==VOICE_LISTENING)return button_hit(x,y)?TAP_VOICE_BACK:TAP_OTHER;
    if(home==HOME_TRANSCRIBING)return button_hit(x,y)?TAP_CANCEL_TRANSCRIPTION:TAP_OTHER;
    if(home==HOME_ASKING)return button_hit(x,y)?TAP_CANCEL_QUESTION:TAP_OTHER;
    if(wake_mode==WAKE_TEACH)return button_hit(x,y)?TAP_LISTEN_STOP:TAP_OTHER;
    if(wake_mode!=WAKE_OFF){
        if(view_on){
            if(button_hit(x,y)){view_close();return TAP_OTHER;}
            return mic_hit(x,y)?TAP_LISTEN_STOP:TAP_OTHER;
        }
        if(button_hit(x,y))return TAP_LISTEN_STOP;
        if(!settled)return TAP_OTHER;
        return band_hit(ASK_Y,x,y) && !capture_local?TAP_REPLIES:band_hit(TRANSCRIBE_Y,x,y)?TAP_TEACH:TAP_OTHER;
    }
    if(!settled)return TAP_OTHER;
    if(voice_phase==VOICE_IDLE && !view_on && sel_hit(x,y))return sel_hit(x,y);
    if(voice_phase==VOICE_RESULT)return mic_hit(x,y)?(cloud_capture==2?TAP_ASK_VOICE:cloud_capture?TAP_TRANSCRIBE:TAP_SPEAK):
        button_hit(x,y)?TAP_VOICE_BACK:TAP_OTHER;
    int ready=(home==HOME_READY || local_on()) && !answer_text[0];
    if(view_on){
        if(button_hit(x,y)){view_close();return TAP_OTHER;}
        return ready && mic_hit(x,y)?TAP_ASK_VOICE:TAP_OTHER;
    }
    if(ready && band_hit(LISTEN_Y,x,y))return TAP_LISTEN;
    if(ready && band_hit(ASK_Y,x,y))return TAP_ASK_VOICE;
    if(ready && band_hit(TRANSCRIBE_Y,x,y))return TAP_TRANSCRIBE;
    if(button_hit(x,y) && (!speech_local || home==HOME_OFFLINE))return TAP_ASK_FACT;
    return mic_ready() && mic_hit(x,y)?TAP_SPEAK:TAP_OTHER;
}
void lab_pad(int count,int wait,int step){
    pad_step=step;
    pad_count=count;pad_wait=wait;
    if(count<0)pad_refused=0;
    wake_display();
}
static int pad_hit(int x,int y){
    if(x>=120 && x<1320 && y>=2220 && y<2470)return 22;
    if(x<120 || x>=1320 || y<760 || y>=2120)return 0;
    x-=120;y-=760;
    if(x%400>=380 || y%340>=320)return 0;
    return 10+y/340*3+x/400;
}
static void draw_pad(void){
    static const char *names[]={"1","2","3","4","5","6","7","8","9","DEL","0","OK"};
    rect(0,0,1440,2560,black);
    text(120,130,16,accent,"MAJEL OS");
    static const char *labels[]={"PIN ONE LAST TIME","OLD PIN ONCE"};
    int legacy=pad_step==1;
    if(pad_refused)text(120,470,6,accent,pad_refused==POWER_OFF?"POWER OFF FAILED":"RESTART FAILED");
    int ready=legacy?pad_count>=8:pad_count==4;
    text(120,350,10,ink,pad_wait?"TRY AGAIN SOON":labels[pad_step]);
    for(int i=0;i<(legacy?12:4);i++)
        rect(120+(legacy?100:300)*i,550,legacy?78:278,i<pad_count?56:8,i<pad_count?accent:ink);
    for(int i=0;i<12;i++){
        int x=120+400*(i%3),y=760+340*(i/3);
        rect(x,y,380,320,i==11 && ready?accent:pixel(0x192934));
        text(x+190-36*length(names[i]),y+118,12,i==11 && ready?black:ink,names[i]);
    }
    text(275,2300,9,accent,"CONTINUE OFFLINE");
}
// Clear the answer screen and its question.
static void answer_dismiss(void){
    answer_text[0]=0;answer_follow=0;
    for(usize i=0;i<sizeof asked_text;i++)((volatile char*)asked_text)[i]=0;
}
#include "lab_shell.h"
void lab_shell_reset(void){
    shell_clear();
    shell_since=PCM_CLOCK;
    voice_since=shell_since-VOICE_GUARD;
    wake_display();
    lab_render();
}
void lab_online(int value){online=value;}
void lab_wifi_meta(int error,int have){wifi_err=error;wifi_have=have;}
void lab_wifi_name(const char *name){
    int i=0;
    if(name)while(name[i] && i<32){wifi_label[i]=name[i];i++;}
    while(i<33)wifi_label[i++]=0;
}
// A picture from the camera: only its own area, so the page around it does not flicker.
void lab_camera_view(const unsigned char *gray){
    if(prefs!=PAGE_SCAN || power_closing || boot_view || pad_count>=0)return;
    wake_display();
    scan_picture(gray);
    pan();
}
// The code was read: the frame closes for a moment before the page ends.
void lab_scan_found(void){
    if(prefs!=PAGE_SCAN || power_closing || boot_view || pad_count>=0)return;
    scan_hit();
    pan();
}
// The picture as it is on the display, plain RGB. The service draws and copies on the
// same thread, so it is never half drawn. 64 bytes at a time: this memory is uncached.
void lab_shot_rows(unsigned *to,int first,int last){
#ifdef __aarch64__
    const unsigned char *from=mem+(usize)first*1440*4;
    unsigned *at=to;
    for(int n=(last-first)*1440*4;n>0;n-=64)
        __asm__ volatile("ldnp q0, q1, [%0]\n\tldnp q2, q3, [%0, #32]\n\t"
                         "stp q0, q1, [%1], #32\n\tstp q2, q3, [%1], #32\n\tadd %0, %0, #64"
                         :"+r"(from),"+r"(at)::"v0","v1","v2","v3","memory");
#else
    for(int i=0;i<1440*(last-first);i++)to[i]=((unsigned*)mem)[1440*first+i];
#endif
}
// As the display has it. Colours of a picture that was read this way:
unsigned lab_shot_color(unsigned value){return physical_rgb(value);}
void lab_shot(unsigned *to){
    lab_shot_rows(to,0,2560);
    for(int i=0;i<1440*2560;i++)to[i]=physical_rgb(to[i]);
}
void lab_live(int on){live_on=on;scan_drawn=0;lab_render();}
void lab_scan_hint(const char *value){
    int i=0;
    while(value[i] && i<32){scan_hint[i]=value[i];i++;}
    scan_hint[i]=0;scan_drawn=0;
    lab_render();
}
// M13: the picture of PID 1 goes on over the whole display while the service
// starts and copies the models. 1 powering up, 2 online, 0 keypad or desktop.
static long boot_from;                 // without a time from PID 1
void lab_boot(int on){if(on && !boot_view)boot_from=PCM_CLOCK;boot_view=on;lab_render();}
// The framebuffer is on screen while it is drawn. Clearing it for each picture
// could flicker and slow the copy down, so only the first one of a phase does.
static int boot_drawn;
static void boot_over(void *unused,int x,int y,int w,int h,uint32_t rgb){
    if(w<1440 || h<2560)boot_rect(unused,x,y,w,h,rgb);
}
static void boot_draw(void){
    const warpcore_canvas over={1440,2560,0,boot_over};
    long elapsed=PCM_CLOCK-(start_first<0?boot_from:start_first);
    int phase=boot_view==2?WARP_ONLINE:WARP_POWERING;
    if(elapsed<0)elapsed=0;
    if(boot_drawn==boot_view)warpcore_draw(&over,elapsed,phase);
    else boot_frame(elapsed,phase);
    boot_drawn=boot_view;
}
void lab_loading(int percent){loading_percent=percent;}
void lab_start_info(long first,long ready,int failed){
    start_first=first;start_ready=ready;pad_refused=failed;
}
// The wish on the page of its own (closing 0) or while everything ends (1).
void lab_power(int wish,int closing){power_view=wish;power_closing=closing;wake_display();}
void lab_input_mode(int value){auto_on=value;lab_render();}
// M11: the service shows, changes and closes the settings pages. It closed
// the microphone before it calls this with a page.
void lab_page(int page){
    if(voice_phase==VOICE_RESULT)voice_enter(VOICE_IDLE);
    prefs=page;path_told=-1;page_text[0]=0;note_text[0]=0;scan_hint[0]=0;scan_drawn=0;
    shell_since=PCM_CLOCK;
    wake_display();
    lab_render();
}
// The own view of TEXT ONLY, MIC TEST or teaching again. It is drawn before
// the service opens the microphone. 0 removes the view and its result.
void lab_run(int kind){
    run_view=kind;
    if(voice_phase==VOICE_RESULT)voice_enter(VOICE_IDLE);
    answer_dismiss();transcript=0;local_tenths=-1;
    shell_since=PCM_CLOCK;
    wake_display();
    lab_render();
}
static long phase_frame,symbol_frame;
// The first tap on a dimmed display only wakes it, so a stray tap never
// starts a recording or a paid request. Stopping is the exception: STOP
// LISTENING, where it is drawn, and any tap while a reply is spoken.
static int asleep_hit(int x,int y){
    if(answer_text[0] && speak_phase!=SPEAK_IDLE)return TAP_SPEECH_STOP;
    if(wake_mode==WAKE_OFF || voice_phase!=VOICE_IDLE || home==HOME_TRANSCRIBING || home==HOME_ASKING)return 0;
    if(answer_text[0]){
        if(!answer_follow || !button_hit(x,y))return 0;
        answer_dismiss();voice_since=PCM_CLOCK;lab_render();
        return TAP_LISTEN_STOP;
    }
    if(view_on && wake_mode!=WAKE_TEACH)return mic_hit(x,y)?TAP_LISTEN_STOP:0;
    return button_hit(x,y)?TAP_LISTEN_STOP:0;
}
// The power key. FBIOBLANK is what the start uses to light the panel. The current
// picture is drawn before the light comes back and shown after the panel is on.
// Returns 0 when the panel stays dark: then everything here stays OFF too. A
// panel that never went dark, see below, shows the picture again in any case.
int lab_screen(int on){
    if(on==!screen_off)return 1;
    if(!on){
        // A driver that refuses still leaves a black picture, dark on this panel.
        panel_off=sys(29,fb-1,0x4611,4)>=0;
        if(!panel_off){rect(0,0,1440,2560,black);pan();}
        screen_off=1;
        return 1;
    }
    if(sys(29,fb-1,0x4611,0)<0 && panel_off)return 0;
    screen_off=panel_off=scan_drawn=0;
    lab_render();
    dimmed=1;wake_display();
    return 1;
}
// M14: entries of the logbook go along with the request that is about to be
// sent. Returns 1 only when the footer on the display says so: the driver took
// the very picture drawn here. Otherwise the hint is withdrawn.
int lab_logbook(int on){
    logbook_sent=on;
    if(!on)return 0;
    pan_shown=0;
    if(!screen_off && !prefs && pad_count<0 && !boot_view && !power_closing && footer_now().hint==entries_hint){
        wake_display();lab_render();
    }
    return logbook_sent=pan_shown;
}
int lab_input(void){
    read_inputs();
    long now=millis();
    if(vol_up && vol_down){
        if(held<0)held=now;
        if(now-held>=2000)return -1;
    }else held=-1;
    if(power_key){
        power_key=0;
        // Nearly dark after a minute: the key brings the light back first.
        if(dimmed && !screen_off){wake_display();return 0;}
        taps=0;
        return TAP_SCREEN;
    }
    if(screen_off){taps=0;return 0;}
    // Anywhere on the start picture, before keypad and desktop look at it.
    if(taps && boot_view){taps=0;wake_display();return TAP_OTHER;}
    if(taps && pad_count>=0){
        int asleep=dimmed;
        taps=0;wake_display();
        return asleep?0:pad_hit(px,py);
    }
    if(shell_enabled && pad_count<0 && home!=HOME_NONE){
        if(taps){
            int asleep=dimmed;
            taps=0;wake_display();
            return shell_tap(px,py,asleep);
        }
        if((lab_speak_busy() || home==HOME_TRANSCRIBING || home==HOME_ASKING) && now>=phase_frame){
            phase_frame=now+100;
            shell_footer(0);pan_rows(AUDIO_Y,2560);
        }
        // The arcs of the Wi-Fi symbol while connecting.
        if(home==HOME_JOINING && now>=symbol_frame && !boot_view && !power_closing){
            symbol_frame=now+300;
            wifi_symbol();pan_rows(0,TOP_RAIL);
        }
    }
    if(taps && !dimmed && answer_text[0]){
        taps=0;
        // While a reply is prepared or spoken, any tap only stops it.
        if(speak_phase!=SPEAK_IDLE){wake_display();return TAP_SPEECH_STOP;}
        // ASK FOLLOW-UP below a spoken answer records the next question at
        // once. READ ALOUD keeps the answer. Any other tap returns. A tap
        // right after the answer appeared does nothing, so a late tap never
        // starts a recording or a paid request by accident.
        int listening=wake_mode!=WAKE_OFF;
        int read=answer_follow && home==HOME_READY && speak_result==SPEAK_OK && speak_hit(px,py);
        int follow=!listening && answer_follow && home==HOME_READY && button_hit(px,py);
        // STOP LISTENING is drawn only below a spoken answer.
        int quit=listening && answer_follow && button_hit(px,py);
        if((follow || read) && PCM_CLOCK-answer_at<VOICE_GUARD)return 0;
        if(read){wake_display();return TAP_READ_ALOUD;}
        answer_dismiss();
        if(!follow)voice_since=PCM_CLOCK;
        wake_display();lab_render();
        return follow?TAP_ASK_VOICE:quit?TAP_LISTEN_STOP:0;
    }
    if(taps || vol_up || vol_down){
        int asleep=dimmed;
        wake_display();
        if(taps){taps=0;return asleep?asleep_hit(px,py):home_hit(px,py);}
    }
    if(!dimmed && now-last_input>60000){
        attr("/sys/class/backlight/panel/brightness","4");
        dimmed=1;
    }
    return 0;
}
void lab_idle(void){
    if(shell_enabled)shell_clear();
    answer_text[0]=0;
    view_on=0;
    wake_display();
    command("CLEAR");
    command("TITLE MAJEL OS");
    command("COLOR CYAN");
    command("TEXT COMPUTER READY");
    command("TEXT READY / USB");
    command("SHOW");
}
static int wifi_status;
static long visible_until;
void lab_network_status(int status){
    if(status==1)answer_text[0]=0;
    wifi_status=status;
    visible_until=millis()+8000;
    wake_display();
}
void lab_render(void){
    if(screen_off)return;
    if(power_closing || boot_view){
        scan_drawn=0;mirror_begin(mirror);
        if(power_closing)power_closing_page();
        else boot_draw();
        pan();
        return;
    }
    boot_drawn=0;
    sample();
    if(shell_enabled && home!=HOME_NONE && pad_count<0){
        if(prefs==PAGE_SCAN && scan_drawn)return;
        mirror_begin(mirror);
        shell_draw();
        scan_drawn=prefs==PAGE_SCAN;
        pan();
        return;
    }
    mirror_begin(mirror);
    render(0,1,0);
    draw_home();
    if(live_on)text(620,30,6,amber(),"LIVE");
    if(answer_text[0]){
        rect(0,300,1440,1840,black);
        text(120,375,14,ink,transcript?"TRANSCRIPT":"COMPUTER");
        // M09: a local text names its origin and time from end of speech.
        if(transcript && local_tenths>=0){
            int end=text(120,500,6,mid,"LOCAL / ");
            end=seconds(end,500,6,mid,local_tenths);
            if(local_ask)text(end,500,6,mid," / NO LOCAL COMMAND");
        }
        int y=600;
        // Question in small grey rows above the answer.
        if(asked_text[0])y=wrap(560,80,7,mid,asked_text,3,28)+60;
        if(answer_follow){
            int ready=home==HOME_READY;
            wrap(y,136,8,ink,answer_text,(1700-y)/136+1,25);
            draw_speak_button(ready);
            if(speak_phase!=SPEAK_IDLE)text(120,1810,7,mid,"TAP ANYWHERE TO STOP");
            else if(wake_mode!=WAKE_OFF){
                text(120,1810,7,mid,"SAY COMPUTER OR TAP TO RETURN");
                band(BUTTON_Y,pixel(0xff4242),black,"STOP LISTENING",0);
            }else{
                text(120,1810,7,mid,"OR TAP ANYWHERE TO RETURN");
                band(BUTTON_Y,ready?accent:dim,ready?black:mid,"ASK FOLLOW-UP",ready);
            }
        }else{
            wrap(y,136,8,ink,answer_text,(1820-y)/136+1,25);
            text(120,1980,8,accent,"TAP TO RETURN");
        }
    }
    if(wifi_status==1 || wifi_status==4 || millis()<visible_until){
        rect(850,120,520,120,black);
        text(850,144,8,wifi_status==3?pixel(0xff4242):accent,
             wifi_status==1?"WIFI ...":wifi_status==2?"WIFI OK":wifi_status==4?"WIFI ON":wifi_status?"WIFI FAIL":"WIFI OFF");
    }
    if(pad_count>=0)draw_pad();
    else draw_wake_chip();
    pan();
}
int lab_row(char *line){
    if(equal(line,"CLEAR")){command(line);return 0;}
    if(!editing)return -1;
    if(equal(line,"SHOW")){
        if(!draft->title[0] || !draft->used)return -1;
        wake_display();command(line);return 1;
    }
    return add_row(line)?0:-1;
}

static void show_message(const char *value,int is_transcript,int follow){
    // M11: only the service leaves a settings page. A status appears on it.
    if(page_message(value))return;
    transcript=is_transcript;log_asks=0;
    if(speak_phase==SPEAK_IDLE)speak_result=SPEAK_OK;
    answer_follow=follow;
    answer_at=PCM_CLOCK;
    int i=0;
    while(value[i] && i<ANSWER_MAX){answer_text[i]=value[i];i++;}
    answer_text[i]=0;
    wake_display();
    lab_render();
}

static void keep_question(const char *value){
    int i=0;
    while(value && value[i] && i<150){asked_text[i]=value[i];i++;}
    asked_text[i]=0;
}
// An answer or a transcript is being read. A status is not.
int lab_reading(void){return answer_text[0] && (answer_follow || transcript);}
void lab_answer(const char *value){show_message(value,0,0);}
void lab_transcript(const char *value){local_tenths=-1;keep_question(0);show_message(value,1,0);}
// M09: local text. ask: it was meant as a command but none matched.
void lab_local_text(const char *value,int tenths,int ask){
    local_tenths=tenths<0?0:tenths;local_ask=ask;
    keep_question(0);show_message(value,1,0);
}
// The question while the model answers, then question and answer together.
// follow: earlier turns were sent along as context.
void lab_asking(const char *question,int follow){keep_question(question);asked_follow=follow;answer_text[0]=0;wake_display();lab_render();}
int lab_view_state(void){return view_on?view_metrics|view_color<<4:-1;}
void lab_qa(const char *value){show_message(value,0,1);}
void lab_log_ask(const char *value){show_message(value,0,1);log_asks=1;lab_render();}
// M10a: show the composition the service passes. Clears an answer or a
// status so the composition is visible; a hidden stopwatch keeps running.
void lab_workspace(const struct lab_state *state,long long now){
    (void)now;
    shown=*state;
    transcript=0;
    answer_dismiss();
    wake_display();
    lab_render();
}
// Short English note in the footer for four seconds. The composition stays.
void lab_note(const char *value){
    int i=0;
    while(value[i] && i<(int)sizeof note_text-1){note_text[i]=value[i];i++;}
    note_text[i]=0;
    note_until=PCM_CLOCK+4000;
    wake_display();
    lab_render();
}
// Only fixed panel rows built from validated enums. Returns 0 and keeps the
// last valid view when the request does not fit.
int lab_view(int metrics,int color){
    if(home==HOME_NONE || metrics<0 || metrics>VIEW_ALL || color<COLOR_KEEP || color>=COLOR_COUNT)return 0;
    static const char *const names[]={"GREEN","ORANGE","RED","BLUE","YELLOW","CYAN","PURPLE","PINK","WHITE"};
    int m=metrics?metrics:view_metrics,c=color==COLOR_KEEP?view_color:color;
    char line[32];
    const char *title=m==VIEW_RAM?"RAM":m==VIEW_CPU?"CPU":m==VIEW_BAT?"BATTERY":"SYSTEM";
    const char *rows[]={
        m&VIEW_CPU?(m==VIEW_CPU?"GRAPH CPU CPU":"BAR CPU CPU"):0,
        m&VIEW_RAM?"BAR RAM RAM":0,
        m&VIEW_BAT?"BAR BATTERY BAT":0
    };
    char clear[]="CLEAR",show[]="SHOW";
    command(clear);
    for(int i=0;i<2;i++){
        const char *a=i?"COLOR ":"TITLE ",*b=i?names[c]:title;
        int n=0;
        while(*a)line[n++]=*a++;
        while(*b)line[n++]=*b++;
        line[n]=0;
        if(!add_row(line)){editing=0;lab_idle();return 0;}
    }
    for(int i=0;i<3;i++){
        if(!rows[i])continue;
        int n=0;
        for(const char *p=rows[i];*p;p++)line[n++]=*p;
        line[n]=0;
        if(!add_row(line)){editing=0;lab_idle();return 0;}
    }
    command(show);
    if(!remote || !equal(visible->title,title)){lab_idle();return 0;}
    prefs=0;view_metrics=m;view_color=c;view_on=1;
    answer_text[0]=0;
    wake_display();
    lab_render();
    return 1;
}
static void view_close(void){
    lab_idle();
    lab_render();
}
