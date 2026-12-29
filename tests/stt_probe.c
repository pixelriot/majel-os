// M09: stands in for the engine inside the production sandbox and reports
// what it can reach. Used by tests/stt_sandbox.sh only.
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/ptrace.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <netinet/in.h>
extern char **environ;
int main(int argc,char **argv){
    printf("ARGV %d %s %s\n",argc,argc>1?argv[1]:"-",argc>2?argv[2]:"-");
    int env=0;for(char **e=environ;*e;e++)env++;
    printf("ENV %d\n",env);
    gid_t groups[8];
    printf("ID %d %d %d %d GROUPS %d\n",getuid(),geteuid(),getgid(),getegid(),getgroups(8,groups));
    printf("FDS");
    for(int i=0;i<64;i++)if(fcntl(i,F_GETFD)!=-1)printf(" %d",i);
    printf("\n");
    errno=0;int s=socket(AF_INET,SOCK_STREAM,0);printf("SOCKET_INET %d %d\n",s,errno);
    errno=0;s=socket(AF_UNIX,SOCK_STREAM,0);printf("SOCKET_UNIX %d %d\n",s,errno);
    // Without the filter (qemu-user only) the namespace must still block.
    int c=socket(AF_INET,SOCK_DGRAM,0);
    struct sockaddr_in to={.sin_family=AF_INET,.sin_port=htons(53),.sin_addr.s_addr=htonl(0x01010101)};
    errno=0;int cr=c<0?-1:connect(c,(struct sockaddr*)&to,sizeof to);
    printf("CONNECT %d %d\n",cr,c<0?-1:errno);
    if(c>=0)close(c);
    errno=0;long p=ptrace(PTRACE_TRACEME,0,0,0);printf("PTRACE %ld %d\n",p,errno);
    errno=0;int d=open("/dev/null",O_RDONLY);printf("DEV %d %d\n",d,errno);
    errno=0;d=open("/dev/block/sda18",O_RDONLY);printf("BLOCK %d %d\n",d,errno);
    errno=0;d=open("/sys/class/power_supply/battery/capacity",O_RDONLY);printf("SYS %d %d\n",d,errno);
    errno=0;d=open("/new",O_WRONLY|O_CREAT,0600);printf("CREATE %d %d\n",d,errno);
    errno=0;d=open("/model",O_WRONLY);printf("MODEL_WRITE %d %d\n",d,errno);
    errno=0;d=open("/model",O_RDONLY);printf("MODEL_READ %d %d\n",d>=0,errno);
    printf("ROOT");
    DIR *dir=opendir("/");
    struct dirent *de;
    while(dir && (de=readdir(dir)))if(de->d_name[0]!='.')printf(" %s",de->d_name);
    printf("\n");
    struct rlimit r;
    getrlimit(RLIMIT_AS,&r);printf("AS %lu\n",(unsigned long)r.rlim_cur);
    getrlimit(RLIMIT_FSIZE,&r);printf("FSIZE %lu\n",(unsigned long)r.rlim_cur);
    char data[512];ssize_t n,total=0;
    while((n=read(0,data,sizeof data))>0)total+=n;
    printf("STDIN %zd\n",total);
    return 0;
}
