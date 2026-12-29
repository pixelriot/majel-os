// M06a: an answer counts only when its worker ended successfully.
// M10b: the same holds for a typed function call: run once, only after a
// clean exit of the still current worker, never with text or a second result.
// Host build of the service (LAB_TEST) with a forked stand-in worker and real pipes.
// Run in an empty directory: lab.c writes screen-test and voice-test there.
// cc -Wall -DLAB_TEST -I<dir with lab-key.inc> -Iboot tests/lab_late.c -lcrypto
#define main lab_service_main
#include "lab.c"
#undef main
#include <assert.h>

static int replies=-1;
static char got[4096];
static void check(int ok,const char *what){
    if(!ok){fprintf(stderr,"FAIL %s\n",what);exit(1);}
}
static size_t slurp(const char *path,char *buf,size_t cap){
    int fd=open(path,O_RDONLY);
    if(fd<0){buf[0]=0;return 0;}
    ssize_t n=read(fd,buf,cap-1);
    close(fd);
    buf[n>0?n:0]=0;
    return n>0?n:0;
}
static const char *usb_text(void){
    size_t used=strlen(got);
    ssize_t n;
    while(used<sizeof got-1 && (n=read(replies,got+used,sizeof got-1-used))>0)used+=n;
    got[used]=0;
    return got;
}
static int zero(const void *p,size_t n){
    const unsigned char *c=p;
    for(size_t i=0;i<n;i++)if(c[i])return 0;
    return 1;
}
static int count(const char *hay,const char *needle){
    int k=0;
    for(const char *p=hay;(p=strstr(p,needle));p+=strlen(needle))k++;
    return k;
}
enum { WAIT=-1 };
// Stand-in worker: writes all lines at once, then waits or exits with code.
static pid_t start(const char *lines,int code){
    int out[2];
    check(!pipe(out),"pipe");
    pid_t pid=fork();
    check(pid>=0,"fork");
    if(!pid){
        setpgid(0,0);
        close(out[0]);
        if(write(out[1],lines,strlen(lines))!=(ssize_t)strlen(lines))_exit(99);
        if(code==WAIT)for(;;)pause();
        _exit(code);
    }
    close(out[1]);
    setpgid(pid,pid);
    worker=pid;netfd=out[0];
    connecting=0;reusing=1;
    asking=1;answered=0;netcancel=netused=0;request_error=NULL;
    // Leave the data in the pipe: it is read only after the job ended.
    struct pollfd p={netfd,POLLIN,0};
    check(poll(&p,1,3000)==1,"worker output");
    return pid;
}
// Main-loop stand-in: read the pipe until the worker is reaped.
static void drain(void){
    long until=now()+5000;
    while(worker){
        check(now()<until,"worker reaped in time");
        struct pollfd p={netfd,POLLIN,0};
        if(poll(&p,1,50)>0)network_output();
    }
}
static void fresh(void){
    unlink("screen-test");unlink("voice-test");
    usb_text();got[0]=0;
}
static char screen[2048],marks[256];
static void observe(void){
    slurp("screen-test",screen,sizeof screen);
    slurp("voice-test",marks,sizeof marks);
    usb_text();
}
static void voice_job(void){
    touch_request=voice_asking=1;
    strcpy(asked_now,"Frage jetzt");
}
static void clean_after(pid_t pid){
    check(kill(pid,0)<0 && errno==ESRCH,"no process left");
    check(netfd<0 && !worker,"pipe closed");
    check(zero(asked_now,sizeof asked_now) && zero(said_text,sizeof said_text),"question and wording deleted");
    check(zero(netline,sizeof netline) && zero(answer_text,sizeof answer_text),"line buffers deleted");
    check(!touch_request && !voice_asking && !request_error,"request state reset");
}
static char saved_q[sizeof context_q],saved_a[sizeof context_a];
static int saved_count;
static struct lab_state saved_state;
static void set_clock(long long ms){
    FILE *f=fopen("clock-test","w");
    check(f && fprintf(f,"%lld\n",ms)>0,"clock file");
    fclose(f);
}
static int state_same(void){return !memcmp(&saved_state,&lab_st,sizeof lab_st);}
static void keep_context(void){
    memcpy(saved_q,context_q,sizeof saved_q);memcpy(saved_a,context_a,sizeof saved_a);
    saved_count=context_count;
    saved_state=lab_st;
}
static int context_same(void){
    return saved_count==context_count && !memcmp(saved_q,context_q,sizeof saved_q) &&
        !memcmp(saved_a,context_a,sizeof saved_a);
}
static const char *const stops[]={"QUESTION CANCELLED","NO RESPONSE IN TIME","WIFI DISCONNECTED"};
int main(void){
    int r[2];
    check(!pipe(r),"reply pipe");
    fcntl(r[0],F_SETFL,O_NONBLOCK);
    usb=r[1];replies=r[0];
    resident=1;
    context_add("Vorher","Antwort vorher.");
    set_clock(5000);
    // A running stopwatch that no failure may touch.
    lab_st.sw.state=SW_RUNNING;lab_st.sw.since_ms=1000;lab_st.sw.kept_ms=0;
    // 1. Spoken question: text or a call buffered, then cancel, timeout or Wi-Fi loss.
    // Variant 0 leaves everything in the pipe, variant 1 reads it while the worker runs.
    const char *replies_text[]={"AI SAID Spaete Antwort.\nAI TEXT LATE ANSWER\nWIFI HTTP 200\n",
        "AI CALL stopwatch reset\nWIFI HTTP 200\n"};
    for(int kind=0;kind<2;kind++)for(int s=0;s<3;s++)for(int early=0;early<2;early++){
        fresh();keep_context();
        voice_job();
        pid_t pid=start(replies_text[kind],WAIT);
        if(early){
            network_output();
            observe();
            check(!screen[0] && !marks[0] && !strstr(got,"LAB ANSWER"),"nothing shown while the worker runs");
        }
        request_error=stops[s];
        finish_job(1);
        drain();
        observe();
        char want[80];
        snprintf(want,sizeof want,"ANSWER %s\n",stops[s]);
        check(!strcmp(screen,want),"only the stop reason is shown");
        check(!marks[0] && state_same(),"no text and no call taken");
        check(context_same(),"context unchanged");
        check(!strstr(got,"LAB ANSWER") && strstr(got,"LAB NET FAIL\n"),"USB sees failure only");
        clean_after(pid);
    }
    puts("Buffered answer after cancel, timeout and Wi-Fi loss discarded PASS");
    // 2. Text arrived, then the worker exits with an error: error, no answer.
    for(int kind=0;kind<2;kind++){
        fresh();keep_context();
        voice_job();
        pid_t pid=start(replies_text[kind],1);
        drain();
        observe();
        check(!strcmp(screen,"ANSWER REQUEST FAILED / TRY AGAIN\n"),"failure message");
        check(!marks[0] && state_same() && context_same(),"nothing taken after failed exit");
        check(!strstr(got,"LAB ANSWER") && strstr(got,"LAB NET FAIL\n"),"USB failure");
        clean_after(pid);
    }
    // Error lines from the worker still name the cause.
    fresh();voice_job();
    pid_t pid=start("AI TEXT TOO EARLY\nWIFI HTTP 429\n",1);
    drain();observe();
    check(!strcmp(screen,"ANSWER API LIMIT REACHED\n") && context_same(),"API error message");
    clean_after(pid);
    puts("Answer followed by worker error discarded PASS");
    // 2b. M10b: replies that must never run anything. Each leaves screen
    // state, stopwatch and context unchanged and names the reply invalid.
    static const char *const invalid[]={
        "AI CALL stopwatch pause\nAI CALL stopwatch pause\nWIFI HTTP 200\n",          // duplicate result
        "AI CALL stopwatch pause\nAI CALL display ram balanced keep\nWIFI HTTP 200\n", // two calls
        "AI SAID Ich pausiere.\nAI CALL stopwatch pause\nWIFI HTTP 200\n",            // text with a call
        "AI CALL stopwatch pause\nAI SAID Ich pausiere.\nWIFI HTTP 200\n",
        "AI CALL stopwatch pause\nAI TEXT ICH PAUSIERE\nWIFI HTTP 200\n",
        "AI TEXT ICH PAUSIERE\nAI CALL stopwatch pause\nWIFI HTTP 200\n",
        "AI CALL stopwatch stop\nWIFI HTTP 200\n",                                    // value not in the catalog
        "AI CALL timer start\nWIFI HTTP 200\n",                                       // unknown tool
        "AI CALL stopwatch pause extra\nWIFI HTTP 200\n",                             // extra field
        "AI CALL display ram,ram balanced keep\nWIFI HTTP 200\n",                     // duplicate item
        "AI CALL display ram balanced\nWIFI HTTP 200\n",                              // missing field
        "AI CALL VIEW RAM\nWIFI HTTP 200\n",
        "AI TEXT ERSTE\nAI TEXT ZWEITE\nWIFI HTTP 200\n",                            // two texts
    };
    for(unsigned i=0;i<sizeof invalid/sizeof invalid[0];i++){
        fresh();keep_context();voice_job();
        pid_t pid=start(invalid[i],0);
        drain();observe();
        check(!strcmp(screen,"ANSWER INVALID ANSWER\n"),"invalid reply named");
        check(!marks[0] && state_same() && context_same(),"invalid reply runs nothing");
        check(!strstr(got,"LAB ANSWER") && strstr(got,"LAB NET FAIL\n"),"USB failure for invalid reply");
        clean_after(pid);
    }
    // A call outside a spoken question (USB text request) is never accepted.
    fresh();keep_context();touch_request=1;
    pid=start("AI CALL stopwatch pause\nWIFI HTTP 200\n",0);
    drain();observe();
    check(!strcmp(screen,"ANSWER INVALID ANSWER\n") && state_same(),"no call without a spoken question");
    clean_after(pid);
    // A valid call, then Home before the worker ended: nothing runs.
    fresh();keep_context();voice_job();
    pid=start("AI CALL stopwatch pause\nWIFI HTTP 200\n",WAIT);
    network_output();
    home_cancel=user_cancel=1;
    finish_job(1);drain();observe();
    check(!screen[0] && !marks[0] && state_same() && context_same(),"Home discards a pending call");
    clean_after(pid);
    puts("Duplicate, mixed, unknown, malformed and cancelled calls run nothing PASS");
    // 3. Follow-up after all of this: shown exactly once, context grows by one turn.
    fresh();keep_context();voice_job();
    pid=start("AI SAID Die Antwort.\nAI TEXT DIE ANTWORT\nWIFI HTTP 200\n",0);
    drain();observe();
    check(!strcmp(screen,"QA DIE ANTWORT\n") && !strcmp(marks,"Q"),"answer shown once");
    check(context_count==2 && !strcmp(context_q[0],"Vorher") && !strcmp(context_q[1],"Frage jetzt") &&
        !strcmp(context_a[1],"Die Antwort."),"context gains exactly the new turn");
    check(count(got,"LAB ANSWER\n")==1 && strstr(got,"LAB ANSWER\n")<strstr(got,"LAB NET OK\n"),"USB answer then OK");
    check(state_same(),"text answer leaves the stopwatch alone");
    clean_after(pid);
    fresh();voice_job();set_clock(9000);
    pid=start("AI CALL stopwatch pause\nWIFI HTTP 200\n",0);
    drain();observe();
    check(!strcmp(screen,"WORKSPACE S1 stopwatch balanced green paused 8000\n") && !strcmp(marks,"V"),"call run once");
    check(lab_st.sw.state==SW_PAUSED && sw_elapsed(&lab_st.sw,99999)==8000,"stopwatch paused at 8 s");
    check(context_count==3 && !strcmp(context_q[2],"Frage jetzt") &&
        !strcmp(context_a[2],"Done: stopwatch pause."),"fixed confirmation in context");
    check(count(got,"LAB ANSWER\n")==1,"USB sees one answer");
    clean_after(pid);
    // An invalid transition from the model: state unchanged, short note.
    fresh();keep_context();voice_job();
    pid=start("AI CALL stopwatch reset\nWIFI HTTP 200\n",0);
    drain();observe();
    check(lab_st.sw.state==SW_PAUSED && sw_elapsed(&lab_st.sw,99999)==8000 && lab_st.ask_reset,"spoken reset only asks");
    check(!strcmp(screen,"WORKSPACE S1 stopwatch balanced green paused 8000\n"),"stopwatch shown");
    check(!strcmp(context_a[context_count-1],"Not done: stopwatch reset waits for a tap on RESET."),"context says not done");
    // Said again it asks again, whatever noise made of the words.
    fresh();keep_context();voice_job();
    pid=start("AI CALL stopwatch reset\nWIFI HTTP 200\n",0);
    drain();observe();
    check(lab_st.sw.state==SW_PAUSED && lab_st.ask_reset,"asked twice, still there");
    stopwatch_key(SW_RESET);
    check(lab_st.sw.state==SW_EMPTY && !lab_st.ask_reset,"the key resets");
    clean_after(pid);
    fresh();keep_context();voice_job();
    pid=start("AI CALL stopwatch pause\nWIFI HTTP 200\n",0);
    drain();observe();
    check(!strcmp(screen,"WORKSPACE S1 stopwatch balanced green empty 0\nNOTE STOPWATCH IS NOT RUNNING\n"),"note for invalid transition");
    check(state_same() && context_same(),"invalid transition changes nothing");
    clean_after(pid);
    puts("Follow-up after discarded answers shown exactly once PASS");
    // 4. Touch text request (ASK COMPUTER) and plain USB request keep their behaviour.
    fresh();touch_request=1;
    pid=start("AI TEXT THE SUN IS A STAR\nWIFI HTTP 200\n",0);
    drain();observe();
    check(!strcmp(screen,"ANSWER THE SUN IS A STAR\n") && count(got,"LAB ANSWER\n")==1,"touch answer");
    clean_after(pid);
    fresh();touch_request=1;
    pid=start("AI TEXT THE SUN IS A STAR\n",1);
    drain();observe();
    check(!strcmp(screen,"ANSWER REQUEST FAILED / TRY AGAIN\n") && !strstr(got,"LAB ANSWER"),"touch failure");
    clean_after(pid);
    fresh();
    pid=start("AI TEXT HELLO AGAIN\nWIFI HTTP 200\n",0);
    drain();observe();
    check(!strcmp(screen,"ANSWER HELLO AGAIN\n") && count(got,"LAB ANSWER\n")==1 && strstr(got,"LAB NET OK\n"),"USB answer");
    clean_after(pid);
    fresh();
    pid=start("AI TEXT HELLO AGAIN\nWIFI HTTP 200\n",WAIT);
    finish_job(1);drain();observe();
    check(!screen[0] && !strstr(got,"LAB ANSWER") && strstr(got,"LAB NET FAIL\n"),"USB cancel");
    clean_after(pid);
    puts("ASK COMPUTER and USB text requests unchanged PASS");
    // 5. TRANSCRIBE: a cancelled transcript is never shown, a finished one once.
    for(int s=0;s<2;s++){
        fresh();
        transcribing=1;voice_ask=0;
        pid=start("AI HEARD Hallo Majel\nAI TEXT HALLO MAJEL\n",WAIT);
        if(s)network_output();
        request_error=s?"NO RESPONSE IN TIME":"TRANSCRIPTION CANCELLED";
        finish_job(1);drain();observe();
        check(!transcribing && !marks[0],"no transcript after stop");
        check(!strcmp(screen,s?"ANSWER NO RESPONSE IN TIME\n":"ANSWER TRANSCRIPTION CANCELLED\n"),"stop reason");
        check(zero(transcript_line,sizeof transcript_line) && zero(heard_text,sizeof heard_text),"transcript deleted");
        clean_after(pid);
    }
    fresh();
    transcribing=1;voice_ask=0;
    pid=start("AI HEARD Hallo Majel\nAI TEXT HALLO MAJEL\n",0);
    drain();observe();
    check(!strcmp(marks,"T") && !screen[0] && !strstr(got,"LAB ANSWER"),"transcript once");
    check(zero(transcript_line,sizeof transcript_line) && zero(heard_text,sizeof heard_text),"transcript deleted after use");
    clean_after(pid);
    puts("TRANSCRIBE cancel, timeout and success PASS");
    return 0;
}
