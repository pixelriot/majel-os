// The simulated kernel for tests/m13_init.c. Child processes are real forks of
// this test, so exit codes and signals arrive as the kernel reports them.
// Everything else only writes a letter into a shared log:
//   D picture drawn  L backlight  S service started  K all processes ended
//   u unmount busy  U unmounted  R restart  O power off  V recovery
// Usage: init <scenario>. Writes the first picture to first.rgba.
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
void init_main(void);
static struct shared { char log[256]; int n,run,busy,reboots,mounted; char env[8][64]; } *s;
static unsigned char *screen;
static long ms=1200;
static int fb_after,umount_error,refuse;
static const int *ends;             // how each start of the service ends: code, or -signal
static const char *scenario;
enum { FB=900, LIGHT=901, FRAME=1440*2560*4 };
static void mark(char c){if(s->n<250)s->log[s->n++]=c;}
static void finish(void){
    int failed=0;
    static const struct { const char *name,*log; } want[]={
        {"volume-or-usb","DLSDKUV"},{"restart","DLSDKUR"},{"poweroff","DLSDKUO"},
        {"crash","DLSLDKUV"},{"killed","DLSLDKUV"},{"no-service","DLSLDKUV"},{"odd-code","DLSLDKUV"},
        // Released on the third try, then the wish.
        {"busy-short","DLSDKuKuKUR"},
        {"unused","DLSDKUR"},
        // Refused: tried once, the service again, then what it ends with.
        {"refused-off","DLSDKUOSDKUV"},{"refused-restart","DLSDKURSDKUV"},
        {"refused-crash","DLSDKUOSLDKUV"},
        {"late-display","DLSDKUV"},{"no-display","V"},{"small-display","V"},{"rgb565","V"},
    };
    if(!strcmp(scenario,"busy-long")){
        // Three seconds of tries, then recovery instead of the wish.
        failed=strncmp(s->log,"DLSDKuKu",8) || strcmp(s->log+s->n-2,"DV") || strchr(s->log,'R') || strchr(s->log,'O');
    }else{
        const char *log=NULL;
        for(unsigned i=0;i<sizeof want/sizeof *want;i++)if(!strcmp(want[i].name,scenario))log=want[i].log;
        failed=!log || strcmp(log,s->log);
    }
    int again=s->run>1;
    if(s->run && strcmp(s->env[0],"MAJEL_START=0001200 MAJEL_POWER=0") && strcmp(scenario,"late-display"))failed|=2;
    if(again && !strstr(s->env[1],strstr(scenario,"restart")?"MAJEL_POWER=1":"MAJEL_POWER=2"))failed|=2;
    if(failed){fprintf(stderr,"FAIL %s: %s | %s | %s\n",scenario,s->log,s->env[0],s->env[1]);exit(1);}
    exit(0);
}
long m13_call(long n,long a,long b,long c,long d,long e,long f){
    (void)d;(void)e;(void)f;
    switch(n){
    case 172:return 1;                                  // getpid
    case 40:return 0;                                   // mount
    case 56:                                            // openat
        if(strstr((char*)b,"/fb0"))return fb_after-->0?-2:FB;
        if(strstr((char*)b,"backlight"))return LIGHT;
        if(!strcmp((char*)b,"/dev/null")){static int next;return next++;}
        return -2;
    case 57:return 0;
    case 64:if(a==LIGHT)mark('L');return c;
    case 29:
        if(a!=FB)return -25;
        if(b==0x4600){
            unsigned *v=(unsigned*)c;
            memset(v,0,160);v[0]=1440;v[1]=v[3]=2560;v[2]=1440;v[6]=32;v[8]=16;v[11]=8;
            if(!strcmp(scenario,"small-display")){v[0]=720;v[1]=1280;}
            if(!strcmp(scenario,"rgb565"))v[6]=16;
        }
        if(b==0x4602){unsigned *v=(unsigned*)c;memset(v,0,80);v[6]=FRAME;v[12]=5760;}
        if(b==0x4606){
            mark('D');
            if(s->n==1){
                FILE *out=fopen("first.rgba","wb");
                if(!out || fwrite(screen,1,FRAME,out)!=FRAME || fclose(out))exit(2);
            }
        }
        return 0;
    case 222:return (long)screen;
    case 113:((long*)b)[0]=ms/1000;((long*)b)[1]=ms%1000*1000000;return 0;
    case 101:ms+=((long*)a)[0]*1000+((long*)a)[1]/1000000;return 0;
    case 220:{pid_t pid=fork();return pid<0?-errno:pid;}
    case 221:{                                          // execve in the child
        char **env=(char**)c;
        int run=s->run++;
        mark('S');
        if(strcmp((char*)a,"/sbin/lab") || run>4)_exit(99);
        snprintf(s->env[run],64,"%s %s",env[0],env[1]);
        if(ends[run]<0){signal(-ends[run],SIG_DFL);raise(-ends[run]);}
        if(ends[run]==127)return -2;                    // no such program
        _exit(ends[run]);
    }
    case 93:_exit((int)a);
    case 260:{int r=waitpid((pid_t)a,(int*)b,(int)c);return r<0?-errno:r;}
    case 129:if(a!=-1 || b!=9)exit(2);mark('K');return -3;
    case 39:
        if(strcmp((char*)a,"/run/storage/data"))exit(2);
        if(s->busy){s->busy--;mark('u');return -16;}
        mark('U');return umount_error;
    case 142:
        if(c==0xa1b2c3d4 && !strcmp((char*)d,"recovery")){mark('V');finish();}
        mark(c==0x4321fedc?'O':c==0x01234567?'R':'?');
        if(refuse)return -22;
        for(;;)pause();                                 // the machine is gone
    }
    return -38;
}
int main(int argc,char **argv){
    static int plan[5];
    if(argc!=2)return 2;
    scenario=argv[1];
    s=mmap(NULL,sizeof *s,PROT_READ|PROT_WRITE,MAP_SHARED|MAP_ANONYMOUS,-1,0);
    screen=mmap(NULL,FRAME,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    ends=plan;
#define is(name) (!strcmp(scenario,name))
    if(is("restart") || is("busy-short") || is("busy-long") || is("refused-restart") || is("unused"))plan[0]=81;
    if(is("poweroff") || is("refused-off") || is("refused-crash"))plan[0]=82;
    if(is("crash"))plan[0]=-SIGSEGV;
    if(is("killed"))plan[0]=-SIGKILL;
    if(is("no-service"))plan[0]=127;
    if(is("odd-code"))plan[0]=83;
    if(is("refused-crash"))plan[1]=-SIGSEGV;
    if(is("busy-short"))s->busy=2;
    if(is("busy-long"))s->busy=1000;
    if(is("unused"))umount_error=-2;
    if(!strncmp(scenario,"refused",7))refuse=1;
    if(is("late-display"))fb_after=2*30;
    if(is("no-display"))fb_after=1000;
    // Accepted: the kernel does not come back. PID 1 must wait and do nothing
    // more; half a second later both processes are ended here.
    if(!refuse && (plan[0]==81 || plan[0]==82) && !is("busy-long")){
        pid_t pid=fork();
        if(!pid){setpgid(0,0);init_main();_exit(3);}
        setpgid(pid,pid);
        for(int i=0;i<500 && !strpbrk(s->log,"RO");i++)usleep(10000);
        usleep(500000);
        int early=waitpid(pid,NULL,WNOHANG)!=0;
        kill(-pid,SIGKILL);waitpid(pid,NULL,0);
        if(early){fprintf(stderr,"FAIL %s: PID 1 ended\n",scenario);return 1;}
        finish();
    }
    init_main();
    return 3;
}
