// One authenticated session, at most four views. No remote commands.
#include <arpa/inet.h>
#include <openssl/ssl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/prctl.h>

extern int show_screen(char *frame, int size);
extern int wait_for_tap(void);
static unsigned char key[32];

static unsigned int supply(SSL *ssl,const char *identity,unsigned char *out,unsigned int cap){
    if(!identity || strcmp(identity,"tp-screen") || cap<sizeof key)return 0;
    memcpy(out,key,sizeof key);
    return sizeof key;
}

int main(void){
    // Parent supplies the local interface address and a random, per-boot PSK.
    signal(SIGPIPE,SIG_IGN);
    alarm(12);
    struct sockaddr_in local={.sin_family=AF_INET};
    if(read(0,&local.sin_addr,4)!=4 || read(0,key,sizeof key)!=sizeof key)return 10;
    close(0);
    int listener=socket(AF_INET,SOCK_STREAM,0);
    socklen_t len=sizeof local;
    if(listener<0 || bind(listener,(void*)&local,len) || listen(listener,1) ||
       getsockname(listener,(void*)&local,&len))return 11;
    SSL_CTX *ctx=SSL_CTX_new(TLS_server_method());
    if(!ctx || !SSL_CTX_set_min_proto_version(ctx,TLS1_3_VERSION) ||
       !SSL_CTX_set_max_proto_version(ctx,TLS1_3_VERSION) ||
       !SSL_CTX_set_ciphersuites(ctx,"TLS_AES_128_GCM_SHA256"))return 12;
    SSL_CTX_set_num_tickets(ctx,0);
    SSL_CTX_set_psk_server_callback(ctx,supply);
    if(dprintf(1,"WIFI PEER %08x%04x\n",ntohl(local.sin_addr.s_addr),ntohs(local.sin_port))<0)return 13;
    close(1);
    int peer=accept(listener,NULL,NULL);
    close(listener);
    SSL *s=SSL_new(ctx);
    if(peer<0 || !s || !SSL_set_fd(s,peer) || SSL_accept(s)!=1)return 14;
    OPENSSL_cleanse(key,sizeof key);
    char frame[2048];
    for(int view=0;view<4;view++){
        int used=0;
        for(;;){
            if(used==(int)sizeof frame)return 18;
            int n=SSL_read(s,frame+used,sizeof frame-used);
            if(n<=0)return 15;
            used+=n;
            if(used>=5 && !memcmp(frame+used-5,"SHOW\n",5))break;
        }
        if(!show_screen(frame,used))return 16;
        if(SSL_write(s,"ACK SHOW\n",9)!=9)return 17;
        char receipt;
        if(SSL_read(s,&receipt,1)!=1)return 19;
        if(receipt=='K'){
            SSL_shutdown(s);
            return 0;
        }
        if(receipt!='T' || view==3)return 19;
        if(!view)alarm(45);
        int tap=wait_for_tap();
        if(tap<0)return 20;
        if(!tap)return 21;
        if(SSL_write(s,"TAP\n",4)!=4)return 22;
    }
    return 18;
}
