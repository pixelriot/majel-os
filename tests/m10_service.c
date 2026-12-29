// M10: the full demo in the service with an injected clock. Host build of
// boot/lab.c (LAB_TEST) with forked stand-in workers and real pipes, as in
// tests/lab_late.c. Run in an empty directory: lab.c writes screen-test,
// voice-test and reads clock-test there.
// cc -Wall -Werror -DLAB_TEST -I<dir with lab-key.inc> -Iboot tests/m10_service.c -lcrypto
#define main lab_service_main
#include "lab.c"
#undef main

static int replies=-1;
static void check(int ok,const char *what){
    if(!ok){fprintf(stderr,"FAIL %s\n",what);exit(1);}
}
static void set_clock(long long ms){
    FILE *f=fopen("clock-test","w");
    check(f && fprintf(f,"%lld\n",ms)>0,"clock file");
    fclose(f);
}
static char screen[8192];
static const char *last_line(const char *prefix){
    static char line[256];
    int fd=open("screen-test",O_RDONLY);
    ssize_t n=fd<0?0:read(fd,screen,sizeof screen-1);
    if(fd>=0)close(fd);
    screen[n>0?n:0]=0;
    line[0]=0;
    for(char *p=screen;*p;){
        char *end=strchr(p,'\n');
        if(!end)break;
        if(!strncmp(p,prefix,strlen(prefix)) && end-p<(long)sizeof line){memcpy(line,p,end-p);line[end-p]=0;}
        p=end+1;
    }
    return line;
}
static void fresh(void){unlink("screen-test");unlink("voice-test");}
static pid_t start(const char *lines,int wait_forever){
    int out[2];
    check(!pipe(out),"pipe");
    pid_t pid=fork();
    check(pid>=0,"fork");
    if(!pid){
        setpgid(0,0);close(out[0]);
        if(write(out[1],lines,strlen(lines))!=(ssize_t)strlen(lines))_exit(99);
        if(wait_forever)for(;;)pause();
        _exit(0);
    }
    close(out[1]);
    setpgid(pid,pid);
    worker=pid;netfd=out[0];
    connecting=0;reusing=1;
    asking=1;answered=0;netcancel=netused=0;request_error=NULL;
    struct pollfd p={netfd,POLLIN,0};
    check(poll(&p,1,3000)==1,"worker output");
    return pid;
}
static void drain(void){
    long until=now()+5000;
    while(worker){
        check(now()<until,"worker reaped in time");
        struct pollfd p={netfd,POLLIN,0};
        if(poll(&p,1,50)>0)network_output();
    }
}
// One spoken command answered with one function call.
static void spoken(const char *question,const char *record){
    char lines[160];
    snprintf(lines,sizeof lines,"AI CALL %s\nWIFI HTTP 200\n",record);
    touch_request=voice_asking=1;
    snprintf(asked_now,sizeof asked_now,"%s",question);
    start(lines,0);
    drain();
}
static void work_is(const char *want){
    const char *got=last_line("WORKSPACE ");
    if(strcmp(got+10,want)){fprintf(stderr,"want WORKSPACE %s\n got %s\n",want,got);exit(1);}
}
static char state_now[WS_STATE_MAX];
static const char *state(void){ws_state_record(&lab_st.ws,lab_st.sw.state,state_now);return state_now;}
int main(void){
    int r[2];
    check(!pipe(r),"reply pipe");
    fcntl(r[0],F_SETFL,O_NONBLOCK);
    usb=r[1];replies=r[0];
    resident=1;intelligence=1;
    fresh();
    // The demo, step by step, with the time the model sees.
    set_clock(1000);
    check(!strcmp(state(),"S1 - balanced green empty"),"empty after start");
    spoken("Computer, starte eine Stoppuhr","stopwatch start");
    work_is("S1 stopwatch balanced green running 0");
    set_clock(6000);
    check(!strcmp(state(),"S1 stopwatch balanced green running"),"state for the follow-up");
    spoken("Zeig mir darunter den Akku","display stopwatch,battery balanced keep");
    work_is("S1 stopwatch,battery balanced green running 5000");
    set_clock(9000);
    spoken("Mach die Uhr größer und lass den Akku weg","display stopwatch focus_first keep");
    work_is("S1 stopwatch focus_first green running 8000");
    check(context_count==3 && !strcmp(context_a[2],"Done: display stopwatch focus_first keep."),"three turns of context");
    set_clock(12000);
    home_tap();
    check(!strcmp(last_line("SHELL"),"SHELL HOME"),"home shown");
    work_is("S1 - balanced green running 11000");
    check(!context_count,"home clears the conversation");
    set_clock(20000);
    spoken("Zeig mir die Stoppuhr wieder","stopwatch show");
    work_is("S1 stopwatch balanced green running 19000");
    puts("Demo: start, battery below, larger without battery, Home, same running watch again PASS");
    // Double actions never reset; follow-ups only change the composition.
    set_clock(21000);
    spoken("Starte eine Stoppuhr","stopwatch start");
    work_is("S1 stopwatch balanced green running 20000");
    spoken("jetzt orange","display stopwatch balanced orange");
    spoken("nur die Uhr","display stopwatch focus_first keep");
    work_is("S1 stopwatch focus_first orange running 20000");
    puts("Double start keeps the time, colour and layout follow-ups keep the watch PASS");
    // Connection loss with a valid call already in the pipe: nothing runs.
    struct lab_state before=lab_st;
    touch_request=voice_asking=1;strcpy(asked_now,"Pause");
    pid_t pid=start("AI CALL stopwatch pause\n",1);
    network_output();
    resident=0;
    // As the main loop does when the resident session is gone.
    if(((transcribing && !local_job) || voice_asking || speaking) && !resident){request_error="WIFI DISCONNECTED";finish_job(1);}
    drain();
    check(kill(pid,0)<0,"worker gone");
    check(!memcmp(&before,&lab_st,sizeof lab_st),"connection loss runs nothing");
    check(!strcmp(last_line("ANSWER"),"ANSWER WIFI DISCONNECTED"),"loss named");
    // Without network the touch keys still work, through the same handler.
    set_clock(30000);
    stopwatch_key(SW_PAUSE);
    work_is("S1 stopwatch focus_first orange paused 29000");
    set_clock(90000);
    stopwatch_key(SW_PAUSE);                                   // pause twice: same, no note
    work_is("S1 stopwatch focus_first orange paused 29000");
    check(strcmp(last_line("NOTE"),"NOTE PAUSE BEFORE RESET") && !last_line("NOTE")[0],"no note for a repeated pause");
    stopwatch_key(SW_RESUME);
    set_clock(91000);
    stopwatch_key(SW_RESET);
    check(!strcmp(last_line("NOTE"),"NOTE PAUSE BEFORE RESET"),"reset needs pause");
    work_is("S1 stopwatch focus_first orange running 30000");
    home_tap();
    stopwatch_key(SW_SHOW);                                    // the desktop time value
    work_is("S1 stopwatch balanced green running 30000");
    puts("Connection loss with a pending call runs nothing, keys work offline, reset only paused PASS");
    // INTELLIGENCE OFF: no recording, the stopwatch instead.
    intelligence=0;
    offer_stopwatch("INTELLIGENCE OFF / USE KEYS");
    check(!strcmp(last_line("NOTE"),"NOTE INTELLIGENCE OFF / USE KEYS"),"off note");
    check(!lab_voice_active(),"nothing recorded");
    // Maximum text lengths: every note fits the 30-cell footer hint, every
    // record and state fits its buffer and the 512-byte service line.
    static const char *const notes[]={"INTELLIGENCE OFF / USE KEYS","NEEDS WIFI AND API KEY","AUTO NEEDS INTELLIGENCE",
        "VIEW NOT AVAILABLE","NOT AVAILABLE","INVALID ANSWER"};
    for(unsigned i=0;i<sizeof notes/sizeof notes[0];i++)check(strlen(notes[i])<=30,"note length");
    for(int rc=SW_OK;rc<=SW_BAD+1;rc++)check(strlen(sw_note(rc))<=30,"stopwatch note length");
    struct tool_call c;tool_init(&c,TOOL_DISPLAY);
    c.count=3;c.items[0]=ITEM_STOPWATCH;c.items[1]=ITEM_BATTERY;c.items[2]=ITEM_RAM;c.layout=LAYOUT_FOCUS_FIRST;c.color=WS_PURPLE;
    char rec[TOOL_RECORD_MAX];
    int n=tool_record(&c,rec);
    check(n==57 && n<(int)sizeof netline,"longest record 57 bytes");
    struct workspace w={3,{ITEM_STOPWATCH,ITEM_BATTERY,ITEM_RAM},LAYOUT_FOCUS_FIRST,WS_PURPLE};
    char st[WS_STATE_MAX];
    check(ws_state_record(&w,SW_RUNNING,st)==(int)strlen("S1 stopwatch,battery,ram focus_first purple running"),"longest state");
    char done[TOOL_RECORD_MAX+8];
    snprintf(done,sizeof done,"Done: %.*s.",n-9,rec+8);
    check(strlen(done)<=400,"confirmation fits the context");
    char t[9];sw_format(1LL<<40,t);check(!strcmp(t,"99:59:59"),"longest time");
    puts("OFF offers the stopwatch; note, record, state, confirmation and time lengths PASS");
    puts("M10 service PASS");
    return 0;
}
