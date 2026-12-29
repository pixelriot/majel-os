// M18: start one generated program in its sandbox, after the model of
// boot/lab_stt_spawn.h. The caller is root and needs a directory APP_ROOT
// (root, 0711) that holds only "engine" (root, 0555). Only used with LAB_APP.
//
//   int in,out; pid_t p=app_spawn(slot,seed,epoch,start,&in,&out);
//   app_kill(p); while(!app_reap(&p))...    the service: never waits
//   app_stop(p);                            tests: kills, waits, returns the status
//
// Slot 0 and 1 are the running program and its successor. Each has a user of
// its own, so neither can signal the other, and each may have two processes: the
// host and its copy for save(). The filter leaves no way out of the process
// group, so killing the group reaches both.
//
// PID 1 of the Galaxy waits for the service only. A save() copy that outlives its
// host for a moment would stay as a zombie and use up the two processes for
// good. app_spawn therefore makes the caller adopt orphans, app_reap collects
// those of its own process group only, and app_adopt(0) ends the adoption when
// no program is left. Orphans of other workers may come to the caller meanwhile.
// They are left alone and stay zombies until the service ends, as with PID 1.
//
// The program gets stdin, stdout and nothing else: no files, devices, profile,
// network, environment or signal settings of the service. The filter names
// what is allowed, all other calls fail with EPERM. Both pipe ends of the
// caller are non-blocking.
//
// APP_* below are only changed by tests, and only together with APP_TEST.
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <signal.h>
#include <stddef.h>
#include <stdio.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>
#if !defined(APP_TEST) && (defined(APP_ARCH) || defined(APP_CLONE) || defined(APP_EXTRA) || defined(APP_SECCOMP) || defined(APP_FILES) || defined(APP_PROCS))
#error "sandbox exceptions are for tests only"
#endif
#ifndef APP_ROOT
#define APP_ROOT "/app"
#endif
#ifndef APP_UID
#define APP_UID 65531                    // and 65532. 65533 is speech, 65534 the old runner, 65530 the live picture
#endif
#ifndef APP_ARCH
#define APP_ARCH 0xc00000b7u             // AArch64, little endian
#endif
#ifndef APP_CLONE
#define APP_CLONE SIGCHLD                // exactly what fork() of musl asks for
#endif
#ifndef APP_EXTRA
#define APP_EXTRA
#endif
#ifndef APP_FILES
#define APP_FILES 5                      // three, and the pipe of save()
#endif
#ifndef APP_PROCS
#define APP_PROCS 2
#endif
#ifndef APP_SECCOMP
#define APP_SECCOMP app_filter
#endif
enum { APP_AS_MIB=32, APP_STACK_KIB=1024, APP_CPU_S=600, APP_PIPE=1<<20 };

