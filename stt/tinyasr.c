// Third local engine: tinyasr (German and French model, INT4 Zipformer). Same
// contract as the other workers (stt/worker.c, stt/parakeet.c), so the same
// sandbox and service path fit:
//
// stdin:  one RIFF WAV, 16 kHz mono S16_LE, 46 to 320044 bytes, nothing else.
// argv:   majel-tinyasr <model.tzf> [threads]
// stdout: "STT TIME <load ms> <inference ms>", "AI HEARD <UTF-8 original>"
//         and "AI TEXT <display form>".
// exit:   0 text, 25 no transcript, 23 model unusable, 26 bad input,
//         27 inference failed, 18 output failed.
//
// Always German: the model needs one fixed language and does not detect it.
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "../boot/glyphs.h"

enum { WAV_MAX=320044, HEARD_MAX=400, SAMPLES_MAX=(WAV_MAX-44)/2 };
static unsigned char wav[WAV_MAX+1];
static float pcm[SAMPLES_MAX];
static char raw[2048],heard[HEARD_MAX+1],shown[301];
#include "text.h"

extern void *majel_tiny_open(const unsigned char *model,size_t len,unsigned threads);
extern long majel_tiny_run(const void *m,const float *pcm,size_t n,char *out,size_t cap);

// The library keeps its own packed copy, the file is only mapped meanwhile.
static void *load(const char *path,int threads){
    struct stat st;
    void *m=NULL;
    int fd=open(path,O_RDONLY|O_CLOEXEC);
    if(fd<0)return NULL;
    if(!fstat(fd,&st) && st.st_size>0){
        void *file=mmap(NULL,st.st_size,PROT_READ,MAP_PRIVATE,fd,0);
        if(file!=MAP_FAILED){m=majel_tiny_open(file,st.st_size,threads);munmap(file,st.st_size);}
    }
    close(fd);
    return m;
}
int main(int argc,char **argv){
    if(argc<2 || argc>3)return 26;
    int threads=argc==3?atoi(argv[2]):4;
    if(threads<1 || threads>8)return 26;
    int n=read_wav();
    if(n<1600){wipe_all();return n<0?26:25;}   // under 0.1 s
    if(!voiced(n)){wipe_all();return 25;}
    long t0=ms();
    void *m=load(argv[1],threads);
    if(!m){wipe_all();return 23;}
    long t1=ms(),len=majel_tiny_run(m,pcm,n,raw,sizeof raw-1),t2=ms();
    int rc=27;
    if(len<0)goto done;
    raw[len]=0;
    strip_notes(raw);
    rc=25;
    if(!plain_text((const unsigned char*)raw,heard,HEARD_MAX))goto done;
    collapse_repeats(heard);
    if(!render((const unsigned char*)heard,shown) || phantom(shown))goto done;
    rc=printf("STT TIME %ld %ld\nAI HEARD %s\nAI TEXT %s\n",t1-t0,t2-t1,heard,shown)<0 || fflush(stdout)?18:0;
done:
    wipe_all();
    return rc;                                 // the process ends, nothing to free
}
