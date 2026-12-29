// MAJEL shell. Shared framebuffer renderer for hero2lte and the browser preview.
// Everything between the two rails belongs to the current view.
// M11: the audio footer is 384 high and touchable over its whole width.
enum { TOP_RAIL=256, AUDIO_Y=2176, PREF_Y=544, PREF_H=256, HARD_H=178, BARS_N=28 };
_Static_assert(AUDIO_Y==WS_BOTTOM,"composition ends at the footer");
// prefs: the settings page shown (PAGE_*). Only the service changes it.
static int prefs,online,history_levels[BARS_N];
// WI-FI page. The service passes the profile and the display name; the
// renderer does not see profile_why, profile_size or the key.
static int wifi_err,wifi_have;
static char wifi_label[33];
enum { WIFI_STATE_Y=376, WIFI_NOTE_Y=600, WIFI_UNLOCK_Y=540, WIFI_UNLOCK_H=190, WIFI_NAME_Y=600,
       WIFI_SCAN_Y=900, SCAN_X=240, SCAN_Y=520, SCAN_DOT=8, SCAN_HINT_Y=1845, SCAN_QUIT_Y=1930 };
static char scan_hint[33];              // what is wrong with the code in view
static int scan_drawn;                  // the page is on screen, only the picture changes
// Data path (engine route and INTELLIGENCE) a turn has already named once.
static int path_told=-1;
// A status that arrives while a settings page is open.
static char page_text[151];
static long page_until;
static void levels_clear(void){for(int i=0;i<BARS_N;i++)history_levels[i]=0;}
static int page_message(const char *value){
    if(!prefs)return 0;
    int i=0;
    while(value[i] && i<150){page_text[i]=value[i];i++;}
    page_text[i]=0;
    page_until=PCM_CLOCK+8000;
    wake_display();lab_render();
    return 1;
}
static long shell_since;
static int transcribing_now(void);
static u32 amber(void){return pixel(0xffaf63);}
static u32 muted(void){return pixel(0x91a3ae);}
static u32 rule(void){return pixel(0x28353c);}
static void centre(int y,int s,u32 c,const char *label){
    text(720-(length(label)*6-1)*s/2,y,s,c,label);
}
static void right_label(int x,int y,int s,u32 c,const char *label){
    text(x-(length(label)*6-1)*s,y,s,c,label);
}
static void sprite(int x,int y,int scale,u32 c,const unsigned short bits[15]){
    for(int j=0;j<15;j++)for(int i=0;i<15;i++)
        if(bits[j]&(1<<(14-i)))rect(x+i*scale,y+j*scale,scale,scale,c);
}
// The symbol alone names the state of the Wi-Fi: white online, arcs lighting up one
// after the other while connecting, grey and crossed out otherwise.
static void wifi_symbol(void){
    static const unsigned short part[3][15]={{0,0,0,0,0,0,0,0,0,0x1c0,0x3e0,0x80,0x80},
        {0,0,0,0,0,0x3e0,0xff8,0x1c1c,0x808},{0,0,0x7f0,0x1ffc,0x780f,0x6003}};
    int joining=home==HOME_JOINING,lit=joining?(int)(PCM_CLOCK/300%4):3;
    rect(104,62,135,135,black);
    for(int i=0;i<3;i++)sprite(104,62,9,joining?(i<lit?amber():muted()):online?ink:muted(),part[i]);
    if(!online && !joining)for(int i=1;i<14;i++){rect(104+i*9,62+i*9,27,18,black);rect(104+i*9,62+i*9,14,14,amber());}
}
static void shell_header(void){
    static const unsigned short gear[15]={0x1c0,0x1c0,0x1ffc,0x3ffe,0x1c1c,0x1818,0x781f,0x781f,0x781f,0x1818,0x1c1c,0x3ffe,0x1ffc,0x1c0,0x1c0};
    rect(0,0,1440,TOP_RAIL,black);
    wifi_symbol();
    text(461,91,11,ink,"MAJEL");
    text(857,91,11,amber(),"OS");
    // The display is shown on a computer right now.
    if(live_on)text(268,107,6,amber(),"LIVE");
    if(bat>=0 && bat<=100){
        rect(1084,99,104,58,ink);rect(1188,114,9,28,ink);
        rect(1092,107,88,42,black);
        rect(1100,115,72*bat/100,26,bat<15?amber():ink);
    }
    sprite(1232,75,7,prefs?amber():ink,gear);
    rect(104,TOP_RAIL-4,1232,4,rule());
}
#include "ship.h"
// M10c: a running or paused stopwatch stays findable on the desktop as a
// small time value. Tapping it opens the stopwatch.
static int chip_shown(void){return shown.sw.state!=SW_EMPTY;}
static void stopwatch_chip(void){
    char t[9];
    sw_format(sw_elapsed(&shown.sw,WS_CLOCK),t);
    u32 tone=shown.sw.state==SW_RUNNING?amber():muted();
    rect(WS_CHIP_X,WS_CHIP_Y,WS_CHIP_W,WS_CHIP_H,black);
    rect(WS_CHIP_X,WS_CHIP_Y,WS_CHIP_W,4,tone);rect(WS_CHIP_X,WS_CHIP_Y+WS_CHIP_H-4,WS_CHIP_W,4,tone);
    rect(WS_CHIP_X,WS_CHIP_Y,4,WS_CHIP_H,tone);rect(WS_CHIP_X+WS_CHIP_W-4,WS_CHIP_Y,4,WS_CHIP_H,tone);
    centre(WS_CHIP_Y+22,6,muted(),shown.sw.state==SW_RUNNING?"STOPWATCH":"STOPWATCH / PAUSED");
    centre(WS_CHIP_Y+76,8,shown.sw.state==SW_RUNNING?ink:muted(),t);
}
// Three cells, right aligned.
static void percent_text(char *at,int n){
    at[0]=n>=100?'1':' ';
    at[1]=n>=10?'0'+n/10%10:' ';
    at[2]='0'+n%10;
}
static void desktop(void){
    ship();
    // The Wi-Fi symbol and the footer name the state, nothing here repeats it.
    if(chip_shown()){stopwatch_chip();return;}
    if(lab_voice_listening() || transcribing_now() || home==HOME_ASKING || home==HOME_THINKING)return;
    if(wake_mode!=WAKE_OFF)return;          // the footer says it
    // The model loads on its own, next to whatever the line above says.
    if(loading_percent>=0){
        static char line[]="SPEECH MODEL LOADING 000 %";
        percent_text(line+21,loading_percent);
        centre(1980,6,muted(),line);
    }
}
static int shell_busy(void){
    return home==HOME_TRANSCRIBING || home==HOME_ASKING || home==HOME_THINKING ||
        home==HOME_SETUP || home==HOME_JOINING || lab_speak_busy() || lab_voice_listening() ||
        wake_mode==WAKE_TEACH;
}
// shell_ready: a transcription can start. ask_ready: a spoken question can
// also reach the model, which needs Wi-Fi and the key after a local text too.
static int shell_ready(void){return speech_local?local_on():home==HOME_READY;}
static int ask_ready(void){return intelligence && shell_ready() && home==HOME_READY;}
// The settings in this order. What is about speech has a page of its own.
enum { PREF_INTELLIGENCE, PREF_INPUT, PREF_REPLIES, PREF_WIFI, PREF_SPEECH, PREF_POWER, PREF_ROWS,
       PREF_TRANSCRIPTION=PREF_ROWS, PREF_ENGINE, PREF_WAKE, PREF_TESTS, PREF_END, SPEECH_ROWS=PREF_END-PREF_ROWS };
