// M11: settings, INPUT and microphone from touch to display. The real service
// loop (boot/lab.c) and the real renderer (tests/m11_render.c) run together on
// ARM64 under QEMU. Simulated: panel, sound card, clock, storage directory and
// both workers. Touches enter as evdev events at the pixel a finger would hit.
// A second thread plays the scenario; exactly one thread runs at a time.
// Usage: flow <scenario>, in a directory prepared by tests/m11_flow.py.
#include <poll.h>
#include <unistd.h>
static int m11_poll(struct pollfd *fds,nfds_t n,int timeout);
long m11_now=100000;
long m11_clock(void){return m11_now;}
#define LAB_CLOCK m11_clock
#define main lab_service_main
#define poll m11_poll
static pid_t m11_fork(void);
#define fork m11_fork
#include "../boot/lab.c"
#undef poll
#undef fork
#undef main
#include <pthread.h>
#include <semaphore.h>
#include <sys/stat.h>

extern int m11_dark,m11_blank_draws,m11_blank_refused,m11_pan_refuse,m11_pan_refused;
extern int m11_off(void),m11_hint_shown(const char *);
extern int m11_opens,m11_closes,m11_plays,m11_bad_opens,m11_need_view;
extern int m11_mic(void),m11_page(void),m11_run(void),m11_auto(void),m11_wake(void),m11_words(void);
extern int m11_heard(void),m11_speaking(void),m11_wiped(void),m11_row(int);
extern long m11_left(void);
extern void m11_say(const short*,long),m11_room(const short*,long),m11_hush(void),m11_touch(int);
extern const char *m11_state(void),*m11_hint(void),*m11_note(void),*m11_page_text(void),*m11_answer(void);
extern const void *m11_frame(void);
enum { OFF, LISTEN, HOLD, TEACH };                      // wake_mode
enum { ROW_INTELLIGENCE, ROW_INPUT, ROW_REPLIES, ROW_WIFI, ROW_SPEECH, ROW_POWER,
       ROW_TRANSCRIPTION=100, ROW_ENGINE, ROW_WAKE, ROW_TESTS };

