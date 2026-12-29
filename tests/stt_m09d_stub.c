// M09d: synthetic stand-in for transcribe.cpp, linked with stt/parakeet.c
// instead of the real library. The model path names the scenario, so each
// transcribe_run status can be produced without a model or audio content:
//   ok              TRANSCRIBE_OK, complete text
//   repetition      TRANSCRIBE_ERR_OUTPUT_REPETITION, partial text readable
//   truncated       TRANSCRIBE_ERR_OUTPUT_TRUNCATED, partial text readable
//   flagged         TRANSCRIBE_OK, but transcribe_was_truncated() is true
//   lang-ok         UNSUPPORTED_LANGUAGE for "de", then OK without a hint
//   lang-repetition UNSUPPORTED_LANGUAGE for "de", then OUTPUT_REPETITION
//   empty           TRANSCRIBE_OK, empty text
//   notes           TRANSCRIBE_OK, only a bracketed note
//   oom             TRANSCRIBE_ERR_OOM
//   missing         transcribe_open fails (model unusable)
// Every transcribe_run call is logged on stderr as "STUB RUN <language>".
#include "transcribe.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct transcribe_session { char scenario[64]; int runs; int truncated; const char *text; };
static struct transcribe_session one;

void transcribe_log_set(transcribe_log_callback cb,void *userdata){(void)cb;(void)userdata;}
void transcribe_model_load_params_init(struct transcribe_model_load_params *p){
    memset(p,0,sizeof *p);p->struct_size=sizeof *p;
}
void transcribe_session_params_init(struct transcribe_session_params *p){
    memset(p,0,sizeof *p);p->struct_size=sizeof *p;
}
void transcribe_run_params_init(struct transcribe_run_params *p){
    memset(p,0,sizeof *p);p->struct_size=sizeof *p;
}
transcribe_status transcribe_open(const char *path,const struct transcribe_model_load_params *lp,
                                  const struct transcribe_session_params *sp,struct transcribe_session **out){
    (void)lp;(void)sp;
    const char *name=strrchr(path,'/');name=name?name+1:path;
    if(!strcmp(name,"missing"))return TRANSCRIBE_ERR_FILE_NOT_FOUND;
    memset(&one,0,sizeof one);
    snprintf(one.scenario,sizeof one.scenario,"%s",name);
    *out=&one;
    return TRANSCRIBE_OK;
}
transcribe_status transcribe_run(struct transcribe_session *s,const float *pcm,int n,
                                 const struct transcribe_run_params *rp){
    (void)pcm;(void)n;
    const char *lang=rp->language;
    fprintf(stderr,"STUB RUN %s\n",lang?lang:"(none)");
    s->runs++;
    const char *sc=s->scenario;
    s->text="Zeig mir den RAM.";
    if(!strncmp(sc,"lang-",5)){
        if(lang)return TRANSCRIBE_ERR_UNSUPPORTED_LANGUAGE;
        sc+=5;
        if(!strcmp(sc,"ok"))return TRANSCRIBE_OK;
    }
    if(!strcmp(sc,"ok"))return TRANSCRIBE_OK;
    if(!strcmp(sc,"repetition")){s->truncated=1;s->text="Zeig mir den";return TRANSCRIBE_ERR_OUTPUT_REPETITION;}
    if(!strcmp(sc,"truncated")){s->truncated=1;s->text="Zeig mir den";return TRANSCRIBE_ERR_OUTPUT_TRUNCATED;}
    if(!strcmp(sc,"flagged")){s->truncated=1;s->text="Zeig mir den";return TRANSCRIBE_OK;}
    if(!strcmp(sc,"empty")){s->text="";return TRANSCRIBE_OK;}
    if(!strcmp(sc,"notes")){s->text="[Musik]";return TRANSCRIBE_OK;}
    if(!strcmp(sc,"oom")){s->text=NULL;return TRANSCRIBE_ERR_OOM;}
    return TRANSCRIBE_ERR_INVALID_ARG;
}
const char *transcribe_full_text(const struct transcribe_session *s){return s->text;}
bool transcribe_was_truncated(const struct transcribe_session *s){return s->truncated;}
void transcribe_session_free(struct transcribe_session *s){if(s)memset(s,0,sizeof *s);}
