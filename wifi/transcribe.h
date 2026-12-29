#include <openssl/rand.h>
// The client runs once per recording. No audio or key in argv or on disk.
static int stt_send(SSL *s,const unsigned char *p,int n){
    while(n>0){
        int wrote=SSL_write(s,(const char*)p,n>16384?16384:n);
        if(wrote<=0)return 0;
        n-=wrote;p+=wrote;
    }
    return 1;
}
static unsigned int wav_size(const unsigned char *p){
    return p[0]|(unsigned)p[1]<<8|(unsigned)p[2]<<16|(unsigned)p[3]<<24;
}
static int send_recording(SSL *s){
    static unsigned char data[513+320044+1];
    static const char format[]="WAVEfmt \020\0\0\0\1\0\1\0\200\076\0\0\0\175\0\0\2\0\020\0data";
    char header[1536];
    int result=26;
    size_t used=0;
    while(used<sizeof data){
        ssize_t got=read(0,data+used,sizeof data-used);
        if(got<0 && errno==EINTR)continue;
        if(got<0)goto done;
        if(!got)break;
        used+=got;
    }
    unsigned char *lf=memchr(data,'\n',used);
    if(!lf || lf-data<12 || lf-data>512 || memcmp(data,"sk-",3))goto done;
    *lf=0;
    if(strspn((const char*)data,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")!=(size_t)(lf-data))goto done;
    unsigned char *wav=lf+1;
    size_t n=used-(wav-data);
    if(n<46 || n>320044 || (n&1) || memcmp(wav,"RIFF",4) ||
       wav_size(wav+4)!=n-8 || memcmp(wav+8,format,sizeof format-1) || wav_size(wav+40)!=n-44)goto done;
    // Random boundary for the binary multipart payload.
    unsigned char random[16];
    if(RAND_bytes(random,sizeof random)!=1)goto done;
    char boundary[33];
    for(int i=0;i<16;i++)snprintf(boundary+2*i,3,"%02x",random[i]);
    char fields[512],tail[48];
    int pre=snprintf(fields,sizeof fields,
        "--%s\r\nContent-Disposition: form-data; name=\"model\"\r\n\r\ngpt-transcribe\r\n"
        "--%s\r\nContent-Disposition: form-data; name=\"file\"; filename=\"voice.wav\"\r\n"
        "Content-Type: audio/wav\r\n\r\n",boundary,boundary);
    int post=snprintf(tail,sizeof tail,"\r\n--%s--\r\n",boundary);
    if(pre<=0 || pre>=sizeof fields || post<=0 || post>=sizeof tail)goto done;
    int len=snprintf(header,sizeof header,
        "POST /v1/audio/transcriptions HTTP/1.1\r\nHost: api.openai.com\r\n"
        "Authorization: Bearer %s\r\nContent-Type: multipart/form-data; boundary=%s\r\n"
        "Content-Length: %zu\r\nConnection: close\r\n\r\n",data,boundary,n+pre+post);
    if(len<=0 || len>=sizeof header)goto done;
    result=stt_send(s,(unsigned char*)header,len) && stt_send(s,(unsigned char*)fields,pre) &&
           stt_send(s,wav,n) && stt_send(s,(unsigned char*)tail,post)?0:18;
done:
    OPENSSL_cleanse(header,sizeof header);
    OPENSSL_cleanse(data,sizeof data);
    return result;
}