static sem_t to_script,to_service;
static int panel;
static const char *scenario;
// One pass of the service loop is 10 ms of simulated time. A real worker gets
// real time to run meanwhile.
static int m11_poll(struct pollfd *fds,nfds_t n,int timeout){
    (void)timeout;
    m11_now+=10;
    sem_post(&to_script);
    while(sem_wait(&to_service)){}
    return poll(fds,n,worker || camera?5:0);
}
// Entries of the logbook go to the worker right after this fork.
static int log_sent,log_unseen;
static pid_t m11_fork(void){
    if(log_round){log_sent++;log_unseen+=m11_dark || !m11_hint_shown("SENDING ENTRIES TO OPENAI");}
    return fork();
}
static void fail(const char *what,int line){
    fprintf(stderr,"FAIL %s line %d: %s | page %d run %d auto %d wake %d mic %d opens %d worker %d state '%s' hint '%s' note '%s' page '%s' answer '%s'\n",
        scenario,line,what,m11_page(),m11_run(),m11_auto(),m11_wake(),m11_mic(),m11_opens,(int)worker,
        m11_state(),m11_hint(),m11_note(),m11_page_text(),m11_answer());
    exit(1);
}
#define check(ok) do{if(!(ok))fail(#ok,__LINE__);}while(0)
// Scenario mirror: the rows named to the live picture hold every change of the
// display, and no picture is left unfinished between two passes.
static struct mirror mirror_seen;
static unsigned mirror_last,mirror_parts,mirror_full,mirror_apps,*mirror_copy;
static void mirror_check(int line){
    const unsigned *frame=m11_frame();
    unsigned seq=mirror_seen.seq;
    static int quiet;
    if(seq==mirror_last && ++quiet<40)return;         // the unchanged display only now and then
    quiet=0;
    if(seq&1)fail("picture begun but not finished",line);
    int from=2560,to=0;
    if(seq-mirror_last>2*(MIRROR_ROWS-2))from=0,to=2560;
    else for(unsigned s=mirror_last+2;s!=seq+2;s+=2){
        int a=mirror_seen.rows[s/2%MIRROR_ROWS].from,b=mirror_seen.rows[s/2%MIRROR_ROWS].to,k=mirror_seen.rows[s/2%MIRROR_ROWS].scale;
        // Handed over beside the display: the last one has to be what it shows.
        if(k && s==seq){
            mirror_apps++;
            for(int y=mirror_seen.app_y;y<mirror_seen.app_y+MIRROR_APP_H*k;y++)for(int x=0;x<MIRROR_APP_W*k;x++)
                if(frame[y*1440+mirror_seen.app_x+x]!=mirror_seen.app[(y-mirror_seen.app_y)/k][x/k])fail("program's picture for the live picture is another",line);
        }
        if(a<from)from=a;
        if(b>to)to=b;
    }
    if(seq!=mirror_last){if(to-from<2560)mirror_parts++;else mirror_full++;}
    if(from>to)from=to=2560;
    if(memcmp(frame,mirror_copy,from*5760L) || memcmp(frame+to*1440L,mirror_copy+to*1440L,(2560-to)*5760L))
        fail("the display changed outside the rows named to the live picture",line);
    memcpy(mirror_copy+from*1440L,frame+from*1440L,(to-from)*5760L);
    mirror_last=seq;
}
static void mirror_start(void){
    if(mirror_copy)return;
    lab_mirror(&mirror_seen);mirror_copy=malloc(1440*2560*4);lab_render();
    memcpy(mirror_copy,m11_frame(),1440*2560*4);mirror_last=mirror_seen.seq;
}
static void mirror_said(void){if(mirror_copy)printf("Live picture: %u whole, %u parts, %u of programs\n",mirror_full,mirror_parts,mirror_apps);}
// Holds in every single pass of every scenario.
static void invariants(int line){
    // MIRROR=1 checks the live picture beside any scenario.
    static int asked;
    if(!asked && !boot_on){asked=1;if(getenv("MIRROR"))mirror_start();}
    if(mirror_copy)mirror_check(line);
    if(m11_bad_opens)fail("microphone opened on a settings page or before its view",line);
    if(m11_page() && m11_mic())fail("microphone open on a settings page",line);
    if(screen_off && m11_mic())fail("microphone open behind a dark display",line);
    if(m11_dark && m11_mic())fail("microphone open behind a panel that is off",line);
    if(screen_off!=m11_off())fail("service and display disagree about the light",line);
    if(screen_off && shot_copy)fail("screenshot kept behind a dark display",line);
    if(log_unseen)fail("entries handed over before the footer said so",line);
    if(screen_off && camera && page==PAGE_SCAN)fail("scan behind a dark display",line);
    if(m11_blank_draws)fail("picture sent to a panel that is off",line);
    if(m11_dark!=screen_off && !(m11_blank_refused&1))fail("panel and service disagree",line);
    if(m11_page() && transcribing)fail("transcription on a settings page",line);
    if(m11_page()!=page || m11_run()!=run || m11_auto()!=auto_on)fail("service and display disagree",line);
}
static void pass_at(int line){
    sem_post(&to_service);
    while(sem_wait(&to_script)){}
    invariants(line);
}
#define run_ms(ms) do{for(long e_=m11_now+(ms);m11_now<e_;)pass_at(__LINE__);}while(0)
#define until(ok,ms) do{long e_=m11_now+(ms);while(!(ok)){if(m11_now>=e_)fail("not reached: " #ok,__LINE__);pass_at(__LINE__);}}while(0)
static void touch(int x,int y){
    struct {long sec,usec;unsigned short type,code;int value;} e[]={
        {0,0,3,47,0},{0,0,3,0x35,x},{0,0,3,0x36,y},{0,0,1,330,1},{0,0,0,0,0},{0,0,1,330,0},{0,0,0,0,0}};
    if(write(panel,e,sizeof e)!=sizeof e)exit(2);
}
// A finger does not tap twice within half a second.
#define tap(x,y) do{touch(x,y);run_ms(500);}while(0)
// The power key, pressed and released.
static void power_press(void){
    struct {long sec,usec;unsigned short type,code;int value;} e[]={{0,0,1,116,1},{0,0,0,0,0},{0,0,1,116,0},{0,0,0,0,0}};
    if(write(panel,e,sizeof e)!=sizeof e)exit(2);
}
#define key() do{power_press();run_ms(100);}while(0)
#define gear() tap(1260,140)
#define home() tap(700,120)
#define footer() tap(720,2350)
// A setting of the page SPEECH is reached and left through it.
#define row(i) pick(i,__LINE__)
static int lines(const char *file){
    FILE *f=fopen(file,"r");
    int n=0,c;
    if(!f)return 0;
    while((c=fgetc(f))!=EOF)n+=c=='\n' || (c>='A' && c<='Z') || c=='+';
    fclose(f);
    return n;
}
// Worker starts: 'locals' holds one '+' per local run, 'net-calls' one line per job.
static int locals_(void){return lines("locals");}
static int nets(void){return lines("net-calls");}
static void put(const char *file,const char *text){
    if(!text){unlink(file);return;}
    FILE *f=fopen(file,"w");
    if(!f || fputs(text,f)<0 || fclose(f))exit(2);
}
static short *speech_data[8];
static long speech_frames[8];
static void load_speech(void){
    FILE *f=fopen("speech.bin","rb");
    unsigned head[2];
    if(!f)exit(2);
    while(fread(head,4,2,f)==2 && head[0]<8){
        speech_data[head[0]]=malloc(head[1]*4L);
        speech_frames[head[0]]=head[1];
        if(fread(speech_data[head[0]],4,head[1],f)!=head[1])exit(2);
    }
    fclose(f);
}
enum { SAY_TEACH, SAY_COMMAND, SAY_WORD, SAY_PLAIN, ROOM };
static void say(int id){m11_say(speech_data[id],speech_frames[id]);}
static void shot(const char *name){
    char path[64];
    snprintf(path,sizeof path,"%s.rgba",name);
    FILE *f=fopen(path,"wb");
    if(!f || fwrite(m11_frame(),5760,2560,f)!=2560 || fclose(f))exit(2);
}
// As after a PIN entry: a live Wi-Fi session with a test key. LOCAL is ready,
// INTELLIGENCE starts OFF with a local model.
static void online(void){
    pid_t pid=fork();
    if(!pid){prctl(PR_SET_PDEATHSIG,SIGKILL,0,0,0);for(;;)pause();}
    resident=pid;
    profile_size=FULL_SIZE;
    strcpy(device_key,"sk-fixtureonly");
    clock_source='S';clock_base=clock_utc=time(NULL);
}
// The start animation fills the display while models load. A tap leaves it.
static void splash(void){
    if(!boot_on)return;
    touch(700,1300);run_ms(60);
    check(!boot_on && !m11_opens && !page);
}
static void begin(void){
    run_ms(100);splash();
    // M12: an installed Parakeet is selected at start. These scenarios were
    // written for Whisper Base; tests/m12_flow.h covers the start itself.
    check(stt_engine==ENGINE_PARAKEET && speech_local && !m11_opens);
    engine_select(ENGINE_WHISPER);
    online();
    run_ms(600);
    check(speech_local && !intelligence && !auto_on && !m11_opens && home_state()==HOME_READY);
}
static void pick(int i,int line){
    if(i<100){tap(700,m11_row(i));return;}
    tap(700,m11_row(ROW_SPEECH));
    if(page!=PAGE_SPEECH)fail("page SPEECH",line);
    tap(700,m11_row(i-100));
    if(page==PAGE_SPEECH)gear();
}
#define expect_state(s) check(!strcmp(m11_state(),s))
#define expect_hint(s) check(!strcmp(m11_hint(),s))
// Settings, INTELLIGENCE on, INPUT AUTO, close, teach, listen.
static void auto_ready(void){
    gear();check(page==PAGE_MAIN);
    if(!intelligence)row(ROW_INTELLIGENCE);
    if(!auto_on)row(ROW_INPUT);
    check(intelligence && auto_on && !m11_opens);
    gear();
    check(!page && m11_wake()==TEACH && m11_mic() && m11_opens==1);
    say(SAY_TEACH);
    until(m11_wake()==LISTEN,15000);
    check(m11_words()==3 && m11_opens==1);              // straight on, no second opening
    m11_hush();run_ms(1000);
}
// One complete turn: exactly one transcription, one question, one restart.
static void turn(int id){
    int l=locals_(),n=nets(),o=m11_opens;
    say(id);
    until(transcribing,20000);
    check(!m11_mic());
    until(!worker && !transcribing && !voice_asking,60000);
    m11_hush();
    if(auto_on){until(m11_mic(),2000);run_ms(1500);check(m11_opens==o+1);}
    else{run_ms(1500);check(!m11_mic());}
    check(locals_()==l+1 && nets()==n+1 && m11_wiped()+m11_mic());
}

