// M19-A, only with LAB_APP: two spoken wishes. Part of the service, end of lab_app.h.
//
// SETTINGS / SPEECH / SYSTEM TESTS / PROGRAM names the cost and starts one test. It
// lives in RAM only. In it the first complete spoken instruction makes a program,
// the second one changes it. There is no look at the words: the model gets them as they
// were heard. The test allows two requests. Each is counted before it is sent and
// stays counted, whatever becomes of it. No repair, no second attempt.
//
// An answer is data until its worker has ended cleanly and in time. Its source runs in
// the sandbox of lab_app_spawn.h only. Before a program is shown, a copy of it is
// tried unseen, see probe_step().
//
// trial_id names the current test. A recording and a request carry the number they were
// made under. What comes back under another number is wiped, never used.
//
// M20: the same way without a test. The model answers a normal question with
// build_program (lab_tools.h), and make_wish() asks for that program at once. trial.spoken
// marks it. These are the only two requests: the question itself and the program. A
// program that is already there stays until the new one has passed its check.
enum { TRIAL_ANSWER_MS=60000, PROBE_STEPS=49, PROBE_WALK_MS=8000 };
static struct trial_view trial;
static int trial_id=1,turn_trial;       // turn_trial: the test a recording belongs to, 0 none
static char make_question[401];         // M20: what was said, for the conversation
static long make_since;                 // when the question went out
static int make_in=-1,make_out=-1;      // its tokens
static int app_ticket,app_call;         // of the request on its way
static long app_asked_at;
static char app_in[APP_SOURCE+128];
static size_t app_in_n;
enum { PR_NONE, PR_START, PR_LOAD, PR_TAP, PR_PICTURE, PR_SAVE, PR_RESTORE, PR_BACK, PR_SAME, PR_LATER, PR_TWIN, PR_TWIN_LOAD };
static struct { int phase,which,step; struct app_slot *a,*b; double at; int fixed; long since,twin_at; unsigned long long tried; } probe;

