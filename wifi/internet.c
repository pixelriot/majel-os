// Fixed destination. Only the dedicated HTTPS image sends an HTTP request.
#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <poll.h>
#include <unistd.h>

#ifdef GALAXY_HTTPS
#include "https.h"
#endif

static int eligible(unsigned ip){
    unsigned a=ip>>24,b=(ip>>16)&255;
    return a && a<224 && a!=10 && a!=127 &&
        !(a==100 && b>=64 && b<=127) && !(a==169 && b==254) &&
        !(a==172 && b>=16 && b<=31) && !(a==192 && b==168) &&
        !(a==198 && (b==18 || b==19)) &&
        ip>>8!=0xc00000 && ip>>8!=0xc00002 && ip>>8!=0xc63364 && ip>>8!=0xcb0071;
}

static int reachable(const struct addrinfo *addr){
    int fd=socket(AF_INET,SOCK_STREAM|SOCK_NONBLOCK,0);
    if(fd<0)return -1;
    int ok=connect(fd,addr->ai_addr,addr->ai_addrlen)==0;
    if(!ok && errno==EINPROGRESS){
        struct pollfd p={.fd=fd,.events=POLLOUT};
        int error=-1;
        socklen_t len=sizeof error;
        ok=poll(&p,1,3000)>0 && (p.revents&POLLOUT) &&
           getsockopt(fd,SOL_SOCKET,SO_ERROR,&error,&len)==0 && !error;
    }
    if(ok)return fd;
    if(fd>=0)close(fd);
    return -1;
}

#ifdef GALAXY_HTTPS
int main(int argc,char **argv){
#ifdef GALAXY_API
    if(argc==3 && !strcmp(argv[2],"stt")){transcribe=use_api=1;argc--;}
    else if(argc==3 && !strcmp(argv[2],"ai")){use_api=1;argc--;}
#ifdef GALAXY_APP
    else if(argc==3 && !strcmp(argv[2],"app")){app_mode=use_api=1;argc--;}
    else if(argc==3 && !strcmp(argv[2],"make")){app_mode=2;use_api=1;argc--;}
#endif
    else if(argc==3 && !strcmp(argv[2],"tts")){speak_mode=use_api=1;argc--;}
#endif
    if(argc!=2 || strlen(argv[1])!=10 || strspn(argv[1],"0123456789")!=10)return 20;
    time_t now=strtoll(argv[1],NULL,10);
    if(now<1704067200 || now>=4102444800LL)return 20;
#ifdef GALAXY_API
    api_time=now;
#endif
#else
int main(void){
#endif
#ifdef GALAXY_APP
    alarm(app_mode?58:use_api?33:19);       // a whole program takes the model longer
#elif defined(GALAXY_API)
    alarm(use_api?33:19);
#else
    alarm(19);
#endif
    struct addrinfo hints={.ai_family=AF_INET,.ai_socktype=SOCK_STREAM},*list=NULL;
    if(getaddrinfo("api.openai.com","443",&hints,&list))return 10;
    int result=11,tries=0;
    for(struct addrinfo *a=list;a && tries<2;a=a->ai_next){
        struct sockaddr_in *v4=(void*)a->ai_addr;
        if(!eligible(ntohl(v4->sin_addr.s_addr)))continue;
        tries++;
        int fd=reachable(a);
        if(fd<0){result=12;continue;}
#ifdef GALAXY_HTTPS
        result=https_probe(fd,now);
#else
        result=0;
#endif
        close(fd);
        break;
    }
    freeaddrinfo(list);
    return result;
}
