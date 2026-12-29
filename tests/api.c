#include <openssl/ssl.h>
#include <errno.h>
#include <unistd.h>
#include <string.h>
#include "../audio/wav16.h"
static const char *simulated;
static size_t remaining;
// Test the production HTTP client with synthetic, deliberately fragmented TLS reads.
static int capture(SSL *s,const char *buf,int n){
    return write(2,buf,simulated && n>137?137:n);
}
static int fragment(SSL *s,char *buf,int n){
    if(!simulated)return read(3,buf,n<7?n:7);
    if(n>7)n=7;
    if(n>remaining)n=remaining;
    memcpy(buf,simulated,n);simulated+=n;remaining-=n;
    return n;
}
#define SSL_write capture
#define SSL_read fragment
#include "../wifi/api.h"
int main(int argc,char **argv){
    if(argc==2 && (!strcmp(argv[1],"wav") || !strcmp(argv[1],"wavn"))){
        static short pcm[960000];
        static unsigned char payload[320044];
        size_t used=0;
        while(used<sizeof pcm){
            ssize_t n=read(0,(char*)pcm+used,sizeof pcm-used);
            if(n<0)return 88;
            if(!n)break;
            used+=n;
        }
        if(used%4 || wav16(payload,45,pcm,1) || wav16(payload,sizeof payload,pcm,480001))return 89;
        int n=wav16(payload,sizeof payload,pcm,used/4);
        if(argv[1][3])wav16_normalize(payload,n);
        return n && write(1,payload,n)==n?0:90;
    }
    if(argc==2){
        transcribe=1;
        simulated=argv[1];remaining=strlen(simulated);
        return api_exchange(NULL);
    }
    if(dup2(0,3)<0)return 88;
    // stdin first contains credentials and question. Use an independent pipe.
    int p[2];
    if(pipe(p) || dup2(p[0],0)<0)return 89;
    // "ask <payload>" sends a spoken question with optional earlier turns,
    // "tts <text>" a speech synthesis whose PCM goes to stdout.
    if(getenv("API_TIME"))api_time=atol(getenv("API_TIME"));
    char fixture[9700];
    speak_mode=argc==3 && !strcmp(argv[1],"tts");
    int size=snprintf(fixture,sizeof fixture,"sk-fixtureonly\n%s",
        argc==3 && (!strcmp(argv[1],"ask") || speak_mode)?argv[2]:"Say \"hi\" in English");
    if(size<0 || size>=sizeof fixture || write(p[1],fixture,size)!=size)return 90;
    close(p[1]);
    return api_exchange(NULL);
}
