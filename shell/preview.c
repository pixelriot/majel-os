// Browser simulator. Real MAJEL renderer and hit tests, simulated audio and sensors.
// M10: the same stopwatch and composition state machine as the service
// (boot/lab_tools.h) with fixed simulated tool calls. No network, no
// microphone, no key.
static long clock_ms=10000;
static long confirm_at;
#define PCM_CLOCK clock_ms
#define WS_CLOCK clock_ms
#include "../boot/lab_display.c"
static u32 screen[1440*2560];
static int phase,elapsed,next,trained,mic_opens,loading;
static int slow;                // demo 10: a transcription that takes seconds
#define mode auto_on
static struct lab_state sim;
static const char *pending;     // fixed record of the simulated model call
enum { IDLE, LEARN, WAITING, WAKE, SPEAK_NOW, RECORD, CONVERT, THINK, TTS, PLAY, RESULT, ERROR };
// Outcome of the next simulated turn.
enum { NEXT_CALL, NEXT_TEXT, NEXT_SILENCE, NEXT_DICTATION, NEXT_LEVEL };
static void change(int p){phase=p;elapsed=0;}
// M11: as in the service INPUT (auto_on) is a wish and the settings keep the
// simulated microphone closed. begin() is the return to the normal screen.
static int mic_open(void){return phase==LEARN || phase==WAITING || phase==WAKE || phase==SPEAK_NOW || phase==RECORD;}
static void begin(void){
    voice_phase=VOICE_IDLE;answer_dismiss();speak_phase=SPEAK_IDLE;
    int listen=mode && intelligence && online && !prefs && !run_view && !(speech_local && loading);
    wake_mode=!listen?WAKE_OFF:trained<3?WAKE_TEACH:WAKE_LISTEN;wake_note=NOTE_NONE;
    if(wake_mode==WAKE_TEACH)trained=kws_words.count=0;
    home=online?HOME_READY:HOME_OFFLINE;
    capture_local=speech_local;cloud_capture=next==NEXT_DICTATION?1:2;
    if(listen)mic_opens++;
    change(!listen?IDLE:wake_mode==WAKE_TEACH?LEARN:WAITING);
}
// A page of the settings: everything stops first, then it appears.
static void page(int to){
    lab_page(to);
    begin();
}
static void run_end(void){
    int back=run_view==RUN_TEACH?PAGE_SPEECH:PAGE_TESTS;
    lab_run(RUN_NONE);
    page(back);
}
static void engine_show(void){
    int state=!engine || !loading?STT_READY:STT_LOADING;
    lab_speech(speech_local,state);
    lab_engine(engine,1,state==STT_READY?100:100-loading/30);
}
// The one handler, as in the service: run once, show, or note.
static void apply(const char *record){
    struct tool_call c;
    int ok=tool_record_parse(record,&c);
    const char *note=ok && tool_asks(&c,&sim)?0:ok?tool_run(&c,&sim,clock_ms):"INVALID ANSWER";
    lab_workspace(&sim,clock_ms);
    if(note)lab_note(note);
}
static void key(int action){
    struct tool_call c;
    tool_init(&c,TOOL_STOPWATCH);c.action=action;sim.ask_reset=0;
    const char *note=tool_run(&c,&sim,clock_ms);
    lab_workspace(&sim,clock_ms);
    if(note)lab_note(note);
}
static void offer(const char *note){
    ws_show_watch(&sim.ws);
    lab_workspace(&sim,clock_ms);
    lab_note(note);
}
void setup(void){
    mem=(unsigned char*)screen;stride=5760;swap_rb=1;shell_enabled=1;
    online=1;bat=84;cpu=31;ram=62;
    ws_clear(&sim.ws);
    // M12: an installed Parakeet is selected at start and loads by itself.
    engine=ENGINE_PARAKEET;loading=3000;
    engine_show();
    speech_local=1;
    // As in the service: INTELLIGENCE starts OFF with a local model.
    lab_intelligence(0);
    begin();
}
static void result(void){
    begin();
    if(next==NEXT_SILENCE){lab_answer("NO SPEECH RECOGNIZED");change(ERROR);return;}
    if(next==NEXT_DICTATION)lab_local_text("GR\xdc\xdf" "E AUS K\xd6LN. HEUTE IST DAS WETTER SCH\xd6N.",14,0);
    else if(next==NEXT_CALL)apply(pending);
    else{
        keep_question("WHY IS THE SKY BLUE?");
        lab_qa("AIR SCATTERS BLUE LIGHT MORE STRONGLY THAN RED LIGHT.");
        // SPOKEN only for a real text answer.
        if(wake_replies){speak_phase=SPEAK_WAIT;if(mode)wake_mode=WAKE_HOLD;change(TTS);return;}
    }
    change(RESULT);
}
static void record(void){
    answer_dismiss();
    capture_local=speech_local;
    cloud_capture=next==NEXT_DICTATION?1:2;
    if(!mode)mic_opens++;
    if(mode && !run_view){wake_note=NOTE_HEARD;listener.cmd_loud=0;change(WAKE);}
    else{cap.start=clock_ms;voice_phase=VOICE_LISTENING;cap.detector.speaking=0;change(SPEAK_NOW);}
}
// Demos: 10 as 4 with a slow transcription, 2 no speech, 3 Wi-Fi on/off, 4 "Computer, show me the RAM" (LOCAL +
// OPENAI, AUTO), 5 spoken answer (OPENAI), 6 to 9 the M10 stopwatch demo.
void demo(int which){
    static const char *const calls[]={"stopwatch start","display stopwatch,battery balanced keep",
        "display stopwatch focus_first keep","stopwatch show"};
    if(run_view)lab_run(RUN_NONE);
    if(prefs)lab_page(PAGE_NONE);
    if(which==3){online=!online;begin();return;}
    slow=which==10;
    if(slow)which=4;
    next=which==2?NEXT_SILENCE:which==5?NEXT_TEXT:NEXT_CALL;
    if(which==4){pending="display ram balanced cyan";lab_intelligence(1);speech_local=1;mode=1;trained=3;kws_words.count=3;begin();}
    else if(which==5){lab_intelligence(1);speech_local=0;online=1;wake_replies=1;mode=1;trained=3;kws_words.count=3;begin();}
    else if(which>=6 && which<=9){pending=calls[which-6];lab_intelligence(1);wake_replies=0;mode=0;begin();}
    else begin();
    record();
}
static int wifi_from;
int tap(int x,int y){
    int e=shell_tap(x,y,0);
    switch(e){
    case TAP_HOME:
        shell_clear();begin();
        ws_clear(&sim.ws);lab_workspace(&sim,clock_ms);
        break;
    case TAP_MODE_LOCAL:case TAP_MODE_OPENAI:
        speech_local=e==TAP_MODE_LOCAL;
        break;                          // INTELLIGENCE stays as it is
    case TAP_ENGINE:
        engine=!engine;loading=engine?3000:0;engine_show();
        break;
    case TAP_SETTINGS_OPEN:
        if(run_view)run_end();
        else page(PAGE_MAIN);
        break;
    case TAP_SETTINGS_CLOSE:page(PAGE_NONE);break;
    case TAP_PAGE_SPEECH:page(PAGE_SPEECH);break;
    case TAP_PAGE_TESTS:page(PAGE_TESTS);break;
    case TAP_PAGE_HARDWARE:page(PAGE_HARDWARE);break;
    case TAP_PAGE_BACK:page(prefs==PAGE_WIFI?wifi_from:prefs==PAGE_SCAN?PAGE_WIFI:prefs==PAGE_HARDWARE?PAGE_TESTS:prefs==PAGE_TESTS?PAGE_SPEECH:prefs==PAGE_CONFIRM?PAGE_POWER:PAGE_MAIN);break;
    case TAP_WIFI_OPEN:case TAP_PAGE_WIFI:
        wifi_from=e==TAP_WIFI_OPEN?PAGE_NONE:PAGE_MAIN;
        lab_wifi_meta(0,1);lab_wifi_name(online?"DEMO NETWORK":"");
        page(PAGE_WIFI);break;
    case TAP_WIFI_SCAN:page(PAGE_SCAN);break;   // no camera in the browser
    case TAP_WIFI_UNLOCK:online=1;page(PAGE_NONE);break;
    case TAP_PAGE_POWER:page(PAGE_POWER);break;
    case TAP_POWER_RESTART:case TAP_POWER_OFF:case TAP_POWER_RECOVERY:
        confirm_at=clock_ms;
        lab_power(e-TAP_POWER_RESTART+POWER_RESTART,0);page(PAGE_CONFIRM);break;
    case TAP_POWER_CANCEL:page(PAGE_MAIN);break;
    case TAP_POWER_CONFIRM:
        if(clock_ms-confirm_at>=500){
            page(PAGE_MAIN);
            lab_answer("PREVIEW ONLY / NO POWER ACTION");
        }
        break;
    case TAP_INPUT:lab_input_mode(!auto_on);break;
    case TAP_RUN_DONE:run_end();break;
    case TAP_INTELLIGENCE:
        lab_intelligence(!intelligence);
        break;
    case TAP_REPLIES:wake_replies=!wake_replies;break;
    case TAP_LISTEN:mode=1;begin();break;
    case TAP_TEACH:
        page(PAGE_NONE);lab_run(RUN_TEACH);
        trained=kws_words.count=0;wake_mode=WAKE_TEACH;mic_opens++;change(LEARN);
        break;
    case TAP_LISTEN_STOP:
        if(run_view){run_end();break;}
        mode=0;begin();break;
    case TAP_READ_ALOUD:speak_phase=SPEAK_WAIT;if(mode)wake_mode=WAKE_HOLD;change(TTS);break;
    case TAP_SPEECH_STOP:speak_phase=SPEAK_IDLE;wake_mode=mode?WAKE_LISTEN:WAKE_OFF;change(RESULT);break;
    case TAP_ASK_FACT:online=1;begin();break;
    case TAP_SPEAK:case TAP_TEXT_ONLY:
        page(PAGE_NONE);lab_run(e==TAP_SPEAK?RUN_MIC:RUN_TEXT);
        next=e==TAP_SPEAK?NEXT_LEVEL:NEXT_DICTATION;record();
        if(e==TAP_SPEAK)cloud_capture=0;
        break;
    case TAP_ASK_VOICE:
        if(!intelligence){offer("INTELLIGENCE OFF / USE KEYS");break;}
        next=NEXT_TEXT;record();break;
    case TAP_SW_START:case TAP_SW_PAUSE:case TAP_SW_RESUME:case TAP_SW_RESET:key(e-TAP_SW_START+SW_START);break;
    case TAP_SW_OPEN:key(SW_SHOW);break;
    case TAP_CANCEL_TRANSCRIPTION:case TAP_CANCEL_QUESTION:case TAP_VOICE_BACK:
        if(run_view)run_end();
        else begin();
        break;
    }
    return e;
}
int tick(int ms){
    clock_ms+=ms;elapsed+=ms;
    if(prefs==PAGE_CONFIRM && clock_ms-confirm_at>30000)page(PAGE_MAIN);
    if(loading && (loading-=ms)<=0){loading=0;engine_show();if(mode && phase==IDLE && !prefs && !run_view && !answer_text[0])begin();}
    else if(loading)engine_show();
    if(phase==LEARN && elapsed>=1200){
        kws_words.count=++trained;elapsed=0;
        if(trained>=3 && run_view){run_end();lab_note("WORD LEARNED");}
        else if(trained>=3){begin();wake_note=NOTE_LEARNED;}
    }else if((phase==WAKE || phase==SPEAK_NOW) && elapsed>=1100){
        cap.detector.speaking=1;listener.cmd_loud=15;change(RECORD);
    }else if(phase==RECORD && elapsed>=2000){
        voice_phase=VOICE_IDLE;
        if(!cloud_capture){voice_phase=VOICE_RESULT;voice_result=VOICE_SPEECH;voice_tenths=20;voice_peak=12560;change(RESULT);}
        else{home=HOME_TRANSCRIBING;handoff.ended=clock_ms;if(mode && !run_view)wake_mode=WAKE_HOLD;change(CONVERT);}
    }else if(phase==CONVERT && elapsed>=(slow?6000:1400)){
        if(intelligence && cloud_capture==2 && next!=NEXT_SILENCE){
            home=HOME_ASKING;
            keep_question(next==NEXT_TEXT?"WHY IS THE SKY BLUE?":"COMPUTER, SHOW IT");
            change(THINK);
        }else result();
    }else if(phase==THINK && elapsed>=1500)result();
    else if(phase==TTS && elapsed>=1100){speak_phase=SPEAK_PLAY;change(PLAY);}
    else if(phase==PLAY && elapsed>=3000){speak_phase=SPEAK_IDLE;wake_mode=mode?WAKE_LISTEN:WAKE_OFF;change(RESULT);}
    if(phase==RECORD || phase==WAKE)listener.frame=listener.wake_end+(elapsed+(phase==RECORD?1100:0))/10;
    if(ms){
        int a=elapsed/70%18;
        int level=(phase==RECORD || phase==LEARN)?(a<10?1<<((a*7)%10):a):0;
        cap.detector.peak=level;listener.level=level/8.0f;
        for(int i=0;i<BARS_N-1;i++)history_levels[i]=history_levels[i+1];
        history_levels[BARS_N-1]=level?1+a%7:0;
        if(phase==PLAY){
            speak_samples=2000;play.next=1536;
            for(int i=0;i<BARS_N;i++)speak_pcm[55*i]=(short)(1<<(6+(i*9+a)%9));
        }
    }
    cpu=31;ram=62;bat=84;
    shell_draw();
    return (int)screen;
}
int stage_id(void){return phase;}
// M11: how often the simulated microphone opened, and whether it is open.
int mics(void){return mic_opens<<1|mic_open();}
int settings(void){return prefs|run_view<<4|auto_on<<8|intelligence<<9|speech_local<<10|engine<<11;}
// M10 simulator check: the stopwatch state the renderer shows.
int watch_state(void){return sim.sw.state;}
int watch_ms(void){return (int)sw_elapsed(&sim.sw,clock_ms);}
int items(void){return sim.ws.count?sim.ws.items[0]|sim.ws.count<<4|sim.ws.layout<<8|sim.ws.color<<12:0;}
