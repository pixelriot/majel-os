// Run radio sessions and API jobs independently of the unprivileged display program.
static pid_t worker,resident;
static int connecting,reusing;
static int netfd=-1;
static long netlimit;
static int netcancel,netused;
static char netline[512];
static int asking,answered,touch_request;
static const char *request_error;
#if !defined(LAB_TEST) || defined(LAB_RENDER)
extern void lab_answer(const char *text),lab_qa(const char *text);
#endif
#ifndef LAB_TEST
#include <net/if.h>
#include <sys/ioctl.h>
#include <netinet/in.h>
extern void lab_network_status(int status);
static void radio_down(void){
    int fd=socket(AF_INET,SOCK_DGRAM,0);
    if(fd<0)return;
    struct ifreq req={.ifr_name="wlan0"};
    if(ioctl(fd,SIOCGIFFLAGS,&req)==0 && (req.ifr_flags&IFF_UP)){
        short flags=req.ifr_flags;
        memset(&req.ifr_addr,0,sizeof req.ifr_addr);
        req.ifr_addr.sa_family=AF_INET;
        ioctl(fd,SIOCSIFADDR,&req);
        req.ifr_flags=flags&~IFF_UP;
        ioctl(fd,SIOCSIFFLAGS,&req);
    }
    close(fd);
}
#else
static void lab_network_status(int status){}
static void radio_down(void){}
#endif

