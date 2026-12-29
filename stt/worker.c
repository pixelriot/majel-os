// MAJEL local speech-to-text worker (M09). Static ARM64 binary, whisper.cpp.
//
// stdin:  one RIFF WAV, 16 kHz mono S16_LE, 46 to 320044 bytes, nothing else.
// argv:   majel-stt <model> [threads]
// stdout: "STT TIME <load ms> <inference ms>", "AI HEARD <UTF-8 original>"
//         and "AI TEXT <display form>", the same lines as the cloud client.
// exit:   0 text, 25 no transcript, 23 model unusable, 26 bad input,
//         27 inference failed, 18 output failed.
//
// No network, no files except the model, no key. The service runs it in an
// empty chroot without devices and a network namespace, see boot/lab_stt.h.
#include "whisper.h"
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "../boot/glyphs.h"

enum { WAV_MAX=320044, HEARD_MAX=400, SAMPLES_MAX=(WAV_MAX-44)/2 };
static unsigned char wav[WAV_MAX+1];
static float pcm[SAMPLES_MAX];
static char raw[2048],heard[HEARD_MAX+1],shown[301];

static void wipe(void *p,size_t n){
    volatile unsigned char *v=p;
    while(n--)*v++=0;
}
static void wipe_all(void){
    wipe(wav,sizeof wav);wipe(pcm,sizeof pcm);
    wipe(raw,sizeof raw);wipe(heard,sizeof heard);wipe(shown,sizeof shown);
}
static long ms(void){
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC,&t);
    return t.tv_sec*1000+t.tv_nsec/1000000;
}
static void quiet(enum ggml_log_level level,const char *text,void *data){
    (void)level;(void)text;(void)data;
}
static unsigned le32(const unsigned char *p){
    return p[0]|(unsigned)p[1]<<8|(unsigned)p[2]<<16|(unsigned)p[3]<<24;
}
// Same header check as the cloud client in wifi/transcribe.h.
static int read_wav(void){
    static const char format[]="WAVEfmt \020\0\0\0\1\0\1\0\200\076\0\0\0\175\0\0\2\0\020\0data";
    size_t used=0;
    for(;;){
        ssize_t got=read(0,wav+used,sizeof wav-used);
        if(got<0 && errno==EINTR)continue;
        if(got<0)return -1;
        if(!got)break;
        used+=got;
        if(used==sizeof wav)return -1;
    }
    if(used<46 || used>WAV_MAX || (used&1) || memcmp(wav,"RIFF",4) || le32(wav+4)!=used-8 ||
       memcmp(wav+8,format,sizeof format-1) || le32(wav+40)!=used-44)return -1;
    int n=(used-44)/2;
    for(int i=0;i<n;i++)pcm[i]=(short)(wav[44+2*i]|wav[45+2*i]<<8)/32768.0f;
    return n;
}
// Original wording: valid UTF-8, no control characters, single spaces.
// Matches plain_text() in wifi/api.h.
static int plain_text(const unsigned char *s,char *out,int cap){
    int n=0;
    while(*s){
        unsigned c=*s;
        int len=c<0x80?1:(c&0xe0)==0xc0 && c>=0xc2?2:(c&0xf0)==0xe0?3:(c&0xf8)==0xf0 && c<=0xf4?4:0;
        int ok=len>0;
        for(int i=1;ok && i<len;i++)ok=(s[i]&0xc0)==0x80;
        if(ok && len==3)ok=!(c==0xe0 && s[1]<0xa0) && !(c==0xed && s[1]>=0xa0);
        if(ok && len==4)ok=!(c==0xf0 && s[1]<0x90) && !(c==0xf4 && s[1]>=0x90);
        if(!ok){s++;continue;}
        if(len==1 && (c<32 || c==127))c=' ';
        if(len==1 && c==' '){
            if(n && out[n-1]!=' ' && n<cap)out[n++]=' ';
            s++;continue;
        }
        if(n+len>cap)break;
        for(int i=0;i<len;i++)out[n++]=s[i];
        s+=len;
    }
    while(n && out[n-1]==' ')n--;
    out[n]=0;
    return n;
}
// Display form: German glyphs, uppercase, safe ASCII subset, single spaces,
// at most 150 cells. Matches render() in wifi/api.h.
static int render(const unsigned char *s,char out[301]){
    int n=0,cells=0;
    while(*s && cells<150){
        int c=next_cell(&s);
        if(c>=128){
            out[n++]=(char)0xc3;
            out[n++]=(char)(0x80 | (c&63));
        }else{
            c=c<0?' ':toupper(c);
            if(!strchr("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789+./%-,?!:",c))c=' ';
            if(c==' ' && (!n || out[n-1]==' '))continue;
            out[n++]=c;
        }
        cells++;
    }
    while(n && out[n-1]==' ')n--;
    out[n]=0;
    return n;
}
// Remove [..], (..) and *..* annotations such as "[Musik]".
static void strip_notes(char *s){
    char *w=s;
    for(char *r=s;*r;){
        char close=*r=='['?']':*r=='('?')':*r=='*'?'*':0;
        char *end=close?strchr(r+1,close):NULL;
        if(end){r=end+1;*w++=' ';continue;}
        *w++=*r++;
    }
    *w=0;
}
// Whisper invents text for silence, especially with a prompt. Require at
// least 100 ms of 20 ms frames above -40 dBFS RMS (the endpoint detector on
// the device starts far higher). Room noise in the tests stays below it.
static int voiced(int n){
    int loud=0;
    for(int f=0;f+320<=n;f+=320){
        double e=0;
        for(int i=f;i<f+320;i++)e+=pcm[i]*pcm[i];
        if(e/320>1e-4)loud++;              // RMS 0.01 = -40 dBFS
    }
    return loud>=5;
}
// Whisper can loop on short clips ("ZEIG MIR DEN RAM. ZEIG MIR DEN RAM. ...").
// Keep a sentence only if it differs from the one before. Letters and digits
// decide, case and punctuation do not.
static int same_words(const char *a,size_t na,const char *b,size_t nb){
    size_t i=0,j=0;
    for(;;){
        while(i<na && !isalnum((unsigned char)a[i]) && (unsigned char)a[i]<0x80)i++;
        while(j<nb && !isalnum((unsigned char)b[j]) && (unsigned char)b[j]<0x80)j++;
        if(i==na || j==nb)return i==na && j==nb;
        if(tolower((unsigned char)a[i])!=tolower((unsigned char)b[j]))return 0;
        i++;j++;
    }
}
static void collapse_repeats(char *s){
    char out[HEARD_MAX+1];
    size_t n=0,len=strlen(s);
    const char *prev=NULL;size_t prev_len=0;
    for(size_t start=0;start<len;){
        size_t end=start;
        while(end<len && !((s[end]=='.' || s[end]=='?' || s[end]=='!') && (end+1==len || s[end+1]==' ')))end++;
        if(end<len)end++;
        const char *cur=s+start;size_t cur_len=end-start;
        while(cur_len && *cur==' '){cur++;cur_len--;}
        if(cur_len && !(prev && same_words(prev,prev_len,cur,cur_len))){
            if(n && n<HEARD_MAX)out[n++]=' ';
            for(size_t k=0;k<cur_len && n<HEARD_MAX;k++)out[n++]=cur[k];
            prev=cur;prev_len=cur_len;
        }
        start=end;
    }
    out[n]=0;
    memcpy(s,out,n+1);
    wipe(out,sizeof out);
}
// Whisper's known subtitle phrases on noise. The whole transcript only.
static int phantom(const char *display){
    static const char *const known[]={
        "UNTERTITEL","UNTERTITELUNG","VIELEN DANK FÜRS ZUSCHAUEN","VIELEN DANK FÜR IHRE AUFMERKSAMKEIT",
        "DANKE FÜRS ZUSCHAUEN","BIS ZUM NÄCHSTEN MAL","TSCHÜSS","COPYRIGHT",
        "AMARA.ORG","SWR 20","ZDF",0
    };
    // Both sides are UTF-8 display form.
    for(int i=0;known[i];i++)
        if(!strncmp(display,known[i],strlen(known[i])))return 1;
    return 0;
}

