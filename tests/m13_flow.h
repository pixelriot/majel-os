// M13 scenarios on the stage of tests/m11_flow.c: start and POWER from touch to
// the exit code PID 1 acts on. tests/m13_flow.py puts them in there.
extern void m13_boot_full(void),m13_word(void *),m13_forget(void);
extern const char *m13_engine_note(void);
extern int m13_boot(void),m13_loading(void),m13_pad(void),m13_closing(void),m13_view(void),m13_yes(void),m13_no(void);
static volatile int expected=-1;        // exit code the scenario waits for
static const char *passed;
static pid_t job;                      // must be gone at the end
static void m13_before(void){
    FILE *f=fopen("refused","r");
    int c=f?fgetc(f):0;
    char value[2]={(char)c,0};
    if(f){setenv("MAJEL_POWER",value,1);setenv("MAJEL_START","0000100",1);fclose(f);}
}
static void m13_ended(int code){
    if(code!=expected || worker || resident || child || m11_mic() || m11_opens!=m11_closes || !m11_wiped() ||
       (job && !kill(job,0))){
        fprintf(stderr,"FAIL %s: ended with %d instead of %d, worker %d resident %d\n",scenario,code,expected,(int)worker,(int)resident);
        exit(1);
    }
    puts(passed);
    exit(0);
}
#define ends() do{run_ms(8000);fail("service still runs",__LINE__);}while(0)
#define expect_end(code,text) do{passed=text;expected=code;}while(0)
#define yes() touch(700,m13_yes())
#define no() tap(700,m13_no())
static void volume(int down){
    struct {long sec,usec;unsigned short type,code;int value;} e[]={{0,0,1,115,down},{0,0,1,114,down},{0,0,0,0,0}};
    if(write(panel,e,sizeof e)!=sizeof e)exit(2);
}
// The keys count in real time (millis() of the renderer), here 2 s.
static void hold(void){
    for(int i=0;i<200;i++){power_since=m11_now;usleep(20000);pass_at(__LINE__);}
    fail("volume keys ignored",__LINE__);
}
static void power_open(void){gear();check(page==PAGE_MAIN);row(ROW_POWER);check(page==PAGE_POWER);}
static void ask_for(int wish){power_open();row(wish-1);check(page==PAGE_CONFIRM && power_wish==wish && m13_view()==wish);}
static void hang(void){put("net-test","#!/bin/sh\nexec sleep 60\n");}
static void m13_restart(void){
    run_ms(300);splash();
    // While AUTO listens: the gear closes the microphone, the restart ends the rest.
    begin();auto_ready();
    gear();shot("settings");check(!m11_mic());row(ROW_POWER);shot("power");
    row(0);shot("confirm-restart");
    expect_end(81,"RESTART: microphone closed, Wi-Fi and workers ended, exit code 81 PASS");yes();
    ends();
}
static void m13_off(void){run_ms(300);splash();ask_for(POWER_OFF);shot("confirm-off");expect_end(82,"POWER OFF: exit code 82 PASS");yes();ends();}
static void m13_recovery(void){run_ms(300);splash();ask_for(POWER_RECOVERY);shot("confirm-recovery");expect_end(0,"RECOVERY: exit code 0 as with the volume keys PASS");yes();ends();}
// Recovery stays reachable with a dark display, and the light is on again for it.
static void screen_lit(void){if(m11_dark)fail("panel left off at the end",__LINE__);}
static void m13_dark(void){
    run_ms(300);splash();key();check(screen_off && m11_dark);
    atexit(screen_lit);
    expect_end(0,"Volume keys with a dark display: recovery, light on PASS");
    volume(1);hold();
}
// 2.40: also when the driver refuses to light the panel, nothing else gets through.
static void m13_dark_stuck(void){
    run_ms(300);splash();key();check(screen_off && m11_dark);
    m11_blank_refused=2;key();check(screen_off && m11_dark && !page);
    expect_end(0,"Volume keys with a panel that stays off: recovery PASS");
    volume(1);hold();
}
static void m13_cancel(void){
    begin();
    for(int wish=POWER_RESTART;wish<=POWER_RECOVERY;wish++){
        ask_for(wish);no();check(page==PAGE_MAIN && !power_closing);gear();check(!page);
        ask_for(wish);gear();check(page==PAGE_POWER && !power_closing);gear();check(page==PAGE_MAIN);gear();
        // "<" beside the title does the same, one page at a time, and an old wish is not confirmed.
        ask_for(wish);tap(130,400);check(page==PAGE_POWER && !power_closing);yes();check(page!=PAGE_CONFIRM && !power_closing);
        if(page==PAGE_POWER)tap(130,400);
        check(page==PAGE_MAIN);gear();
        ask_for(wish);home();check(!page && !power_closing);
        ask_for(wish);run_ms(31000);check(page==PAGE_MAIN);gear();     // nobody answered
        // Around the keys and in the footer nothing happens.
        ask_for(wish);tap(20,m13_yes());tap(720,1000);tap(720,2350);tap(700,(m13_yes()+m13_no())/2);
        check(page==PAGE_CONFIRM && !power_closing);no();gear();
    }
    power_open();gear();check(page==PAGE_MAIN);gear();
    run_ms(3000);
    check(!m11_opens && !nets() && !locals_() && home_state()==HOME_READY && resident);
    puts("CANCEL, gear, MAJEL OS and 30 s without an answer: back in the settings or the desktop, nothing ended PASS");
}
static void m13_double(void){
    run_ms(300);splash();
    for(int i=0;i<3;i++){
        power_open();
        int y=m11_row(i);
        touch(700,y);run_ms(120);touch(700,y);run_ms(120);touch(700,y);run_ms(300);
        check(page==PAGE_CONFIRM && !power_closing);
        no();gear();
        // Right after the page appeared even its key does nothing.
        power_open();touch(700,y);run_ms(100);yes();run_ms(100);yes();run_ms(700);
        check(page==PAGE_CONFIRM && !power_closing);
        no();gear();
    }
    ask_for(POWER_OFF);expect_end(82,"Double and triple taps: never past the question, one confirmation counts once PASS");yes();yes();yes();
    ends();
}
static void m13_busy(void){
    begin();
    put("storage-busy","");
    ask_for(POWER_OFF);yes();run_ms(500);
    check(power_closing && m13_closing());shot("closing");
    home();tap(700,m13_no());check(power_closing);     // no way around it
    run_ms(1500);
    check(!power_closing && !m13_closing() && page==PAGE_POWER && strstr(m11_page_text(),"STORAGE IS BUSY"));
    shot("busy");
    check(resident && home_state()==HOME_READY);
    gear();gear();run_ms(300);check(!page);
    // A task that does not end.
    put("storage-busy",NULL);
    power_open();
    pid_t pid=fork();
    if(!pid){for(;;)pause();}
    int p[2];check(!pipe(p));close(p[1]);
    worker=pid;netfd=open("/dev/null",O_RDONLY);close(p[0]);netcancel=1;netlimit=m11_now+100000;reusing=1;
    row(0);yes();run_ms(1000);
    check(power_closing && worker==pid);
    run_ms(1500);
    check(!power_closing && page==PAGE_POWER && strstr(m11_page_text(),"TASK DID NOT END"));
    kill(pid,SIGKILL);until(!worker,3000);
    // Now it works.
    row(0);check(page==PAGE_CONFIRM);expect_end(81,"Busy storage and a stuck task: nothing done, reason shown, still usable, next try works PASS");yes();
    ends();
}
static void m13_jobs(void){
    run_ms(300);splash();
    power_open();
    hang();chmod("net-test",0755);
    network_job((const unsigned char*)"SCAN",4,0);check(worker);
    pid_t pid=worker;
    run_ms(500);check(worker==pid);job=pid;
    row(0);expect_end(81,"Running network job: ended before the exit code PASS");yes();
    ends();
}
static void m13_volume(void){
    run_ms(300);splash();
    put("storage-busy","");
    ask_for(POWER_OFF);yes();run_ms(100);check(power_closing);
    expect_end(0,"Both volume keys while closing: recovery, not the wish PASS");
    volume(1);hold();
    
}
static void m13_words(void){
    // Neither the model nor a signed USB command knows these actions.
    static const char *const no_calls[]={"power off","power restart","restart","poweroff","reboot recovery","display power balanced keep",
        "stopwatch restart","settings power"};
    struct tool_call c;
    for(unsigned i=0;i<sizeof no_calls/sizeof *no_calls;i++)check(!tool_record_parse(no_calls[i],&c));
    begin();
    // Out of place the events do nothing: no page, wrong page.
    for(int at=PAGE_NONE;at<=PAGE_POWER;at++){
        page_show(at);
        power_event(TAP_POWER_CONFIRM);power_event(TAP_POWER_CANCEL);
        check(!power_closing && page==at);
        if(at!=PAGE_POWER){power_event(TAP_POWER_OFF);check(page==at);}
    }
    page_show(PAGE_NONE);
    lab_answer("POWER OFF. RESTART. RECOVERY.");run_ms(2000);
    check(!power_closing && !page);
    puts("Model text, unknown calls and events out of place never lead to a power action PASS");
}
static int key_x(int k){return 120+400*(k%3)+190;}
static int key_y(int k){return 760+340*(k/3)+160;}
static void m13_pin(void){
    // Whisper Base is still being copied, Parakeet has not even begun.
    // The animation fills the display meanwhile and moves.
    run_ms(50);
    check(locked && m13_boot()==1);
    check(stt_state==STT_LOADING && speech_local && !intelligence);
    static unsigned char before[2560*5760];
    memcpy(before,m11_frame(),sizeof before);
    run_ms(260);
    check(memcmp(before,m11_frame(),sizeof before)!=0 && locked && m13_boot()==1);
    shot("pin-while-loading");
    // A tap only leaves the picture, here beside all keys.
    touch(700,300);run_ms(60);
    check(locked && !m13_boot() && m13_pad()==0 && !digits[0] && stt_state==STT_LOADING);
    int from=stt_small_percent(&stt_a);
    for(int i=0;i<3;i++){touch(key_x(i),key_y(i));run_ms(60);check(m13_pad()==i+1);}
    check(!strcmp(digits,"123") && stt_state==STT_LOADING && stt_small_percent(&stt_a)>=from);
    tap(700,2300);                                              // CONTINUE OFFLINE
    check(!locked && home_state()==HOME_OFFLINE && m13_loading()>=0 && !m13_boot());
    shot("offline-while-loading");
    // Offline works meanwhile.
    gear();check(page==PAGE_MAIN);gear();footer();check(!m11_opens && stt_state==STT_LOADING);
    keypad(0);
    put("slow-whisper",NULL);
    until(stt_b_state==STT_READY && stt_state==STT_READY,20000);run_ms(100);
    check(m13_loading()<0 && speech_local && !intelligence && !m11_opens && !nets());
    puts("PIN from the first pass on, offline start and settings while the models load PASS");
}
// Without a touch: until both models are there, ONLINE for a moment, keypad.
static void m13_splash(void){
    int online=0,early=0,pictures=0;long began=m11_now;
    run_ms(50);check(m13_boot()==1);put("slow-whisper",NULL);
    long from=m11_now;
    while(m13_boot()){
        early|=m13_boot()==2 && (stt_state!=STT_READY || stt_b_state!=STT_READY);
        if(m13_boot()==2 && !online){online=1;from=m11_now;shot("splash-online");}
        check(locked && !digits[0] && !m11_opens && m11_now-began<15000);
        // Drawn over the last picture it is the same as on a cleared screen.
        if(pictures<40 && m13_boot()){
            static unsigned char over[2560*5760];
            lab_render();memcpy(over,m11_frame(),sizeof over);
            m13_boot_full();check(!memcmp(over,m11_frame(),sizeof over));
            pictures++;
        }
        pass_at(__LINE__);
    }
    check(online && !early && pictures>5 && m11_now-from>=400 && m11_now-from<=700);
    check(locked && m13_pad()==0 && !nets());run_ms(300);
    touch(key_x(0),key_y(0));run_ms(60);check(m13_pad()==1);
    puts("Animation on the whole display until both models are ready, then the keypad PASS");
}
static void m13_pin_volume(void){
    run_ms(50);check(locked && stt_state==STT_LOADING);
    expect_end(0,"Both volume keys while the first model loads: recovery PASS");
    volume(1);hold();
    
}
static void m13_pin_off(void){
    run_ms(50);splash();tap(700,2300);check(!locked && stt_state==STT_LOADING);
    ask_for(POWER_OFF);expect_end(82,"POWER OFF while the first model loads PASS");yes();
    ends();
}
static void m13_empty(void){
    run_ms(50);
    check(!locked && !m13_boot() && home_state()==HOME_EMPTY && !m11_answer()[0]);
    run_ms(3000);
    check(!m11_answer()[0]);shot("empty");
    puts("Nothing set up: desktop at once, no error message PASS");
}
static void m13_model(void){
    // Damaged and slow: the keypad has long been answered when it turns out.
    run_ms(50);
    check(speech_local && !intelligence && stt_state==STT_LOADING);
    put("slow-whisper",NULL);
    until(stt_state==STT_DAMAGED,20000);run_ms(100);
    check(!strcmp(m11_answer(),"LOCAL MODEL INCOMPLETE OR DAMAGED. INSTALL IT AGAIN VIA USB OR CHOOSE OPENAI IN SETTINGS."));
    check(!m11_opens && !nets() && speech_local && !intelligence);   // never OPENAI by itself
    shot("model-damaged");
    home();run_ms(2000);check(!m11_answer()[0]);
    puts("Slow and damaged Whisper: usable meanwhile, cause named once, nothing recorded or sent PASS");
}
static void m13_profile(void){
    run_ms(100);splash();
    check(!locked && home_state()==HOME_EMPTY && strstr(m11_answer(),"WIFI PROFILE DAMAGED"));
    shot("profile-damaged");
    home();ask_for(POWER_RECOVERY);expect_end(0,"Unreadable profile: cause and way out shown, MAJEL works offline PASS");yes();
    ends();
}
static void m13_refused(void){
    run_ms(100);
    check(!strncmp(m11_answer(),"POWER OFF FAILED.",17) && !getenv("MAJEL_POWER"));
    shot("refused");
    run_ms(60000);check(!power_closing);                        // no second try by itself
    puts("Refused power off: named after the new start, no repetition PASS");
}
// The word taught through the real detector, saved, forgotten and loaded.
static void m13_keep(void){
    static unsigned char word[SETTINGS_WORD],back[SETTINGS_WORD];
    begin();
    page_event(TAP_SETTINGS_OPEN);check(page==PAGE_MAIN);run_ms(500);
    row(ROW_INTELLIGENCE);row(ROW_REPLIES);check(intelligence && lab_wake_replies());
    row(ROW_ENGINE);row(ROW_ENGINE);check(stt_engine==ENGINE_WHISPER);
    row(ROW_INPUT);check(auto_on);gear();
    say(SAY_TEACH);
    until(m11_wake()==LISTEN,15000);m11_hush();
    struct stat st;
    check(stat("tp-phone/settings.v1",&st) || !set_saved.word);     // never beside an open microphone
    gear();run_ms(1000);check(!m11_mic() && set_saved.word && !stat("tp-phone/settings.v1",&st));
    m13_word(word);
    m13_forget();set_engine=0;stt_b_threads=4;
    memset(&set_saved,0,sizeof set_saved);
    check(settings_load()==1 && lab_wake_trained() && lab_wake_replies() && set_engine==1+ENGINE_WHISPER);
    m13_word(back);check(!memcmp(word,back,sizeof word));
    // A valid checksum does not make senseless values usable.
    for(int i=0;i<4;i++){
        memcpy(back,word,sizeof back);
        float nan=0;nan/=nan;
        int len=i==1?121:-1;
        if(!i)memcpy(back+400,&nan,4);
        else if(i<3)memcpy(back+17280,&len,4);
        else memcpy(back+17296,&nan,4);
        check(!lab_wake_word_set(back,sizeof back));
        m13_word(back);check(!memcmp(word,back,sizeof word));
    }
    // 2.26: everything on the page is in the file, each choice of its own.
    check(set_ai==AI_OPENAI && !set_route && auto_on);
    page_event(TAP_SETTINGS_OPEN);if(!page)gear();check(page==PAGE_MAIN);
    row(ROW_TRANSCRIPTION);check(!speech_local && set_route==ROUTE_OPENAI);
    row(ROW_INPUT);check(!auto_on);run_ms(1000);
    set_route=set_ai=0;auto_on=1;check(settings_load()==1);
    check(set_route==ROUTE_OPENAI && set_ai==AI_OPENAI && !auto_on);
    row(ROW_TRANSCRIPTION);check(speech_local && set_route==ROUTE_LOCAL);
    row(ROW_INPUT);check(auto_on);
    // Changed and closed at once: saved before the microphone opens.
    row(ROW_INPUT);run_ms(1000);check(!auto_on);set_next=m11_now+60000;
    touch(700,m11_row(ROW_INPUT));run_ms(300);check(!(set_saved.flags&FLAG_AUTO));touch(1260,140);run_ms(60);
    check(m11_mic() && set_saved.flags==(FLAG_REPLIES|FLAG_AUTO|ROUTE_LOCAL<<FLAG_ROUTE|AI_OPENAI<<FLAG_AI));
    run_ms(400);gear();
    // The word works after loading.
    gear();until(m11_mic(),3000);
    say(SAY_COMMAND);until(m11_heard(),20000);
    puts("All settings and the word saved with the microphone closed, loaded bytewise, still heard PASS");
}
// Starts with the settings of the last run, see BACK in tests/m13_flow.py.
static void back_start(int local,int ai,int aut){
    run_ms(100);
    check(locked && speech_local==local && intelligence==ai && auto_on==aut && stt_engine==ENGINE_WHISPER);
    splash();put("slow-whisper",NULL);
    until(stt_state!=STT_LOADING,20000);
    // Nobody has entered the PIN: whatever is stored, the microphone is closed.
    run_ms(15000);check(locked && !m11_opens && !nets() && !locals_());
}
static void m13_back(void){
    back_start(0,1,1);check(lab_wake_replies());
    online();run_ms(3000);check(locked && !m11_opens);
    keypad(0);until(m11_mic(),2000);
    check(m11_wake()==LISTEN && m11_opens==1);run_ms(500);
    expect_state("SAY COMPUTER");shot("back-listening");
    gear();check(!m11_mic());row(ROW_INPUT);gear();run_ms(3000);check(!auto_on && m11_opens==1);
    puts("OPENAI, INTELLIGENCE, SPOKEN and AUTO are back, listening starts only behind the PIN PASS");
}
static void m13_back_local(void){
    run_ms(100);check(speech_local && intelligence && auto_on);
    splash();online();keypad(0);run_ms(500);
    check(stt_state==STT_LOADING && !m11_opens);expect_state("LOADING MODEL");
    put("slow-whisper",NULL);until(m11_mic(),20000);
    check(stt_state==STT_READY && m11_wake()==LISTEN && m11_opens==1);
    // STOP ends AUTO as always, and that is what the next start finds.
    footer();run_ms(1000);check(!auto_on && !m11_mic() && !(set_saved.flags&FLAG_AUTO));
    puts("LOCAL and AUTO are back, listening waits for the model, STOP is stored PASS");
}
static void m13_back_active(void){
    back_start(1,1,0);online();keypad(0);run_ms(20000);
    check(!m11_opens);expect_state("TAP TO SPEAK");
    footer();check(m11_mic());
    puts("INTELLIGENCE is back, ACTIVE still waits for a tap PASS");
}
static void m13_back_tap(void){
    back_start(1,1,1);keypad(0);run_ms(5000);
    check(home_state()==HOME_OFFLINE && !m11_opens);
    gear();gear();run_ms(1000);check(!strcmp(m11_note(),"AUTO NEEDS WI-FI"));
    online();run_ms(20000);
    check(auto_on && !m11_opens);expect_state("TAP TO LISTEN");
    footer();check(m11_wake()==LISTEN);
    puts("Offline start: AUTO opens nothing, after the settings it waits for a tap PASS");
}
static void m13_back_damaged(void){
    back_start(1,1,1);online();keypad(0);run_ms(500);
    check(stt_state==STT_DAMAGED && strstr(m11_answer(),"LOCAL MODEL INCOMPLETE OR DAMAGED"));
    run_ms(30000);
    check(speech_local && !m11_opens && !nets() && !locals_());
    puts("Stored LOCAL and AUTO with a damaged model: never OPENAI, no microphone PASS");
}
static void m13_back_word(void){
    back_start(1,1,1);online();keypad(0);run_ms(20000);
    check(auto_on && !m11_opens);expect_state("TAP TO LISTEN");
    footer();check(m11_wake()==TEACH);
    puts("Stored AUTO without a taught word: teaching only after a tap PASS");
}
static void m13_back_old(void){
    back_start(1,0,0);check(lab_wake_replies() && lab_wake_trained() && !set_route && !set_ai);
    puts("File of 2.25: word, replies and engine stay, the rest starts with the defaults PASS");
}
static void m13_back_gone(void){
    run_ms(100);splash();
    check(speech_local && !intelligence);keypad(0);online();
    run_ms(12000);for(int i=0;i<3;i++)footer();
    check(speech_local && !m11_opens && !nets());
    puts("Stored LOCAL without any model: still LOCAL, nothing sent PASS");
}
#define M13_SCENARIOS {"back",m13_back},{"back-local",m13_back_local},{"back-active",m13_back_active},{"back-tap",m13_back_tap}, \
    {"back-damaged",m13_back_damaged},{"back-word",m13_back_word},{"back-old",m13_back_old},{"back-gone",m13_back_gone}, \
    {"keep",m13_keep}, {"restart",m13_restart},{"off",m13_off},{"recovery",m13_recovery},{"dark",m13_dark},{"dark-stuck",m13_dark_stuck},{"cancel",m13_cancel}, \
    {"double",m13_double},{"busy",m13_busy},{"jobs",m13_jobs},{"volume",m13_volume},{"words",m13_words},{"pin",m13_pin},{"splash",m13_splash}, \
    {"pin-volume",m13_pin_volume},{"pin-off",m13_pin_off},{"empty",m13_empty},{"model",m13_model},{"profile",m13_profile},{"refused",m13_refused},
