// M12 scenarios for tests/m11_flow.c: start with Parakeet, feedback from the
// word to the text, elapsed seconds, trimmed silence and the time limit.
// Included there; run by tests/m12_flow.py with its own speech records.
extern int m12_elapsed(void);
enum { SAY_LONG=5, SAY_LATE=6, SAY_LATE_LOUD=7 };
static void loaded(void){until(stt_b_state==STT_READY,20000);}
static void m12_start(void){
    put("slow-load","");
    run_ms(50);splash();
    check(stt_engine==ENGINE_PARAKEET && speech_local && !intelligence && !auto_on);
    until(stt_b_state==STT_LOADING,1000);
    int from=stt_b_percent();
    // The PIN dialog works while the copy goes on.
    keypad(1);check(locked);run_ms(500);
    check(stt_b_state==STT_LOADING && stt_b_percent()>=from && locked && !m11_opens);
    keypad(0);
    online();run_ms(500);
    gear();check(page==PAGE_MAIN && !m11_opens);shot("start-loading");
    // INTELLIGENCE is still a free choice, its value survives the end of the copy.
    row(ROW_INTELLIGENCE);check(intelligence);
    gear();expect_state("LOADING MODEL");expect_hint("MIC OFF");
    footer();run_ms(300);check(!m11_opens && !worker);
    put("slow-load",NULL);loaded();run_ms(5000);
    // Ready changes nothing by itself: no microphone, no request, no job.
    check(!m11_opens && !locals_() && !nets() && intelligence && speech_local && !auto_on);
    expect_state("TAP TO SPEAK");
    footer();check(m11_opens==1);turn(SAY_PLAIN);
    check(lines("engines")==1 && stt_stat.engine==ENGINE_PARAKEET && stt_stat.threads==4);
    puts("Start: Parakeet selected, PIN and settings during the copy, no microphone by loading PASS");
}
static void m12_damaged(void){
    until(stt_b_state==STT_DAMAGED,20000);
    run_ms(200);
    check(speech_local && stt_engine==ENGINE_PARAKEET && strstr(m11_answer(),"PARAKEET FILES DAMAGED"));
    shot("start-damaged");
    home();run_ms(3000);check(!m11_answer()[0]);        // named once
    splash();online();run_ms(300);
    gear();row(ROW_INTELLIGENCE);gear();
    int n=nets();
    footer();run_ms(1500);
    check(!m11_opens && !locals_() && nets()==n);       // no other engine, no cloud
    // The way out: ENGINE in the settings.
    gear();row(ROW_ENGINE);check(stt_engine==ENGINE_WHISPER && speech_local && intelligence);
    gear();run_ms(300);footer();check(m11_mic());
    turn(SAY_PLAIN);
    check(stt_stat.engine==ENGINE_WHISPER && stt_stat.threads==4);
    puts("Damaged Parakeet: named once, no other engine or cloud by itself, Whisper by hand PASS");
}
static void m12_feedback(void){
    loaded();online();run_ms(600);
    auto_ready();
    put("stt-mode","slow");
    say(SAY_WORD);
    until(m11_heard(),10000);
    expect_state("SPEAK NOW");expect_hint("COMPUTER HEARD");        // in the same pass
    say(SAY_PLAIN);
    until(!strcmp(m11_state(),"RECORDING"),5000);
    // From the end of speech on the footer never falls back to idle.
    while(m11_mic())pass_at(__LINE__);
    // What is drawn counts: the state text of this pass, when the microphone
    // has just closed, is the one that stays while the transcriber runs.
    long t=m11_now;
    static unsigned at_end[200*1440];
    enum { BAND=2380 };
    memcpy(at_end,(const unsigned *)m11_frame()+BAND*1440,sizeof at_end);
    pass_at(__LINE__);pass_at(__LINE__);
    expect_state("TRANSCRIBING");expect_hint("ON DEVICE / THEN OPENAI");
    check(!m12_elapsed());
    int differs=0;
    for(int y=0;y<100;y++)for(int x=0;x<1000;x++)differs+=at_end[y*1440+x]!=((const unsigned *)m11_frame())[(BAND+y)*1440+x];
    if(differs)printf("footer pixels changed after the end of speech: %d\n",differs);
    check(!differs);
    int seen=0;
    while(transcribing || (m11_now-t<50 && !voice_asking)){
        expect_state("TRANSCRIBING");
        int s=m12_elapsed(),real=(int)((m11_now-t)/1000);
        check(s==0 || (s>=2 && s>=real-1 && s<=real+1 && s>=seen));
        if(s>seen){seen=s;if(s==3)shot("transcribing-seconds");}
        pass_at(__LINE__);
    }
    check(seen>=2 && !m12_elapsed());
    until(!worker && !voice_asking,60000);m11_hush();until(m11_mic(),2000);run_ms(1500);
    check(stt_stat.pause_ms>=800 && stt_stat.start_ms>=0 && stt_stat.text_ms>=seen*1000 && stt_stat.show_ms>=stt_stat.text_ms);
    // Cancel while the seconds count: no text, no question.
    int n=nets();
    say(SAY_COMMAND);until(m12_elapsed()>=2,30000);m11_hush();
    footer();until(!worker,5000);run_ms(500);put("stt-mode",NULL);
    check(nets()==n && !m12_elapsed() && !strcmp(m11_answer(),"TRANSCRIPTION CANCELLED"));
    check(stt_stat.text_ms==-1 && stt_stat.show_ms==-1);
    puts("Heard, recording, end of speech shown at once, elapsed seconds, cancel PASS");
}
static void m12_trim(void){
    loaded();online();run_ms(600);
    gear();row(ROW_INTELLIGENCE);gear();
    m11_room(speech_data[SAY_LATE],48000*3);            // a quiet room, also before and after
    // The same sentence after three seconds of silence, with both engines.
    footer();check(m11_mic());
    turn(SAY_LATE);
    long clip=stt_stat.clip_ms,cut=stt_stat.trim_ms;
    check(stt_stat.engine==ENGINE_PARAKEET && cut>=2500 && clip>800);
    int *lead=stt_stat.lead;
    printf("LEAD quiet start %d/%d/%d/%d/%d\n",lead[0],lead[1],lead[2],lead[3],lead[4]);
    check(lead[0]>=0 && lead[1]<lead[0]*2+4 && !lead[2] && lead[3]>=2500 && lead[4]>=lead[3]);
    // A loud sound 120 to 200 ms after the microphone opens may be a word: the
    // beginning stays, and the numbers say why.
    static short click[2*9600];
    for(int i=0;i<2*9600;i++)click[i]=i<2*5760?0:i/2/24%2?3000:-3000;
    m11_say(click,9600);
    footer();check(m11_mic());
    turn(SAY_LATE);
    printf("LEAD click %d/%d/%d/%d/%d trim %ld\n",lead[0],lead[1],lead[2],lead[3],lead[4],stt_stat.trim_ms);
    check(lead[1]>1000 && !lead[2] && lead[3]>=100 && lead[3]<=260 && stt_stat.trim_ms<=300);
    // The switch-on sound measured on the Galaxy only fades: left out like silence.
    for(int i=0;i<9600;i++){
        int level=i<4800?140:140-(i-4800)*140/4800;
        click[2*i]=click[2*i+1]=i/24%2?level:-level;
    }
    m11_say(click,9600);
    footer();check(m11_mic());
    turn(SAY_LATE);
    printf("LEAD switch-on %d/%d/%d/%d/%d trim %ld\n",lead[0],lead[1],lead[2],lead[3],lead[4],stt_stat.trim_ms);
    check(lead[2]>0 && lead[3]>=2500 && stt_stat.trim_ms>=cut-100 && stt_stat.trim_ms<=cut+100);
    // A louder room could hide soft speech: nothing is left out.
    m11_room(speech_data[SAY_LATE_LOUD],48000*3);
    footer();check(m11_mic());
    turn(SAY_LATE_LOUD);
    check(lead[0]>4 && !stt_stat.trim_ms);
    m11_room(speech_data[SAY_LATE],48000*3);
    gear();row(ROW_ENGINE);gear();run_ms(700);
    footer();check(m11_mic());
    turn(SAY_LATE);
    check(stt_stat.engine==ENGINE_WHISPER && !stt_stat.trim_ms && stt_stat.lead[0]==-1);
    long both=stt_stat.clip_ms-clip-cut;
    check(both>=-100 && both<=100);                     // nothing lost beyond the named silence
    printf("Silence before and after speech: Parakeet %ld ms instead of %ld ms, Whisper unchanged PASS\n",clip,stt_stat.clip_ms);
}
// M12.1: a request cut by the limit. No transcriber, no question, clip gone.
static void cut_turn(int local,int automatic){
    int l=locals_(),n=nets(),o=m11_opens;
    if(automatic){say(SAY_COMMAND);until(m11_heard(),10000);}
    else{footer();check(m11_mic());}
    say(SAY_LONG);
    until(strstr(m11_answer(),"NOT SENT TO AI"),20000);
    m11_hush();
    check(!worker && !transcribing && !voice_asking && upload_fd<0 && !upload_size);
    for(size_t i=0;i<sizeof upload;i++)check(!upload[i]);
    if(automatic){until(m11_mic(),2000);check(m11_opens==o+1);run_ms(1500);}
    else{run_ms(1500);check(!m11_mic() && m11_wiped());}
    check(locals_()==l && nets()==n);
    // The next request: one transcription and one question.
    if(!automatic){footer();check(m11_mic());}
    say(automatic?SAY_COMMAND:SAY_PLAIN);until(transcribing,20000);
    until(!worker && !transcribing && !voice_asking,60000);m11_hush();
    if(automatic)until(m11_mic(),2000);
    run_ms(1500);
    check(locals_()==l+local && nets()==n+2-local);
}
static void m12_limit(void){
    loaded();online();run_ms(600);
    int l,n;
    gear();row(ROW_INTELLIGENCE);check(intelligence);gear();
    for(int local=1;local>=0;local--){
        if(!local){gear();row(ROW_TRANSCRIPTION);check(!speech_local);gear();}
        cut_turn(local,0);
        if(local){footer();say(SAY_LONG);until(strstr(m11_answer(),"NOT SENT TO AI"),20000);m11_hush();run_ms(500);shot("time-limit");}
        // TEXT ONLY still shows what was recorded.
        l=locals_();n=nets();
        gear();row(ROW_TESTS);tap(700,m11_row(0));say(SAY_LONG);until(transcribing,20000);m11_hush();until(!worker,60000);run_ms(500);
        check(locals_()==l+local && nets()==n+1-local && strstr(m11_answer(),local?"GR":"WIE SP"));
        footer();gear();gear();gear();check(!page);
    }
    // AUTO: 8 s after the word. It listens again and the next request works.
    gear();row(ROW_INPUT);gear();check(m11_wake()==TEACH);
    say(SAY_TEACH);until(m11_wake()==LISTEN,15000);m11_hush();run_ms(1000);
    cut_turn(0,1);
    gear();row(ROW_TRANSCRIPTION);check(speech_local);gear();until(m11_mic(),2000);run_ms(1500);
    cut_turn(1,1);
    puts("Cut by the time limit: no transcriber, no request, clip wiped, next turn works; LOCAL and OPENAI, ACTIVE and AUTO; transcripts unchanged PASS");
}
#undef M12_SCENARIOS
#define M12_SCENARIOS {"start",m12_start},{"damaged",m12_damaged},{"feedback",m12_feedback},{"trim",m12_trim},{"limit",m12_limit},
