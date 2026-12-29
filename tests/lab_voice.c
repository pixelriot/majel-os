// Lab push-to-talk with a simulated sound card. No device access, no USB,
// no network. Writes four reproducible RGBA frames to stdout:
// home with SPEAK, listening, speech result, start error.
#define LAB_AUDIO_MOCK
#define VOICE_TEST
static long test_now=100000;
#define PCM_CLOCK test_now
#include "../boot/lab_display.c"
static u32 screen[1440*2560];
static void check(int ok){if(!ok)call(93,1,0,0,0,0,0);}

enum { M_SILENCE, M_BURST, M_SPEECH, M_CONSTANT, M_NODATA, M_EDGE };
static int edge;               // M_EDGE: first quiet window after the speech
static int mode,fail_hw,fail_read,fail_restore,current[900];
static int opens,closes,step_reads,total_reads,started;
static long produced;
static int full_windows;
static int loud(long f){
    int w=f/WINDOW;
    return mode==M_BURST?w>=100 && w<103:
           mode==M_SPEECH?(w>=50 && w<100) || (w>=120 && w<170):
           mode==M_EDGE?w>=100 && w<edge:
           mode==M_CONSTANT?w>=20:0;
}
static short pattern(long f){return loud(f)?(f%2?4000:-4000):0;}
// Full and uneven blocks, one frame before and after window boundaries.
static const int sizes[]={WINDOW*4-4,8,WINDOW*4+4,4096,4,2000,WINDOW*4,12};
static long pcm_read(short *out,long n){
    step_reads++;total_reads++;
    if(mode==M_NODATA || total_reads%5==0)return -11;
    if(fail_read && total_reads>=fail_read)return -5;
    long size=full_windows?WINDOW*4:sizes[total_reads%8];
    if(size>n)size=n;
    for(long i=0;i<size/4;i++){
        out[2*i]=pattern(produced+i);
        out[2*i+1]=pattern(produced+i)/2;
    }
    produced+=size/4;
    return size;
}
static long mixer(long b,long c){
    if(b==CTL_INFO){
        struct control_info *v=(void*)c;
        for(int i=0;i<STEPS;i++){
            struct route *s=&route[i];
            if(v->id.num!=s->id)continue;
            v->type=s->type;v->access=3;v->count=1;
            label(v->id.name,s->name,43);
            if(s->choice)label(v->value.choice.name,s->choice,63);
            return 0;
        }
        return -1;
    }
    struct control_value *v=(void*)c;
    int id=v->id.num;
    if(b==CTL_READ)v->data.integers[0]=current[id];
    else if(b==CTL_WRITE){
        if(fail_restore && !v->data.integers[0])return -5;
        current[id]=v->data.integers[0];
    }else return -1;
    return 0;
}
static long mock(long n,long a,long b,long c){
    if(n==64){check(a==1 || a==2);return call(64,a,b,c,0,0,0);}
    if(n==93)return call(93,a,0,0,0,0,0);
    if(n==56){
        const char *p=(const char*)b;
        if(equal(p,"/dev/snd/controlC0")){opens++;return 50;}
        if(equal(p,"/dev/snd/pcmC0D0c")){check(c==(2048|2));opens++;return 51;}
        check(prefix(p,"/proc/") || prefix(p,"/sys/"));
        return -2;
    }
    if(n==57){if(a==50 || a==51)closes++;return 0;}
    if(n==63)return a==51?pcm_read((short*)b,c):-11;
    if(n==29 && a==50)return mixer(b,c);
    if(n==29 && a==51){
        if(b==HW_PARAMS){
            check(params.intervals[3].min==RATE && params.intervals[2].min==2);
            return fail_hw?-22:0;
        }
        if(b==START)started=1;
        if(b==DROP)started=0;
        return 0;
    }
    if(n==29)return 0;
    if(n==101)return 0;
    check(n!=198 && n!=203 && n!=206 && n!=211);
    return -38;
}

