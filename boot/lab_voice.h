// Only the explicitly selected cloud mode may prepare audio for upload.
#include "../audio/wav16.h"
static int cloud_capture;
static unsigned char clip[320044];
static int clip_bytes;
// M12: facts about the clip above for the service, in milliseconds. ended: the
// clock when the end of speech was decided. pause: silence before that.
// trimmed: silence left out. cut: the time limit came before the closing pause was
// complete, so the sentence may lack its end.
static struct { long ended; int pause,trimmed,cut; } handoff;
void lab_voice_handoff(long *ended,int *pause,int *trimmed,int *cut){
    *ended=handoff.ended;*pause=handoff.pause;*trimmed=handoff.trimmed;*cut=handoff.cut;
}
int lab_take_clip(unsigned char *dst,int capacity){
    int n=clip_bytes;
    if(n>capacity)n=-1;
    if(n>0)for(int i=0;i<n;i++)dst[i]=clip[i];
    for(int i=0;i<clip_bytes;i++)((volatile unsigned char*)clip)[i]=0;
    clip_bytes=0;
    return n;
}
enum { VOICE_IDLE, VOICE_LISTENING, VOICE_RESULT };
enum { VOICE_SPEECH, VOICE_LIMIT, VOICE_SILENCE, VOICE_CANCELLED, VOICE_ERROR, VOICE_RESET_FAILED };
enum { MIC_Y=1620, VOICE_GUARD=600, VOICE_READS=16, VOICE_FRAME_MS=80, VOICE_CANCEL=-2 };
static int mic_hit(int x,int y){
    return x>=BUTTON_X && x<BUTTON_X+BUTTON_W && y>=MIC_Y && y<MIC_Y+BUTTON_H;
}

// Handoff for the later transcription step. Called only after a capture with
// speech whose mixer values were restored. The samples are valid during the
// call only and are wiped right after it returns. Interleaved S16_LE.
struct voice_pcm { const short *samples; int frames,channels,rate; };
#ifdef VOICE_TEST
static void voice_deliver(const struct voice_pcm *pcm);
#else
static void voice_deliver(const struct voice_pcm *pcm){(void)pcm;}
#endif

