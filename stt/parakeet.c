// M09b: comparison worker for NVIDIA Parakeet TDT 0.6B v3 with transcribe.cpp.
// Test only, not installed, not in the manifest. Same contract as the
// installed worker (stt/worker.c), so the same sandbox and service path fit:
//
// stdin:  one RIFF WAV, 16 kHz mono S16_LE, 46 to 320044 bytes, nothing else.
// argv:   majel-parakeet <model.gguf> [threads]
// stdout: "STT TIME <load ms> <inference ms>", "AI HEARD <UTF-8 original>"
//         and "AI TEXT <display form>".
// exit:   0 text, 25 no transcript, 23 model unusable, 26 bad input,
//         27 inference failed or incomplete, 18 output failed.
//
// M09d: transcribe.cpp reports a decode that stopped before end-of-stream as
// TRANSCRIBE_ERR_OUTPUT_TRUNCATED (budget) or TRANSCRIBE_ERR_OUTPUT_REPETITION
// (loop); the partial text is readable but incomplete. The worker then prints
// no line at all on stdout (no STT TIME, AI HEARD or AI TEXT), so nothing that
// looks like a complete transcript reaches the service, and exits 27. The
// same holds for TRANSCRIBE_OK with transcribe_was_truncated() set. stderr
// (/dev/null in the sandbox) names the reason for the test bench.
//
// The model is memory-mapped (transcribe.cpp default on the CPU): the weights
// stay clean file pages of the RAM copy and are not duplicated in the worker.
// No prompt: Parakeet has no context prompt. Language hint "de" when the model
// accepts one, otherwise its own language detection.
#include "transcribe.h"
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
#include "text.h"

static void quiet(transcribe_log_level level,const char *text,void *data){
    (void)level;(void)text;(void)data;
}

int main(int argc,char **argv){
    if(argc<2 || argc>3)return 26;
    int threads=argc==3?atoi(argv[2]):4;
    if(threads<1 || threads>8)return 26;
    transcribe_log_set(quiet,NULL);
    int n=read_wav();
    if(n<1600){wipe_all();return n<0?26:25;}   // under 0.1 s
    if(!voiced(n)){wipe_all();return 25;}
    long t0=ms();
    struct transcribe_model_load_params lp;
    transcribe_model_load_params_init(&lp);
    lp.backend=TRANSCRIBE_BACKEND_CPU;
    struct transcribe_session_params sp;
    transcribe_session_params_init(&sp);
    sp.n_threads=threads;
    struct transcribe_session *session=NULL;
    if(transcribe_open(argv[1],&lp,&sp,&session)!=TRANSCRIBE_OK || !session){wipe_all();return 23;}
    long t1=ms();
    struct transcribe_run_params rp;
    transcribe_run_params_init(&rp);
    rp.task=TRANSCRIBE_TASK_TRANSCRIBE;
    rp.timestamps=TRANSCRIBE_TIMESTAMPS_NONE;
    rp.language="de";
    transcribe_status st=transcribe_run(session,pcm,n,&rp);
    if(st==TRANSCRIBE_ERR_UNSUPPORTED_LANGUAGE || st==TRANSCRIBE_ERR_UNSUPPORTED_TIMESTAMPS){
        rp.language=st==TRANSCRIBE_ERR_UNSUPPORTED_LANGUAGE?NULL:rp.language;
        if(st==TRANSCRIBE_ERR_UNSUPPORTED_TIMESTAMPS)rp.timestamps=TRANSCRIBE_TIMESTAMPS_AUTO;
        st=transcribe_run(session,pcm,n,&rp);
    }
    long t2=ms();
    int rc=27;
    if(st==TRANSCRIBE_OK && transcribe_was_truncated(session))st=TRANSCRIBE_ERR_OUTPUT_TRUNCATED;
    if(st==TRANSCRIBE_ERR_OUTPUT_TRUNCATED || st==TRANSCRIBE_ERR_OUTPUT_REPETITION){
        fprintf(stderr,"STT INCOMPLETE %s %ld %ld\n",
                st==TRANSCRIBE_ERR_OUTPUT_REPETITION?"REPETITION":"TRUNCATED",t1-t0,t2-t1);
        goto done;
    }
    if(st!=TRANSCRIBE_OK)goto done;
    const char *text=transcribe_full_text(session);
    snprintf(raw,sizeof raw,"%s",text?text:"");
    strip_notes(raw);
    rc=25;
    if(!plain_text((const unsigned char*)raw,heard,HEARD_MAX))goto done;
    collapse_repeats(heard);
    if(!render((const unsigned char*)heard,shown) || phantom(shown))goto done;
    rc=printf("STT TIME %ld %ld\nAI HEARD %s\nAI TEXT %s\n",t1-t0,t2-t1,heard,shown)<0 || fflush(stdout)?18:0;
done:
    transcribe_session_free(session);
    wipe_all();
    return rc;
}