struct app_rule { unsigned short code; unsigned char jt,jf; unsigned k; };
struct app_prog { unsigned short len; struct app_rule *rule; };
#define APP_YES {0x06,0,0,0x7fff0000u}
#define APP_NO {0x06,0,0,0x00050000u|EPERM}
#define APP_LD(off) {0x20,0,0,(off)}
#define APP_LET(nr) {0x15,0,1,(nr)},APP_YES
// Low half of an argument equals v, or has none of the bits v.
#define APP_LET_IF(nr,arg,v) {0x15,0,4,(nr)},APP_LD(16+8*(arg)),{0x15,0,1,(v)},APP_YES,APP_NO
#define APP_LET_WITHOUT(nr,arg,v) {0x15,0,4,(nr)},APP_LD(16+8*(arg)),{0x45,1,0,(v)},APP_YES,APP_NO
#define APP_LET_IF2(nr,a,v,b,w) {0x15,0,6,(nr)},APP_LD(16+8*(a)),{0x15,0,3,(v)},APP_LD(16+8*(b)),{0x15,0,1,(w)},APP_YES,APP_NO
static const struct app_rule app_rules[]={
    APP_LD(4),{0x15,1,0,APP_ARCH},{0x06,0,0,0},           // another architecture: kill
    APP_LD(0),
    APP_LET(SYS_read),APP_LET(SYS_readv),APP_LET(SYS_write),APP_LET(SYS_writev),APP_LET(SYS_close),
    APP_LET(SYS_brk),APP_LET(SYS_munmap),APP_LET(SYS_mremap),APP_LET(SYS_madvise),
    APP_LET_WITHOUT(SYS_mmap,2,4),APP_LET_WITHOUT(SYS_mprotect,2,4),   // never PROT_EXEC
    APP_LET(SYS_rt_sigaction),APP_LET(SYS_rt_sigprocmask),APP_LET(SYS_rt_sigreturn),APP_LET(SYS_restart_syscall),
    APP_LET(SYS_setitimer),APP_LET(SYS_clock_gettime),
    APP_LET(SYS_set_tid_address),APP_LET(SYS_getpid),APP_LET(SYS_getppid),APP_LET(SYS_gettid),
    APP_LET(SYS_pipe2),APP_LET(SYS_dup3),APP_LET(SYS_wait4),
    APP_LET_IF(SYS_clone,0,APP_CLONE),                    // a copy, no thread, no namespace
    APP_LET_IF2(SYS_prctl,0,PR_SET_PDEATHSIG,1,SIGKILL),
    APP_LET_IF(SYS_prlimit64,0,0),                        // only itself
    APP_LET(SYS_execve),                                  // the engine is all there is to run
    APP_LET(SYS_exit),APP_LET(SYS_exit_group),
    APP_EXTRA
    APP_NO
};
__attribute__((unused)) static int app_filter(void){
    struct app_prog prog={sizeof app_rules/sizeof *app_rules,(struct app_rule*)app_rules};
    return prctl(PR_SET_SECCOMP,2,&prog,0,0);
}
static int app_limit(int what,rlim_t value){
    struct rlimit l={value,value};
    return setrlimit(what,&l);
}
static void app_child(int slot,pid_t service,int in,int out,char **argv){
    char *empty[]={NULL};
    // Ends 3 and up first, so that the pipe can also have been 0, 1 or 2.
    in=fcntl(in,F_DUPFD,3);out=fcntl(out,F_DUPFD,3);
    int null=open("/dev/null",O_WRONLY);
    if(setpgid(0,0) || in<0 || out<0 || null<0 || dup2(in,0)<0 || dup2(out,1)<0 || dup2(null,2)<0)_exit(125);
    struct rlimit files;
    int top=getrlimit(RLIMIT_NOFILE,&files) || files.rlim_cur>65536?65536:(int)files.rlim_cur;
    for(int i=3;i<top;i++)close(i);
    // The service ignores SIGPIPE. A blocked or ignored signal survives exec
    // and could switch off the time limit or the wait for the save() copy.
    sigset_t none;
    sigemptyset(&none);
    for(int s=1;s<32;s++)if(s!=SIGKILL && s!=SIGSTOP)signal(s,SIG_DFL);
    if(sigprocmask(SIG_SETMASK,&none,NULL) ||
       syscall(SYS_unshare,0x40000000L) ||                // CLONE_NEWNET, empty
       chroot(APP_ROOT) || chdir("/") ||
       app_limit(RLIMIT_AS,(rlim_t)APP_AS_MIB<<20) || app_limit(RLIMIT_STACK,(rlim_t)APP_STACK_KIB<<10) ||
       app_limit(RLIMIT_CPU,APP_CPU_S) || app_limit(RLIMIT_FSIZE,0) || app_limit(RLIMIT_CORE,0) ||
       app_limit(RLIMIT_MEMLOCK,0) || app_limit(RLIMIT_MSGQUEUE,0) ||
       app_limit(RLIMIT_NOFILE,APP_FILES) || app_limit(RLIMIT_NPROC,APP_PROCS) ||
       setgroups(0,NULL) || setgid(APP_UID+slot) || setuid(APP_UID+slot) || !setuid(0) ||
       // Changing the user clears the parent-death signal, so it is set last.
       prctl(PR_SET_PDEATHSIG,SIGKILL,0,0,0) || getppid()!=service ||
       prctl(PR_SET_NO_NEW_PRIVS,1,0,0,0) || APP_SECCOMP())_exit(126);
    execve("/engine",argv,empty);
    _exit(127);
}
static int app_adopt(int on){return prctl(36,on,0,0,0);}          // PR_SET_CHILD_SUBREAPER
static pid_t app_spawn(int slot,unsigned seed,long long epoch,double start,int *in_fd,int *out_fd){
    int in[2],out[2];
    if(slot<0 || slot>1 || app_adopt(1) || pipe2(in,O_CLOEXEC))return -1;
    if(pipe2(out,O_CLOEXEC)){close(in[0]);close(in[1]);return -1;}
    // Before the fork, so that a refusal leaves nothing but pipes to clean up.
    if(fcntl(in[1],F_SETFL,O_WRONLY|O_NONBLOCK) || fcntl(out[0],F_SETFL,O_RDONLY|O_NONBLOCK)){
        close(in[0]);close(in[1]);close(out[0]);close(out[1]);return -1;
    }
    // Room for a whole picture: the host is not held up by a busy service.
    // Without it everything still works, in smaller pieces.
    fcntl(out[1],F_SETPIPE_SZ,APP_PIPE);
    char s[16],e[24],t[40];
    snprintf(s,sizeof s,"%u",seed);snprintf(e,sizeof e,"%lld",epoch);snprintf(t,sizeof t,"%.17g",start);
    char *argv[]={"engine","-",s,e,t,NULL};
    pid_t service=getpid(),pid=fork();
    if(!pid)app_child(slot,service,in[0],out[1],argv);
    close(in[0]);close(out[1]);
    if(pid<0){close(in[1]);close(out[0]);return -1;}
    setpgid(pid,pid);
    *in_fd=in[1];*out_fd=out[0];
    return pid;
}
// SIGKILL to the group reaches the save() copy even when the host is stuck or
// already gone but not yet reaped.
static void app_kill(pid_t pid){if(pid>1){kill(-pid,SIGKILL);kill(pid,SIGKILL);}}
// Collects host and copy without waiting. *host is the pid until the host is
// reaped, then its negative. 1: nothing of this program is left. After that
// the number may belong to somebody else and must not be used again.
__attribute__((unused)) static int app_reap(pid_t *host){
    pid_t r;
    if(*host>1){
        while((r=waitpid(*host,NULL,WNOHANG))<0 && errno==EINTR){}
        if(!r)return 0;
        *host=-*host;
    }
    while((r=waitpid(*host,NULL,WNOHANG))>0 || (r<0 && errno==EINTR)){}
    return r<0;
}
__attribute__((unused)) static int app_stop(pid_t pid){
    int status=0;
    if(pid<=1)return -1;
    app_kill(pid);
    while(waitpid(pid,&status,0)<0)if(errno!=EINTR)return -1;
    while(waitpid(-pid,NULL,0)>0 || errno==EINTR){}
    return status;
}
