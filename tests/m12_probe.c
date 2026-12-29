// M12 host probe for the pinned Parakeet model (transcribe.cpp, x86 build of
// the same sources). Where does a run spend its time, and can the backend
// stream this model? Not a worker, never installed. With --text it
// also prints the text of the synthetic clips for tests/m12_trim.py.
//   m12_probe <model.gguf> <threads> [--text] <wav>...
#include "transcribe.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static void quiet(transcribe_log_level level,const char *text,void *data){(void)level;(void)text;(void)data;}
static double ms(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec*1e3+t.tv_nsec/1e6;}
int main(int argc,char **argv){
    if(argc<4)return 2;
    transcribe_log_set(quiet,NULL);
    struct transcribe_model_load_params lp;transcribe_model_load_params_init(&lp);lp.backend=TRANSCRIBE_BACKEND_CPU;
    struct transcribe_session_params sp;transcribe_session_params_init(&sp);sp.n_threads=atoi(argv[2]);
    struct transcribe_model *m=NULL;
    struct transcribe_session *s=NULL;
    double t0=ms();
    if(transcribe_model_load_file(argv[1],&lp,&m)!=TRANSCRIBE_OK || transcribe_session_init(m,&sp,&s)!=TRANSCRIBE_OK)return 3;
    printf("LOAD %.0f\n",ms()-t0);
    struct transcribe_capabilities caps;transcribe_capabilities_init(&caps);
    if(transcribe_model_get_capabilities(m,&caps)!=TRANSCRIBE_OK)return 4;
    struct transcribe_run_params rp;transcribe_run_params_init(&rp);
    rp.task=TRANSCRIBE_TASK_TRANSCRIBE;rp.timestamps=TRANSCRIBE_TIMESTAMPS_NONE;
    struct transcribe_stream_params st;transcribe_stream_params_init(&st);
    printf("STREAM supported=%d begin_status=%d\n",caps.supports_streaming,(int)transcribe_stream_begin(s,&rp,&st));
    transcribe_stream_reset(s);
    static unsigned char wav[320044];static float pcm[160000];
    int text=!strcmp(argv[3],"--text");
    for(int a=3+text;a<argc;a++){
        FILE *f=fopen(argv[a],"rb");
        if(!f)return 5;
        int n=((int)fread(wav,1,sizeof wav,f)-44)/2;fclose(f);
        for(int i=0;i<n;i++)pcm[i]=(short)(wav[44+2*i]|wav[45+2*i]<<8)/32768.f;
        transcribe_reset_timings(s);
        t0=ms();
        int rc=transcribe_run(s,pcm,n,&rp);
        double total=ms()-t0;
        struct transcribe_timings t;transcribe_timings_init(&t);transcribe_get_timings(s,&t);
        printf("RUN clip_ms=%d rc=%d total=%.0f mel=%.0f encode=%.0f decode=%.0f\n",n/16,rc,total,t.mel_ms,t.encode_ms,t.decode_ms);
        if(text)printf("TEXT %s\t%s\n",argv[a],transcribe_full_text(s));
    }
    transcribe_session_free(s);
    transcribe_model_free(m);
    return 0;
}
