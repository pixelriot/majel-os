// M07 and M08 in the real renderer code on ARM64 under QEMU, with a simulated
// sound card. Synthetic speech arrives on stdin (see tests/wake_local.py),
// results go to stdout as lines, five RGBA frames to stderr.
// No device access, no USB, no network.
#define LAB_AUDIO_MOCK
#define VOICE_TEST
static long test_now=100000;
#define PCM_CLOCK test_now
#include "../boot/lab_display.c"
static u32 screen[1440*2560];
static void check_at(int ok,int line){
    if(ok)return;
    char msg[32]="FAIL line ";
    int n=10;
    char d[8];int k=0;
    do{d[k++]='0'+line%10;line/=10;}while(line);
    while(k)msg[n++]=d[--k];
    msg[n++]='\n';
    call(64,1,(long)msg,n,0,0,0);
    call(93,1,0,0,0,0,0);
}
#define check(ok) check_at(!!(ok),__LINE__)
static void out(const char *s){call(64,1,(long)s,length(s),0,0,0);}
static void outn(long v){
    char d[24];int k=0,neg=v<0;
    if(neg)v=-v;
    do{d[k++]='0'+v%10;v/=10;}while(v);
    if(neg)out("-");
    char s[24];int n=0;
    while(k)s[n++]=d[--k];
    s[n]=0;out(s);
}

// Input: records of u32 id, u32 frames, frames*2 S16 samples (stereo).
static unsigned char input[160*48000*4+4096];
static long input_size;
static const short *stream;
static long stream_frames,produced;
static int select_record(unsigned id){
    long pos=0;
    while(pos+8<=input_size){
        unsigned rid=*(unsigned*)(input+pos),frames=*(unsigned*)(input+pos+4);
        if(rid==id){stream=(const short*)(input+pos+8);stream_frames=frames;produced=0;return 1;}
        pos+=8+(long)frames*4;
    }
    return 0;
}

// Simulated sound card: capture on fd 51, playback on fd 52, mixer on 50.
static int current[900],opens,closes,started,reads,fail_read,fail_restore,fail_play,play_errors;
static int playing,play_writes,play_drops,underrun_at,capture_seen_open;
static long played;
static int overrun,right_switch,most_periods=16;
static const short *play_source;
static int play_source_count;
static long pcm_read(short *dst,long n){
    reads++;
    if(overrun){overrun=0;return -32;}
    if(reads%5==0)return -11;
    if(fail_read && reads>=fail_read)return -5;
    if(produced>=stream_frames)return -11;
    long frames=n/4;
    if(frames>1024)frames=1024;
    if(frames>stream_frames-produced)frames=stream_frames-produced;
    for(long i=0;i<2*frames;i++)dst[i]=stream[2*produced+i];
    produced+=frames;
    return frames*4;
}
// Expected 48 kHz stereo output of the 24 kHz mono input.
static short expect(long frame){
    int i=frame/2,a=play_source[i],b=i+1<play_source_count?play_source[i+1]:a;
    return frame%2?(short)((a+b)/2):(short)a;
}
static long pcm_write(const short *src,long n){
    play_writes++;
    if(underrun_at && play_writes==underrun_at)return -32;
    if(play_errors && play_writes>=play_errors)return -5;
    if(play_writes%4==0)return -11;
    long frames=n/4;
    if(frames>700)frames=700;
    for(long i=0;i<frames;i++){
        check(src[2*i]==src[2*i+1]);
        check(src[2*i]==expect(played+i));
    }
    played+=frames;
    return frames*4;
}
static struct route *find_route(int id){
    for(int i=0;i<STEPS;i++)if(route[i].id==(u32)id)return &route[i];
    for(int i=0;i<SPEAKER_STEPS;i++)if(speaker_route[i].id==(u32)id)return &speaker_route[i];
    return 0;
}
static long mixer(long b,long c){
    if(b==CTL_INFO){
        struct control_info *v=(void*)c;
        struct route *s=find_route(v->id.num);
        if(!s)return -1;
        v->type=s->type;v->access=3;v->count=s->id==261?2:1;
        label(v->id.name,s->name,43);
        if(s->choice)label(v->value.choice.name,s->choice,63);
        return 0;
    }
    struct control_value *v=(void*)c;
    int id=v->id.num;
    if(b==CTL_READ){
        v->data.integers[0]=current[id];
        if(id==261)v->data.integers[1]=right_switch;
    }
    else if(b==CTL_WRITE){
        if(fail_restore && !v->data.integers[0])return -5;
        current[id]=v->data.integers[0];
        if(id==261)right_switch=v->data.integers[1];
    }else return -1;
    return 0;
}
static long mock(long n,long a,long b,long c){
    if(n==64 && a==52)return pcm_write((const short*)b,c);
    if(n==64){check(a==1 || a==2);return call(64,a,b,c,0,0,0);}
    if(n==93)return call(93,a,0,0,0,0,0);
    if(n==56){
        const char *p=(const char*)b;
        if(equal(p,"/dev/snd/controlC0")){opens++;return 50;}
        if(equal(p,"/dev/snd/pcmC0D0c")){check(c==(2048|2) && !playing);opens++;return 51;}
        if(equal(p,"/dev/snd/pcmC0D0p")){
            // Feedback guard: the microphone is closed before any sound.
            check(c==(2048|2) && cap.fd<0 && !started);
            capture_seen_open|=cap.fd>=0;
            opens++;playing=1;return 52;
        }
        check(prefix(p,"/proc/") || prefix(p,"/sys/"));
        return -2;
    }
    if(n==57){if(a==50 || a==51 || a==52)closes++;if(a==52)playing=0;return 0;}
    if(n==63)return a==51?pcm_read((short*)b,c):-11;
    if(n==29 && a==50)return mixer(b,c);
    if(n==29 && (a==51 || a==52)){
        if(b==HW_PARAMS){
            check(params.intervals[3].min==RATE && params.intervals[2].min==2);
            // Playback keeps its short buffer. A driver may refuse a long one.
            check(a==51 || params.intervals[7].min==4);
            if(params.intervals[7].min>(u32)most_periods)return -22;
            return a==52 && fail_play?-22:0;
        }
        if(b==START){check(a==51);started=1;}
        if(b==DROP){if(a==51)started=0;else play_drops++;}
        return 0;
    }
    if(n==29)return 0;
    if(n==101)return 0;
    check(n!=198 && n!=203 && n!=206 && n!=211);
    return -38;
}
static void voice_deliver(const struct voice_pcm *pcm){(void)pcm;}