static void sc_settings(void){
    begin();
    expect_state("AI OFF");
    gear();
    check(page==PAGE_MAIN);expect_state("AI OFF");
    // Any number of changes, always visible, always the same page.
    for(int i=1;i<=7;i++){row(ROW_INPUT);check(page==PAGE_MAIN && auto_on==(i&1));}
    shot("settings-auto");
    // The footer is no key here, wherever it is hit, and speech is ignored.
    say(SAY_COMMAND);
    footer();tap(20,2180);tap(1420,2550);run_ms(3000);
    row(ROW_TESTS);check(page==PAGE_TESTS);run_ms(1000);footer();
    tap(700,m11_row(2));check(page==PAGE_HARDWARE);run_ms(1000);footer();
    gear();check(page==PAGE_TESTS);
    gear();check(page==PAGE_SPEECH);
    gear();check(page==PAGE_MAIN && auto_on);
    check(!m11_opens && !locals_() && !nets());
    // Without INTELLIGENCE the reason is shown and nothing opens.
    gear();
    check(!page && !m11_opens && auto_on);
    check(!strcmp(m11_note(),"AUTO NEEDS INTELLIGENCE"));
    run_ms(5000);check(!m11_opens);
    expect_state("MIC OFF");expect_hint("AUTO NEEDS INTELLIGENCE");
    shot("auto-blocked");
    puts("Settings and sub pages: any number of INPUT changes, no microphone, no recording, no worker PASS");
}
static void sc_auto(void){
    begin();
    auto_ready();
    expect_state("SAY COMPUTER");expect_hint("TEXT GOES TO OPENAI");
    shot("listening");
    turn(SAY_COMMAND);
    expect_state("SAY COMPUTER");expect_hint("");       // named once, not repeated
    // Gear while listening: closed at once, the word stays, no training again.
    int o=m11_opens,l=locals_(),n=nets();
    gear();
    check(page==PAGE_MAIN && !m11_mic() && m11_wiped() && m11_words()==3);
    say(SAY_COMMAND);run_ms(6000);m11_hush();
    check(m11_opens==o);
    row(ROW_TESTS);gear();gear();gear();
    check(m11_wake()==LISTEN && m11_opens==o+1 && m11_words()==3);
    // Gear after the word was heard: activation and audio are dropped.
    say(SAY_COMMAND);until(m11_heard(),10000);
    gear();
    check(page==PAGE_MAIN && !m11_mic() && m11_wiped());
    m11_hush();run_ms(3000);
    gear();run_ms(3000);
    check(m11_wake()==LISTEN && !m11_heard() && m11_opens==o+2);
    // AUTO to ACTIVE: the closing tap and the time after it record nothing.
    gear();row(ROW_INPUT);check(!auto_on);
    gear();run_ms(3000);
    check(!page && m11_wake()==OFF && m11_opens==o+2);
    expect_state("TAP TO SPEAK");
    // Settings closed with MAJEL OS, from a sub page as well.
    gear();row(ROW_INPUT);home();run_ms(500);
    check(!page && auto_on && m11_wake()==LISTEN && m11_opens==o+3);
    gear();row(ROW_TESTS);tap(700,m11_row(2));home();run_ms(500);
    check(!page && m11_wake()==LISTEN && m11_opens==o+4);
    // Changed twice: still AUTO, opened once.
    gear();row(ROW_INPUT);row(ROW_INPUT);gear();run_ms(500);
    check(m11_wake()==LISTEN && m11_opens==o+5);
    check(locals_()==l && nets()==n);
    puts("AUTO, settings, AUTO: one opening each, word kept, activation dropped, ACTIVE waits for a tap PASS");
}
// The tap arrives around the pass in which the clip would be complete.
static void race(int stop){
    begin();
    auto_ready();
    // The word and the instruction end at the same simulated millisecond each time.
    long t=m11_now;
    say(SAY_COMMAND);
    until(transcribing,20000);
    long d=m11_now-t;
    until(!worker && !transcribing && !voice_asking,60000);
    m11_hush();until(m11_mic(),2000);run_ms(2000);
    int before=0,after=0;
    for(int early=-10;early<=50;early+=10){
        int l=locals_(),n=nets(),o=m11_opens;
        // Same phase of the detector as in the reference turn.
        gear();gear();check(m11_wake()==LISTEN && m11_opens==o+1);run_ms(1500);
        t=m11_now;
        say(SAY_COMMAND);
        while(m11_now<t+d-early && !transcribing)pass_at(__LINE__);
        int started=transcribing;
        touch(stop?720:1260,stop?2350:140);
        run_ms(20);
        if(!started && !transcribing){
            before++;
            check(!m11_mic() && m11_wiped() && !worker);
            if(stop)check(!auto_on && m11_wake()==OFF);
            else check(page==PAGE_MAIN);
            run_ms(2000);
            check(locals_()==l && nets()==n && !m11_mic());
        }else{
            // Processing had begun: the gear is locked, STOP cancels.
            after++;
            check(!page && !m11_mic());
            until(!worker && !transcribing && !voice_asking,60000);
            if(stop)check(nets()==n);
        }
        m11_hush();run_ms(1500);
        if(page)gear();
        if(!auto_on || m11_wake()==OFF){gear();if(!auto_on)row(ROW_INPUT);gear();}
        until(m11_wake()==LISTEN,3000);
    }
    check(before>0 && after>0);
    printf("%s in the same pass as the end of a clip: %d before, %d after, never both PASS\n",stop?"STOP":"Gear",before,after);
}
static void sc_race_gear(void){race(0);}
static void sc_race_stop(void){race(1);}
static void sc_active(void){
    begin();
    gear();row(ROW_INTELLIGENCE);gear();
    check(!m11_opens && !auto_on);
    expect_state("TAP TO SPEAK");expect_hint("TEXT GOES TO OPENAI");
    footer();
    check(m11_mic() && m11_opens==1);
    expect_hint("TEXT GOES TO OPENAI");
    turn(SAY_PLAIN);
    check(strstr(m11_answer(),"ZW"));
    expect_state("TAP TO SPEAK");expect_hint("");
    // Gear during an ACTIVE recording drops it.
    footer();say(SAY_PLAIN);until(m11_speaking(),5000);
    int l=locals_();
    gear();check(page==PAGE_MAIN && !m11_mic() && m11_wiped());
    run_ms(2000);
    // OPENAI transcription: INTELLIGENCE stays, the hint now names audio.
    row(ROW_TRANSCRIPTION);check(!speech_local && intelligence);
    gear();m11_hush();run_ms(500);
    check(locals_()==l && !m11_mic());
    expect_hint("AUDIO GOES TO OPENAI");
    int n=nets();
    footer();expect_hint("AUDIO GOES TO OPENAI");
    say(SAY_PLAIN);until(transcribing,10000);run_ms(20);
    expect_state("TRANSCRIBING");expect_hint("SENDING AUDIO TO OPENAI");
    until(!worker && !transcribing && !voice_asking,60000);
    check(nets()==n+2 && locals_()==l);
    // Independent in both directions, with INTELLIGENCE off and on.
    gear();
    for(int ai=0;ai<2;ai++){
        if(intelligence!=ai)row(ROW_INTELLIGENCE);
        for(int i=0;i<2;i++){
            int was=speech_local;
            row(ROW_TRANSCRIPTION);check(speech_local==!was && intelligence==ai);
        }
        row(ROW_ENGINE);until(stt_b_state==STT_READY,20000);check(intelligence==ai && stt_engine==ENGINE_PARAKEET);
        row(ROW_ENGINE);check(intelligence==ai && stt_engine==ENGINE_WHISPER && stt_b_state==STT_INSTALLED);
        check(access("run-stt-b/model",F_OK));
    }
    check(nets()==n+2 && locals_()==l);                 // no switch causes a request
    puts("ACTIVE turn, gear drops a recording, destinations named, independent choices PASS");
}
static void sc_tests(void){
    begin();
    auto_ready();
    int o=m11_opens,n=nets();
    // TEXT ONLY: own view first, one recording, no model, back to SYSTEM TESTS.
    gear();row(ROW_TESTS);
    m11_need_view=RUN_TEXT;
    tap(700,m11_row(0));
    check(!page && run==RUN_TEXT && m11_mic() && m11_opens==o+1);
    expect_hint("STAYS ON THIS DEVICE");shot("text-only");
    say(SAY_PLAIN);until(transcribing,10000);until(!worker,60000);m11_hush();
    run_ms(5000);
    check(run==RUN_TEXT && !m11_mic() && m11_opens==o+1 && nets()==n && locals_()==1);
    check(strstr(m11_answer(),"GR"));
    footer();
    check(page==PAGE_TESTS && !run && !m11_mic());
    run_ms(3000);check(m11_opens==o+1);                 // no AUTO meanwhile
    // MIC TEST: levels only, no worker at all.
    m11_need_view=RUN_MIC;
    tap(700,m11_row(1));
    check(run==RUN_MIC && m11_mic());
    say(SAY_PLAIN);until(!m11_mic(),20000);m11_hush();run_ms(1500);
    check(!worker && locals_()==1 && run==RUN_MIC);
    footer();check(page==PAGE_TESTS && m11_opens==o+2);
    // Cancelled while recording: directly back, nothing transcribed.
    run_ms(700);
    m11_need_view=RUN_TEXT;
    tap(700,m11_row(0));check(m11_mic());
    say(SAY_PLAIN);until(m11_speaking(),5000);
    footer();m11_hush();
    check(page==PAGE_TESTS && !m11_mic() && m11_wiped() && locals_()==1 && m11_opens==o+3);
    // Cancelled while transcribing: the late text is dropped.
    run_ms(700);put("stt-mode","late");
    tap(700,m11_row(0));say(SAY_PLAIN);until(transcribing,10000);m11_hush();
    until(!access("stt-waiting",F_OK),20000);
    // The page opens when the worker is gone. For 250 ms it ignores taps.
    footer();until(!worker,5000);run_ms(300);put("stt-mode",NULL);
    check(page==PAGE_TESTS && !run && !m11_answer()[0]);
    // Teaching again: back to SETTINGS, microphone off, word learned.
    gear();gear();
    m11_need_view=RUN_TEACH;
    row(ROW_WAKE);
    check(run==RUN_TEACH && m11_wake()==TEACH && m11_mic());
    say(SAY_TEACH);until(!run,15000);m11_hush();
    check(page==PAGE_SPEECH && !m11_mic() && m11_words()==3 && m11_wake()==OFF);
    check(!strcmp(m11_note(),"WORD LEARNED"));
    o=m11_opens;run_ms(3000);check(m11_opens==o);
    // Cancelled after the first sample: the earlier word survives.
    tap(700,m11_row(ROW_WAKE-100));say(SAY_TEACH);until(m11_words()==1,10000);
    footer();m11_hush();
    check(page==PAGE_SPEECH && m11_words()==3 && !m11_mic() && auto_on);gear();
    m11_need_view=0;
    o=m11_opens;n=nets();
    gear();run_ms(500);
    check(m11_wake()==LISTEN && m11_opens==o+1);
    turn(SAY_COMMAND);
    check(nets()==n+1);
    puts("TEXT ONLY, MIC TEST, teaching again: own view first, no AUTO meanwhile, back with the microphone off PASS");
}
static void sc_errors(void){
    begin();
    auto_ready();
    int o=m11_opens;
    // A failed turn closes AUTO; only a tap opens the microphone again.
    put("stt-mode","crash");
    say(SAY_COMMAND);until(transcribing,20000);until(!worker,60000);m11_hush();
    put("stt-mode",NULL);
    run_ms(6000);
    check(!m11_mic() && m11_opens==o && auto_on && !strcmp(m11_answer(),"LOCAL TRANSCRIPTION FAILED"));
    expect_state("TAP TO LISTEN");shot("auto-paused");
    footer();check(m11_wake()==LISTEN && m11_opens==o+1);
    // Exit 27: no text, no question.
    int n=nets();
    put("stt-mode","fail27");
    run_ms(1000);say(SAY_COMMAND);until(transcribing,20000);until(!worker,60000);m11_hush();
    put("stt-mode",NULL);run_ms(3000);
    check(nets()==n && !m11_mic() && !strcmp(m11_answer(),"LOCAL TEXT INCOMPLETE / TRY AGAIN"));
    footer();check(m11_wake()==LISTEN);run_ms(1000);
    // Home while the answer is in the pipe: discarded, listening once again.
    put("ask-late","");
    o=m11_opens;
    say(SAY_COMMAND);until(voice_asking,60000);m11_hush();
    until(!access("ask-waiting",F_OK),20000);
    home();until(!worker,5000);until(m11_mic(),2000);run_ms(3000);
    put("ask-late",NULL);
    check(m11_opens==o+1 && !m11_answer()[0] && m11_wake()==LISTEN);
    // The PIN dialog closes everything and starts nothing afterwards.
    keypad(1);run_ms(1000);
    check(!m11_mic() && m11_opens==o+1);
    keypad(0);run_ms(4000);
    check(!m11_mic() && m11_opens==o+1);
    gear();check(page==PAGE_MAIN);
    keypad(1);run_ms(500);check(!page);
    keypad(0);run_ms(4000);
    check(!m11_mic() && m11_opens==o+1);
    expect_state("TAP TO LISTEN");
    // Wi-Fi loss while listening: closed, no restart.
    footer();check(m11_wake()==LISTEN);
    kill(resident,SIGKILL);
    until(!resident,2000);run_ms(4000);
    check(!m11_mic() && m11_opens==o+2);
    puts("Errors, exit 27, Home, PIN dialog and Wi-Fi loss start no recording by themselves PASS");
}
static void sc_spoken(void){
    begin();
    gear();row(ROW_INTELLIGENCE);row(ROW_REPLIES);gear();
    auto_ready();
    int o=m11_opens,n=nets();
    say(SAY_COMMAND);until(transcribing,20000);
    until(lab_speak_busy(),60000);m11_hush();
    check(!m11_mic());
    until(m11_plays==1,20000);
    expect_state("SPEAKING");expect_hint("OPENAI VOICE");
    check(!m11_mic());
    until(m11_mic(),20000);run_ms(3000);
    check(m11_opens==o+1 && m11_plays==1 && nets()==n+2 && locals_()==1);
    puts("Spoken reply: one transcription, one question, one voice, listening once afterwards PASS");
}
static void sc_parakeet(void){
    begin();
    gear();row(ROW_INTELLIGENCE);
    put("slow-load","");
    row(ROW_ENGINE);
    check(stt_engine==ENGINE_PARAKEET && stt_b_state==STT_LOADING && speech_local && intelligence);
    shot("parakeet-loading");
    // AUTO chosen while the copy runs: waits, then opens once.
    row(ROW_INPUT);gear();run_ms(1000);
    check(stt_b_state==STT_LOADING && !m11_opens);
    expect_state("LOADING MODEL");
    footer();run_ms(500);check(!m11_opens && auto_on);
    put("slow-load",NULL);
    until(m11_wake()==TEACH,20000);
    check(stt_b_state==STT_READY && m11_opens==1);
    say(SAY_TEACH);until(m11_wake()==LISTEN,15000);m11_hush();run_ms(1000);
    turn(SAY_COMMAND);
    check(lines("engines")==1);
    // Too little memory for the run: refused, no other engine, no upload.
    int l=locals_(),n=nets();
    put("meminfo-test","MemTotal: 3700000 kB\nMemAvailable: 900000 kB\n");
    say(SAY_COMMAND);until(m11_wake()!=LISTEN,20000);m11_hush();run_ms(3000);
    check(locals_()==l && nets()==n && !m11_mic() && !strcmp(m11_answer(),"NOT ENOUGH MEMORY FOR PARAKEET"));
    put("meminfo-test",NULL);
    // Back to Whisper without another install.
    gear();row(ROW_ENGINE);check(stt_engine==ENGINE_WHISPER);
    gear();until(m11_wake()==LISTEN,3000);run_ms(1000);
    turn(SAY_COMMAND);
    FILE *f=fopen("engines","r");char used[8]={0};
    check(f && fgets(used,sizeof used,f) && !strcmp(used,"BW"));fclose(f);
    puts("Parakeet: AUTO waits for the copy, one engine per recording, memory refusal, back to Whisper PASS");
}
// A USB command of the desktop and the first line of the answer.
static int usb_pair[2]={-1,-1};
static void usb_open(void){if(socketpair(AF_UNIX,SOCK_STREAM,0,usb_pair) || usb>=0)exit(2);usb=usb_pair[0];}
static void usb_expect(void (*job)(const unsigned char*,size_t),const char *data,const char *answer,int line){
    char got[64]={0};
    while(recv(usb_pair[1],got,sizeof got-1,MSG_DONTWAIT)>0){}
    memset(got,0,sizeof got);
    job((const unsigned char*)data,strlen(data));
    if(recv(usb_pair[1],got,sizeof got-1,MSG_DONTWAIT)<=0 || strcmp(got,answer))fail(got,line);
}
#define usb_job(job,data,answer) usb_expect(job,data,answer,__LINE__)
// 2.40: the panel was switched off and the driver refuses to light it again.
// Called while AUTO listens, ends the same way.
static void unblank_refused(void){
    int o=m11_opens,l=locals_(),n=nets();
    usb_open();
    for(int usb_wakes=0;usb_wakes<2;usb_wakes++){
        key();check(screen_off && m11_dark && !m11_mic());
        m11_blank_refused=2;
        for(int i=0;i<3;i++){
            key();run_ms(1000);
            check(screen_off && m11_dark && !m11_mic());
            usb_job(screen_job,"?","LAB SCREEN OFF\n");usb_job(screen_job,"1","LAB SCREEN OFF\n");
        }
        // No touch gets through and nothing said is heard.
        footer();gear();home();check(!page && auto_on);
        say(SAY_COMMAND);run_ms(8000);m11_hush();
        check(screen_off && !m11_mic() && m11_opens==o && locals_()==l && nets()==n);
        m11_blank_refused=0;
        if(usb_wakes)usb_job(screen_job,"1","LAB SCREEN ON\n");else key();
        run_ms(5000);
        check(!screen_off && !m11_dark && m11_wake()==LISTEN && m11_mic() && m11_opens==o+1);
        o++;
    }
    turn(SAY_COMMAND);
    puts("Panel that stays off: OFF for service, display and USB, no microphone or touch, later AUTO once PASS");
}
// 2.40: the picture of a dark display is not handed out.
static void shot_dark(void){
    usb_job(shot_job,"S","LAB SHOT 1440 2560\n");
    check(shot_copy && !strcmp(m11_note(),"SCREENSHOT VIA USB"));
    key();check(!shot_copy);
    usb_job(shot_job,"R0","LAB ERROR\n");usb_job(shot_job,"S","LAB ERROR\n");check(!shot_copy);
    key();check(!shot_copy);usb_job(shot_job,"R0","LAB ERROR\n");
    run_ms(5000);
    usb_job(shot_job,"S","LAB SHOT 1440 2560\n");check(shot_copy && !strcmp(m11_note(),"SCREENSHOT VIA USB"));
    run_ms(16000);check(!shot_copy);
    puts("Screenshot: refused in the dark, copy wiped, a new one with its note afterwards PASS");
}
// 2.39: the power key switches the display off. Nothing records behind it.
static void sc_screen(void){
    begin();
    gear();row(ROW_INTELLIGENCE);gear();
    // Off and on again: same view, no touch gets through, nothing recorded.
    int o=m11_opens,l=locals_(),n=nets();
    key();check(screen_off && m11_dark);
    footer();gear();home();run_ms(70000);check(!page && screen_off && m11_opens==o);
    key();check(!screen_off && !m11_dark && !page && m11_opens==o);
    expect_state("TAP TO SPEAK");
    // A recording is dropped and wiped, and does not come back by itself.
    footer();say(SAY_PLAIN);until(m11_speaking(),5000);
    key();check(screen_off && !m11_mic() && m11_wiped());
    run_ms(8000);m11_hush();
    key();run_ms(2000);check(!m11_mic() && m11_opens==o+1 && locals_()==l && nets()==n);
    // Stopped while the text is made: no microphone, the answer waits for the light.
    footer();say(SAY_PLAIN);until(transcribing,20000);
    key();check(screen_off);until(!worker && !transcribing && !voice_asking,60000);m11_hush();run_ms(3000);
    check(screen_off && !m11_mic() && nets()==n+1);
    key();check(strstr(m11_answer(),"ZW"));shot("screen-answer");
    // A one-shot ends on its page. A settings page stays.
    gear();row(ROW_SPEECH);tap(700,m11_row(ROW_TESTS-100));tap(700,m11_row(0));check(m11_mic());
    key();run_ms(500);check(screen_off && !m11_mic() && page==PAGE_TESTS);
    key();check(page==PAGE_TESTS);gear();gear();gear();check(!page);
    o=m11_opens;l=locals_();n=nets();
    // AUTO: closed at once, a command said in the dark is not heard, then it listens again.
    gear();row(ROW_INPUT);gear();check(m11_wake()==TEACH && m11_mic());
    key();check(!m11_mic() && m11_wake()==OFF && m11_words()==0);
    key();run_ms(300);check(m11_wake()==TEACH && m11_mic());
    say(SAY_TEACH);until(m11_wake()==LISTEN,15000);m11_hush();run_ms(1000);
    key();check(!m11_mic() && m11_wiped() && auto_on);
    say(SAY_COMMAND);run_ms(8000);m11_hush();check(locals_()==l && nets()==n);
    key();run_ms(1000);check(m11_wake()==LISTEN && m11_mic() && m11_words()==3);
    expect_state("SAY COMPUTER");
    // After the word, before the end of the command: dropped as well.
    say(SAY_COMMAND);until(m11_heard(),10000);
    key();check(!m11_mic() && m11_wiped());m11_hush();run_ms(3000);
    key();run_ms(1000);check(m11_mic() && !m11_heard() && locals_()==l && nets()==n);
    // During a turn: it finishes, AUTO listens again only with the light.
    say(SAY_COMMAND);until(transcribing,20000);
    key();until(!worker && !transcribing && !voice_asking,60000);m11_hush();run_ms(5000);
    check(screen_off && !m11_mic() && locals_()==l+1 && nets()==n+1);
    key();run_ms(1000);check(m11_wake()==LISTEN && m11_mic());
    turn(SAY_COMMAND);
    // Pressed again and again: one state, one microphone.
    for(int i=0;i<7;i++){power_press();run_ms(30);}
    check(screen_off && !m11_mic());key();run_ms(1000);check(m11_mic());
    // AUTO chosen while a page is open and the display off: only after both.
    gear();key();run_ms(2000);check(page==PAGE_MAIN && !m11_mic());key();run_ms(2000);check(!m11_mic());
    gear();run_ms(500);check(m11_mic());
    unblank_refused();
    shot_dark();
    // A driver that refuses: a black picture instead, the same behaviour.
    m11_blank_refused=1;key();check(screen_off && !m11_mic());
    const unsigned *p=m11_frame();for(int i=0;i<1440*2560;i++)if(p[i]&0xffffff)fail("not black",__LINE__);
    key();run_ms(1000);check(!screen_off && m11_mic());
    // It never went dark, so a refusal to light it up locks nobody out.
    m11_blank_refused=3;key();check(screen_off && !m11_dark && !m11_mic());
    for(int i=0;i<1440*2560;i++)if(p[i]&0xffffff)fail("not black",__LINE__);
    key();run_ms(1000);check(!screen_off && m11_mic());m11_blank_refused=0;
    puts("Power key: dark display without microphone in ACTIVE, AUTO, teaching and one-shots, answers wait PASS");
}
// 2.40: entries of the logbook leave the device only behind a footer that says so.
static void log_question(const char *search){
    put("ask-log",search);unlink("log-sent");unlink("ask-waiting");
    footer();check(m11_mic());
    say(SAY_PLAIN);until(voice_asking,60000);m11_hush();
}
#define answered() until(!worker && !transcribing && !voice_asking,60000)
static int sent_has(const char *text){
    char b[4096]={0};
    FILE *f=fopen("log-sent","r");
    if(!f)return 0;
    if(!fread(b,1,sizeof b-1,f)){}
    fclose(f);
    return !!strstr(b,text);
}
static void sc_logbook(void){
    begin();
    gear();row(ROW_INTELLIGENCE);gear();
    log_unlock(OPEN_PIN);
    check(!log_add("Reifen am Fahrrad gewechselt.",utc_now()) && !log_add("Kaffee bestellt.",utc_now()));
    int n=nets();
    // Worker that answers at once, with and without a match.
    log_question("all Reifen");answered();run_ms(1000);
    check(nets()==n+2 && log_sent==1 && sent_has("Reifen") && !sent_has("Kaffee") && strstr(m11_answer(),"DEZEMBER"));
    log_question("all Zahnarzt");answered();run_ms(1000);
    check(nets()==n+4 && log_sent==2 && sent_has("0 matching entries, 0 shown.") && !sent_has("Reifen"));
    // The driver refuses the picture with the hint, alone or like all others, after
    // it showed the same one before: no entries, no second try. Asked again it works.
    for(int i=1;i<=2;i++){
        n=nets();int sent=log_sent,refused=m11_pan_refused;
        put("ask-hold","");log_question("all Reifen");until(!access("ask-waiting",F_OK),20000);
        m11_pan_refuse=i;put("ask-hold",NULL);answered();run_ms(5000);
        check(m11_pan_refused>refused && (i==2 || (m11_pan_refused==refused+1 && !m11_pan_refuse)));
        m11_pan_refuse=0;run_ms(15000);
        check(log_sent==sent && nets()==n+1 && access("log-sent",F_OK) && !m11_mic());
        check(strstr(m11_answer(),"DISPLAY ERROR") && strstr(m11_answer(),"NO LOGBOOK ENTRIES SENT") && strstr(m11_answer(),"ASK AGAIN"));
        expect_state("TAP TO RETRY");expect_hint("MIC OFF");check(!m11_hint_shown("SENDING ENTRIES TO OPENAI"));
        if(i==1)shot("logbook-refused");
        log_question("all Reifen");answered();run_ms(1000);
        check(log_sent==sent+1 && nets()==n+3 && sent_has("Reifen") && strstr(m11_answer(),"DEZEMBER"));
    }
    n=nets()-4;log_sent=2;
    // Ended by the person before the entries are due.
    for(int i=0;i<2;i++){
        put("ask-hold","");log_question("all Reifen");until(!access("ask-waiting",F_OK),20000);
        if(i)home();else footer();
        put("ask-hold",NULL);answered();run_ms(3000);
        check(log_sent==2 && nets()==n+5+i && (i?!m11_answer()[0]:!strcmp(m11_answer(),"QUESTION CANCELLED")));
    }
    // Dark between the rounds: the entries stay here, the reason waits for the light.
    n=nets();
    put("ask-hold","");log_question("all Reifen");until(!access("ask-waiting",F_OK),20000);
    key();check(screen_off);put("ask-hold",NULL);answered();run_ms(3000);
    check(log_sent==2 && nets()==n+1 && access("log-sent",F_OK));
    key();run_ms(5000);
    check(log_sent==2 && nets()==n+1 && !m11_mic() && strstr(m11_answer(),"DISPLAY WAS OFF") && strstr(m11_answer(),"ASK AGAIN"));
    shot("logbook-dark");
    // Asked again by the person it works. Dark after the handover: answered.
    put("ask-hold2","");log_question("all Reifen");until(!access("ask-waiting",F_OK),20000);
    check(log_sent==3);key();put("ask-hold2",NULL);answered();run_ms(1000);
    check(screen_off && nets()==n+3);key();check(strstr(m11_answer(),"DEZEMBER"));
    // An ordinary question goes on in the dark and is read aloud there.
    gear();row(ROW_REPLIES);gear();
    put("ask-hold","");log_question(NULL);until(!access("ask-waiting",F_OK),20000);
    key();put("ask-hold",NULL);until(m11_plays==1,60000);
    check(screen_off && !m11_mic());until(!lab_speak_busy(),20000);
    check(log_sent==3 && nets()==n+5);key();check(strstr(m11_answer(),"ZW"));
    gear();row(ROW_REPLIES);gear();
    // AUTO: the same reason, then it listens again, once.
    gear();row(ROW_INPUT);gear();say(SAY_TEACH);until(m11_wake()==LISTEN,15000);m11_hush();run_ms(1000);
    int o=m11_opens;n=nets();
    put("ask-log","all Reifen");put("ask-hold","");unlink("ask-waiting");
    say(SAY_COMMAND);until(!access("ask-waiting",F_OK),60000);m11_hush();
    key();put("ask-hold",NULL);answered();run_ms(3000);check(screen_off && !m11_mic() && m11_opens==o);
    key();run_ms(3000);
    check(m11_mic() && m11_opens==o+1 && nets()==n+1 && log_sent==3 && strstr(m11_answer(),"DISPLAY WAS OFF"));
    // The same with a refused picture: it goes on listening, a new question works.
    o=m11_opens;n=nets();put("ask-hold","");unlink("ask-waiting");unlink("log-sent");
    say(SAY_COMMAND);until(!access("ask-waiting",F_OK),60000);m11_hush();
    m11_pan_refuse=1;put("ask-hold",NULL);answered();run_ms(5000);
    check(!m11_pan_refuse && m11_wake()==LISTEN && m11_mic() && m11_opens==o+1);
    check(nets()==n+1 && log_sent==3 && access("log-sent",F_OK) && strstr(m11_answer(),"DISPLAY ERROR"));
    say(SAY_COMMAND);until(voice_asking,60000);m11_hush();answered();run_ms(3000);
    check(nets()==n+3 && log_sent==4 && sent_has("Reifen") && m11_mic() && m11_opens==o+2);
    puts("Logbook entries: footer first, none in the dark, after a refused picture, Home or CANCEL, no second try by itself PASS");
}
#ifdef M12_SCENARIOS
#include "m12_flow.h"
#else
#define M12_SCENARIOS
#endif
// Three engines: the row names each and what the next tap chooses.
static void speech_shot(const char *name){tap(700,m11_row(ROW_SPEECH));check(page==PAGE_SPEECH);run_ms(100);shot(name);tap(300,400);check(page==PAGE_MAIN);}
static void sc_tiny(void){
    begin();
    gear();row(ROW_INTELLIGENCE);
    check(stt_engine==ENGINE_WHISPER && stt_c_state==STT_READY);speech_shot("tiny-whisper");
    row(ROW_ENGINE);until(stt_b_state==STT_READY,20000);run_ms(100);speech_shot("tiny-parakeet");
    row(ROW_ENGINE);check(stt_engine==ENGINE_TINY && stt_b_state==STT_INSTALLED && set_engine==1+ENGINE_TINY);
    run_ms(100);speech_shot("tiny-selected");
    row(ROW_INTELLIGENCE);int l=locals_(),n=nets();
    row(ROW_TESTS);tap(700,m11_row(0));check(run==RUN_TEXT && m11_mic());
    say(SAY_PLAIN);until(transcribing,10000);until(!worker,60000);m11_hush();run_ms(500);
    check(locals_()==l+1 && nets()==n && stt_stat.engine==ENGINE_TINY && stt_stat.lead[0]>=0 && strstr(m11_answer(),"GR"));
    footer();gear();row(ROW_ENGINE);check(stt_engine==ENGINE_WHISPER);
    puts("tinyasr: chosen after Parakeet, one local turn, then Whisper again PASS");
}
static void sc_mirror(void){
    begin();
    mirror_start();
    lab_live(1);run_ms(1500);shot("live");
    gear();row(ROW_INTELLIGENCE);gear();
    footer();turn(SAY_PLAIN);run_ms(1500);
    gear();row(ROW_INTELLIGENCE);gear();run_ms(500);home();
    key();run_ms(300);check(screen_off);key();run_ms(500);
    check(mirror_parts>20 && mirror_full>20);
    printf("Live picture: %u whole pictures and %u parts, every change named PASS\n",mirror_full,mirror_parts);
    lab_mirror(NULL);free(mirror_copy);mirror_copy=NULL;
}
static const struct { const char *name; void (*run)(void); } scenarios[]={
    {"mirror",sc_mirror},
    {"tinyasr",sc_tiny},
    M12_SCENARIOS
    {"settings",sc_settings},{"auto",sc_auto},{"race-gear",sc_race_gear},{"race-stop",sc_race_stop},{"active",sc_active},{"screen",sc_screen},{"logbook",sc_logbook},
    {"tests",sc_tests},{"errors",sc_errors},{"spoken",sc_spoken},{"parakeet",sc_parakeet},
};
static void *script(void *arg){
    (void)arg;
    while(sem_wait(&to_script)){}
    for(unsigned i=0;i<sizeof scenarios/sizeof *scenarios;i++)if(!strcmp(scenarios[i].name,scenario)){
        scenarios[i].run();mirror_said();
        check(m11_opens==m11_closes+m11_mic());
        fflush(stdout);
        if(worker)kill(-worker,SIGKILL);
        if(resident)kill(resident,SIGKILL);
        _exit(0);
    }
    _exit(2);
}
int main(int argc,char **argv){
    if(argc!=2)return 2;
    scenario=argv[1];
    int p[2];
    if(pipe(p) || fcntl(p[0],F_SETFL,O_NONBLOCK))return 2;
    panel=p[1];
    m11_touch(p[0]);
    load_speech();
    m11_room(speech_data[ROOM],speech_frames[ROOM]);
    sem_init(&to_script,0,0);sem_init(&to_service,0,0);
    pthread_t t;
    pthread_attr_t a;
    pthread_attr_init(&a);pthread_attr_setstacksize(&a,1<<20);
    if(pthread_create(&t,&a,script,NULL))return 2;
    lab_service_main();
    fputs("service ended\n",stderr);
    return 3;
}