static void clear_lease(void){
#ifndef LAB_TEST
    unlink("/run/lease-ready");
    unlink("/run/gateway");
    unlink("/etc/resolv.conf");
    unlink("/run/wpa.conf");
    unlink("/run/check");
    unlink("/run/ctrl/wlan0");
#endif
}
static void disconnect_wifi(void){
    if(resident){
        kill(-resident,SIGKILL);
        kill(resident,SIGKILL);
        while(waitpid(resident,NULL,0)<0 && errno==EINTR){}
        resident=0;
        radio_down();
        clear_lease();
        lab_network_status(0);
    }
    wifi_dropped();
}
static void check_wifi(void){
    if(!resident)return;
    int status=0;
    if(waitpid(resident,&status,WNOHANG)==resident){
        kill(-resident,SIGKILL);
        resident=0;
        forget_session();
        radio_down();
        clear_lease();
        lab_network_status(3);
        wifi_dropped();
    }
}
static int transcribing,voice_ask,voice_asking;
// M08: a speech synthesis job. Its output is raw PCM, 24 kHz mono S16_LE,
// at most 40 s. It is played only after the worker exited cleanly.
enum { SPEECH_MAX=24000*2*40 };
static int speaking,speak_cancelled,user_cancel;
static unsigned char speech[SPEECH_MAX];
static int speech_used;
static void speak_finished(int ok,int status);
static void turn_end(int failed);
// heard_text: original wording from the transcription. asked_now: the question
// being answered. said_text: original wording of the answer, for the next turn.
static char heard_text[401],asked_now[401],said_text[401];
enum { ANSWER_MAX=400 };
// answer_text: a validated AI TEXT line, held until the worker has ended.
// It is shown, used as transcript or added to the context only after a clean exit.
static char answer_text[ANSWER_MAX+1];
// M10b: a validated AI CALL record of a spoken question, held the same way and
// run once after a clean exit. A second result of any kind, text together
// with a call or an invalid record makes the whole reply invalid.
#include "lab_tools.h"
static struct tool_call pending_call;
static int call_ready,reply_conflict;
static int log_round;               // M14: the second round after a logbook search
static void upload_finished(int ok,int status);
static void answer_accept(void);
// M09: the worker is the local transcriber. It never touches Wi-Fi state.
static int local_job,home_cancel;
static void stt_worker_done(int ok,int status,const struct rusage *usage);
#ifdef LAB_APP
// M19-A: the worker asks for a program, see lab_app_trial.h.
static int app_asking;
static int app_receive(const char *data,size_t n);
static void app_answered(int ok,int status);
static void make_used(const char *line);
#endif
static void finish_job(int cancel){
    int status=0,was_connecting=connecting;
    if(!worker)return;
    if(cancel && !netcancel){
        netcancel=1;
        kill(-worker,SIGKILL);kill(worker,SIGKILL);
    }
    struct rusage usage;
    memset(&usage,0,sizeof usage);
    pid_t pid=wait4(worker,&status,WNOHANG,&usage);
    if(pid==0)return;
    if(pid<0 && errno==EINTR)return;
    close(netfd);netfd=-1;
    worker=0;
    OPENSSL_cleanse(netline,sizeof netline);netused=0;
    if(reply_conflict && !netcancel && !request_error)request_error="INVALID ANSWER";
    int ok=!connecting && !netcancel && pid>0 && !status && (!asking || answered) && !reply_conflict;
    if(local_job)stt_worker_done(ok,status,&usage);
    else{
        if(!reusing)clear_lease();
        if(!reusing && (netcancel || (pid>0 && WIFSIGNALED(status))))radio_down();
        if(connecting)forget_session();
        lab_network_status(resident?4:ok?2:3);
    }
    connecting=reusing=0;
    // A failed or cancelled connect must not keep the previous network name.
    // An ordinary job (ASK2, speech, transcription) leaves it alone.
    if(was_connecting && !resident)wifi_failed();
    int spoken=voice_asking;
    if(ok)answer_accept();
    OPENSSL_cleanse(answer_text,sizeof answer_text);
    OPENSSL_cleanse(&pending_call,sizeof pending_call);
    call_ready=reply_conflict=0;
    // M14: answer_accept() asked again with the entries. The turn goes on.
    if(worker)return;
    log_round=0;lab_logbook(0);
#ifdef LAB_APP
    if(app_asking)app_answered(ok,status);
#endif
    if(home_cancel){
        if(transcribing)upload_finished(0,status);
        home_cancel=0;
        if(speaking)speak_finished(0,status);
        touch_request=voice_asking=0;request_error=NULL;
        OPENSSL_cleanse(asked_now,sizeof asked_now);
        OPENSSL_cleanse(said_text,sizeof said_text);
        lab_wake_resume();
        return;
    }
    if(transcribing){upload_finished(ok,status);return;}
    if(speaking){speak_finished(ok,status);return;}
    if(touch_request && !ok)lab_answer(request_error?request_error:"REQUEST FAILED / TRY AGAIN");
    if(spoken && !ok)turn_end(!user_cancel);
    touch_request=voice_asking=0;request_error=NULL;
    OPENSSL_cleanse(asked_now,sizeof asked_now);
    OPENSSL_cleanse(said_text,sizeof said_text);
    reply(ok?"LAB NET OK\n":"LAB NET FAIL\n");
}
enum { ASK2_MAX=9000 };
// stamp and mode select /sbin/internet <stamp> stt|tts, otherwise lab-net.
static int spawn_network(const char *stamp,const char *mode){
    int in[2],out[2];
    if(pipe(in)){return -1;}
    if(pipe(out)){close(in[0]);close(in[1]);return -1;}
    if(!resident)clear_lease();
    stt_b_pause();
    pid_t pid=fork();
    if(!pid){
        if(setpgid(0,0) || dup2(in[0],0)<0 || dup2(out[1],1)<0)_exit(125);
        for(int i=3;i<256;i++)close(i);
        if(prctl(PR_SET_PDEATHSIG,SIGKILL,0,0,0) || getppid()==1)_exit(126);
#ifdef LAB_TEST
        if(stamp){execl("./net-test","net-test",stamp,mode,(char*)0);_exit(127);}
        execl("./net-test","net-test",(char*)0);
#else
        if(stamp){execl("/sbin/internet","internet",stamp,mode,(char*)0);_exit(127);}
        execl("/sbin/lab-net","lab-net",(char*)0);
#endif
        _exit(127);
    }
    close(in[0]);close(out[1]);
    if(pid<0){close(in[1]);close(out[0]);return -1;}
    setpgid(pid,pid);
    worker=pid;netfd=out[0];
    return in[1];
}
#include "lab_upload.h"
static const char *join_why;            // why the last connect failed, if known
// automatic: 1 the stored network, 2 the one of a scanned code
static void network_job(const unsigned char *data,size_t size,int automatic){
    if(worker){reply("LAB BUSY\n");return;}
    int scan=size==4 && !memcmp(data,"SCAN",4);
    int live=size==15 && !memcmp(data,"LIVE ",5);
    int query=size>=29 && size<=ASK2_MAX && !memcmp(data,"ASK2 ",5);
    if((live || query)!=!!resident){reply(resident?"LAB BUSY\n":"LAB OFFLINE\n");return;}
    int ai=size>=83 && size<=1171 && !memcmp(data,"ASK1 ",5);
    if(!automatic && !live && !query && !ai && !scan && (size<83 || size>145 || memcmp(data,"HTPS ",5))){
        reply("LAB ERROR\n");return;
    }
    // After the refusals above, so a rejected job does not wipe a live name.
    // The caller cleanses its buffer as soon as this function returns.
    if(automatic)wifi_begin(data,size);
    int writer=spawn_network(NULL,NULL);
    if(writer<0){if(automatic)wifi_failed();reply("LAB ERROR\n");return;}
    connecting=!!automatic;join_why=NULL;
    reusing=!!resident;
    asking=ai || query;answered=0;
    netcancel=netused=0;
    netlimit=now()+(scan?25000:asking?100000:85000);
#ifdef LAB_TEST
    if(!access("short-limit",F_OK))netlimit=now()+1500;
#endif
    if(automatic==2?write(writer,"CODE",4)!=4 || write(writer,data+4,size-4)!=size-4:write(writer,data,size)!=size)netlimit=0;
    close(writer);
    lab_network_status(1);
}
static void network_output(void){
    // Worker writes only fixed diagnostics. No raw supplicant output.
    char buf[1024];
    ssize_t n=read(netfd,buf,sizeof buf);
#ifdef LAB_APP
    if(n>0 && app_asking && !netcancel){
        int fits=app_receive(buf,n);
        OPENSSL_cleanse(buf,sizeof buf);
        if(!fits)finish_job(1);
        return;
    }
#endif
    if(n>0 && speaking && !netcancel){
        // Binary audio, no lines. Too much ends the job as a failure.
        if(n>SPEECH_MAX-speech_used){OPENSSL_cleanse(buf,sizeof buf);finish_job(1);return;}
        memcpy(speech+speech_used,buf,n);
        speech_used+=n;
        OPENSSL_cleanse(buf,sizeof buf);
    }else if(n>0 && netcancel){
        // Stopped job: drain the pipe until the worker is gone, use nothing.
        OPENSSL_cleanse(buf,sizeof buf);
        OPENSSL_cleanse(netline,sizeof netline);
        netused=0;
    }else if(n>0){
        for(int i=0;i<n;i++){
            if(netused>=sizeof netline-1){OPENSSL_cleanse(buf,sizeof buf);finish_job(1);return;}
            netline[netused++]=buf[i];
            if(buf[i]=='\n'){
                netline[netused]=0;
                if(connecting && !netcancel && !strcmp(netline,"WIFI ONLINE\n")){
                    resident=worker;
                    worker=0;connecting=0;netused=0;
                    close(netfd);netfd=-1;
                    lab_network_status(4);
                    wifi_connected();
                    reply("WIFI ONLINE\n");
                    return;
                }
                if(connecting){
                    if(!strcmp(netline,"WIFI AUTH NOT_FOUND\n"))join_why="NETWORK NOT FOUND";
                    if(!strcmp(netline,"WIFI AUTH WRONG_KEY\n"))join_why="WRONG PASSWORD IN THE CODE";
                }
                if(touch_request){
                    if(!strcmp(netline,"WIFI HTTP 401\n"))request_error="API KEY REJECTED";
                    if(!strcmp(netline,"WIFI HTTP 403\n"))request_error="API ACCESS DENIED";
                    if(!strcmp(netline,"WIFI HTTP 429\n"))request_error="API LIMIT REACHED";
                    if(!strcmp(netline,"WIFI TLS DATE FAIL\n"))request_error="CHECK DEVICE TIME";
                    if(!strcmp(netline,"WIFI DNS FAIL\n"))request_error="DNS FAILED";
                }
                // M09: timings of the local transcriber, numbers only.
                if(local_job && !strncmp(netline,"STT TIME ",9)){
                    long load=-1,infer=-1;
                    if(sscanf(netline+9,"%ld %ld",&load,&infer)==2 && load>=0 && infer>=0){
                        stt_run.load=load;stt_run.infer=infer;
                    }
                }
                // Original wording of a spoken question. Kept in RAM for one
                // follow-up request, never shown, logged or sent over USB.
                int heard=transcribing && !strncmp(netline,"AI HEARD ",9);
                if(heard || (voice_asking && !strncmp(netline,"AI SAID ",8))){
                    netline[netused-1]=0;
                    // M10b: wording of a text answer never comes with a call.
                    if(!heard && (call_ready || said_text[0]))reply_conflict=1;
                    const unsigned char *raw=(const unsigned char*)netline+(heard?9:8);
                    char *keep=heard?heard_text:said_text;
                    size_t n=strlen((const char*)raw),i=0;
                    while(i<n && raw[i]>=32 && raw[i]!=127)i++;
                    if(i==n && n && n<401 && !keep[0])memcpy(keep,raw,n+1);
                    OPENSSL_cleanse(netline,sizeof netline);
                }else if(asking && !strncmp(netline,"AI TEXT ",8)){
                    netline[netused-1]=0;
                    char *text=netline+8;
                    int cells=display_cells(text);
                    if(voice_asking && (answered || call_ready))reply_conflict=1;
                    else if(!answered && cells>0 && cells<=(voice_asking?ANSWER_MAX:150) && strlen(text)<sizeof answer_text &&
                       strspn(text,"ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789+./%-,?!: \xc4\xd6\xdc\xdf")==strlen(text)){
                        memcpy(answer_text,text,strlen(text)+1);
                        answered=1;
                    }
                    OPENSSL_cleanse(netline,sizeof netline);
                }else if(asking && !strncmp(netline,"AI CALL ",8)){
                    // M10b: validated again against the catalog before it is kept.
                    netline[netused-1]=0;
                    struct tool_call c;
                    if(!voice_asking || log_round || answered || call_ready || said_text[0] || !tool_record_parse(netline+8,&c))
                        reply_conflict=1;
                    else{pending_call=c;call_ready=answered=1;}
                    OPENSSL_cleanse(&c,sizeof c);
                    OPENSSL_cleanse(netline,sizeof netline);
#ifdef LAB_APP
                }else if(voice_asking && !answered && !strncmp(netline,"AI USED ",8)){
                    netline[netused-1]=0;
                    make_used(netline+8);
#endif
                }else if(!transcribing && !strncmp(netline,"WIFI ",5))reply(netline);
                netused=0;
            }
        }
        OPENSSL_cleanse(buf,sizeof buf);
    }else if(!n)finish_job(0);
    else if(errno!=EINTR && errno!=EAGAIN)finish_job(1);
}