// Nothing open, every mixer value back, no audio left in RAM.
static void clean(void){
    check(cap.fd<0 && cap.ctrl<0 && play.fd<0 && play.ctrl<0 && !started && !playing && opens==closes);
    for(int i=0;i<900;i++)check(!current[i]);
    for(int i=0;i<FRAMES*2;i++)check(!samples[i]);
    for(int i=0;i<SPEAK_MAX;i++)check(!speak_pcm[i]);
    for(usize i=0;i<PLAY_CHUNK*2;i++)check(!play_chunk[i]);
    check(!capture_stream);
}
static void frame(void){
    lab_render();
    check(call(64,2,(long)mem,sizeof screen,0,0,0)==sizeof screen);
}
static void step(void){test_now+=10;}
// Run the listener until the stream is used up. Returns 1 if a clip came.
static int note_seen;
static int listen_until_done(long extra){
    int ready=0;
    note_seen=NOTE_NONE;
    for(long i=0;i<200000;i++){
        int before=wake_note;
        ready=lab_wake_step();
        if(wake_note!=before && wake_note==NOTE_HEARD && note_seen!=NOTE_HEARD){
            out(" HEARD");note_seen=NOTE_HEARD;
        }
        if(wake_note==NOTE_NO_COMMAND && note_seen!=NOTE_NO_COMMAND){out(" NOCMD");note_seen=NOTE_NO_COMMAND;}
        if(ready || wake_mode!=WAKE_LISTEN)break;
        step();
        if(produced>=stream_frames && extra--<=0)break;
    }
    return ready;
}
static unsigned char wave[320044];
// Each record after the teaching one is a separate scenario.
static void scenario(unsigned id){
    check(select_record(id));
    out("SCENARIO ");outn(id);
    int o=opens;
    test_now+=1000;
    lab_wake_start();
    check(wake_mode==WAKE_LISTEN && opens==o+2 && capture_stream);
    int clips=0;
    for(;;){
        int ready=listen_until_done(0);
        if(!ready)break;
        clips++;
        // Microphone closed and mixer restored before anything leaves.
        check(wake_mode==WAKE_HOLD && cap.fd<0 && cap.ctrl<0 && !started && opens==closes);
        for(int i=0;i<900;i++)check(!current[i]);
        for(int i=0;i<FRAMES*2;i++)check(!samples[i]);
        check(lab_voice_cloud()==2);
        int n=lab_take_clip(wave,sizeof wave);
        check(n>44 && wave[0]=='R' && wave[22]==1 && !clip_bytes);
        long frames=wake_cut_end-wake_cut_start;
        check(n==44+2*((frames+2)/3));
        // Never anything of the word: the clip starts at its detected end.
        check(wake_cut_start>=wake_cut_word);
        out(" CMD ");outn(wake_cut_start);out(" ");outn(wake_cut_end);
        out(" WORD ");outn(wake_cut_word);
        // Held: no reads, no second command while the request runs.
        long held=produced;
        int r=reads;
        for(int i=0;i<50;i++){check(!lab_wake_step());step();}
        check(produced==held && reads==r && wake_mode==WAKE_HOLD);
        lab_wake_resume();
        for(int i=0;i<WAKE_GUARD/10-1;i++){lab_wake_step();step();check(wake_mode==WAKE_HOLD);}
        for(int i=0;i<3 && wake_mode==WAKE_HOLD;i++){lab_wake_step();step();}
        check(wake_mode==WAKE_LISTEN && cap.fd>=0);
        // Stream frames restart with the new capture, report where it began.
        out(" RESUME ");outn(produced);
    }
    out(" END ");outn(clips);out("\n");
    lab_wake_stop();
    check(wake_mode==WAKE_OFF);
    clean();
}
void _start(void){
    mem=(unsigned char*)screen;stride=5760;
    for(;;){
        long got=call(63,0,(long)input+input_size,sizeof input-input_size,0,0,0);
        check(got>=0);
        if(!got)break;
        input_size+=got;
    }
    lab_idle();
    lab_home(HOME_READY);
    test_now+=VOICE_GUARD;
    check(!lab_wake_trained());
    check(home_hit(720,LISTEN_Y+110)==TAP_LISTEN && home_hit(720,ASK_Y+110)==TAP_ASK_VOICE);
    frame();

    // Teaching: three samples, then listening starts with the microphone open.
    check(select_record(0));
    lab_wake_teach();
    check(wake_mode==WAKE_TEACH && cap.fd>=0 && started && capture_stream);
    check(home_hit(720,BUTTON_Y+110)==TAP_LISTEN_STOP && home_hit(720,MIC_Y+110)==TAP_OTHER);
    for(long i=0;i<100000 && wake_mode==WAKE_TEACH;i++){lab_wake_step();step();}
    check(wake_mode==WAKE_LISTEN && lab_wake_trained() && wake_note==NOTE_LEARNED && cap.fd>=0);
    out("TAUGHT limit ");outn((long)(kws_words.limit*1000));
    out(" spread ");outn((long)(kws_words.spread*1000));
    out(" lengths ");outn(kws_words.len[0]);out(" ");outn(kws_words.len[1]);out(" ");outn(kws_words.len[2]);out("\n");
    test_now+=VOICE_GUARD;
    check(home_hit(720,ASK_Y+110)==TAP_REPLIES && home_hit(720,TRANSCRIBE_Y+110)==TAP_TEACH);
    check(home_hit(720,BUTTON_Y+110)==TAP_LISTEN_STOP && home_hit(720,LISTEN_Y+110)==TAP_OTHER);
    frame();
    lab_wake_stop();
    clean();
    check(lab_wake_trained());

    unsigned id=1;
    while(select_record(id)){scenario(id);id++;}
    out("SCENARIOS ");outn(id-1);out("\n");

    // Stop while the instruction is still being recorded: no clip.
    check(select_record(1));
    lab_wake_start();
    for(long i=0;i<100000 && wake_note!=NOTE_HEARD && wake_mode==WAKE_LISTEN;i++){lab_wake_step();step();}
    check(wake_note==NOTE_HEARD && listener.state==KWS_AFTER);
    lab_wake_stop();
    check(!clip_bytes && !lab_take_clip(wave,sizeof wave));
    clean();
    out("Stop during the instruction PASS\n");

    // Drop an interrupted utterance. Isolated overruns do not accumulate
    // across a long session, but repeated failure shuts the mic down.
    check(select_record(1));
    lab_wake_start();
    check(lab_wake_fd()==51);
    for(int i=0;i<100000 && wake_note!=NOTE_HEARD;i++){lab_wake_step();step();}
    check(wake_note==NOTE_HEARD);
    for(int i=0;i<4;i++){
        if(i){for(int j=0;j<4;j++){test_now+=650;lab_wake_step();}}
        overrun=1;
        check(!lab_wake_step() && cap.xruns==1 && wake_mode==WAKE_LISTEN);
        check(!clip_bytes && !cap.pos && !wake_fed && listener.state==KWS_WAIT);
    }
    for(int i=2;i<=STREAM_XRUNS;i++){overrun=1;check(!lab_wake_step() && cap.xruns==i && wake_mode==WAKE_LISTEN);}
    overrun=1;check(!lab_wake_step() && lab_wake_fd()==-1);
    check(wake_mode==WAKE_OFF && prefix(answer_text,"MIC ERROR / LISTENING OFF / PCM READ -32 PERIODS 16"));
    answer_text[0]=0;
    clean();
    // The driver refuses the long buffer: half, then the old one, no message.
    for(int most=8;most>=4;most-=4){
        most_periods=most;check(select_record(1));lab_wake_start();
        check(wake_mode==WAKE_LISTEN && cap.periods==most && !used);
        lab_wake_stop();clean();
    }
    most_periods=2;lab_wake_start();check(wake_mode==WAKE_OFF && prefix(answer_text,"MIC ERROR / LISTENING OFF / HW PARAMS -22"));
    most_periods=16;answer_text[0]=0;clean();
    // Listening next to an answer that stays: no redraw every second.
    int shell=shell_enabled;
    check(select_record(1));lab_wake_start();shell_enabled=1;answer_text[0]='A';answer_text[1]=0;
    check(lab_wake_static());
    shell_enabled=shell;answer_text[0]=0;lab_wake_stop();clean();
    out("Isolated overruns discard incomplete speech, burst stops with PCM code PASS\n");

    // Read error and failed mixer restore end the mode with a message.
    check(select_record(1));
    reads=0;fail_read=30;
    lab_wake_start();
    for(int i=0;i<200 && wake_mode==WAKE_LISTEN;i++){lab_wake_step();step();}
    check(wake_mode==WAKE_OFF && prefix(answer_text,"MIC ERROR / LISTENING OFF / PCM READ -5"));
    fail_read=0;answer_text[0]=0;
    clean();
    check(select_record(1));
    lab_wake_start();
    fail_restore=1;
    for(long i=0;i<100000 && wake_mode==WAKE_LISTEN;i++){lab_wake_step();step();}
    check(wake_mode==WAKE_OFF && equal(answer_text,"MIC RESET FAILED / LISTENING OFF") && !clip_bytes);
    fail_restore=0;answer_text[0]=0;
    for(int i=0;i<900;i++)current[i]=0;
    check(cap.fd<0 && cap.ctrl<0 && opens==closes);
    out("Microphone error and failed restore end listening PASS\n");

    // Push-to-talk and active listening never share the microphone.
    test_now+=VOICE_GUARD;
    check(lab_voice_start());
    lab_wake_start();
    check(wake_mode==WAKE_OFF);
    lab_voice_abort();
    clean();

    // M08 playback. Reply audio from the last scenario record (speech), with
    // active listening on: the microphone closes before the earpiece opens.
    unsigned speech_id=id-1;
    check(select_record(speech_id));
    static unsigned char reply[2*SPEAK_MAX];
    int count=stream_frames/2>SPEAK_MAX?SPEAK_MAX:(int)(stream_frames/2);
    for(int i=0;i<count;i++){short v=stream[4*i];reply[2*i]=(unsigned char)v;reply[2*i+1]=(unsigned char)(v>>8);}
    static short source[SPEAK_MAX];
    for(int i=0;i<count;i++)source[i]=(short)(reply[2*i] | reply[2*i+1]<<8);
    play_source=source;play_source_count=count;
    check(select_record(1));
    lab_wake_start();
    for(int i=0;i<20;i++){lab_wake_step();step();}
    check(wake_mode==WAKE_LISTEN && cap.fd>=0);
    lab_home(HOME_READY);
    lab_qa("DER HIMMEL IST BLAU, WEIL KURZES LICHT ST\xc4RKER STREUT.");
    test_now+=VOICE_GUARD;
    taps=1;px=SPEAK_X+100;py=SPEAK_Y+50;
    check(lab_input()==TAP_READ_ALOUD && answer_text[0]);
    lab_speak_wait(1);
    check(wake_mode==WAKE_HOLD && cap.fd<0 && speak_phase==SPEAK_WAIT);
    long r=reads;
    played=play_writes=0;
    check(lab_speak(reply,2*count));
    check(speak_phase==SPEAK_PLAY && play.fd>=0 && current[627]==20 && current[516]==1 && current[261]==1);
    check(right_switch==1 && current[239]==23);
    frame();
    // A tap while speaking only stops; it does not dismiss the answer.
    for(int i=0;i<40;i++){lab_speak_step();lab_wake_step();step();}
    check(speak_phase==SPEAK_PLAY && played>0 && reads==r);
    taps=1;px=720;py=1000;
    check(lab_input()==TAP_SPEECH_STOP && answer_text[0]);
    int drops=play_drops;
    lab_speak_stop();
    check(speak_phase==SPEAK_IDLE && play_drops==drops+1 && play.fd<0 && speak_result==SPEAK_OK);
    check(!right_switch);
    for(int i=0;i<900;i++)check(!current[i]);
    for(int i=0;i<SPEAK_MAX;i++)check(!speak_pcm[i]);
    // Listening again only after the guard time.
    for(int i=0;i<WAKE_GUARD/10-1;i++){lab_wake_step();step();check(wake_mode==WAKE_HOLD);}
    for(int i=0;i<3 && wake_mode==WAKE_HOLD;i++){lab_wake_step();step();}
    check(wake_mode==WAKE_LISTEN && cap.fd>=0);
    out("Read aloud, stop at once, listen again after the guard PASS\n");

    // Full playback with an underrun, every frame checked. Feedback: while it
    // plays the microphone stays closed, so its own "Computer" is not heard.
    right_switch=1;current[239]=32;
    played=play_writes=0;underrun_at=7;
    check(lab_speak(reply,2*count));
    r=reads;
    for(long i=0;i<200000 && speak_phase==SPEAK_PLAY;i++){lab_speak_step();lab_wake_step();step();}
    check(speak_phase==SPEAK_IDLE && speak_result==SPEAK_OK && played==2L*count && reads==r);
    check(current[261]==0 && right_switch==1 && current[239]==32);
    right_switch=current[239]=0;
    check(!capture_seen_open && wake_note!=NOTE_HEARD);
    underrun_at=0;
    for(int i=0;i<WAKE_GUARD/10+3 && wake_mode==WAKE_HOLD;i++){lab_wake_step();step();}
    check(wake_mode==WAKE_LISTEN);
    out("Complete playback, underrun recovery, no feedback into listening PASS\n");

    // Playback failures leave the text and end active listening.
    fail_play=1;
    check(!lab_speak(reply,2*count));
    check(speak_result==SPEAK_SPEAKER_FAILED && wake_mode==WAKE_OFF && answer_text[0] && used>0);
    fail_play=0;
    clean();
    frame();
    lab_qa("NOCH EINE ANTWORT.");
    check(speak_result==SPEAK_OK);
    played=play_writes=0;play_errors=12;
    check(lab_speak(reply,2*count));
    for(long i=0;i<200000 && speak_phase==SPEAK_PLAY;i++){lab_speak_step();step();}
    check(speak_result==SPEAK_SPEAKER_FAILED && speak_phase==SPEAK_IDLE && answer_text[0]);
    play_errors=0;
    clean();
    // Synthesis failure: text stays, no audio device was touched.
    lab_qa("DRITTE ANTWORT.");
    int o=opens;
    lab_speak_wait(1);lab_speak_wait(-1);
    check(synth_code==1);
    lab_speak_wait(1);lab_speak_wait(-24);
    check(synth_code==24);
    check(speak_result==SPEAK_SYNTH_FAILED && opens==o && answer_text[0]);
    taps=1;px=SPEAK_X+100;py=SPEAK_Y+50;test_now+=VOICE_GUARD;
    check(lab_input()==0 && !answer_text[0]);
    // A push-to-talk recording never shares the device with playback.
    test_now+=VOICE_GUARD;
    check(lab_voice_start());
    check(!lab_speak(reply,2*count) && play.fd<0);
    lab_voice_abort();
    clean();
    out("Speaker and synthesis failures keep the text, mic and earpiece exclusive PASS\n");

    // Screens: answer while listening with STOP LISTENING, and a live view.
    check(select_record(1));
    lab_wake_start();
    lab_home(HOME_READY);
    lab_qa("ES IST 12 UHR.");
    test_now+=VOICE_GUARD;
    frame();
    taps=1;px=720;py=BUTTON_Y+110;
    check(lab_input()==TAP_LISTEN_STOP && !answer_text[0]);
    // Below a plain message the same spot only returns.
    lab_answer("QUESTION CANCELLED");
    test_now+=VOICE_GUARD;
    taps=1;px=720;py=BUTTON_Y+110;
    check(lab_input()==0 && !answer_text[0] && wake_mode==WAKE_LISTEN);
    check(lab_view(VIEW_RAM,COLOR_ORANGE) && view_on);
    check(home_hit(720,MIC_Y+110)==TAP_LISTEN_STOP);
    check(home_hit(720,BUTTON_Y+110)==TAP_OTHER && !view_on && wake_mode==WAKE_LISTEN);

    // Dimmed after 60 s: the first tap wakes the display. STOP LISTENING
    // acts at once, any other spot does nothing.
    #define ASLEEP(x,y) (dimmed=1,taps=1,px=(x),py=(y),lab_input())
    test_now+=VOICE_GUARD;
    check(ASLEEP(720,ASK_Y+110)==0 && !dimmed && !wake_replies && wake_mode==WAKE_LISTEN);
    check(ASLEEP(720,TRANSCRIBE_Y+110)==0 && wake_mode==WAKE_LISTEN);
    check(ASLEEP(720,MIC_Y+110)==0);
    check(ASLEEP(720,BUTTON_Y+110)==TAP_LISTEN_STOP && !dimmed);
    // Answer screen: READ ALOUD and the text do nothing, STOP LISTENING ends.
    lab_qa("ES IST 13 UHR.");
    test_now+=VOICE_GUARD;
    check(ASLEEP(SPEAK_X+100,SPEAK_Y+50)==0 && answer_text[0] && speak_phase==SPEAK_IDLE);
    check(ASLEEP(720,1000)==0 && answer_text[0]);
    check(ASLEEP(720,BUTTON_Y+110)==TAP_LISTEN_STOP && !answer_text[0] && !asked_text[0]);
    // A plain message has no STOP band: nothing.
    lab_answer("QUESTION CANCELLED");
    check(ASLEEP(720,BUTTON_Y+110)==0 && answer_text[0]);
    lab_answer("");
    // Live view: BACK only wakes, the STOP band in the view ends.
    check(lab_view(VIEW_RAM,COLOR_ORANGE) && view_on);
    check(ASLEEP(720,BUTTON_Y+110)==0 && view_on);
    check(ASLEEP(720,MIC_Y+110)==TAP_LISTEN_STOP && view_on);
    view_close();
    // Teaching: the STOP band also acts.
    lab_wake_stop();
    wake_mode=WAKE_TEACH;
    check(ASLEEP(720,BUTTON_Y+110)==TAP_LISTEN_STOP);
    wake_mode=WAKE_OFF;
    // Passive: no tap on a dimmed display starts listening, a recording or
    // a paid request; a spoken reply still stops at once.
    test_now+=VOICE_GUARD;
    check(ASLEEP(720,LISTEN_Y+110)==0 && ASLEEP(720,ASK_Y+110)==0 && ASLEEP(720,TRANSCRIBE_Y+110)==0);
    check(ASLEEP(720,MIC_Y+110)==0 && ASLEEP(720,BUTTON_Y+110)==0 && voice_phase==VOICE_IDLE);
    lab_qa("ES IST 14 UHR.");
    test_now+=VOICE_GUARD;
    check(ASLEEP(720,BUTTON_Y+110)==0 && answer_text[0] && answer_follow);
    speak_phase=SPEAK_WAIT;
    check(ASLEEP(720,1000)==TAP_SPEECH_STOP && answer_text[0]);
    speak_phase=SPEAK_IDLE;
    lab_answer("");
    clean();
    out("Dimmed display: STOP LISTENING and stopping a reply with one tap, nothing else starts PASS\n");
    lab_wake_stop();
    clean();
    out("Answer and view while listening, one tap ends PASS\n");
    call(93,0,0,0,0,0,0);
}
