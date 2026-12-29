// Feed a single verified HTTPS client through a nonblocking, RAM-only pipe.
// No USB command starts a transcription or receives its contents.
#include "lab_stt.h"
#include "lab_tools.h"
#include "lab_time.h"
#include "lab_logbook.h"
static void network_job(const unsigned char *data,size_t size,int automatic);
static unsigned char upload[513+320044];
static int upload_fd=-1,upload_pos,upload_size;
static char transcript_line[151];
// M09: speech_local is the selection LOCAL (1) or OPENAI (0). turn_local is
// fixed when a recording or a listening session starts and holds for the
// whole turn. A local turn never falls back to the cloud.
static int speech_local,turn_local,turn_engine;
static int turn_cut;            // the time limit came before the closing pause
static int turn_shown;          // the transcript of this turn was drawn
// M10c: INTELLIGENCE OFF (0) or OPENAI (1). With OFF no question, command
// or context leaves the device and nothing is recorded for the model.
// Switching it on is accepted only between turns with the microphone closed.
static int intelligence;
#if !defined(LAB_TEST) || defined(LAB_RENDER)
extern void lab_local_text(const char *text,int tenths,int ask);
#endif
// M08: original wording of the last spoken text answer, for READ ALOUD.
// Wiped with the next question, on lock and at exit.
static char speak_text[401];
static int speak_pending;
// M07: after a turn in active listening, listen again unless it failed.
// Errors end the mode. Cancelling by the user and "no command" do not.
static void turn_end(int failed){
    if(!lab_wake_on())return;
    if(failed)lab_wake_stop();
    else lab_wake_resume();
}
static void clear_upload(void){
    if(upload_fd>=0)close(upload_fd);
    upload_fd=-1;upload_pos=upload_size=0;
    OPENSSL_cleanse(upload,sizeof upload);
}
// Half a sentence may miss its "not". Nothing is asked and nothing runs.
static void cut_answer(void){
    lab_answer("TIME LIMIT REACHED / NOT SENT TO AI. SAY IT AGAIN, SHORTER OR WITH LESS NOISE.");
    turn_end(0);
}
// M12.1: a request for the model that was cut is dropped before any transcriber,
// local or cloud, gets the audio. TEXT ONLY and INTELLIGENCE OFF go on: they
// only show what was heard. Called right after the clip was taken.
static int cut_dropped(void){
    if(!turn_cut || !intelligence || lab_voice_cloud()!=2)return 0;
    clear_upload();cut_answer();
    return 1;
}
// Conversation context for spoken follow-ups: the last six turns in RAM.
// It expires after five minutes without a question and on lock, and is sent
// only together with a spoken question, marked FOLLOW-UP on the display.
enum { CONTEXT_TURNS=6, CONTEXT_MS=300000 };
static char context_q[CONTEXT_TURNS][401],context_a[CONTEXT_TURNS][401];
static int context_count;
static long context_at;
static void context_clear(void){
    OPENSSL_cleanse(context_q,sizeof context_q);
    OPENSSL_cleanse(context_a,sizeof context_a);
    context_count=0;
}
static void context_add(const char *q,const char *a){
    if(!q[0] || !a[0] || strlen(q)>400 || strlen(a)>400)return;
    if(context_count==CONTEXT_TURNS){
        memmove(context_q[0],context_q[1],sizeof context_q-sizeof context_q[0]);
        memmove(context_a[0],context_a[1],sizeof context_a-sizeof context_a[0]);
        context_count--;
    }
    strcpy(context_q[context_count],q);
    strcpy(context_a[context_count],a);
    context_count++;
    context_at=now();
}
// M10a: the service owns the stopwatch and the composition. The renderer
// draws a copy. Time comes from CLOCK_BOOTTIME, which includes suspend.
static struct lab_state lab_st;
static long long boot_ms(void){
#ifdef LAB_TEST
    // 'clock-test' holds an injected time in milliseconds for the PTY tests.
    FILE *f=fopen("clock-test","r");
    if(f){long long v=0;int ok=fscanf(f,"%lld",&v)==1;fclose(f);if(ok)return v;}
#endif
    struct timespec t;
    clock_gettime(CLOCK_BOOTTIME,&t);
    return t.tv_sec*1000LL+t.tv_nsec/1000000;
}
static void state_show(void){lab_workspace(&lab_st,boot_ms());}
// The one handler for touch and validated model calls. Runs the call once,
// except a spoken reset of a measured time, which waits for the RESET key,
// shows the result or a short English note. question: the spoken request,
// remembered with a fixed confirmation for follow-ups; NULL for touch.
static void tool_apply(const struct tool_call *c,const char *question){
    lab_st.ask_reset=0;
    if(question && tool_asks(c,&lab_st)){
        state_show();
        context_add(question,"Not done: stopwatch reset waits for a tap on RESET.");
        return;
    }
    const char *note=tool_run(c,&lab_st,boot_ms());
    state_show();
    if(note){lab_note(note);return;}
    char record[TOOL_RECORD_MAX],done[TOOL_RECORD_MAX+8];
    if(question && tool_record(c,record)>0){
        record[strlen(record)-1]=0;
        snprintf(done,sizeof done,"Done: %s.",record+8);
        context_add(question,done);
    }
}
// M10b: the model's reply is either text or one validated function call.
static void voice_answer(const char *text){
    lab_qa(text);
    context_add(asked_now,said_text[0]?said_text:text);
    const char *words=said_text[0]?said_text:text;
    OPENSSL_cleanse(speak_text,sizeof speak_text);
    if(strlen(words)<sizeof speak_text)memcpy(speak_text,words,strlen(words)+1);
    // Automatic spoken replies are an explicit session preference.
    if(lab_wake_replies() && speak_text[0])speak_pending=1;
    else turn_end(0);
    OPENSSL_cleanse(asked_now,sizeof asked_now);
    OPENSSL_cleanse(said_text,sizeof said_text);
}
// M14: the same text as the display shows it, uppercase in its own alphabet.
static void show_form(const char *text,char *out,int cap){
    const unsigned char *s=(const unsigned char*)text;
    int n=0;
    while(*s && n<cap-1){
        int c=next_cell(&s);
        if(c>='a' && c<='z')c-=32;
        if(c<=0 || (c<128 && !strchr("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789+./%-,?!:",c)))c=' ';
        if(c==' ' && (!n || out[n-1]==' '))continue;
        out[n++]=(char)c;
    }
    out[n]=0;
}
static int request_add(unsigned char *request,int n,const char *text,int mark){
    int len=strlen(text);
    if(n<0 || n+len+1>=ASK2_MAX)return -1;
    memcpy(request+n,text,len);
    n+=len;
    if(mark)request[n++]=mark;
    return n;
}
static int ask_request(unsigned char *request,const char *question);
// Saved here, by the device. The confirmation shows what is on the disk.
static void log_entry(void){
    const char *why=log_add(pending_call.text,utc_now());
    if(why){lab_answer(why);turn_end(0);return;}
    char line[ANSWER_MAX+1],spoken[TOOL_TEXT_MAX+1];
    memcpy(line,"SAVED IN LOGBOOK: ",18);
    show_form(pending_call.text,line+18,sizeof line-18);
    lab_qa(line);
    context_add(asked_now,"Saved in the logbook.");
    snprintf(spoken,sizeof spoken,"%s",pending_call.text);
    OPENSSL_cleanse(speak_text,sizeof speak_text);
    strcpy(speak_text,spoken);
    if(lab_wake_replies())speak_pending=1;
    else turn_end(0);
    OPENSSL_cleanse(line,sizeof line);OPENSSL_cleanse(spoken,sizeof spoken);
}
// The newest entry with a DELETE button. log_offer: where it starts plus one,
// 0 when nothing is offered. Any other entry, answer or lock ends the offer.
static int log_offer;
static void log_ask(void){
    const char *why=log_why();
    int at=log_last();
    log_offer=0;
    if(why || at<0){lab_answer(why?why:"LOGBOOK IS EMPTY.");turn_end(0);return;}
    char line[ANSWER_MAX+1],raw[32+TOOL_TEXT_MAX+1],when[32];
    local_time(atol(log_text+at),when);
    snprintf(raw,sizeof raw,"%s: %.*s",when,log_used-at-12,log_text+at+11);
    show_form(raw,line,sizeof line);
    lab_log_ask(line);
    log_offer=at+1;
    context_add(asked_now,"Not deleted yet: the newest entry waits for a tap on DELETE.");
    OPENSSL_cleanse(line,sizeof line);OPENSSL_cleanse(raw,sizeof raw);
    turn_end(0);
}
static void log_delete(void){
    int same=log_offer && log_offer==log_last()+1;
    log_offer=0;
    if(!same)return;
    // Not next to an open microphone, writing may take longer than its buffer.
    int listening=lab_wake_on();
    if(listening)lab_wake_hold();
    const char *why=log_drop();
    lab_answer(why?why:"ENTRY DELETED");
    // 2.40: earlier questions and answers may quote the entry. They would go
    // out again with the next question.
    if(!why){
        context_clear();
        OPENSSL_cleanse(speak_text,sizeof speak_text);
        context_add("I tapped DELETE.","The newest logbook entry is deleted.");
    }
    if(listening)lab_wake_resume();
}
// Exactly one second request with the entries that match. The other side can
// only answer with text then. 2.40: the footer says so before anything is
// handed over. Behind a dark display, or when the driver refuses that picture,
// nothing is, and it is not sent later.
static void log_lookup(void){
    if(screen_off){
        lab_answer("DISPLAY WAS OFF. NO LOGBOOK ENTRIES SENT. PLEASE ASK AGAIN.");
        turn_end(0);
        return;
    }
    static unsigned char request[ASK2_MAX+1];
    char found[LOG_OUT],record[TOOL_RECORD_MAX];
    const char *why=log_why();
    int n=-1,unseen=0,k=tool_record(&pending_call,record);
    if(!why && k>8){
        record[k-1]=0;
        log_find(pending_call.text,pending_call.action,utc_now(),found,sizeof found);
        n=ask_request(request,asked_now);
        n=request_add(request,n,"\x1c",0);
        n=request_add(request,n,record+8,0x1c);
        n=request_add(request,n,found,0);
        unseen=n>0 && !lab_logbook(1);
        if(n>0 && !unseen){log_round=1;network_job(request,n,0);}
    }
    OPENSSL_cleanse(found,sizeof found);OPENSSL_cleanse(record,sizeof record);
    OPENSSL_cleanse(request,sizeof request);
    if(worker)return;
    log_round=0;
    lab_answer(why?why:unseen?"DISPLAY ERROR. NO LOGBOOK ENTRIES SENT. PLEASE ASK AGAIN.":"REQUEST FAILED");
    turn_end(!unseen);
}
#ifdef LAB_APP
static void make_wish(void),make_asked(void);
static int make_shown(void);
#endif
// Called by finish_job() only after the worker exited cleanly and in time.
static void answer_accept(void){
    // Exactly once, after the still current worker ended cleanly.
    if(voice_asking)log_offer=0;
    if(voice_asking && call_ready && pending_call.tool==TOOL_LOG_UNDO){
        log_ask();
        reply("LAB ANSWER\n");
        return;
    }
    if(voice_asking && call_ready && pending_call.tool==TOOL_LOG_SEARCH){
        log_lookup();
        return;
    }
    if(voice_asking && call_ready && pending_call.tool==TOOL_LOG_ADD){
        log_entry();
        reply("LAB ANSWER\n");
        return;
    }
#ifdef LAB_APP
    if(voice_asking && call_ready && pending_call.tool==TOOL_BUILD){make_wish();return;}
#endif
    if(voice_asking && call_ready){
        tool_apply(&pending_call,asked_now);
        turn_end(0);
        OPENSSL_cleanse(asked_now,sizeof asked_now);
        OPENSSL_cleanse(said_text,sizeof said_text);
        reply("LAB ANSWER\n");
        return;
    }
    if(!answer_text[0])return;
    if(transcribing){snprintf(transcript_line,sizeof transcript_line,"%.150s",answer_text);return;}
    if(voice_asking)voice_answer(answer_text);
    else lab_answer(answer_text);
    reply("LAB ANSWER\n");
}
// State, earlier turns and the question. Oldest turns go first when the request
// would not leave room for a logbook result. Returns the length or -1.
static int ask_request(unsigned char *request,const char *question){
    char state[WS_STATE_MAX];
    long utc=utc_now();
    if(!utc || ws_state_record(&lab_st.ws,lab_st.sw.state,state)<0)return -1;
    int size=strlen(question),first=context_count;
    while(first && size+(int)(strlen(context_q[first-1])+strlen(context_a[first-1]))+2<ASK2_MAX-LOG_OUT-TOOL_RECORD_MAX-700){
        first--;size+=strlen(context_q[first])+strlen(context_a[first])+2;
    }
#ifdef LAB_APP
    int n=snprintf((char*)request,ASK2_MAX,"ASK2 %ld\n%s\n\x1e%s%s\x1d",utc,device_key,state,make_shown()?"+program":"");
#else
    int n=snprintf((char*)request,ASK2_MAX,"ASK2 %ld\n%s\n\x1e%s\x1d",utc,device_key,state);
#endif
    if(n<=0 || n>=ASK2_MAX)return -1;
    for(int i=first;i<context_count;i++){
        n=request_add(request,n,context_q[i],0x1f);
        n=request_add(request,n,context_a[i],0x1f);
    }
    return request_add(request,n,question,0);
}
#ifdef LAB_APP
static int trial_stale(void),trial_wish(void);
static void trial_turn(void);
#endif
// ASK BY VOICE with INTELLIGENCE OPENAI: the transcript goes once to the
// model as the question, with the screen state, the original wording and the
// context, over the existing Responses client. The answer is text or one
// function call. No local keyword rules, no retry; every failure ends in a
// message. With OFF nothing is sent: the text is shown as a transcript.
static void voice_question(int local){
    if(child)return;
#ifdef LAB_APP
    if(trial_stale())return;
#endif
    long limit=CONTEXT_MS;
#ifdef LAB_TEST
    if(!access("short-context",F_OK))limit=1000;
#endif
    if(context_count && now()-context_at>limit)context_clear();
    if(!intelligence){
        if(local)lab_local_text(transcript_line,(int)(stt_stat.latency/100),1);
        else lab_transcript(transcript_line);
        turn_shown=1;turn_end(0);return;
    }
    if(turn_cut){cut_answer();return;}          // normally dropped before, see cut_dropped()
    if(!heard_text[0]){lab_answer("NO QUESTION HEARD");turn_end(1);return;}
    long utc=utc_now();
    if(!utc){lab_answer("CLOCK ERROR / CHECK DEVICE TIME");turn_end(1);return;}
    if(!resident || !device_key[0]){lab_answer("WIFI DISCONNECTED");turn_end(1);return;}
#ifdef LAB_APP
    if(trial_wish())return;
#endif
    unsigned char request[ASK2_MAX+1];
    log_round=0;
    int n=ask_request(request,heard_text);
    if(n>0)network_job(request,n,0);
    OPENSSL_cleanse(request,sizeof request);
    if(worker){
        touch_request=voice_asking=1;user_cancel=0;
#ifdef LAB_APP
        make_asked();
#endif
        memcpy(asked_now,heard_text,sizeof asked_now);
        lab_asking(transcript_line,context_count>0);turn_shown=1;
    }else{lab_answer(n<0?"QUESTION TOO LONG":"REQUEST FAILED");turn_end(1);}
}
static void upload_finished(int ok,int status){
    int code=WIFEXITED(status)?WEXITSTATUS(status):-1;
    int ask=voice_ask,local=local_job;
    clear_upload();
    transcribing=voice_ask=local_job=0;
    if(home_cancel){ /* Home owns the workspace. Still wipe the buffers below. */ }
    else if(ok && transcript_line[0]){
        if(local)stt_stat.latency=now()-stt_stat.started;
        if(local && stt_stat.ended>=0)stt_stat.text_ms=now()-stt_stat.ended;
        turn_shown=!ask;
        if(ask)voice_question(local);
        else if(local)lab_local_text(transcript_line,(int)(stt_stat.latency/100),0);
        else lab_transcript(transcript_line);
        if(local && turn_shown && stt_stat.ended>=0)stt_stat.show_ms=now()-stt_stat.ended;
    }else if(local){
        lab_answer(request_error?request_error:
        code==23?"LOCAL MODEL UNUSABLE":code==25?"NO SPEECH RECOGNIZED":
        code==26?"LOCAL AUDIO INVALID":code==27?"LOCAL TEXT INCOMPLETE / TRY AGAIN":code==125 || code==126 || code==127?"LOCAL ENGINE BLOCKED":
        "LOCAL TRANSCRIPTION FAILED");
        if(ask)turn_end(!user_cancel);
    }else{
        lab_answer(request_error?request_error:
        code==21?"API KEY REJECTED":code==22?"API ACCESS DENIED":
        code==23?"MODEL UNAVAILABLE":code==24?"API LIMIT REACHED":
        code==25?"NO TRANSCRIPT":code==14?"CHECK DEVICE TIME":
        code==10?"DNS FAILED":"TRANSCRIPTION FAILED");
        if(ask)turn_end(!user_cancel);
    }
    OPENSSL_cleanse(transcript_line,sizeof transcript_line);
    OPENSSL_cleanse(heard_text,sizeof heard_text);
    OPENSSL_cleanse(netline,sizeof netline);
    request_error=NULL;
}
// Fix route and engine for the next recording or listening session. LOCAL is
// a promise: if the engine is gone later, the turn fails, it never uploads.
static void turn_fix(void){turn_local=speech_local;turn_engine=stt_engine;}
// M09: the same clip to the local worker. WAV only, no key, no clock, no Wi-Fi.
static void start_local(void){
    int parakeet=turn_engine==ENGINE_PARAKEET;
    int ready=parakeet?stt_b_state==STT_READY:stt_ready();
    int n=lab_take_clip(upload,320044);
    if(!n)return;
    OPENSSL_cleanse(speak_text,sizeof speak_text);
    speak_pending=0;
    int pause,trimmed;
    stt_run=stt_run_none;
    stt_run.started=now();
    lab_voice_handoff(&stt_run.ended,&pause,&trimmed,&turn_cut);
    if(cut_dropped())return;
    stt_run.pause_ms=pause;stt_run.trim_ms=trimmed;
    lab_voice_lead(stt_run.lead);
    if(n>=44)stt_run.clip_ms=(n-44)/32;         // 16 kHz mono S16_LE
    if(n<46 || n>320044 || worker || child || !ready){
        clear_upload();lab_answer(ready?"LOCAL TRANSCRIPTION FAILED":"LOCAL MODEL MISSING");turn_end(1);return;
    }
    stt_run.mem_mib=stt_mem_available();
    if(parakeet && !stt_b_run_memory()){
        clear_upload();lab_answer(stt_run.mem_mib<0?"MEMORY UNKNOWN / PARAKEET NOT STARTED":"NOT ENOUGH MEMORY FOR PARAKEET");
        turn_end(1);return;
    }
    upload_size=n;
    upload_fd=stt_spawn(turn_engine);
    if(upload_fd<0){clear_upload();lab_answer("LOCAL ENGINE BLOCKED");turn_end(1);return;}
    if(stt_run.ended>=0)stt_run.start_ms=now()-stt_run.ended;
    stt_run.engine=turn_engine;stt_run.threads=stt_threads_for(parakeet);
    stt_sensors(&stt_run.bat0,&stt_run.temp0);
    local_job=transcribing=reusing=asking=1;user_cancel=0;
    voice_ask=lab_voice_cloud()==2;
    OPENSSL_cleanse(heard_text,sizeof heard_text);
    connecting=answered=netcancel=netused=touch_request=0;
    request_error=NULL;
    netlimit=now()+STT_LIMIT_MS;
#ifdef LAB_TEST
    if(!access("short-limit",F_OK))netlimit=now()+1500;
    if(!access("slow-engine",F_OK))netlimit=now()+900000;
#endif
    if(fcntl(upload_fd,F_SETFL,O_NONBLOCK)<0){clear_upload();finish_job(1);}
}
static void stt_worker_done(int ok,int status,const struct rusage *usage){
    stt_run.worker_ms=now()-stt_run.started;
    stt_run.rss_kb=usage->ru_maxrss;
    stt_run.code=WIFEXITED(status)?WEXITSTATUS(status):WIFSIGNALED(status)?-WTERMSIG(status):-1;
    stt_runs++;
    if(!ok)stt_fails++;
    stt_sensors(&stt_run.bat1,&stt_run.temp1);
    stt_stat=stt_run;                           // one run as a whole, see lab_stt.h
}
static void start_upload(void){
#ifdef LAB_APP
    trial_turn();
#endif
    if(turn_local){start_local();return;}
    int k=strlen(device_key);
    int n=lab_take_clip(upload+k+1,320044);
    if(!n)return;
    long utc=utc_now(),ended;
    int pause,trimmed;
    lab_voice_handoff(&ended,&pause,&trimmed,&turn_cut);
    OPENSSL_cleanse(speak_text,sizeof speak_text);
    speak_pending=0;
    if(cut_dropped())return;
    if(n<44 || n>320044 || !resident || !k || !utc || worker){
        clear_upload();lab_answer("CANNOT TRANSCRIBE / CHECK WIFI AND CLOCK");turn_end(1);return;
    }
    memcpy(upload,device_key,k);upload[k]='\n';
    upload_size=k+1+n;
    char stamp[24];
    snprintf(stamp,sizeof stamp,"%ld",utc);
    // Transcription seam for M09. Push-to-talk and active listening deliver
    // the same clip here. The worker gets "<key>\n<WAV 16 kHz mono>" on stdin
    // and answers with AI HEARD and AI TEXT lines and an exit code. A local
    // transcriber can take this place with the same protocol. On failure
    // nothing falls back to the cloud.
    upload_fd=spawn_network(stamp,"stt");
    if(upload_fd<0){clear_upload();lab_answer("TRANSCRIPTION FAILED");turn_end(1);return;}
    transcribing=reusing=asking=1;user_cancel=0;
    voice_ask=lab_voice_cloud()==2;
    OPENSSL_cleanse(heard_text,sizeof heard_text);
    connecting=answered=netcancel=netused=touch_request=0;
    request_error=NULL;
    netlimit=now()+45000;
#ifdef LAB_TEST
    if(!access("short-limit",F_OK))netlimit=now()+1500;
#endif
    if(fcntl(upload_fd,F_SETFL,O_NONBLOCK)<0){clear_upload();finish_job(1);}
}
static void upload_pump(void){
    if(netcancel){clear_upload();return;}
    ssize_t n=write(upload_fd,upload+upload_pos,upload_size-upload_pos);
    if(n<0 && (errno==EAGAIN || errno==EINTR))return;
    if(n<=0){clear_upload();return;}
    upload_pos+=n;
    if(upload_pos==upload_size)clear_upload();
}
// M08: synthesise the last spoken answer once. The text goes to OpenAI over
// the verified HTTPS client, the audio comes back into RAM. No retry.
static void speak_job(void){
    int k=strlen(device_key);
    long utc=utc_now();
    if(!speak_text[0] || worker || !resident || !k || !utc || child){
        lab_speak_wait(-1);turn_end(1);return;
    }
    unsigned char request[1024];
    int n=snprintf((char*)request,sizeof request,"%s\n%s",device_key,speak_text);
    char stamp[24];
    snprintf(stamp,sizeof stamp,"%ld",utc);
    int fd=n>0 && n<(int)sizeof request?spawn_network(stamp,"tts"):-1;
    if(fd<0){OPENSSL_cleanse(request,sizeof request);lab_speak_wait(-1);turn_end(1);return;}
    speaking=reusing=1;
    asking=connecting=answered=netcancel=netused=touch_request=speak_cancelled=0;
    speech_used=0;request_error=NULL;
    netlimit=now()+40000;
#ifdef LAB_TEST
    if(!access("short-limit",F_OK))netlimit=now()+1500;
#endif
    lab_speak_wait(1);
    // Small enough for the pipe buffer, the worker reads it at once.
    if(write(fd,request,n)!=n)netlimit=0;
    close(fd);
    OPENSSL_cleanse(request,sizeof request);
}
static void speak_finished(int ok,int status){
    speaking=0;
    if(ok && speech_used>=2 && !(speech_used&1)){
        if(!lab_speak(speech,speech_used))turn_end(1);
    }else{
        int code=WIFEXITED(status)?WEXITSTATUS(status):1;
        lab_speak_wait(speak_cancelled?0:code?-code:-25);
        turn_end(!speak_cancelled);
    }
    OPENSSL_cleanse(speech,sizeof speech);
    speech_used=speak_cancelled=0;
    request_error=NULL;
}