#ifdef LAB_APP
enum { TEST_TEXT_ONLY, TEST_MIC, TEST_HARDWARE, TEST_PROGRAM, TEST_ROWS };
#else
enum { TEST_TEXT_ONLY, TEST_MIC, TEST_HARDWARE, TEST_ROWS };
#endif
static int pref_rows(void){return prefs==PAGE_TESTS?TEST_ROWS:prefs==PAGE_SPEECH?SPEECH_ROWS:PREF_ROWS;}
static int pref_first(void){return prefs==PAGE_SPEECH?PREF_ROWS:0;}
static const char *pref_name(int i){
    static const char *const names[]={"INTELLIGENCE","INPUT","REPLIES","WI-FI","SPEECH","POWER","TRANSCRIPTION","ENGINE","WAKE WORD","SYSTEM TESTS"};
    static const char *const tests[]={"TEXT ONLY","MIC TEST","HARDWARE"};
#ifdef LAB_APP
    if(prefs==PAGE_TESTS && i==TEST_PROGRAM)return "PROGRAM";
#endif
    return prefs==PAGE_TESTS?tests[i]:names[i];
}
// These rows open a page and show only an arrow. All others show what they are
// set to, or what they do, and no arrow.
static int pref_opens(int i){
#ifdef LAB_APP
    if(prefs==PAGE_TESTS && i==TEST_PROGRAM)return 1;
#endif
    return prefs==PAGE_TESTS?i==TEST_HARDWARE:i==PREF_WIFI || i==PREF_SPEECH || i==PREF_POWER || i==PREF_TESTS;
}
static const char *pref_value(int i){
    if(pref_opens(i))return ">";
    if(prefs==PAGE_TESTS)return "START";
    switch(i){
    case PREF_TRANSCRIPTION:return speech_local?"LOCAL":"OPENAI";
    case PREF_INTELLIGENCE:return intelligence?"OPENAI":"OFF";
    case PREF_ENGINE:return engine==ENGINE_PARAKEET?"PARAKEET V3":engine==ENGINE_TINY?"TINYASR":"WHISPER BASE";
    case PREF_INPUT:return auto_on?"AUTO":"ACTIVE";
    case PREF_REPLIES:return intelligence && wake_replies?"SPOKEN":"TEXT";
    default:return lab_wake_trained()?"RETRAIN":"TEACH";
    }
}
// The local engine in use, or why it is not usable yet, and what a tap chooses:
// Whisper, Parakeet, tinyasr, Whisper, without those that are not installed.
#define ENGINE_NOTE(why) (engine==ENGINE_PARAKEET && engine_c?why " / TAP FOR TINYASR":why " / TAP FOR WHISPER")
static const char *engine_note(void){
    static char loading[]="LOADING 000 % / TAP TO CANCEL";
    if(engine!=ENGINE_WHISPER)switch(speech_model){
    case STT_READY:return ENGINE_NOTE("LOADED");
    case STT_LOADING:
        percent_text(loading+8,engine_percent);
        return loading;
    case STT_MEMORY:return ENGINE_NOTE("LOW MEMORY");
    case STT_DAMAGED:return ENGINE_NOTE("DAMAGED");
    case STT_TIMEOUT:return ENGINE_NOTE("TOO SLOW");
    case STT_MISSING:return ENGINE_NOTE("MISSING");
    default:return ENGINE_NOTE("NOT LOADED");
    }
    if(speech_model==STT_LOADING){
        static char whisper[]="LOADING 000 % / ON DEVICE";
        percent_text(whisper+8,engine_percent);
        return whisper;
    }
    if(!engine_b && engine_c)return speech_model==STT_READY?"LOCAL / TAP FOR TINYASR":"NO WHISPER / TAP FOR TINYASR";
    if(!engine_b)return speech_model==STT_READY?(engine_broken?"LOCAL / PARAKEET INCOMPLETE":"LOCAL / PARAKEET MISSING"):
        speech_model==STT_DAMAGED?"DAMAGED / INSTALL VIA USB":engine_broken?"PARAKEET INCOMPLETE":"NO LOCAL MODEL";
    return speech_model==STT_READY?"LOCAL / TAP FOR PARAKEET":"NO WHISPER / TAP FOR PARAKEET";
}
// At most 29 cells, the width of a row.
static const char *pref_note(int i){
#ifdef LAB_APP
    if(prefs==PAGE_TESTS && i==TEST_PROGRAM)return "BY VOICE / PAID / OPENAI";
#endif
    if(prefs==PAGE_TESTS)return i==TEST_TEXT_ONLY?(speech_local?"ONCE / ON DEVICE / NO AI":"ONCE / SENDS AUDIO / NO AI"):
        i==TEST_MIC?"LEVEL ONLY / NO TEXT":"LOCAL VALUES";
    switch(i){
    // What leaves the device: audio here, text and view below.
    case PREF_TRANSCRIPTION:return speech_local?"ON DEVICE / AUDIO STAYS HERE":"SENDS AUDIO TO OPENAI";
    case PREF_ENGINE:return engine_note();
    case PREF_INTELLIGENCE:return intelligence?"SENDS TEXT AND VIEW TO OPENAI":"NO AI / NO TEXT SENT";
    case PREF_INPUT:return !auto_on?"TAP TO SPEAK / AFTER CLOSING":intelligence?"SAY COMPUTER / AFTER CLOSING":"AUTO NEEDS INTELLIGENCE";
    case PREF_REPLIES:return !intelligence?"NEEDS INTELLIGENCE":wake_replies?"OPENAI VOICE / SENDS TEXT":"SHOWN ON THE DISPLAY";
    case PREF_WIFI:return "NETWORK / SCAN QR CODE";
    case PREF_SPEECH:return "TRANSCRIPTION / WORD / TESTS";
    case PREF_WAKE:return "SAY COMPUTER 3 TIMES";
    case PREF_TESTS:return "TEXT / MIC / HARDWARE";
    default:return "RESTART / OFF / RECOVERY";
    }
}
static int pref_allowed(int i){
    if(prefs==PAGE_TESTS){
#ifdef LAB_APP
        if(i==TEST_PROGRAM)return 1;    // the page explains and asks first
#endif
        if(shell_busy())return 0;
        return i==TEST_TEXT_ONLY?shell_ready():1;
    }
    // INPUT is only a wish until the settings are closed: always possible.
    if(i==PREF_INPUT || i==PREF_POWER || i==PREF_SPEECH)return 1;
    if(shell_busy())return 0;
    switch(i){
    case PREF_TRANSCRIPTION:case PREF_INTELLIGENCE:case PREF_TESTS:case PREF_WAKE:return 1;
    case PREF_ENGINE:return engine!=ENGINE_WHISPER || engine_b || engine_c;
    case PREF_REPLIES:return intelligence;
    case PREF_WIFI:return 1;
    default:return 0;
    }
}
// The title of a page below another one. The arrow and the title lead back.
enum { TITLE_Y=360, TITLE_BACK_X=248, BACK_END_X=900, BACK_END_Y=500 };
static void sub_title(const char *name){
    text(104,TITLE_Y,12,amber(),"<");
    text(TITLE_BACK_X,TITLE_Y,12,ink,name);
}
static int back_hit(int x,int y){return prefs>PAGE_MAIN && y>=TOP_RAIL && y<BACK_END_Y && x<BACK_END_X;}
#ifdef LAB_APP
// M19-A: PROGRAM. What the test does and costs before it can start, what its requests
// took afterwards. Only the key START begins one, below the rows of the page before.
enum { TRIAL_KEY_Y=1700, TRIAL_KEY_H=240 };
static int number_text(char *to,int v){
    char d[12];int k=0,n=0;
    do{d[k++]='0'+v%10;v/=10;}while(v && k<11);
    while(k)to[n++]=d[--k];
    return n;
}
static void trial_call_rows(int y){
    static const char *const what[2][2]={{"1 NEW PROGRAM","2 CHANGE"},{"1 DECISION","2 PROGRAM"}};
    for(int i=0;i<TRIAL_CALLS;i++,y+=300){
        int state=trial.call[i].state;
        rect(104,y,1232,4,rule());
        text(104,y+40,8,ink,what[trial.spoken][i]);
        if(state>1 && trial.call[i].ms>=0)seconds(1080,y+40,8,amber(),trial.call[i].ms/100);
        else right_label(1336,y+40,8,muted(),state==1?"ON ITS WAY":"NOT USED");
        char line[64];
        int n=0;
        if(state>1 && trial.call[i].in>=0){
            const char *part[]={" TOKENS IN / "," OUT"};
            for(int k=0;k<2;k++){n+=number_text(line+n,k?trial.call[i].out:trial.call[i].in);for(const char *p=part[k];*p;)line[n++]=*p++;}
        }else if(state>1)for(const char *p="TOKENS NOT KNOWN";*p;)line[n++]=*p++;
        line[n]=0;
        text(104,y+124,7,muted(),line);
        if(trial.call[i].why[0])wrap(y+196,60,6,amber(),trial.call[i].why,2,34);
    }
}
static void trial_page(void){
    int seen=trial.on || trial.used;
    sub_title("PROGRAM");
    right_label(1336,390,6,trial.on && !trial.spoken?amber():muted(),trial.spoken?"LAST WISH":trial.on?"TEST RUNS":"TEST");
    int y=wrap(PREF_Y,84,7,ink,"TWO SPOKEN WISHES. THE FIRST MAKES A PROGRAM, THE SECOND CHANGES IT WHILE IT RUNS.",4,29);
    y=wrap(y+20,84,7,amber(),"AT MOST 2 PAID REQUESTS TO OPENAI, COUNTED EVEN IF THEY FAIL.",3,29);
    if(!seen)wrap(y+20,72,6,muted(),"SENT: YOUR WISH AS TEXT, WITH THE SECOND ALSO THE PROGRAM. NO AUDIO, NO VALUES. NOTHING IS STORED. HOME ENDS IT.",4,34);
    else trial_call_rows(y+20);
    if(page_text[0] && PCM_CLOCK<page_until)wrap(TRIAL_KEY_Y+TRIAL_KEY_H+40,76,6,amber(),page_text,2,34);
    if(trial.on && !trial.spoken){centre(TRIAL_KEY_Y+90,8,muted(),"HOME ENDS THIS TEST");return;}
    rect(104,TRIAL_KEY_Y,1232,TRIAL_KEY_H,amber());
    centre(TRIAL_KEY_Y+84,10,black,seen && !trial.spoken?"START NEW TEST":"START TEST");
}
// The middle of the display while the test has no program yet.
static void trial_wait(void){
    int checking=trial.phase==TRIAL_CHECKING;
    if(trial.spoken){
        centre(560,10,muted(),"NEW PROGRAM");
        centre(960,12,ink,checking?"CHECKING":"ONE MOMENT");
        centre(1180,7,muted(),checking?"IT IS TRIED UNSEEN":"ALMOST READY");
        centre(1620,7,muted(),"HOME CANCELS");
        return;
    }
    centre(560,10,muted(),"PROGRAM TEST");
    centre(960,12,ink,checking?"CHECKING":"SAY WHAT YOU NEED");
    centre(1180,7,muted(),checking?"THE PROGRAM IS TRIED UNSEEN":auto_on?"SAY COMPUTER, THEN YOUR WISH":"TAP BELOW, THEN YOUR WISH");
    centre(1500,7,amber(),trial.used?"1 OF 2 PAID REQUESTS USED":"0 OF 2 PAID REQUESTS USED");
    centre(1620,7,muted(),"HOME ENDS THE TEST");
}
#endif
static void hardware_page(void){
    static const char *const model[STT_STATES]={"NO MODEL","READY","DAMAGED","STORAGE ERROR","LOADING","LOW MEMORY","NOT LOADED","TOO SLOW"};
    static const char *const names[]={"CPU","RAM","BATTERY","TEMPERATURE","LOCAL MODEL","WI-FI","MICROPHONE"};
    sub_title("HARDWARE");
    right_label(1336,390,6,muted(),"MEASURED HERE");
    int values[]={cpu,ram,bat};
    for(int i=0;i<7;i++){
        int y=PREF_Y+i*HARD_H;
        rect(104,y,1232,4,rule());
        text(104,y+60,8,ink,names[i]);
        if(i<4){
            int v=i<3?values[i]:temp;
            char b[12];
            int n=0,ok=i<3?v>=0 && v<=100:v>=0 && v<1000;
            if(ok){
                int w=i<3?v:v/10;
                char d[4];int k=0;
                do{d[k++]='0'+w%10;w/=10;}while(w && k<4);
                while(k)b[n++]=d[--k];
                if(i==3){b[n++]='.';b[n++]='0'+v%10;b[n++]=' ';b[n++]='C';}else b[n++]='%';
            }
            b[n]=0;
            right_label(1336,y+60,8,ok?amber():muted(),ok?b:"N/A");
        }else right_label(1336,y+60,8,amber(),i==4?model[speech_model>=0 && speech_model<STT_STATES?speech_model:0]:
            i==5?(online?"ONLINE":"OFFLINE"):"OFF");
    }
    // Seconds since the kernel started: first picture, first accepted touch.
    if(start_first>=0 && start_ready>=start_first && start_ready<100000){
        int y=PREF_Y+7*HARD_H;
        rect(104,y,1232,4,rule());
        text(104,y+30,8,ink,"START");
        text(104,y+108,6,muted(),"TO PICTURE / TOUCH");
        seconds(850,y+60,8,amber(),(int)(start_first/100));
        seconds(1110,y+60,8,amber(),(int)(start_ready/100));
    }
}
// M13: POWER. The keys of the second page lie below the rows of the first, so
// a double tap on a row cannot hit one.
enum { POWER_ROWS=3, POWER_YES_Y=1420, POWER_NO_Y=1760, POWER_KEY_H=240 };
static const char *power_name(int wish){return wish==POWER_RESTART?"RESTART":wish==POWER_OFF?"POWER OFF":"RECOVERY";}
static void power_page(void){
    static const char *const notes[]={"MAJEL STARTS AGAIN","THE POWER KEY STARTS IT AGAIN","MAJEL STAYS INSTALLED"};
    sub_title("POWER");
    for(int i=0;i<POWER_ROWS;i++){
        int y=PREF_Y+i*PREF_H;
        rect(104,y,1232,4,rule());
        text(104,y+56,9,ink,power_name(i+1));
        text(104,y+156,7,muted(),notes[i]);
        right_label(1354,y+56,9,amber(),">");     // two empty columns of the glyph
    }
    if(page_text[0] && PCM_CLOCK<page_until)wrap(1400,84,7,amber(),page_text,6,29);
}
// On a cable the phone may start into its charging mode instead of staying off.
static int power_cable(void){return readfile("/sys/class/power_supply/battery/status") && !prefix(buf,"Discharging");}
static void power_confirm_page(void){
    sub_title(power_name(power_view));
    centre(700,10,ink,power_view==POWER_RECOVERY?"START RECOVERY?":power_view==POWER_OFF?"POWER OFF NOW?":"RESTART NOW?");
    centre(900,7,muted(),"STOPWATCH AND VIEW ARE LOST");
    if(power_view==POWER_OFF && power_cable())centre(1000,7,amber(),"ON A CABLE IT MAY START AGAIN");
    rect(104,POWER_YES_Y,1232,POWER_KEY_H,amber());
    centre(POWER_YES_Y+84,10,black,power_name(power_view));
    rect(104,POWER_NO_Y,1232,POWER_KEY_H,dim);
    centre(POWER_NO_Y+84,10,ink,"CANCEL");
}
static void power_closing_page(void){
    rect(0,0,1440,2560,black);
    centre(1130,12,amber(),power_view==POWER_RESTART?"RESTARTING":power_view==POWER_OFF?"POWERING OFF":"RECOVERY");
    centre(1290,7,muted(),"CLOSING TASKS AND STORAGE");
}
static int power_tap(int x,int y){
    if(x<104 || x>=1336)return TAP_OTHER;
    if(prefs==PAGE_POWER)return y>=PREF_Y && y<PREF_Y+POWER_ROWS*PREF_H?TAP_POWER_RESTART+(y-PREF_Y)/PREF_H:TAP_OTHER;
    if(y>=POWER_YES_Y && y<POWER_YES_Y+POWER_KEY_H)return TAP_POWER_CONFIRM;
    return y>=POWER_NO_Y && y<POWER_NO_Y+POWER_KEY_H?TAP_POWER_CANCEL:TAP_OTHER;
}
static int wifi_can_unlock(void){return wifi_have && !wifi_err && !online;}
static int wifi_name_scale(void){return length(wifi_label)<=25?8:6;}
// Four states only, named next to the title.
// CONNECT sits above the PIN grid (y 760) so a second tap cannot enter a digit.
// Corners of a square to aim with, all four sides once the code was read.
enum { MARK_X=12, MARK_Y=32, MARK_SIZE=96, MARK_ARM=18 };
static int scan_mark(int x,int y,int whole){
    x-=MARK_X;y-=MARK_Y;
    if(x<0 || y<0 || x>=MARK_SIZE || y>=MARK_SIZE)return 0;
    int fx=x<MARK_SIZE-1-x?x:MARK_SIZE-1-x,fy=y<MARK_SIZE-1-y?y:MARK_SIZE-1-y,wide=whole?4:2;
    return (fx<wide || fy<wide) && (whole || (fx<MARK_ARM && fy<MARK_ARM));
}
static void scan_hit(void){
    for(int y=0;y<CAM_H;y++)for(int x=0;x<CAM_W;x++)
        if(scan_mark(x,y,1))rect(SCAN_X+x*SCAN_DOT,SCAN_Y+y*SCAN_DOT,SCAN_DOT,SCAN_DOT,pixel(0x76ff76));
    rect(104,SCAN_HINT_Y,1232,42,black);
    centre(SCAN_HINT_Y,6,pixel(0x76ff76),"CODE FOUND");
}
static void scan_picture(const unsigned char *gray){
    for(int y=0;y<CAM_H;y++)for(int x=0;x<CAM_W;x++)
        rect(SCAN_X+x*SCAN_DOT,SCAN_Y+y*SCAN_DOT,SCAN_DOT,SCAN_DOT,scan_mark(x,y,0)?amber():pixel(gray[y*CAM_W+x]*0x10101u));
}
static void scan_page(void){
    sub_title("SCAN CODE");
    right_label(1336,390,6,amber(),"CAMERA ON");
    rect(SCAN_X,SCAN_Y,CAM_W*SCAN_DOT,CAM_H*SCAN_DOT,dim);
    centre(SCAN_Y+CAM_H*SCAN_DOT/2,8,ink,"STARTING CAMERA");
    centre(SCAN_HINT_Y,6,scan_hint[0]?amber():muted(),scan_hint[0]?scan_hint:"POINT THE REAR CAMERA AT THE CODE");
    rect(104,SCAN_QUIT_Y,1232,WIFI_UNLOCK_H,dim);
    centre(SCAN_QUIT_Y+60,10,ink,"CANCEL");
}
static void wifi_scan_key(void){
    rect(104,WIFI_SCAN_Y,1232,WIFI_UNLOCK_H,wifi_have && !wifi_err?dim:amber());
    centre(WIFI_SCAN_Y+60,10,wifi_have && !wifi_err?ink:black,"SCAN QR CODE");
    centre(WIFI_SCAN_Y+240,6,muted(),"REAR CAMERA / PICTURES STAY HERE");
    if(page_text[0] && PCM_CLOCK<page_until)wrap(1290,84,7,amber(),page_text,6,29);
}
static void wifi_page(void){
    sub_title("WI-FI");
    wifi_scan_key();
    if(wifi_err){right_label(1336,WIFI_STATE_Y,8,amber(),"PROFILE ERROR");return;}
    if(!wifi_have){
        right_label(1336,WIFI_STATE_Y,8,amber(),"NOT SET UP");
        centre(WIFI_NOTE_Y,7,muted(),"SCAN A CODE OR SET UP VIA USB");
        return;
    }
    if(!online){
        right_label(1336,WIFI_STATE_Y,8,amber(),"OFFLINE");
        rect(104,WIFI_UNLOCK_Y,1232,WIFI_UNLOCK_H,amber());
        centre(WIFI_UNLOCK_Y+60,10,black,"CONNECT");
        return;
    }
    right_label(1336,WIFI_STATE_Y,8,amber(),"CONNECTED");
    if(wifi_label[0])centre(WIFI_NAME_Y,wifi_name_scale(),ink,wifi_label);
}
static void settings_page(void){
    if(prefs==PAGE_WIFI){wifi_page();return;}
    if(prefs==PAGE_SCAN){scan_page();return;}
    if(prefs==PAGE_HARDWARE){hardware_page();return;}
#ifdef LAB_APP
    if(prefs==PAGE_APP){trial_page();return;}
#endif
    if(prefs==PAGE_POWER){power_page();return;}
    if(prefs==PAGE_CONFIRM){power_confirm_page();return;}
    if(prefs==PAGE_MAIN){
        text(104,TITLE_Y,12,ink,"SETTINGS");
        right_label(1336,390,6,muted(),"V 2.39");
    }else sub_title(prefs==PAGE_TESTS?"SYSTEM TESTS":"SPEECH");
    int rows=pref_rows();
    for(int k=0;k<rows;k++){
        int i=pref_first()+k,y=PREF_Y+k*PREF_H,ok=pref_allowed(i);
        rect(104,y,1232,4,rule());
        text(104,y+56,9,ok?ink:muted(),pref_name(i));
        text(104,y+156,7,muted(),pref_note(i));
        int opens=pref_opens(i);
        right_label(opens?1354:1336,y+(opens?56:60),opens?9:8,ok?amber():muted(),pref_value(i));
    }
    // The main page is full: its messages stand in the footer.
    if(prefs!=PAGE_MAIN){
        const char *message=note_text[0] && PCM_CLOCK<note_until?note_text:page_text[0] && PCM_CLOCK<page_until?page_text:0;
        if(message)wrap(PREF_Y+rows*PREF_H+60,84,7,amber(),message,6,29);
    }
}
// M10c composition: only the middle, y WS_TOP up to WS_BOTTOM.
static const u32 ws_rgb[WS_COLORS]={0x76ff76,0xff922f,0xff4242,0x388bff,0xffdf28,0x20e5eb,0xbc83ff,0xff79be,0xffffff};
static void composition_geometry(struct ws_geometry *g,char t[9]){
    sw_format(sw_elapsed(&shown.sw,WS_CLOCK),t);
    ws_geometry(&shown.ws,shown.sw.state,length(t),g);
}
static void watch_key(const struct ws_rect *r,u32 fill,u32 color,const char *label){
    rect(r->x,r->y,r->w,r->h,fill);
    text(r->x+r->w/2-(length(label)*6-1)*4,r->y+r->h/2-28,8,color,label);
}
static void composition(void){
    static const char *const names[]={"STOPWATCH","BATTERY","RAM","CPU"};
    static const char *const keys[]={"START","PAUSE","RESUME","RESET"};
    struct ws_geometry g;
    char t[9];
    composition_geometry(&g,t);
    u32 tone=pixel(ws_rgb[shown.ws.color>=0 && shown.ws.color<WS_COLORS?shown.ws.color:0]);
    for(int i=0;i<g.count;i++){
        const struct ws_rect *r=&g.box[i];
        int item=shown.ws.items[i],s=g.scale[i];
        rect(r->x,r->y,r->w,4,rule());
        text(r->x+12,r->y+24,6,muted(),names[item]);
        int top=r->y+WS_LABEL;
        if(item==ITEM_STOPWATCH){
            int st=shown.sw.state;
            int ask=shown.ask_reset && st==SW_PAUSED;
            if(ask)right_label(r->x+r->w-12,r->y+24,6,amber(),"TAP RESET TO CLEAR");
            else right_label(r->x+r->w-12,r->y+24,6,st==SW_RUNNING?tone:muted(),st==SW_RUNNING?"RUNNING":st==SW_PAUSED?"PAUSED":"READY");
            int bottom=g.key[0].y-WS_KEY_GAP;
            text(720-(length(t)*6-1)*s/2,top+(bottom-top-7*s)/2,s,st==SW_RUNNING?tone:st==SW_PAUSED?ink:muted(),t);
            for(int k=0;k<g.keys;k++){
                int a=g.key_action[k];
                int quiet=(a==SW_RESET)!=ask;       // the question brings RESET forward
                watch_key(&g.key[k],quiet?dim:tone,quiet?ink:black,keys[a]);
            }
            continue;
        }
        int v=item==ITEM_BATTERY?bat:item==ITEM_RAM?ram:cpu;
        int known=v>=0 && v<=100;
        char value[5]={'-','-',0};
        if(known){
            int n=0;
            if(v>=100)value[n++]='1';
            if(v>=10)value[n++]='0'+v/10%10;
            value[n++]='0'+v%10;value[n++]='%';value[n]=0;
        }
        int graph=item==ITEM_CPU && r->h>=780;
        int bar=r->y+r->h-96;
        int bottom=(graph?bar-200:bar)-16;
        text(1320-(length(value)*6-1)*s,top+(bottom-top-7*s)/2,s,known?tone:muted(),value);
        for(int j=0;j<50;j++)rect(120+j*24,bar,16,80,known && j*2<v?tone:rule());
        if(graph){
            for(int j=0;j<60;j++){
                int h=history[(count+j)%60];
                if(h>0 && h<=100)rect(120+j*20,bar-24-180*h/100,12,180*h/100,tone);
            }
        }
    }
}
static int shell_peak(void){
    if(lab_voice_listening())return cap.detector.peak-cap.detector.noise;
    if(lab_wake_busy())return (int)(listener.level*8);
    return 0;
}
// M11: the footer says one thing: what happens now or what a tap does. A
// second short line appears when it is needed: where a recording goes before
// anything can leave the device, a reason, or the next action. It never
// repeats the settings. stop: a tap ends what is running.
struct footer { const char *state,*hint; int stop,meter,run; };
static const char entries_hint[]="SENDING ENTRIES TO OPENAI";
// M12: the recording is over and its clip is on the way to the transcriber,
// or the transcriber runs. Counted from the end of speech, no guess of how
// long it will take.
enum { ELAPSED_FROM=2000 };
static int transcribing_now(void){return home==HOME_TRANSCRIBING || clip_bytes>0;}
static int elapsed_seconds(void){
    long ms=PCM_CLOCK-handoff.ended;
    return transcribing_now() && ms>=ELAPSED_FROM && ms<600000?(int)(ms/1000):0;
}
static int data_path(void){return !!speech_local|!!intelligence<<1;}
static const char *destination(void){
    if(!cloud_capture)return "STAYS ON THIS DEVICE";
    if(!capture_local)return "AUDIO GOES TO OPENAI";
    return cloud_capture==2 && intelligence?"TEXT GOES TO OPENAI":"STAYS ON THIS DEVICE";
}
static struct footer footer_now(void){
    struct footer f={"TAP TO SPEAK",0,1,0,0};
    // The next turn's destination, until a turn has named it once.
    const char *next=path_told==data_path()?0:speech_local?"TEXT GOES TO OPENAI":"AUDIO GOES TO OPENAI";
    if(speak_phase==SPEAK_PLAY){f.state="SPEAKING";f.hint="OPENAI VOICE";f.meter=1;}
    else if(speak_phase==SPEAK_WAIT){f.state="MAKING VOICE";f.hint="SENDING TEXT TO OPENAI";f.run=1;}
    else if(transcribing_now()){
        f.state="TRANSCRIBING";f.run=1;
        f.hint=!capture_local?"SENDING AUDIO TO OPENAI":cloud_capture==2 && intelligence?"ON DEVICE / THEN OPENAI":"ON DEVICE / NOTHING SENT";
    }else if(home==HOME_ASKING || home==HOME_THINKING){f.state="THINKING";f.hint=logbook_sent?entries_hint:"SENDING TEXT TO OPENAI";f.run=1;
#ifdef LAB_APP
        if(trial.on && trial.spoken && trial.phase==TRIAL_ASKING){
            f.state=trial.change?"CHANGING":"BUILDING";
            f.hint=trial.change?"PROGRAM GOES TO OPENAI":"SENDING WISH TO OPENAI";
        }else if(trial.on && trial.phase==TRIAL_ASKING)f.hint=trial.used>1?"REQUEST 2 OF 2 TO OPENAI":"REQUEST 1 OF 2 TO OPENAI";
#endif
    }
    else if(wake_mode==WAKE_TEACH){f.state="SAY COMPUTER";f.hint=wake_note==NOTE_BAD_SAMPLE?"TRY AGAIN":"STAYS ON THIS DEVICE";f.meter=1;}
    else if(wake_mode==WAKE_LISTEN){
        f.state="SAY COMPUTER";f.hint=next;f.meter=1;
        if(wake_note==NOTE_NO_COMMAND)f.hint="NO COMMAND / NOTHING SENT";
        // The destination comes first: it must be seen before the first turn.
        if(wake_note==NOTE_LEARNED && !next)f.hint="WORD LEARNED";
        if(wake_note==NOTE_HEARD){
            int loud=listener.cmd_loud>=KWS_CMD_MIN;
            f.state=loud?"RECORDING":"SPEAK NOW";
            f.hint=!loud?"COMPUTER HEARD":capture_local?"TEXT GOES TO OPENAI":"AUDIO GOES TO OPENAI";
        }
    }else if(wake_mode==WAKE_HOLD){f.state="MIC PAUSED";f.hint="ONE MOMENT";}
    else if(lab_voice_listening()){
        f.state=cap.detector.speaking?"RECORDING":"SPEAK NOW";f.hint=destination();f.meter=1;
    }else{
        f.stop=0;
        if(run_view){f.state="TAP TO RETURN";f.hint="MIC OFF";}
        else if(!intelligence){
            f.state=auto_on?"MIC OFF":"AI OFF";
            f.hint=auto_on?"AUTO NEEDS INTELLIGENCE":"TAP FOR STOPWATCH";
#ifdef LAB_APP
            if(app_rgb && !auto_on)f.hint="SWITCH ON IN SETTINGS";
#endif
        // The Wi-Fi itself is shown by its symbol only. A tap still connects.
        }else if(home!=HOME_READY){
            f.state="MIC OFF";
            if(home!=HOME_JOINING && home!=HOME_OFFLINE && home!=HOME_EMPTY)f.hint="API KEY NOT READY";
        }
        else if(speech_local && speech_model==STT_LOADING){f.state="LOADING MODEL";f.hint=auto_on?"THEN SAY COMPUTER":"MIC OFF";f.run=1;}
        else if(!ask_ready()){f.state="MIC OFF";f.hint=speech_model==STT_MEMORY?"PARAKEET NEEDS MEMORY":"LOCAL MODEL NOT READY";}
        else if(auto_on){f.state="TAP TO LISTEN";f.hint="AUTO PAUSED / MIC OFF";}
        else if(voice_phase==VOICE_RESULT || (answer_text[0] && !transcript && !answer_follow)){f.state="TAP TO RETRY";f.hint="MIC OFF";}
        else f.hint=speak_result!=SPEAK_OK && answer_follow?"VOICE FAILED / TEXT ONLY":next;
    }
    return f;
}
static void shell_footer(int shift){
    static const unsigned short mic[15]={0x1c0,0x3e0,0x3e0,0x3e0,0x3e0,0x13e4,0x13e4,0x11c4,0x808,0x630,0x3e0,0x80,0x80,0x3e0,0};
    int open=lab_voice_listening() || lab_wake_busy();
    rect(0,AUDIO_Y,1440,2560-AUDIO_Y,black);
    rect(104,AUDIO_Y,1232,4,rule());
    // Settings: the real state of the microphone and nothing to tap.
    if(prefs){
        const char *message=note_text[0] && PCM_CLOCK<note_until?note_text:page_text[0] && PCM_CLOCK<page_until?page_text:0;
        if(prefs!=PAGE_MAIN)message=0;
        centre(message?2208:2336,9,open?amber():muted(),open?"MIC ON":"MIC OFF");
        if(message)wrap(2310,56,6,amber(),message,4,29);
        return;
    }
    struct footer f=footer_now();
    if(transcribing_now())path_told=data_path();
    int noted=!f.stop && PCM_CLOCK<note_until && note_text[0];
#ifdef LAB_APP
    // In AUTO the microphone is open again at once. What became of a wish is still said.
    noted|=trial.on && wake_mode==WAKE_LISTEN && wake_note!=NOTE_HEARD && PCM_CLOCK<note_until && note_text[0];
#endif
    if(noted)f.hint=note_text;
#ifdef LAB_APP
    else if(trial.on && trial.spoken && trial.phase==TRIAL_CHECKING && (!f.stop || (wake_mode==WAKE_LISTEN && wake_note!=NOTE_HEARD)))f.hint="CHECKING PROGRAM";
#endif
    u32 tone=open?pixel(0xff895d):amber();
    for(int i=-9;i<=9;i++){
        int w=9;while(w>0 && w*w+i*i>94)w--;
        rect(216-w*12,2374+i*12,12+24*w,12,tone);
    }
    if(f.stop)rect(180,2338,84,84,black);
    else if(run_view)text(192,2331,12,black,"<");     // back, not a recording
    else sprite(162,2324,8,black,mic);
    // Bars only while sound is recorded or played or a job runs.
    int bars=f.meter || f.run;
    int y=bars?2256:f.hint?2292:2344;
    text(416,y,10,ink,f.state);
    if(f.hint)text(416,y+(bars?92:104),length(f.hint)<=25?6:5,noted?amber():muted(),f.hint);
    if(!bars)return;
    int h=0;
    long clock=PCM_CLOCK;
    if(shift && open){
        for(int p=shell_peak();p>1 && h<7;p=p*2/3)h++;
        for(int i=0;i<BARS_N-1;i++)history_levels[i]=history_levels[i+1];
        history_levels[BARS_N-1]=h;
    }
    for(int i=0;i<BARS_N;i++){
        int level=open?history_levels[i]:0;
        if(speak_phase==SPEAK_PLAY && speak_samples){
            int n=play.next-1536+i*55;
            if(n>=0 && n<speak_samples){
                int a=speak_pcm[n];if(a<0)a=-a;
                for(;a>55 && level<7;a/=2)level++;
            }
        }
        if(f.run){
            int d=(i+BARS_N-(clock/70%BARS_N))%BARS_N;
            level=d<6?6-d:0;
        }
        rect(416+24*i,2470-level*8,12,12+16*level,level?tone:pixel(0x48616a));
    }
    if(lab_voice_listening() || (wake_mode==WAKE_LISTEN && wake_note==NOTE_HEARD)){
        int ms=lab_voice_listening()?(int)(clock-cap.start):(int)((listener.frame-listener.wake_end)*10);
        if(ms<0 || ms>20000)ms=0;
        seconds(1130,2455,6,ink,ms/100);
    }else if(elapsed_seconds())text(num(1130,2455,6,ink,elapsed_seconds()),2455,6,ink," S");
}
// What a tap on the footer does. Stopping always works; starting needs a
// settled screen and is impossible on a settings page.
static int footer_tap(int asleep){
    if(prefs)return TAP_OTHER;
    if(home==HOME_TRANSCRIBING)return TAP_CANCEL_TRANSCRIPTION;
    if(home==HOME_ASKING)return TAP_CANCEL_QUESTION;
    if(home==HOME_THINKING)return TAP_HOME;
    if(lab_voice_listening())return TAP_VOICE_BACK;
    if(wake_mode!=WAKE_OFF)return TAP_LISTEN_STOP;
    if(asleep || PCM_CLOCK-shell_since<400 || PCM_CLOCK-answer_at<400)return TAP_OTHER;
    if(run_view)return PCM_CLOCK-voice_since<400?TAP_OTHER:TAP_RUN_DONE;
    if(voice_phase==VOICE_RESULT){
        voice_enter(VOICE_IDLE);
        voice_since=PCM_CLOCK-VOICE_GUARD;
    }
    // M10c: with INTELLIGENCE OFF nothing is recorded. The service shows
    // the local stopwatch and a note instead, also without network.
    if(!intelligence)return TAP_ASK_VOICE;
    if(ask_ready()){
        levels_clear();
        return auto_on?TAP_LISTEN:TAP_ASK_VOICE;
    }
    // The model copy is still running: nothing to start yet.
    if(home==HOME_READY && speech_local && speech_model==STT_LOADING)return TAP_OTHER;
    // Offline the tap unlocks Wi-Fi; otherwise the service names what is
    // missing and offers the local stopwatch.
    return home==HOME_OFFLINE?TAP_ASK_FACT:TAP_ASK_VOICE;
}
// What the middle shows, in this order. The composition only appears when
// nothing more urgent is on screen; it keeps its state underneath.
enum { SV_PREFS, SV_TEACH, SV_RUN, SV_VOICE, SV_ASKING, SV_ANSWER, SV_WORK, SV_DESKTOP, SV_APP, SV_TRIAL };
static int shell_view(void){
    if(prefs)return SV_PREFS;
    if(wake_mode==WAKE_TEACH || (run_view==RUN_TEACH && !answer_text[0]))return SV_TEACH;
    if(voice_phase==VOICE_RESULT)return SV_VOICE;
    if(run_view && !answer_text[0])return SV_RUN;
#ifdef LAB_APP
    // A program stays while a question is recorded and asked. An answer is read first.
    if(app_rgb && !answer_text[0])return SV_APP;
#endif
    if(home==HOME_ASKING && asked_text[0])return SV_ASKING;
    if(answer_text[0])return SV_ANSWER;
#ifdef LAB_APP
    if(trial.on)return SV_TRIAL;
#endif
    if(shown.ws.count)return SV_WORK;
    return SV_DESKTOP;
}
#ifdef LAB_APP
static int app_shown(void){
    return shell_enabled && !screen_off && !boot_view && !power_closing && home!=HOME_NONE && pad_count<0 && shell_view()==SV_APP;
}
#endif
// A running stopwatch on screen needs a redraw every second, a hidden one none.
int lab_clock_visible(void){
    if(!shell_enabled || home==HOME_NONE || pad_count>=0 || shown.sw.state!=SW_RUNNING)return 0;
    int v=shell_view();
    return (v==SV_WORK && ws_has(&shown.ws,ITEM_STOPWATCH)) || v==SV_DESKTOP;
}
// The own view of an explicit one-shot, shown before the microphone opens.
static void run_page(void){
    int cloud=run_view==RUN_TEXT && !speech_local;
    centre(735,10,muted(),"SYSTEM TEST");
    centre(960,16,ink,run_view==RUN_MIC?"MIC TEST":"TEXT ONLY");
    centre(1230,7,cloud?amber():muted(),cloud?"SENDS AUDIO TO OPENAI ONCE":"STAYS ON THIS DEVICE");
    centre(1330,7,muted(),run_view==RUN_MIC?"LEVEL ONLY / NO TEXT":"ONE RECORDING / NO AI");
}
// Teaching: progress, and that nothing of it leaves the device.
static void teach_page(void){
    static const char *const step[]={"SAMPLE 1 OF 3","SAMPLE 2 OF 3","SAMPLE 3 OF 3"};
    int n=kws_words.count;
    centre(560,10,muted(),"TEACH WAKE WORD");
    centre(760,8,amber(),"SAY IT 3 TIMES");
    centre(1000,20,ink,"COMPUTER");
    for(int i=0;i<3;i++)rect(444+i*192,1310,168,24,i<n?amber():rule());
    centre(1400,8,ink,step[n<0?0:n>2?2:n]);
    centre(1520,6,wake_note==NOTE_BAD_SAMPLE?amber():muted(),wake_note==NOTE_BAD_SAMPLE?"TOO SHORT OR TOO LONG / AGAIN":"PAUSE AFTER EACH ONE");
    centre(1640,7,muted(),"ON THIS DEVICE / NOTHING SENT");
}
enum { DELETE_X=104, KEEP_X=740, DELETE_Y=1880, DELETE_W=596, DELETE_H=190 };
static void shell_workspace(void){
    int v=shell_view();
    if(v==SV_PREFS){settings_page();return;}
    if(v==SV_TEACH){
        teach_page();
    }else if(v==SV_RUN){
        run_page();
    }else if(v==SV_VOICE){
        draw_voice();
        rect(0,1560,1440,AUDIO_Y-1560,black);
        if(!run_view)text(104,1690,8,amber(),"TAP TITLE TO RESET");
    }else if(v==SV_ASKING){
        text(104,390,8,amber(),asked_follow?"FOLLOW-UP":"YOU SAID");
        wrap(600,118,9,ink,asked_text,9,22);
    }else if(v==SV_ANSWER){
        text(104,390,8,amber(),transcript?"TRANSCRIPT":log_asks?"DELETE LAST ENTRY?":answer_follow?"MAJEL":"STATUS");
        if(transcript && local_tenths>=0){
            int end=seconds(860,410,6,muted(),local_tenths);
            (void)end;
            if(local_ask)text(104,1730,7,muted(),"NO LOCAL COMMAND");
            else if(run_view)text(104,1730,7,muted(),"ON THIS DEVICE / NOTHING SENT");
        }
        int y=600;
        if(answer_follow && asked_text[0] && !log_asks)y=wrap(y,82,7,muted(),asked_text,3,28)+84;
        // Long answers smaller: up to 400 cells fit above the footer.
        if(length(answer_text)<=170)wrap(y,111,8,ink,answer_text,8,25);
        else wrap(y,78,6,ink,answer_text,15,33);
        if(log_asks){
            rect(DELETE_X,DELETE_Y,DELETE_W,DELETE_H,amber());
            text(DELETE_X+(DELETE_W-35*12)/2,DELETE_Y+(DELETE_H-84)/2,12,black,"DELETE");
            rect(KEEP_X,DELETE_Y,DELETE_W,DELETE_H,dim);
            text(KEEP_X+(DELETE_W-23*12)/2,DELETE_Y+(DELETE_H-84)/2,12,ink,"KEEP");
        }else if(answer_follow && intelligence && !lab_speak_busy()){
            if(speak_result==SPEAK_OK)right_label(1336,395,7,amber(),"READ ALOUD >");
            else if(speak_result==SPEAK_SYNTH_FAILED){
                text(935,395,7,muted(),"TTS");num(1110,395,7,muted(),synth_code);
            }else right_label(1336,395,7,muted(),"AUDIO FAIL");
        }
#ifdef LAB_APP
    }else if(v==SV_TRIAL){
        trial_wait();
#endif
    }else if(v==SV_WORK)composition();
    else desktop();
}
static void shell_draw(void){
#ifdef LAB_APP
    // Straight over the last picture, without a black moment in between.
    if(shell_view()==SV_APP){
        accent=amber();
        if(app_blit(0))rect(0,TOP_RAIL,1440,AUDIO_Y-TOP_RAIL,black);
        app_drawn=1;
        shell_header();
        shell_footer(0);
        return;
    }
    app_drawn=0;
#endif
    rect(0,0,1440,2560,black);
    accent=amber();
    shell_workspace();
    shell_header();
    shell_footer(0);
}
static void shell_clear(void){
    prefs=0;run_view=0;path_told=-1;page_text[0]=0;view_on=0;view_metrics=VIEW_ALL;view_color=COLOR_GREEN;
    answer_dismiss();transcript=asked_follow=0;local_tenths=-1;
    for(usize i=0;i<sizeof answer_text;i++)answer_text[i]=0;
    levels_clear();
    speak_result=SPEAK_OK;
}
static int shell_tap(int x,int y,int asleep){
    if(y<TOP_RAIL && x>=350 && x<=1060)return TAP_HOME;
    if(home==HOME_NONE || home==HOME_SETUP)return TAP_OTHER;
#ifdef LAB_APP
    // The program gets this finger from app_finger_event(), nobody else does.
    if(y>=TOP_RAIL && y<AUDIO_Y && shell_view()==SV_APP)return TAP_OTHER;
#endif
    if(lab_speak_busy())return TAP_SPEECH_STOP;
    if(y>=AUDIO_Y)return footer_tap(asleep);
    if(asleep)return TAP_OTHER;
    if(y<TOP_RAIL && x>1130){
        // Only reported: the service closes the microphone first and then
        // shows or leaves a page. Not while a request or a reply runs.
        if(PCM_CLOCK-shell_since<250)return TAP_OTHER;
        if(prefs)return prefs==PAGE_MAIN?TAP_SETTINGS_CLOSE:TAP_PAGE_BACK;
#ifdef LAB_APP
        // A program may take the model a minute.
        if(home==HOME_ASKING && trial.on && trial.phase==TRIAL_ASKING)return TAP_SETTINGS_OPEN;
#endif
        if(shell_busy() && !lab_voice_listening() && wake_mode!=WAKE_TEACH)return TAP_OTHER;
        return TAP_SETTINGS_OPEN;
    }
    // The Wi-Fi symbol opens the WI-FI page, as the gear opens the settings.
    // On any settings page, including this one, it does nothing. A recording
    // or AUTO that is listening is reported so the service can close it first.
    if(y<TOP_RAIL && x<300){
        if(prefs || PCM_CLOCK-shell_since<250)return TAP_OTHER;
        if(shell_busy() && !lab_voice_listening() && wake_mode!=WAKE_TEACH)return TAP_OTHER;
        shell_since=PCM_CLOCK;
        return TAP_WIFI_OPEN;
    }
    if(prefs){
        if(back_hit(x,y))return PCM_CLOCK-shell_since<250?TAP_OTHER:TAP_PAGE_BACK;
        if(prefs==PAGE_WIFI){
            if(PCM_CLOCK-shell_since<250)return TAP_OTHER;
            if(wifi_can_unlock() && x>=104 && x<1336 && y>=WIFI_UNLOCK_Y && y<WIFI_UNLOCK_Y+WIFI_UNLOCK_H){
                shell_since=PCM_CLOCK;
                return TAP_WIFI_UNLOCK;
            }
            if(x>=104 && x<1336 && y>=WIFI_SCAN_Y && y<WIFI_SCAN_Y+WIFI_UNLOCK_H){
                shell_since=PCM_CLOCK;
                return TAP_WIFI_SCAN;
            }
            return TAP_OTHER;
        }
        if(prefs==PAGE_SCAN)return PCM_CLOCK-shell_since>=250 && x>=104 && x<1336 && y>=SCAN_QUIT_Y &&
            y<SCAN_QUIT_Y+WIFI_UNLOCK_H?TAP_PAGE_BACK:TAP_OTHER;
        if(prefs==PAGE_POWER || prefs==PAGE_CONFIRM){
            if(PCM_CLOCK-shell_since<250)return TAP_OTHER;
            return power_tap(x,y);
        }
#ifdef LAB_APP
        if(prefs==PAGE_APP)return PCM_CLOCK-shell_since>=250 && (!trial.on || trial.spoken) && x>=104 && x<1336 && y>=TRIAL_KEY_Y &&
            y<TRIAL_KEY_Y+TRIAL_KEY_H?TAP_APP_START:TAP_OTHER;
#endif
        if(prefs==PAGE_HARDWARE || y<PREF_Y || x<70 || x>1370 || PCM_CLOCK-shell_since<250)return TAP_OTHER;
        int i=(y-PREF_Y)/PREF_H;
        if(i>=pref_rows() || !pref_allowed(i+=pref_first()))return TAP_OTHER;
        shell_since=PCM_CLOCK;
#ifdef LAB_APP
        if(prefs==PAGE_TESTS && i==TEST_PROGRAM)return TAP_APP_PAGE;
#endif
        if(prefs==PAGE_TESTS)return i==TEST_TEXT_ONLY?TAP_TEXT_ONLY:i==TEST_MIC?TAP_SPEAK:TAP_PAGE_HARDWARE;
        switch(i){
        case PREF_TRANSCRIPTION:return speech_local?TAP_MODE_OPENAI:TAP_MODE_LOCAL;
        case PREF_ENGINE:return TAP_ENGINE;
        case PREF_INTELLIGENCE:return TAP_INTELLIGENCE;
        case PREF_INPUT:return TAP_INPUT;
        case PREF_REPLIES:return TAP_REPLIES;
        case PREF_SPEECH:return TAP_PAGE_SPEECH;
        case PREF_TESTS:return TAP_PAGE_TESTS;
        case PREF_WAKE:return TAP_TEACH;
        case PREF_POWER:return TAP_PAGE_POWER;
        case PREF_WIFI:return TAP_PAGE_WIFI;
        default:return TAP_OTHER;
        }
    }
    if(y<TOP_RAIL)return TAP_OTHER;
    int v=shell_view();
    // M10c: the stopwatch keys and the time value on the desktop. Both run
    // the same handler as a validated model call.
    if(v==SV_WORK){
        struct ws_geometry g;
        char t[9];
        composition_geometry(&g,t);
        int a=ws_hit(&g,x,y);
        return a==SW_START?TAP_SW_START:a==SW_PAUSE?TAP_SW_PAUSE:a==SW_RESUME?TAP_SW_RESUME:
            a==SW_RESET?TAP_SW_RESET:TAP_OTHER;
    }
    if(v==SV_DESKTOP && chip_shown()){
        struct ws_rect chip={WS_CHIP_X,WS_CHIP_Y,WS_CHIP_W,WS_CHIP_H};
        if(ws_inside(&chip,x,y))return TAP_SW_OPEN;
    }
    if(v==SV_ANSWER && log_asks){
        struct ws_rect key={DELETE_X,DELETE_Y,DELETE_W,DELETE_H},keep={KEEP_X,DELETE_Y,DELETE_W,DELETE_H};
        if(PCM_CLOCK-answer_at<VOICE_GUARD)return TAP_OTHER;
        // KEEP is the same as the title: back to the desktop, nothing deleted.
        return ws_inside(&key,x,y)?TAP_LOG_DELETE:ws_inside(&keep,x,y)?TAP_HOME:TAP_OTHER;
    }
    if(answer_text[0] && answer_follow && intelligence && home==HOME_READY &&
       speak_result==SPEAK_OK && x>=770 && y<560 && y>=TOP_RAIL &&
       PCM_CLOCK-answer_at>=VOICE_GUARD)return TAP_READ_ALOUD;
#ifdef LAB_APP
    // Back to the program that runs underneath.
    if(v==SV_ANSWER && app_rgb && PCM_CLOCK-answer_at>=VOICE_GUARD){answer_dismiss();lab_render();}
#endif
    return TAP_OTHER;
}