static int delivered,delivered_frames;
static void voice_deliver(const struct voice_pcm *pcm){
    // Only after the PCM is closed and every mixer value is back.
    check(cap.fd<0 && cap.ctrl<0 && !started && opens==closes);
    for(int i=0;i<900;i++)check(!current[i]);
    check(pcm->samples==samples && pcm->channels==2 && pcm->rate==RATE);
    for(int f=0;f<pcm->frames;f++)check(samples[2*f]==pattern(f));
    delivered++;delivered_frames=pcm->frames;
}
static void configured(void){
    for(int i=0;i<STEPS;i++)check(current[route[i].id]==(int)route[i].target);
}
// After every attempt: nothing open, mixer restored, buffer wiped.
static void clean(void){
    check(cap.fd<0 && cap.ctrl<0 && !started && opens==closes);
    for(int i=0;i<900;i++)check(!current[i]);
    for(int i=0;i<FRAMES*2;i++)check(!samples[i]);
    check(!voice_frames);
}
static void begin(int m){
    mode=m;produced=0;total_reads=0;
    test_now+=VOICE_GUARD;
    check(lab_voice_start());
}
static void run(int limit){
    for(int i=0;i<limit && voice_phase==VOICE_LISTENING;i++){
        step_reads=0;
        lab_voice_step();
        check(step_reads<=VOICE_READS);
        test_now+=10;
    }
    check(voice_phase==VOICE_RESULT);
}
static void attempt(int m,int result,int frames,int tenths){
    int before=delivered;
    begin(m);
    check(voice_phase==VOICE_LISTENING);
    configured();
    run(2000);
    check(voice_result==result && (tenths<0 || voice_tenths==tenths));
    check(delivered==before+(frames>0));
    if(frames)check(delivered_frames==frames);
    clean();
}
static void frame_to(int fd){
    lab_render();
    check(call(64,fd,(long)mem,sizeof screen,0,0,0)==sizeof screen);
}
static void frame(void){frame_to(1);}
enum { MX=720, MY=MIC_Y+110, BX=720, BY=BUTTON_Y+110 };
void _start(void){
    mem=(unsigned char*)screen;stride=5760;
    lab_idle();
    lab_home(HOME_READY);
    frame();

    // Taps on the home screen.
    check(home_hit(MX,MY)==3 && home_hit(BX,BY)==2 && home_hit(720,745)==1);
    // M09: the selector LOCAL | OPENAI replaces the title row.
    check(home_hit(300,640)==TAP_MODE_LOCAL && home_hit(1000,640)==TAP_MODE_OPENAI);
    lab_home(HOME_THINKING);check(home_hit(MX,MY)==1);
    lab_home(HOME_JOINING);check(home_hit(MX,MY)==1);
    lab_home(HOME_SETUP);check(home_hit(MX,MY)==1);
    lab_home(HOME_NONE);check(home_hit(MX,MY)==1 && home_hit(BX,BY)==1);
    lab_home(HOME_OFFLINE);check(home_hit(MX,MY)==3);
    lab_home(HOME_READY);
    answer_text[0]='X';check(home_hit(MX,MY)==1);answer_text[0]=0;

    // Speech with a short pause: onset after four loud windows, end after
    // 45 quiet windows following window 169.
    attempt(M_SPEECH,VOICE_SPEECH,215*WINDOW,43);
    check(voice_peak*100/32768==12);
    // Silence and a three-window click both end after the 5 s wait.
    attempt(M_SILENCE,VOICE_SILENCE,0,50);
    attempt(M_BURST,VOICE_SILENCE,0,50);
    // Continuous level up to FRAMES.
    attempt(M_CONSTANT,VOICE_LIMIT,FRAMES,100);

    // Identical endpoint decisions when every read spans a whole window.
    full_windows=1;
    attempt(M_SPEECH,VOICE_SPEECH,215*WINDOW,43);
    attempt(M_SILENCE,VOICE_SILENCE,0,50);
    attempt(M_BURST,VOICE_SILENCE,0,50);
    attempt(M_CONSTANT,VOICE_LIMIT,FRAMES,100);
    full_windows=0;
    // M12.1: the closing pause of 45 windows ends one window before the limit,
    // exactly on it, and would end one window later. Only the last is cut.
    for(int i=0;i<3;i++){
        edge=FRAMES/WINDOW-46+i;
        attempt(M_EDGE,i<2?VOICE_SPEECH:VOICE_LIMIT,FRAMES-(i?0:WINDOW),-1);
        lab_voice_secondary();
        mode=M_EDGE;produced=total_reads=0;test_now+=VOICE_GUARD;
        check(lab_voice_begin(2));
        for(int j=0;j<2000 && lab_voice_listening();j++){lab_voice_step();test_now+=10;}
        long ended;int pause,trimmed,cut;
        lab_voice_handoff(&ended,&pause,&trimmed,&cut);
        check(cut==(i==2) && pause==(i<2?900:880) && clip_bytes>44);
        check(lab_take_clip(0,0)==-1 && !clip_bytes);
        clean();
    }
    attempt(M_SPEECH,VOICE_SPEECH,215*WINDOW,43);

    // Fresh result ignores the tap that ended the recording, then accepts.
    check(!lab_voice_start());
    check(home_hit(MX,MY)==1 && home_hit(BX,BY)==1);
    test_now+=VOICE_GUARD;
    check(home_hit(MX,MY)==3 && home_hit(BX,BY)==4);
    // BACK, then the ASK button below is not hit by the same double tap.
    lab_voice_secondary();
    check(voice_phase==VOICE_IDLE && home_hit(BX,BY)==1);
    test_now+=VOICE_GUARD;
    check(home_hit(BX,BY)==2);

    // Double tap while listening, cancel and the listening frame.
    int before=delivered,o=opens;
    begin(M_SPEECH);
    check(opens==o+2 && !lab_voice_start() && opens==o+2);
    test_now+=VOICE_GUARD;
    check(!lab_voice_start() && opens==o+2);
    check(home_hit(MX,MY)==1 && home_hit(BX,BY)==4);
    for(int i=0;i<80 && !cap.detector.speaking;i++){lab_voice_step();test_now+=10;}
    for(int i=0;i<12;i++){lab_voice_step();test_now+=80;}
    check(cap.detector.speaking && voice_phase==VOICE_LISTENING);
    frame();
    lab_voice_secondary();
    check(voice_result==VOICE_CANCELLED && delivered==before);
    clean();
    lab_voice_secondary();
    check(voice_phase==VOICE_IDLE);

    // Speech result frame.
    attempt(M_SPEECH,VOICE_SPEECH,215*WINDOW,43);
    frame();

    // Recovery or a program start during the recording.
    begin(M_SPEECH);
    for(int i=0;i<20;i++){lab_voice_step();test_now+=10;}
    lab_voice_abort();
    check(voice_phase==VOICE_IDLE && delivered==before+1);
    clean();

    // Read error, timeout, mixer restore failure.
    fail_read=40;
    attempt(M_SPEECH,VOICE_ERROR,0,-1);
    fail_read=0;
    begin(M_NODATA);
    for(int i=0;i<200 && voice_phase==VOICE_LISTENING;i++){lab_voice_step();test_now+=100;}
    check(voice_result==VOICE_ERROR && delivered==before+1);
    clean();
    begin(M_SPEECH);
    fail_restore=1;
    run(2000);
    check(voice_result==VOICE_RESET_FAILED && delivered==before+1);
    check(cap.fd<0 && cap.ctrl<0 && !started && opens==closes);
    fail_restore=0;
    for(int i=0;i<900;i++)current[i]=0;
    for(int i=0;i<FRAMES*2;i++)check(!samples[i]);

    // HW_PARAMS failure shows the error at once and restores the mixer.
    fail_hw=1;
    test_now+=VOICE_GUARD;
    check(lab_voice_start());
    check(voice_phase==VOICE_RESULT && voice_result==VOICE_ERROR);
    clean();
    frame();
    fail_hw=0;

    // A second recording after all of that.
    lab_voice_secondary();
    attempt(M_SPEECH,VOICE_SPEECH,215*WINDOW,43);
    // The local path never makes a WAV available. Cloud capture must be
    // selected explicitly and yield no upload on silence, error or cancel.
    static unsigned char wave[320044];
    check(!lab_take_clip(wave,sizeof wave));
    for(int i=0;i<5;i++){
        test_now+=VOICE_GUARD;
        mode=i==0?M_SILENCE:i==4?M_CONSTANT:M_SPEECH;
        produced=total_reads=0;
        fail_read=i==1?40:0;
        check(lab_voice_begin(1));
        if(i==2){lab_voice_step();lab_voice_secondary();}
        else if(i<3)run(2000);
        else{
            for(int j=0;j<2000 && lab_voice_listening();j++){
                lab_voice_step();test_now+=10;
            }
            check(!lab_voice_active());
        }
        clean();
        int n=lab_take_clip(wave,sizeof wave);
        if(i<3)check(!n);
        else{
            check(n==(i==3?44+215*WINDOW*2/3:320044));
            check(wave[0]=='R' && wave[8]=='W' && wave[22]==1 && wave[24]==128 && wave[25]==62);
            for(int j=0;j<n;j++)check(!clip[j]);
            check(!lab_take_clip(wave,sizeof wave));
        }
    }

    // ASK BY VOICE on the home screen, the question while waiting, then
    // question and answer together. Dismissing clears the question.
    lab_voice_secondary();
    test_now+=VOICE_GUARD;
    lab_home(HOME_READY);
    check(home_hit(720,ASK_Y+110)==TAP_ASK_VOICE && home_hit(720,TRANSCRIBE_Y+110)==TAP_TRANSCRIBE);
    lab_home(HOME_THINKING);check(home_hit(720,ASK_Y+110)==TAP_OTHER);
    lab_home(HOME_ASKING);
    lab_asking("WARUM IST DER HIMMEL BLAU?",0);
    check(home_hit(BX,BY)==TAP_CANCEL_QUESTION && home_hit(MX,MY)==TAP_OTHER);
    frame();
    lab_home(HOME_READY);
    lab_qa("DAS LICHT DER SONNE WIRD IN DER LUFT GESTREUT, BLAUES AM ST\xc4RKSTEN.");
    frame();
    taps=1;px=720;py=1000;
    check(lab_input()==0 && !answer_text[0]);
    for(usize i=0;i<sizeof asked_text;i++)check(!asked_text[i]);
    // ASK FOLLOW-UP below a spoken answer: ignored right away, then it
    // returns TAP_ASK_VOICE without arming the recording guard.
    lab_qa("ER IST 157 METER HOCH.");
    long guard=voice_since;
    taps=1;px=BX;py=BY;
    check(lab_input()==0 && answer_text[0] && answer_follow);
    test_now+=VOICE_GUARD;
    taps=1;px=BX;py=BY;
    check(lab_input()==TAP_ASK_VOICE && !answer_text[0] && !answer_follow && voice_since==guard);
    lab_answer("NO TRANSCRIPT");
    test_now+=VOICE_GUARD;
    taps=1;px=BX;py=BY;
    check(!answer_follow && lab_input()==0 && !answer_text[0]);
    lab_home(HOME_OFFLINE);lab_qa("OFFLINE ANSWER");
    test_now+=VOICE_GUARD;
    taps=1;px=BX;py=BY;
    check(lab_input()==0 && !answer_text[0]);
    lab_home(HOME_READY);

    // Live views: only valid enums, the last valid view survives a bad
    // request, a colour change keeps the metric, BACK restores the home.
    test_now+=VOICE_GUARD;
    check(!lab_view(8,COLOR_KEEP) && !lab_view(VIEW_RAM,COLOR_COUNT) && !lab_view(-1,0) && !view_on);
    check(lab_view(VIEW_RAM,COLOR_KEEP) && view_on && equal(visible->title,"RAM") && visible->used==1);
    check(visible->rows[0].kind==BAR && visible->rows[0].n==LIVE_RAM);
    check(lab_view(0,COLOR_ORANGE) && equal(visible->title,"RAM") && visible->rgb==0xff922f);
    check(!lab_view(9,COLOR_RED) && view_on && view_metrics==VIEW_RAM && view_color==COLOR_ORANGE);
    check(home_hit(MX,MY)==TAP_ASK_VOICE && home_hit(720,ASK_Y+110)==TAP_OTHER);
    // Live values come from the host's /proc, so this frame is not hashed.
    frame_to(2);
    lab_home(HOME_OFFLINE);check(home_hit(MX,MY)==TAP_OTHER);
    lab_home(HOME_READY);
    check(home_hit(BX,BY)==TAP_OTHER && !view_on && equal(visible->title,"MAJEL OS"));
    check(lab_view(VIEW_CPU,COLOR_KEEP) && visible->rows[0].kind==GRAPH && visible->rgb==0xff922f);
    check(lab_view(VIEW_ALL,COLOR_BLUE) && visible->used==3 && visible->height<=MIC_Y-560);
    lab_home(HOME_NONE);
    check(!lab_view(VIEW_RAM,COLOR_KEEP));
    lab_idle();check(!view_on);
    call(93,0,0,0,0,0,0);
}
