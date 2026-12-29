// M13 start, seen from privacy and POWER: what leaves the device when the only
// local model turns out unusable after the person has already seen LOCAL, and
// what a refused or late confirmation still does. Same stage as
// tests/m13_flow.h; tests/m13_start.py puts them in there.
// Network workers are counted separately: 'stt' carries audio, 'ask' text.
static int calls_of(const char *kind){
    FILE *f=fopen("net-calls","r");
    char line[32];
    int n=0;
    if(!f)return 0;
    while(fgets(line,sizeof line,f)){line[strcspn(line,"\n")]=0;n+=!strcmp(line,kind);}
    fclose(f);
    return n;
}
#define SENT(audio,words) (calls_of("stt")==(audio) && calls_of("ask")==(words))
static void report(const char *at){
    char seen[160];
    snprintf(seen,sizeof seen,"%s",m11_answer());
    for(char *c=seen;*c;c++)if(*c&0x80)*c='_';          // display bytes are not UTF-8
    fprintf(stderr,"  %s: speech %s, intelligence %s, model %s, mic %d, opened %d, sent audio %d text %d, answer '%s'\n",at,
        speech_local?"LOCAL":"OPENAI",intelligence?"OPENAI":"OFF",stt_state_name(),m11_mic(),m11_opens,
        calls_of("stt"),calls_of("ask"),seen);
}
// Online, the person sees LOCAL and AI OFF while Whisper Base is copied.
static void s_loading(void){
    run_ms(50);splash();online();run_ms(300);
    check(speech_local && !intelligence && stt_state==STT_LOADING && !m11_answer()[0]);
}
static void s_broken(void){put("slow-whisper",NULL);until(stt_state!=STT_LOADING,20000);run_ms(300);}
static void s_speak(void){say(SAY_PLAIN);run_ms(8000);until(!worker && !transcribing && !voice_asking,60000);m11_hush();}
// The page still open never had room for the message about OPENAI.
static void s_text(void){
    s_loading();
    gear();row(ROW_TESTS);check(page==PAGE_TESTS);shot("tests-loading");
    s_broken();report("model unusable, page still open");shot("tests-after");
    row(0);                                             // TEXT ONLY
    if(m11_mic())s_speak();
    report("after TEXT ONLY");
    check(SENT(0,0) && !m11_opens);
    puts("Damaged Whisper while SYSTEM TESTS is open: TEXT ONLY sends no audio unannounced PASS");
}
// AUTO chosen while LOCAL and AI OFF were shown.
static void s_auto(void){
    s_loading();
    gear();row(ROW_INPUT);check(auto_on);shot("auto-loading");
    s_broken();report("model unusable, page still open");
    gear();run_ms(1000);
    report("settings closed");
    if(m11_mic()){say(SAY_TEACH);run_ms(12000);m11_hush();run_ms(1000);say(SAY_COMMAND);run_ms(8000);until(!worker,60000);m11_hush();}
    report("after one spoken instruction");
    check(SENT(0,0) && !m11_opens);
    puts("AUTO chosen under LOCAL / AI OFF: a damaged model opens no microphone and sends nothing PASS");
}
static void s_auto_closed(void){
    s_loading();
    gear();row(ROW_INPUT);gear();
    check(auto_on && !m11_opens);
    s_broken();report("model unusable");
    home();gear();gear();run_ms(1000);                  // only looked at the settings
    report("settings opened and closed");
    check(SENT(0,0) && !m11_opens);
    puts("AUTO wish from before the damage opens no microphone later PASS");
}
// A fault names itself, OPENAI only by the person's own tap.
static void s_named_end(void){
    s_broken();report("model unusable");
    check(speech_local && !intelligence && strstr(m11_answer(),"LOCAL MODEL"));
    check(strstr(m11_answer(),"CHOOSE OPENAI IN SETTINGS"));
    check(!m11_opens && SENT(0,0));
    printf("%s: LOCAL stays, cause and way out are named PASS\n",scenario);
}
static void s_named(void){s_loading();s_named_end();}
// Engine there, model file not: known a few passes after LOCAL was shown.
static void s_incomplete(void){
    pass_at(__LINE__);check(speech_local && !intelligence && stt_state==STT_LOADING);
    online();s_named_end();
}
// Known before the first picture: only one file of a model, or a wrong length.
static void s_early(void){
    pass_at(__LINE__);online();run_ms(300);report("started");
    check(speech_local && !intelligence && stt_state==STT_MISSING && strstr(m11_answer(),"CHOOSE OPENAI IN SETTINGS"));
    home();run_ms(500);footer();run_ms(500);
    check(!m11_opens && SENT(0,0));
    gear();row(ROW_TRANSCRIPTION);check(!speech_local);  // the way out works
    printf("%s: LOCAL stays, nothing opened or sent, OPENAI by a tap PASS\n",scenario);
}
static void s_whisper(void){
    run_ms(300);splash();run_ms(60);report("started");
    check(stt_ready() && stt_engine==ENGINE_WHISPER && speech_local && !intelligence);
    check(strstr(m11_answer(),"WHISPER BASE IS USED") && !m11_opens && SENT(0,0));
    gear();run_ms(300);check(!strcmp(m13_engine_note(),"LOCAL / PARAKEET INCOMPLETE"));
    puts("Damaged Parakeet next to a good Whisper: named, stays LOCAL PASS");
}
static void s_storage(void){
    s_loading();
    stt_b_pause();stt_state=STT_STORAGE;                // as stt_load_step() when the mount fails
    run_ms(300);report("storage failed");
    check(speech_local && !intelligence && strstr(m11_answer(),"LOCAL MODEL"));
    check(strstr(m11_answer(),"CHOOSE OPENAI IN SETTINGS"));
    check(!m11_opens && SENT(0,0));
    puts("Storage error while loading: LOCAL stays, cause and way out are named PASS");
}
// The message about POWER must not swallow the one about the model.
static void s_refused(void){
    run_ms(100);online();run_ms(200);
    check(!strncmp(m11_answer(),"POWER OFF FAILED.",17));
    report("first message");
    int named=0;
    for(int i=0;i<1500;i++){run_ms(10);named|=!!strstr(m11_answer(),"LOCAL MODEL");}
    report("15 s later");
    check(named && speech_local && !intelligence);
    check(!power_closing && !m11_opens && SENT(0,0));
    puts("Refused power off and damaged Whisper: both are named PASS");
}
// The second message waits while an answer is read, and comes afterwards.
static void s_reading(void){
    run_ms(100);online();run_ms(200);
    check(!strncmp(m11_answer(),"POWER OFF FAILED.",17));
    until(stt_state==STT_DAMAGED,20000);
    run_ms(2000);home();lab_qa("ES IST ZWOELF.");
    run_ms(30000);check(!strcmp(m11_answer(),"ES IST ZWOELF."));
    home();
    int named=0;
    for(int i=0;i<1000;i++){run_ms(10);named|=!!strstr(m11_answer(),"LOCAL MODEL");}
    check(named && !m11_opens && SENT(0,0));
    puts("An answer within the first seconds stays, the model message follows after it PASS");
}
// Explicit choices during the copy survive its failure.
static void s_choice(void){
    s_loading();
    gear();row(ROW_INTELLIGENCE);row(ROW_INTELLIGENCE);check(!intelligence && speech_local);
    s_broken();check(speech_local && !intelligence);
    gear();run_ms(500);
    check(strstr(m11_answer(),"DAMAGED") && speech_local && !intelligence);
    home();gear();row(ROW_INTELLIGENCE);gear();check(intelligence && speech_local);
    for(int i=0;i<3;i++){footer();run_ms(500);}
    check(!m11_opens && SENT(0,0));
    // The way out is the person's own tap, and then it does send.
    gear();row(ROW_TRANSCRIPTION);check(!speech_local);
    gear();run_ms(500);footer();check(m11_mic());s_speak();
    check(SENT(1,1));
    puts("Own choice during the copy stays LOCAL, OPENAI only by a tap: 1 audio, 1 text PASS");
}
// The microphone is open for a level test while the copy waits.
static void s_mic(void){
    s_loading();
    gear();row(ROW_TESTS);row(1);
    check(run==RUN_MIC && m11_mic() && stt_state==STT_LOADING);
    put("slow-whisper",NULL);
    say(SAY_PLAIN);until(!m11_mic(),20000);m11_hush();
    until(stt_state==STT_DAMAGED,20000);run_ms(3000);
    report("after MIC TEST");
    check(SENT(0,0) && !worker && m11_wiped());
    puts("MIC TEST begun before the damage was known: nothing kept, nothing sent PASS");
}
// A LOCAL recording is running when the engine is lost and the start default
// would turn to OPENAI. Forced: the service never loads during a recording.
static void s_turn(void){
    begin();
    for(int ask=0;ask<2;ask++){
        gear();if(intelligence!=ask)row(ROW_INTELLIGENCE);
        if(ask){gear();footer();}else{row(ROW_TESTS);row(0);}
        check(m11_mic() && turn_local);
        say(SAY_PLAIN);until(m11_speaking(),5000);
        stt_ram[0]=stt_ram[1]=0;stt_state=STT_DAMAGED;stt_b_installed=0;start_waits=1;
        until(!m11_mic(),20000);m11_hush();run_ms(3000);
        report(ask?"question":"text only");
        check(SENT(0,0) && !locals_() && !worker && m11_wiped());
        stt_ram[0]=stt_ram[1]=1;stt_state=STT_READY;stt_b_installed=1;speech_local=1;
        home();run_ms(12000);home();
    }
    puts("LOCAL recording running when the engine is lost: 0 audio, 0 text PASS");
}
static void pin(const char *code){
    for(;*code;code++){int k=*code=='0'?10:*code-'1';touch(key_x(k),key_y(k));run_ms(60);}
    touch(key_x(11),key_y(11));run_ms(60);
}
static void s_pin(void){
    run_ms(50);splash();check(locked && stt_state==STT_LOADING);
    int from=stt_small_percent(&stt_a);
    pin("9999");
    check(locked && attempts==1 && !digits[0] && stt_state==STT_LOADING && !connecting);
    pin("0123");check(locked && attempts==1);           // the waiting time holds
    run_ms(3000);
    put("net-test","#!/bin/sh\necho \"${2:-ask}\" >> net-calls\necho WIFI ONLINE\nexec sleep 60\n");chmod("net-test",0755);
    pin("0123");
    check(!locked && !attempts && stt_small_percent(&stt_a)>=from);
    until(resident,5000);
    put("slow-whisper",NULL);
    until(stt_b_state==STT_READY && stt_state==STT_READY,20000);run_ms(300);
    check(speech_local && !intelligence && !m11_opens && calls_of("stt")==0 && !digits[0]);
    puts("Wrong PIN, waiting time and right PIN during the copy: online, models complete PASS");
}
// Refused by the service: the storage gets free and the stuck task ends by
// itself, nothing may come back to the old wish.
static void s_again(void){
    begin();
    for(int stuck=0;stuck<2;stuck++){
        pid_t pid=0;
        if(!stuck)put("storage-busy","");
        power_open();
        if(stuck){
            pid=fork();
            if(!pid){for(;;)pause();}
            worker=pid;netfd=open("/dev/null",O_RDONLY);netcancel=1;netlimit=m11_now+100000;reusing=1;
        }
        row(POWER_OFF-1);yes();run_ms(100);check(power_closing);
        yes();yes();run_ms(3000);check(!power_closing && page==PAGE_POWER);
        put("storage-busy",NULL);
        if(stuck){kill(pid,SIGKILL);until(!worker,3000);}
        run_ms(120000);
        check(!power_closing && page==PAGE_POWER && resident);
        gear();gear();check(!page);run_ms(5000);
    }
    check(SENT(0,0));
    ask_for(POWER_OFF);expect_end(82,"Refused twice, then free for 120 s: no second try without a new confirmation PASS");yes();
    ends();
}
// The question ends after 30 s; the key counts up to then and not later.
static void s_late(void){
    begin();
    for(int late=0;late<=400;late+=40){
        ask_for(POWER_OFF);
        while(m11_now<power_since+30020+late)pass_at(__LINE__);
        yes();run_ms(100);
        check(!power_closing && page!=PAGE_CONFIRM && page!=PAGE_POWER);
        run_ms(500);home();home();
    }
    ask_for(POWER_OFF);
    while(m11_now<power_since+29900)pass_at(__LINE__);
    expect_end(82,"Confirmation after 30.02 to 30.42 s does nothing, after 29.9 s it counts PASS");yes();
    ends();
}
// CANCEL lies above WAKE WORD, WI-FI and POWER of the page it leads back to.
// The second half of a double tap must not reach them.
static void s_cancel(void){
    run_ms(100);splash();keypad(0);run_ms(600);
    for(int y=m13_no()-110;y<=m13_no()+110;y+=20)for(int gap=60;gap<=360;gap+=60){
        ask_for(POWER_OFF);touch(700,y);run_ms(gap);touch(700,y);run_ms(30);
        if(page!=PAGE_MAIN || locked || run || m11_mic())
            fprintf(stderr,"  second tap after %d ms at y %d: page %d keypad %d mic %d\n",gap,y,page,locked,m11_mic());
        check(page==PAGE_MAIN && !locked && !run && !m11_opens);
        run_ms(500);gear();
    }
    // At the end of the 30 s a late tap on the key does not reach SYSTEM TESTS.
    ask_for(POWER_OFF);until(page==PAGE_MAIN,31000);run_ms(300);yes();run_ms(30);
    check(page==PAGE_MAIN);run_ms(500);row(ROW_TESTS);check(page==PAGE_TESTS);
    puts("Double tap on CANCEL and a tap right after the 30 s: only the settings, no microphone, no keypad PASS");
}
#define START_SCENARIOS {"s-cancel",s_cancel},{"s-text",s_text},{"s-auto",s_auto},{"s-auto-closed",s_auto_closed},{"s-damaged",s_named}, \
    {"s-incomplete",s_incomplete},{"s-storage",s_storage},{"s-short",s_early},{"s-half",s_early},{"s-dir",s_early},{"s-link",s_early},{"s-half-whisper",s_early},{"s-whisper",s_whisper},{"s-refused",s_refused},{"s-reading",s_reading},{"s-choice",s_choice},{"s-mic",s_mic}, \
    {"s-turn",s_turn},{"s-pin",s_pin},{"s-again",s_again},{"s-late",s_late},