int main(int argc,char **argv){
    if(argc<2 || argc>3)return 26;
    int threads=argc==3?atoi(argv[2]):4;
    if(threads<1 || threads>8)return 26;
    int rc=26;
    whisper_log_set(quiet,NULL);
    int n=read_wav();
    if(n<1600){wipe_all();return n<0?26:25;}   // under 0.1 s
    if(!voiced(n)){wipe_all();return 25;}
    long t0=ms();
    struct whisper_context_params cp=whisper_context_default_params();
    cp.use_gpu=false;
    cp.flash_attn=false;
    struct whisper_context *ctx=whisper_init_from_file_with_params(argv[1],cp);
    if(!ctx){wipe_all();return 23;}
    long t1=ms();
    struct whisper_full_params p=whisper_full_default_params(WHISPER_SAMPLING_GREEDY);
    p.n_threads=threads;
    p.language="de";
    p.translate=false;
    p.detect_language=false;
    p.no_context=true;
    p.no_timestamps=true;
    p.single_segment=true;
    p.print_special=p.print_progress=p.print_realtime=p.print_timestamps=false;
    p.suppress_blank=true;
    p.suppress_nst=true;
    p.temperature_inc=0.0f;      // no repeated decoding: bounded time
    p.greedy.best_of=1;
    // About 7 tokens per second of German speech, plus a margin. Bounds both
    // the time and a loop that the collapse below would have to clean up.
    p.max_tokens=12+n/16000*7;
    // Short clips need only part of the 30 s encoder window. 1500 frames are
    // 30 s, one frame is 20 ms. Keep a margin and a floor.
    int frames=n/320+64;
    p.audio_ctx=frames<256?256:frames>1500?0:frames;
    // Only the closed command vocabulary of boot/lab_command.h as context.
    p.initial_prompt="Computer, zeig mir den RAM, die CPU und den Akku. Jetzt in Orange, Rot, Blau oder Grün.";
    // Tuning on the development host only. The service passes an empty environment.
    const char *v;
    if((v=getenv("MAJEL_STT_CTX")))p.audio_ctx=atoi(v);
    if((v=getenv("MAJEL_STT_PROMPT")))p.initial_prompt=*v=='-'?NULL:v;
    if((v=getenv("MAJEL_STT_BEAM")) && atoi(v)>1){
        p.strategy=WHISPER_SAMPLING_BEAM_SEARCH;p.beam_search.beam_size=atoi(v);
    }
    int fail=whisper_full(ctx,p,pcm,n);
    long t2=ms();
    if(fail){rc=27;goto done;}
    size_t used=0;
    int segments=whisper_full_n_segments(ctx);
    for(int i=0;i<segments;i++){
        if(whisper_full_get_segment_no_speech_prob(ctx,i)>0.8f)continue;
        const char *t=whisper_full_get_segment_text(ctx,i);
        size_t len=t?strlen(t):0;
        if(used+len+2>sizeof raw)break;
        memcpy(raw+used,t,len);used+=len;
        raw[used++]=' ';
    }
    raw[used]=0;
    strip_notes(raw);
    rc=25;
    if(!plain_text((const unsigned char*)raw,heard,HEARD_MAX))goto done;
    collapse_repeats(heard);
    if(!render((const unsigned char*)heard,shown) || phantom(shown))goto done;
    rc=printf("STT TIME %ld %ld\nAI HEARD %s\nAI TEXT %s\n",t1-t0,t2-t1,heard,shown)<0 || fflush(stdout)?18:0;
done:
    whisper_free(ctx);
    wipe_all();
    return rc;
}