void lab_render(void);
static int voice_phase,voice_result,voice_tenths,voice_peak,voice_levels[BARS];
static long voice_since,voice_redraw;
#include "lab_trim.h"
static void voice_enter(int phase){voice_phase=phase;voice_since=PCM_CLOCK;}
static void voice_wipe(void){
    for(usize i=0;i<FRAMES*2;i++)((volatile short*)samples)[i]=0;
    voice_frames=0;
}
// status is CAP_DONE, CAP_FAIL or VOICE_CANCEL.
static void voice_finish(int status){
    const struct endpoint *e=&cap.detector;
    handoff.ended=PCM_CLOCK;handoff.pause=e->quiet*20;handoff.trimmed=handoff.cut=0;
    voice_lead_reset();
    int restored=capture_close();
    int frames=status==CAP_DONE?voice_frames:0;
    voice_tenths=(frames?frames:e->frames+e->skipped)/(RATE/10);
    // PEAK is the loudest sample, not the detector's average level.
    int count=frames?frames:e->frames;
    if(count>FRAMES)count=FRAMES;
    for(int i=0;i<2*count;i++){int v=samples[i];if(v<0)v=-v;if(v>voice_peak)voice_peak=v;}
    voice_result=!restored?VOICE_RESET_FAILED:status==CAP_FAIL?VOICE_ERROR:
        status!=CAP_DONE?VOICE_CANCELLED:!frames?VOICE_SILENCE:
        // The pause may become complete with the very last window: a whole sentence.
        frames>=FRAMES && e->quiet<quiet_limit(e)?VOICE_LIMIT:VOICE_SPEECH;
    if(voice_result==VOICE_SPEECH || voice_result==VOICE_LIMIT){
        if(cloud_capture){
            int start=0,length=frames;
            if(capture_local && engine!=ENGINE_WHISPER)length=voice_trim(e,frames,&start);
            clip_bytes=wav16(clip,sizeof clip,samples+2*start,length);
            handoff.trimmed=(frames-length)/(RATE/1000);
            handoff.cut=voice_result==VOICE_LIMIT;
            if(clip_bytes<=0)voice_result=VOICE_ERROR;
            else wav16_normalize(clip,clip_bytes);
        }else voice_deliver(&(struct voice_pcm){samples,frames,2,RATE});
    }
    voice_wipe();
    voice_enter(clip_bytes>0?VOICE_IDLE:VOICE_RESULT);
}
int lab_voice_active(void){return voice_phase!=VOICE_IDLE;}
// 0 local, 1 transcribe only, 2 ask by voice.
int lab_voice_cloud(void){return cloud_capture;}
int lab_voice_listening(void){return voice_phase==VOICE_LISTENING;}
// Returns 1 if the tap opened the microphone or showed a start error.
int lab_voice_begin(int cloud){
    if(voice_phase==VOICE_LISTENING || PCM_CLOCK-voice_since<VOICE_GUARD)return 0;
    cloud_capture=cloud;
    capture_local=cloud?speech_local:0;
    wake_seconds=wake_budget=0;
    voice_peak=voice_tenths=0;
    for(int i=0;i<BARS;i++)voice_levels[i]=4;
    answer_text[0]=0;
    for(usize i=0;i<sizeof asked_text;i++)((volatile char*)asked_text)[i]=0;
    voice_enter(VOICE_LISTENING);
    voice_redraw=voice_since+VOICE_FRAME_MS;
    if(!capture_open())voice_finish(CAP_FAIL);
    wake_display();
    lab_render();
    return 1;
}
int lab_voice_start(void){return lab_voice_begin(0);}
// Bounded work per call: at most VOICE_READS nonblocking reads.
void lab_voice_step(void){
    if(voice_phase!=VOICE_LISTENING)return;
    int status=CAP_MORE;
    for(int i=0;i<VOICE_READS && status==CAP_MORE;i++)status=capture_pump();
    if(status==CAP_DONE || status==CAP_FAIL){voice_finish(status);lab_render();return;}
    long now=PCM_CLOCK;
    if(now<voice_redraw)return;
    voice_redraw=now+VOICE_FRAME_MS;
    struct endpoint *e=&cap.detector;
    if(shell_enabled){shell_footer(1);e->peak=0;pan_rows(2176,2560);return;}
    rect(120,1100,1200,80,black);
    text(120,1100,10,ink,e->speaking?"LISTENING ...":"SPEAK NOW");
    draw_mic_meter(MIC_Y,e,voice_levels,1);
    e->peak=0;
    pan();
}
// CANCEL while listening, BACK on the result.
void lab_voice_secondary(void){
    if(voice_phase==VOICE_LISTENING)voice_finish(VOICE_CANCEL);
    else if(voice_phase==VOICE_RESULT)voice_enter(VOICE_IDLE);
    else return;
    lab_render();
}
// Program start, AI setup, PIN dialog, network job or recovery. No result view.
void lab_voice_abort(void){
    if(clip_bytes)lab_take_clip(0,0);
    if(voice_phase==VOICE_LISTENING){capture_close();voice_wipe();}
    if(voice_phase!=VOICE_IDLE)voice_enter(VOICE_IDLE);
}
static int seconds(int x,int y,int s,u32 c,int tenths){
    int end=num(x,y,s,c,tenths/10);
    end=text(end,y,s,c,".");
    end=num(end,y,s,c,tenths%10);
    return text(end,y,s,c," S");
}
static void draw_voice(void){
    static const char *titles[]={"SPEECH RECORDED","TIME LIMIT REACHED","NO SPEECH HEARD",
        "RECORDING CANCELLED","MIC ERROR","MIC RESET FAILED"};
    u32 red=pixel(0xff4242);
    if(voice_phase==VOICE_LISTENING){
        const struct endpoint *e=&cap.detector;
        text(120,600,8,red,"MIC ON / LISTENING");
        text(120,920,8,mid,!cloud_capture?"STAYS ON THIS DEVICE":capture_local?"LOCAL TEXT / NOT SENT":"SENDS AUDIO TO OPENAI");
        text(120,1100,10,ink,e->speaking?"LISTENING ...":"SPEAK NOW");
        text(120,1220,10,ink,"PAUSE TO FINISH");
        if(cloud_capture==2)text(120,1380,7,mid,capture_local?"THEN A LOCAL COMMAND":"THEN ASKS THE AI / PAID");
        text(120,1480,7,mid,"5 S TO START / MAX 10 S");
        draw_mic_meter(MIC_Y,e,voice_levels,0);
        rect(BUTTON_X,BUTTON_Y,BUTTON_W,BUTTON_H,dim);
        text(180,1980,8,ink,"CANCEL");
        return;
    }
    int failed=voice_result>=VOICE_ERROR;
    text(120,600,8,failed?red:voice_result<=VOICE_LIMIT?accent:ink,titles[voice_result]);
    if(failed){
        // ALSA diagnostics only: control names and error codes, never samples.
        text(120,920,8,mid,"CHECK DEVICE AUDIO");
        for(int row=0;row<3 && row*25<used;row++){
            char line[26];
            int n=0;
            for(;n<25 && row*25+n<used;n++){
                char c=output[row*25+n];
                line[n]=c>='a' && c<='z'?c-32:c<32 || c>126?' ':c;
            }
            line[n]=0;
            text(120,1100+row*90,7,ink,line);
        }
    }else{
        text(120,920,8,mid,"AUDIO DISCARDED");
        text(120,1100,10,mid,"LENGTH");
        seconds(600,1100,10,ink,voice_tenths);
        text(120,1220,10,mid,"PEAK");
        int end=num(600,1220,10,ink,voice_peak*100/32768);
        text(end,1220,10,ink,"%");
    }
    text(120,1480,7,mid,"NOTHING SENT");
    rect(BUTTON_X,MIC_Y,BUTTON_W,BUTTON_H,accent);
    text(180,MIC_Y+80,8,black,cloud_capture==2?"TRY AGAIN / ASK":cloud_capture?(capture_local?"RETRY / LOCAL":"RETRY / OPENAI"):"RECORD AGAIN");
    text(1220,MIC_Y+80,8,black,">");
    rect(BUTTON_X,BUTTON_Y,BUTTON_W,BUTTON_H,dim);
    text(180,1980,8,ink,"BACK");
}
