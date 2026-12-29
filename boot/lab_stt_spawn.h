// M09: start the local speech worker in its sandbox. Kept apart from
// lab_stt.h so that tests/stt_sandbox.c can run exactly this code as root in
// an ARM64 container. Needs STT_RAM, STT_UID and STT_THREADS.
//
// M11: fixed boxes, one per verified engine, each with its own directory
// and address space. Whisper keeps 768 MiB, only Parakeet gets 1536 MiB (its
// memory-mapped model counts in full), tinyasr 256 MiB. Nothing else differs, and neither USB
// nor the model can choose a path, program or limit.
//
// The child gets the WAV pipe as stdin, the result pipe as stdout, /dev/null
// as stderr and nothing else. Without LAB_TEST: own network namespace,
// chroot into the RAM copy, no groups, own UID, no_new_privs, a seccomp
// filter against network and debugging calls and resource limits. Returns
// the child's pid or -1; *in_fd and *out_fd are the parent's pipe ends.
#include <signal.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#ifndef LAB_TEST
// Refuse network and debugging calls. The network namespace already has no
// interfaces; this is a second barrier. Constants from the Linux UAPI.
struct stt_filter { unsigned short code; unsigned char jt,jf; unsigned k; };
struct stt_fprog { unsigned short len; struct stt_filter *filter; };
#define STT_LD(off) {0x20,0,0,(off)}
#define STT_DENY(nr) {0x15,0,1,(nr)},{0x06,0,0,0x00050000u|EACCES}
static const struct stt_filter stt_rules[]={
    STT_LD(4),{0x15,1,0,0xc00000b7u},{0x06,0,0,0},       // arch AArch64 or kill
    STT_LD(0),
    STT_DENY(SYS_socket),STT_DENY(SYS_socketpair),STT_DENY(SYS_connect),
    STT_DENY(SYS_bind),STT_DENY(SYS_listen),STT_DENY(SYS_accept),STT_DENY(SYS_accept4),
    STT_DENY(SYS_ptrace),STT_DENY(SYS_mount),STT_DENY(SYS_setns),STT_DENY(SYS_unshare),
    {0x06,0,0,0x7fff0000u}
};
static int stt_seccomp(void){
    struct stt_fprog prog={sizeof stt_rules/sizeof stt_rules[0],(struct stt_filter*)stt_rules};
    return prctl(PR_SET_SECCOMP,2,&prog,0,0);
}
// tests/stt_sandbox.c replaces both under qemu-user only: qemu refuses every
// seccomp filter, and it fakes /proc/cpuinfo (read by ggml for its CPU name)
// through a temporary file that a size limit of 0 kills. The service always
// uses the filter and the limit 0; in its chroot /proc/cpuinfo is absent.
#ifndef STT_SECCOMP_APPLY
#define STT_SECCOMP_APPLY stt_seccomp
#endif
#ifndef STT_FILE_LIMIT
#define STT_FILE_LIMIT 0
#endif
#endif
#ifndef STT_RAM_B
#define STT_RAM_B STT_RAM "-b"
#endif
#ifndef STT_RAM_C
#define STT_RAM_C STT_RAM "-c"
#endif
static const struct stt_box { const char *root,*engine,*model; long as_mib; } stt_boxes[3]={
    {STT_RAM,STT_RAM "/engine",STT_RAM "/model",768},
    {STT_RAM_B,STT_RAM_B "/engine",STT_RAM_B "/model",1536},
    {STT_RAM_C,STT_RAM_C "/engine",STT_RAM_C "/model",256},
};
// M12: threads of the Parakeet worker. 4 is the reference and the default. A
// signed USB command may choose 2, 4 or 6, kept by lab_settings.h.
// The other two always get STT_THREADS.
static int stt_b_threads=STT_THREADS;
static int stt_threads_ok(int n){return n==2 || n==4 || n==6;}
static int stt_threads_for(int which){return which==1 && stt_threads_ok(stt_b_threads)?stt_b_threads:STT_THREADS;}
static pid_t stt_exec_box(int which,int *in_fd,int *out_fd){
    if(which<0 || which>2)return -1;
    const struct stt_box *box=&stt_boxes[which];
    int in[2],out[2];
    if(pipe(in))return -1;
    if(pipe(out)){close(in[0]);close(in[1]);return -1;}
    char threads[4];
    snprintf(threads,sizeof threads,"%d",stt_threads_for(which));
    pid_t pid=fork();
    if(!pid){
        char *empty[]={NULL};
        if(setpgid(0,0) || dup2(in[0],0)<0 || dup2(out[1],1)<0)_exit(125);
        int null=open("/dev/null",O_WRONLY);
        if(null<0 || dup2(null,2)<0)_exit(125);
        for(int i=3;i<1024;i++)close(i);
        if(prctl(PR_SET_PDEATHSIG,SIGKILL,0,0,0) || getppid()==1)_exit(126);
#ifdef LAB_TEST
        // The verified RAM copy, as on the device, only without the sandbox.
        execle(box->engine,"engine",box->model,threads,(char*)0,empty);
#else
        struct rlimit mem={box->as_mib*1024*1024,box->as_mib*1024*1024},cpu={120,120},none={0,0},
                      written={STT_FILE_LIMIT,STT_FILE_LIMIT},files={8,8},procs={16,16};
        if(syscall(SYS_unshare,0x40000000L) ||   // CLONE_NEWNET
           chroot(box->root) || chdir("/") ||
           setrlimit(RLIMIT_AS,&mem) || setrlimit(RLIMIT_CPU,&cpu) || setrlimit(RLIMIT_FSIZE,&written) ||
           setrlimit(RLIMIT_CORE,&none) || setrlimit(RLIMIT_NOFILE,&files) || setrlimit(RLIMIT_NPROC,&procs) ||
           setgroups(0,NULL) || setgid(STT_UID) || setuid(STT_UID) ||
           // Changing credentials clears the parent-death signal. Rearm it.
           prctl(PR_SET_PDEATHSIG,SIGKILL,0,0,0) || getppid()==1 ||
           prctl(PR_SET_NO_NEW_PRIVS,1,0,0,0) || STT_SECCOMP_APPLY())_exit(126);
        execle("/engine","engine","/model",threads,(char*)0,empty);
#endif
        _exit(127);
    }
    close(in[0]);close(out[1]);
    if(pid<0){close(in[1]);close(out[0]);return -1;}
    setpgid(pid,pid);
    *in_fd=in[1];*out_fd=out[0];
    return pid;
}
__attribute__((unused)) static pid_t stt_exec(int *in_fd,int *out_fd){return stt_exec_box(0,in_fd,out_fd);}
