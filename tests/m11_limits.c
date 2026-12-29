// M11: the limits of both boxes in boot/lab_stt_spawn.h on a real kernel.
// Two roles in one static host binary, see tests/m11_sandbox.sh:
//   limits <0|1>     run the production sandbox of that engine
//   engine /model 4  stand-in for the engine inside: reports what it gets
// The copy under test only has the seccomp architecture replaced by x86-64.
#define _GNU_SOURCE
#define STT_RAM "/run/stt"
#define STT_UID 65533
#define STT_THREADS 4
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/ptrace.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sched.h>
#include <sys/wait.h>
#include "lab_stt_spawn.h"
extern char **environ;
static unsigned long limit(int what){struct rlimit r;getrlimit(what,&r);return r.rlim_cur==r.rlim_max?r.rlim_cur:~0UL;}
static int maps(size_t mib){
    void *p=mmap(NULL,mib<<20,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_NORESERVE,-1,0);
    if(p==MAP_FAILED)return 0;
    munmap(p,mib<<20);return 1;
}
static int engine(int argc,char **argv){
    char text[64]={0};
    gid_t groups[8];
    int fds=0,f=open("/model",O_RDONLY);
    if(f>=0){if(read(f,text,sizeof text-1)<0)text[0]=0;close(f);}
    for(int i=0;i<1024;i++)fds+=fcntl(i,F_GETFD)!=-1;
    printf("ARGV %d %s %s ENV %d FDS %d\n",argc,argv[1],argv[2],environ[0]!=NULL,fds);
    printf("ID %d %d %d GROUPS %d NNP %d SECCOMP %d\n",getuid(),geteuid(),getgid(),getgroups(8,groups),
        prctl(PR_GET_NO_NEW_PRIVS,0,0,0,0),prctl(PR_GET_SECCOMP,0,0,0,0));
    printf("LIMITS AS %lu CPU %lu FSIZE %lu CORE %lu NOFILE %lu NPROC %lu\n",limit(RLIMIT_AS)>>20,limit(RLIMIT_CPU),
        limit(RLIMIT_FSIZE),limit(RLIMIT_CORE),limit(RLIMIT_NOFILE),limit(RLIMIT_NPROC));
    printf("MAPS 700 %d 1000 %d 1400 %d 1600 %d\n",maps(700),maps(1000),maps(1400),maps(1600));
    errno=0;int s=socket(AF_INET,SOCK_STREAM,0);printf("SOCKET %d %d",s,errno);
    errno=0;long p=ptrace(PTRACE_TRACEME,0,0,0);printf(" PTRACE %ld %d",p,errno);
    errno=0;int u=unshare(0x10000000);printf(" UNSHARE %d %d\n",u,errno);
    errno=0;int d=open("/new",O_WRONLY|O_CREAT,0600);printf("CREATE %d %d",d,errno);
    errno=0;d=open("/model",O_WRONLY);printf(" WRITE %d %d",d,errno);
    errno=0;d=open("/run/stt/model",O_RDONLY);printf(" OTHER %d %d",d,errno);
    errno=0;d=open("/dev/null",O_RDONLY);printf(" DEV %d %d\n",d,errno);
    printf("MODEL %s\n",text);
    return 0;
}
int main(int argc,char **argv){
    if(!strcmp(argv[0],"engine"))return argc==3?engine(argc,argv):9;
    signal(SIGPIPE,SIG_IGN);
    int which=argc>1?atoi(argv[1]):-1,in,out,status;
    int extra=socket(AF_INET,SOCK_DGRAM,0);          // must not be inherited
    pid_t pid=stt_exec_box(which,&in,&out);
    if(pid<0){puts("REFUSED");return 0;}
    close(in);
    char buf[2048];ssize_t n;
    while((n=read(out,buf,sizeof buf))>0)fwrite(buf,1,n,stdout);
    waitpid(pid,&status,0);
    printf("STATUS %d\n",WIFEXITED(status)?WEXITSTATUS(status):-WTERMSIG(status));
    close(extra);
    return 0;
}
