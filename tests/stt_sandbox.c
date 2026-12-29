// M09: run the production sandbox of the local worker (boot/lab_stt_spawn.h,
// without LAB_TEST) as root in an ARM64 container. See tests/stt_sandbox.sh.
//   sandbox <wav>   start the worker exactly as the service does, send the
//                   WAV, print its output and exit status
//   sandbox <wav> 1 the same in the Parakeet box (M11)
//   sandbox --bpf   run the seccomp program through a BPF interpreter
// qemu-user refuses every seccomp filter (EINVAL). Only then is the filter
// skipped here and its logic checked with --bpf instead, and the file size
// limit is 1 MB instead of 0 (qemu writes its fake /proc/cpuinfo to a file). A real kernel
// returns EFAULT for the probe below and the filter is applied as on the
// device. An extra socket and file check that nothing is inherited.
#define STT_RAM "/run/stt"
#define STT_UID 65533
#define STT_THREADS 4
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/wait.h>
static int qemu_user;
static int stt_seccomp(void);
static int seccomp_or_skip(void){return qemu_user?0:stt_seccomp();}
#define STT_SECCOMP_APPLY seccomp_or_skip
#define STT_FILE_LIMIT (qemu_user?1048576:0)
#include "../boot/lab_stt_spawn.h"

// Classic BPF as seccomp runs it: LD W ABS, JEQ K, RET K.
static unsigned bpf(int nr,unsigned arch){
    unsigned a=0;
    unsigned n=sizeof stt_rules/sizeof stt_rules[0];
    for(unsigned pc=0;pc<n;pc++){
        const struct stt_filter *f=&stt_rules[pc];
        if(f->code==0x20)a=f->k==0?(unsigned)nr:f->k==4?arch:0xdeadu;
        else if(f->code==0x15)pc+=a==f->k?f->jt:f->jf;
        else if(f->code==0x06)return f->k;
        else return 0xbadu;
    }
    return 0xbadu;
}
static int check_bpf(void){
    const unsigned aa64=0xc00000b7u,deny=0x00050000u|EACCES,allow=0x7fff0000u;
    const int denied[]={SYS_socket,SYS_socketpair,SYS_connect,SYS_bind,SYS_listen,SYS_accept,
                        SYS_accept4,SYS_ptrace,SYS_mount,SYS_setns,SYS_unshare};
    const int allowed[]={SYS_read,SYS_write,SYS_openat,SYS_close,SYS_mmap,SYS_munmap,SYS_brk,
                         SYS_futex,SYS_clone,SYS_execve,SYS_exit_group,SYS_fstat,SYS_lseek,
                         SYS_sendto,SYS_recvfrom};
    int bad=0;
    for(unsigned i=0;i<sizeof denied/sizeof*denied;i++)if(bpf(denied[i],aa64)!=deny){printf("BPF DENY %d\n",denied[i]);bad=1;}
    for(unsigned i=0;i<sizeof allowed/sizeof*allowed;i++)if(bpf(allowed[i],aa64)!=allow){printf("BPF ALLOW %d\n",allowed[i]);bad=1;}
    // 32-bit ARM, x86-64 and AArch64 big endian are killed, whatever the number.
    const unsigned other[]={0x40000028u,0xc000003eu,0x800000b7u};
    for(unsigned i=0;i<3;i++)if(bpf(SYS_read,other[i])!=0 || bpf(SYS_socket,other[i])!=0){printf("BPF ARCH %x\n",other[i]);bad=1;}
    printf(bad?"BPF FAIL\n":"BPF OK %u rules\n",(unsigned)(sizeof stt_rules/sizeof stt_rules[0]));
    return bad;
}
static unsigned char buf[400000];
int main(int argc,char **argv){
    if(argc>1 && !strcmp(argv[1],"--bpf"))return check_bpf();
    signal(SIGPIPE,SIG_IGN);                    // as in the service
    errno=0;
    if(prctl(PR_SET_SECCOMP,2,NULL,0,0)==0)return 5;
    qemu_user=errno==EINVAL;
    printf("SECCOMP %s\n",qemu_user?"QEMU":"KERNEL");
    int spare=socket(AF_INET,SOCK_DGRAM,0);     // like a service socket
    int file=open("/etc/hostname",O_RDONLY);
    if(spare<0 || file<0)return 2;
    int in,out;
    pid_t pid=stt_exec_box(argc>2?atoi(argv[2]):0,&in,&out);
    if(pid<0)return 3;
    size_t n=0;
    if(argc>1){
        FILE *f=fopen(argv[1],"rb");
        if(!f)return 4;
        n=fread(buf,1,sizeof buf,f);
        fclose(f);
    }
    for(size_t w=0;w<n;){
        ssize_t m=write(in,buf+w,n-w);
        if(m<=0)break;
        w+=m;
    }
    close(in);
    fflush(stdout);
    ssize_t r;
    while((r=read(out,buf,sizeof buf))>0)fwrite(buf,1,r,stdout);
    int status;
    waitpid(pid,&status,0);
    if(WIFEXITED(status))printf("EXIT %d\n",WEXITSTATUS(status));
    else printf("SIGNAL %d\n",WTERMSIG(status));
    return 0;
}