static int trial_test(void){return trial.on && !trial.spoken;}
static void trial_push(void){lab_app_trial(&trial);}
// Umlauts and sharp s of a model's sentence stay, as cells of the display (glyphs.h).
// Anything else as in app_plain().
static void trial_say(int call,int state,const char *why){
    char *to=trial.call[call].why;
    size_t n=0;
    trial.call[call].state=state;
    for(;why && *why && n+1<sizeof trial.call[call].why;why++){
        if(strchr("\xc4\xd6\xdc\xdf",*why)){to[n++]=*why;continue;}
        char one[2]={*why,0};
        app_plain(to+n++,2,one);
    }
    to[n]=0;
}
static void probe_end(void){
    app_drop(probe.a);app_drop(probe.b);
    memset(&probe,0,sizeof probe);
}
// The test is over: nothing that is still under way counts any more.
static void trial_end(void){
    probe_end();
    app_fixed=app_fresh_fixed=0;
    OPENSSL_cleanse(make_question,sizeof make_question);
    if(!trial.on)return;
    trial.on=0;trial.phase=TRIAL_OFF;trial_id++;
    for(int i=0;i<TRIAL_CALLS;i++)if(trial.call[i].state==1)trial_say(i,3,trial.spoken?"ENDED":"TEST ENDED");
    trial_push();
    if(app_asking && worker){user_cancel=1;finish_job(1);}
}
// What was said while the program disappeared is not a new question.
static void trial_hush(void){
    if(lab_voice_listening())lab_voice_abort();
    if(lab_wake_busy()){lab_wake_hold();lab_wake_resume();}
}
// A request gave nothing. The first one ends the test, after the second the old
// program goes on as before.
static void trial_fail(int call,const char *why){
    char line[ANSWER_MAX+1],reason[200];
    snprintf(reason,sizeof reason,"%s",why);
    // The lines below end the sentence themselves.
    if(trial.spoken)while(reason[0] && strchr(". ",reason[strlen(reason)-1]))reason[strlen(reason)-1]=0;
    trial_say(call,3,reason);
    if(trial.spoken && make_question[0]){
        context_add(make_question,trial.change?"Not done: the program was not changed.":"Not done: no program was built.");
        OPENSSL_cleanse(make_question,sizeof make_question);
    }
    if(trial.spoken && !app_now){
        app_end();
        snprintf(line,sizeof line,"NO PROGRAM: %s. NOTHING IS REPEATED. SAY IT AGAIN TO TRY ONCE MORE.",trial.call[1].why);
        lab_answer(line);
        return;
    }
    if(!call){
        app_end();
        snprintf(line,sizeof line,"NO PROGRAM: %s. TEST ENDED, NOTHING IS REPEATED. START A NEW ONE IN SETTINGS.",trial.call[0].why);
        lab_answer(line);
        return;
    }
    if(app_now)trial.phase=TRIAL_RUNNING;
    trial_push();
    // Only the first sentence fits. The page of the test shows all of it.
    snprintf(line,32,trial.spoken && !trial.change?"NOT BUILT: %.*s":"NO CHANGE: %.*s",(int)strcspn(trial.call[1].why,"."),trial.call[1].why);
    lab_note(line);
}
static void trial_begin(void){
    if(page!=PAGE_APP || trial_test())return;
    const char *why=worker || child || locked || stage_until || power_closing?"BUSY / TRY AGAIN":
        !intelligence?"SWITCH INTELLIGENCE TO OPENAI FIRST":!speech_local?"SWITCH TRANSCRIPTION TO LOCAL FIRST":
        !engine_ready()?"LOCAL MODEL NOT READY":home_state()!=HOME_READY?"NEEDS WI-FI AND API KEY":!utc_now()?"CHECK DEVICE TIME":NULL;
    if(why){lab_answer(why);return;}
    app_end();
    memset(&trial,0,sizeof trial);
    trial.on=1;trial.phase=TRIAL_READY;trial_id++;
    for(int i=0;i<TRIAL_CALLS;i++)trial.call[i].ms=trial.call[i].in=trial.call[i].out=-1;
    speak_pending=0;log_offer=0;
    OPENSSL_cleanse(speak_text,sizeof speak_text);
    lab_shell_reset();                  // no old answer above the test
    settings_close();
    trial_push();
}
// The transcript of a turn is there. 1: it was for the test, or for one that is over.
static int trial_stale(void){
    int turn=turn_trial;
    turn_trial=0;
    if(!turn || (trial.on && turn==trial_id))return 0;
    lab_note("TEST ENDED / NOTHING SENT");
    turn_end(0);
    return 1;
}
static void trial_turn(void){turn_trial=trial_test()?trial_id:0;}
static void app_send_wish(int call,const char *wish,size_t n,const char *mode);
static int trial_wish(void){
    if(!trial_test())return 0;
    int call=trial.used;
    const char *why=call>=TRIAL_CALLS?"BOTH REQUESTS ARE USED":call && (!app_now || !app_has_picture || app_change || probe.phase)?"NOT READY YET / NOTHING SENT":NULL;
    if(why){lab_note(why);turn_end(0);return 1;}
    size_t n=call?app_size[0]:0;
    app_send_wish(call,heard_text,n,"app");
    return 1;
}
// Key, wish and, for a change, the program itself (n bytes of it). No values
// of it, no earlier turns, no view of the device, no sound.
static void app_send_wish(int call,const char *wish,size_t n,const char *mode){
    int k=strlen(device_key),w=strlen(wish);
    clear_upload();
    memcpy(upload,device_key,k);upload[k]='\n';
    memcpy(upload+k+1,wish,w);upload[k+1+w]='\n';
    memcpy(upload+k+w+2,app_source[0],n);
    upload_size=k+w+2+n;
    char stamp[24];
    snprintf(stamp,sizeof stamp,"%ld",utc_now());
    trial.used++;                       // counted before anything can leave the device
    trial_say(call,1,NULL);
    upload_fd=spawn_network(stamp,mode);
    if(upload_fd<0){clear_upload();trial_fail(call,"NO PROCESS");turn_end(0);return;}
    app_asking=reusing=1;user_cancel=0;app_ticket=trial_id;app_call=call;app_in_n=0;
    asking=connecting=answered=netcancel=netused=touch_request=0;
    request_error=NULL;
    app_asked_at=now();netlimit=app_asked_at+TRIAL_ANSWER_MS;
#ifdef LAB_TEST
    if(!access("short-limit",F_OK))netlimit=now()+1500;
#endif
    trial.phase=TRIAL_ASKING;
    trial_push();
    if(!trial.spoken){lab_asking(transcript_line,0);turn_shown=1;}
    if(fcntl(upload_fd,F_SETFL,O_NONBLOCK)<0){clear_upload();finish_job(1);}
}
// M20: the model wants a program built. Called once, by answer_accept(), after the worker
// of the question has ended cleanly. That question is over here, whatever follows.
static void make_wish(void){
    int change=pending_call.action==BUILD_CHANGE;
    const char *why=trial_test() || child || locked || stage_until || power_closing || !intelligence?"BUSY / TRY AGAIN":
        !resident || !device_key[0]?"WIFI DISCONNECTED":!utc_now()?"CHECK DEVICE TIME":
        app_wanted || app_change || probe.phase || (app_now && !app_has_picture)?"NOT READY YET / NOTHING BUILT":
        change && !app_now?"NO PROGRAM TO CHANGE":change && app_fixed?"CANNOT BE CHANGED / ASK ANEW":NULL;
    if(why){
        context_add(asked_now,"Not done: nothing was built.");
        if(app_now)lab_note(why);
        else lab_answer(why);
        turn_end(0);
        return;
    }
    memset(&trial,0,sizeof trial);
    trial.on=trial.spoken=1;trial.change=change;trial_id++;
    trial.used=1;
    trial.call[0].ms=(int)(now()-make_since);trial.call[0].in=make_in;trial.call[0].out=make_out;
    trial.call[1].ms=trial.call[1].in=trial.call[1].out=-1;
    trial_say(0,2,NULL);
    memcpy(make_question,asked_now,sizeof make_question);
    voice_asking=touch_request=0;
    app_send_wish(1,pending_call.text,change?app_size[0]:0,"make");
    OPENSSL_cleanse(asked_now,sizeof asked_now);
    OPENSSL_cleanse(said_text,sizeof said_text);
}
static void make_asked(void){make_since=now();make_in=make_out=-1;}
static int make_shown(void){return app_now && app_has_picture;}
// "AI USED <in> <out>" of a question, numbers only.
static void make_used(const char *line){
    int in,out,end=0;
    if(sscanf(line,"%9d %9d%n",&in,&out,&end)==2 && !line[end] && in>=-1 && out>=-1){make_in=in;make_out=out;}
}
// Bytes of the worker, see wifi/app.h. 0: more than an answer can have.
static int app_receive(const char *data,size_t n){
    if(n>sizeof app_in-1-app_in_n){request_error="INVALID ANSWER";return 0;}
    memcpy(app_in+app_in_n,data,n);app_in_n+=n;
    return 1;
}
static const char *app_status(int status){
    if(!WIFEXITED(status))return "NO ANSWER IN TIME";
    switch(WEXITSTATUS(status)){
    case 10:return "DNS FAILED";
    case 11:case 12:return "CONNECTION FAILED";
    case 14:return "CHECK DEVICE TIME";
    case 13:case 15:case 16:case 17:return "TLS CHECK FAILED";
    case 18:return "CONNECTION LOST";
    case 19:return "SERVICE ERROR";
    case 21:return "API KEY REJECTED";
    case 22:return "API ACCESS DENIED";
    case 23:return "MODEL UNAVAILABLE";
    case 24:return "API LIMIT REACHED";
    case 25:return "INVALID ANSWER";
    case 27:return "ANSWER INCOMPLETE";
    case 28:return "MODEL REFUSED";
    case 29:return "PROGRAM TOO LONG";
    default:return "REQUEST FAILED";
    }
}
// Called by finish_job() when the worker has ended. ok: cleanly and not cancelled.
static void app_answered(int ok,int status){
    int call=app_call,mine=trial.on && app_ticket==trial_id,used=0;
    long in=-1,out=-1;
    size_t n=0;
    char kind=0,said[200];
    const char *why=request_error;
    app_asking=0;
    clear_upload();
    app_in[app_in_n]=0;
    char *text=memchr(app_in,'\n',app_in_n);
    if(text){
        *text++=0;
        if(sscanf(app_in,"APP1 %9ld %9ld %c %7zu%n",&in,&out,&kind,&n,&used)!=4 || app_in[used] || in<-1 || out<-1 ||
           n!=app_in_n-(size_t)(text-app_in) || memchr(text,0,n)){in=out=-1;kind=0;}
    }
    trial.call[call].ms=(int)(now()-app_asked_at);
    trial.call[call].in=(int)in;trial.call[call].out=(int)out;
    if(!why && now()>=netlimit)why="NO ANSWER IN TIME";
    if(!why && !ok)why=app_status(status);
    if(!why && kind=='N'){
        snprintf(said,sizeof said,"NOT POSSIBLE. %s",display_cells(text)<0?"":text);
        why=said;
    }
    if(!why && (kind!='P' || !n || n>APP_SOURCE))why="INVALID ANSWER";
    if(!mine)trial_push();
    else if(why)trial_fail(call,why);
    else{
        memcpy(app_source[call],text,n);app_size[call]=n;
        trial.phase=TRIAL_CHECKING;
        probe.which=call;probe.phase=PR_START;probe.since=now();
        trial_push();
    }
    OPENSSL_cleanse(app_in,sizeof app_in);
    app_in_n=0;request_error=NULL;
    turn_end(0);                        // AUTO goes on listening, also after an error
}
// The program of the answer before anybody sees it. Taps all over the area, 60 apart,
// and each time its values have changed a fresh copy takes them over: the runtime accepts
// values once per process, and a change starts one late as well. Now and later the copy
// must show the same words at the same places. For a change the other
// place is taken by the running program: there the new one is only tapped and saved, the
// switch compares the values. The time in here is made up, the program that is
// shown starts afresh at zero.
static void probe_frame(struct app_slot *p,int tap){
    char text[64];
    int n=0,i=probe.step-1;
    if(tap && i>=0)n=snprintf(text,sizeof text,"D %d %d\nU %d %d\n",30+i%6*60,30+i/6*60,30+i%6*60,30+i/6*60);
    app_ask_frame(p,probe.at,text,n);
}
static void probe_fail(const char *why){
    int which=probe.which;
    char reason[80];
    snprintf(reason,sizeof reason,"%s",why);
    probe_end();
    app_size[which]=0;
    trial_fail(which,reason);
}
static long app_day(void){
    long utc=utc_now();
    struct tm tm=utc?local_tm(utc):(struct tm){0};
    return utc?utc+tm.tm_gmtoff:0;
}
// M20: the checked program starts afresh and at zero. A program that is there stays in
// use until this one has shown that it starts, see app_replace().
static void make_replace(int fixed){
    if(app_now){
        app_fresh=1;app_fresh_fixed=fixed;
        app_change=CH_SPAWN;app_change_due=now()+APP_CHANGE_MS;
        return;
    }
    memcpy(app_source[0],app_source[1],sizeof app_source[0]);app_size[0]=app_size[1];
    app_size[1]=0;app_fixed=fixed;
    app_epoch=app_day();app_zero=app_ms();
    app_wanted=1;app_change_at=now();app_frame_due=0;
    app_say("LOADING",NULL);
}
static void probe_next(void){
    if(++probe.step>PROBE_STEPS){
        int which=probe.which,fixed=probe.fixed;
        probe_end();
        if(trial.spoken && !trial.change){make_replace(fixed);return;}
        if(which){app_change=CH_SPAWN;app_change_due=now()+APP_CHANGE_MS;return;}
        app_zero=app_ms();app_wanted=1;app_change_at=now();app_frame_due=0;
        app_say("LOADING",NULL);
        return;
    }
    // Enough seen on a slow device: straight to the last step, a minute later.
    if(now()-probe.since>PROBE_WALK_MS && probe.step<PROBE_STEPS)probe.step=PROBE_STEPS;
    probe.at+=probe.step==PROBE_STEPS?60:.25;
    probe_frame(probe.a,probe.step<PROBE_STEPS);
    probe.phase=PR_TAP;
}
static void probe_step(void){
    if(!probe.phase)return;
    if(probe.phase==PR_START){
        app_why=NULL;
        // A running program keeps the clock it was started with.
        long kept=app_epoch;
        int anew=trial.spoken && !trial.change;
        if(!probe.which || anew)app_epoch=app_day();
        if(!probe.a)probe.a=app_begin(probe.which,0);
        if(anew)app_epoch=kept;
        if(probe.a)probe.fixed=0;
        if(app_why){probe_fail(app_why);return;}
        if(!probe.a){
            if(now()-probe.since>APP_REPLY_MS)probe_fail("OLD PROGRAM DOES NOT END");
            return;
        }
        probe.phase=PR_LOAD;
    }
    for(int i=0;i<16;i++){
        struct app_slot *two[]={probe.a,probe.b};
        int open=0;
        for(int j=0;j<2;j++)if(two[j]){
            if(two[j]->ask && app_pump(two[j])<0){probe_fail(app_why);return;}
            open|=two[j]->ask;
        }
        if(open)return;
        struct app_slot *a=probe.a,*b=probe.b;
        switch(probe.phase){
        case PR_LOAD:probe_frame(a,0);probe.phase=PR_TAP;break;
        case PR_TAP:
            if(!probe.step){app_ask(a,ASK_PICTURE,"P\n",2);probe.phase=PR_PICTURE;break;}
            app_ask(a,ASK_SAVE,"S\n",2);probe.phase=PR_SAVE;
            break;
        case PR_PICTURE:
            if(!memcmp(a->rx,a->rx+3,APP_PICTURE-3)){probe_fail("EMPTY PICTURE");return;}
            app_ask(a,ASK_SAVE,"S\n",2);probe.phase=PR_SAVE;
            break;
        case PR_SAVE:
            // A new game may have more in it than it can hand over. It is played all the same,
            // only a change of it is not possible later and costs no request.
            if(a->refused && trial.spoken && !trial.change){probe.fixed=1;probe_next();if(!probe.phase)return;break;}
            if(a->refused){probe_fail(app_why);return;}
            unsigned long long h=14695981039346656037u;
            for(size_t k=0;k<a->values_n;k++)h=(h^(unsigned char)a->values[k])*1099511628211u;
            if(probe.which || (h==probe.tried && probe.step<PROBE_STEPS)){probe_next();if(!probe.phase)return;break;}
            probe.tried=h;probe.twin_at=now();probe.phase=PR_TWIN;
            break;
        case PR_TWIN:
            app_drop(b);
            app_why=NULL;
            probe.b=app_begin(0,probe.at);
            if(app_why){probe_fail(app_why);return;}
            if(!probe.b){
                if(now()-probe.twin_at>APP_REPLY_MS)probe_fail("OLD PROGRAM DOES NOT END");
                return;
            }
            probe.phase=PR_TWIN_LOAD;
            break;
        case PR_TWIN_LOAD:app_give(b,a,probe.at);probe.phase=PR_RESTORE;break;
        case PR_RESTORE:app_ask(b,ASK_SAVE,"S\n",2);probe.phase=PR_BACK;break;
        case PR_BACK:
            if(b->refused || !app_same(a,b)){probe_fail(b->refused?app_why:"VALUES DO NOT COME BACK");return;}
            probe_frame(b,0);probe.phase=PR_SAME;
            break;
        case PR_SAME:case PR_LATER:
            if(a->words!=b->words){probe_fail("LOOKS WRONG AFTER A CHANGE");return;}
            if(probe.phase==PR_LATER){probe_next();if(!probe.phase)return;break;}
            probe.at+=1.125;
            probe_frame(a,0);probe_frame(b,0);probe.phase=PR_LATER;
            break;
        }
    }
}
// Once per pass. The local transcription and the model are what the test is about:
// without one of them it ends, it never sends sound instead.
static int trial_step(void){
    if(trial.spoken){probe_step();return 1;}        // M20: the program itself needs neither
    if(trial.on && (!speech_local || !intelligence)){
        app_end();
        lab_answer("PROGRAM TEST ENDED. IT NEEDS LOCAL TRANSCRIPTION AND INTELLIGENCE.");
        return 0;
    }
    probe_step();
    return 1;
}
static void trial_shown(void){
    if(!trial.on || !trial.used)return;
    int call=trial.used-1;
    if(trial.call[call].state!=1)return;
    int changed=trial.spoken?trial.change:call;
    trial_say(call,2,NULL);
    trial.phase=TRIAL_RUNNING;
    trial_push();
    lab_note(changed?"PROGRAM CHANGED":"PROGRAM READY");
    if(trial.spoken && make_question[0]){
        context_add(make_question,changed?"Done: the program on the screen was changed.":"Done: the program was built and is on the screen.");
        OPENSSL_cleanse(make_question,sizeof make_question);
    }
}
// Signed USB, reads only. Numbers and fixed words, no wish and no source.
static void trial_job(void){
    char line[300];
    int n=snprintf(line,sizeof line,"LAB APP TEST %s %d %d",trial_test()?"ON":trial.on?"VOICE":"OFF",trial.phase,trial.used);
    for(int i=0;i<TRIAL_CALLS;i++)n+=snprintf(line+n,sizeof line-n," / %d %d %d %d",trial.call[i].state,trial.call[i].ms,trial.call[i].in,trial.call[i].out);
    snprintf(line+n,sizeof line-n,"\n");
    reply(line);
}
