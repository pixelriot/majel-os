// M11: the real renderer (boot/lab_display.c) for tests/m11_flow.c, with a
// simulated sound card, clock and touch panel. Freestanding like the original,
// no device access.
#define LAB_AUDIO_MOCK
extern long m11_now;
extern long m11_clock(void);
#define PCM_CLOCK m11_clock()
#define lab_init device_init
#define lab_serial device_serial
#include "../boot/lab_display.c"
#undef lab_init
#undef lab_serial
static u32 frame_buffer[1440*2560];
// The microphone: every open, close and delivered block is counted.
int m11_opens,m11_closes;
int m11_plays,m11_bad_opens,m11_need_view;
int m11_dark,m11_blank_draws;            // FBIOBLANK: the panel is off; pictures sent to it meanwhile
int m11_blank_refused;                  // the driver refuses: 1 switching off, 2 switching on, 3 both
// The driver refuses to show a picture: 1 once, the next one with the logbook
// hint, 2 every picture until reset. Drawn into memory it is all the same.
int m11_pan_refuse,m11_pan_refused;
// The line below the footer's state as it was at the last picture shown.
enum { HINT_X=416, HINT_Y=2348, HINT_W=920, HINT_H=48 };
static u32 hint_strip[HINT_H][HINT_W],hint_scratch[1440*2560];
static void hint_keep(void){
    for(int y=0;y<HINT_H;y++)for(int x=0;x<HINT_W;x++)hint_strip[y][x]=frame_buffer[(HINT_Y+y)*1440+HINT_X+x];
}
int m11_hint_shown(const char *line){
    int same=1;
    mem=(unsigned char*)hint_scratch;
    rect(HINT_X,HINT_Y,HINT_W,HINT_H,black);
    text(HINT_X,HINT_Y,length(line)<=25?6:5,muted(),line);
    for(int y=0;y<HINT_H;y++)for(int x=0;x<HINT_W;x++)same&=hint_strip[y][x]==hint_scratch[(HINT_Y+y)*1440+HINT_X+x];
    mem=(unsigned char*)frame_buffer;
    return same;
}
static int drawn_run;                   // one-shot view of the last full redraw
static const short *source;             // speech to deliver, then room tone
static long source_frames,source_at;
static long mic_since,mic_given;        // clock and frames since START
static const short *tone;static long tone_frames,tone_at;
void m11_room(const short *data,long frames){tone=data;tone_frames=frames;}
static int fake_mixer[900],right_channel;
int m11_mic(void){return m11_opens!=m11_closes;}
void m11_say(const short *data,long frames){source=data;source_frames=frames;source_at=0;}
long m11_left(void){return source_frames-source_at;}
void m11_hush(void){source_frames=source_at=0;}
static struct route *find_route(int id){
    for(int i=0;i<STEPS;i++)if(route[i].id==(u32)id)return &route[i];
    for(int i=0;i<SPEAKER_STEPS;i++)if(speaker_route[i].id==(u32)id)return &speaker_route[i];
    return 0;
}
static long mixer(long b,long c){
    if(b==CTL_INFO){
        struct control_info *v=(void*)c;
        struct route *s=find_route(v->id.num);
        if(!s)return -1;
        v->type=s->type;v->access=3;v->count=s->id==261?2:1;
        label(v->id.name,s->name,43);
        if(s->choice)label(v->value.choice.name,s->choice,63);
        return 0;
    }
    struct control_value *v=(void*)c;
    int id=v->id.num;
    if(b==CTL_READ){
        v->data.integers[0]=fake_mixer[id];
        if(id==261)v->data.integers[1]=right_channel;
        return 0;
    }
    if(b!=CTL_WRITE)return -1;
    fake_mixer[id]=v->data.integers[0];
    if(id==261)right_channel=v->data.integers[1];
    return 0;
}
// As fast as the clock allows, 48 frames per millisecond.
static long pcm_read(short *dst,long n){
    long due=(m11_now-mic_since)*48-mic_given,frames=n/4;
    if(due<=0)return -11;
    if(frames>1024)frames=1024;
    if(frames>due)frames=due;
    for(long i=0;i<frames;i++){
        const short *from=source_at<source_frames?source+2*source_at++:tone+2*tone_at;
        if(from>=tone && from<tone+2*tone_frames)tone_at=(tone_at+1)%tone_frames;
        dst[2*i]=from[0];dst[2*i+1]=from[1];
    }
    mic_given+=frames;
    return frames*4;
}
static long mock(long n,long a,long b,long c){
    if(n==64 && a==952)return c;                            // earpiece: accepted at once
    if(n==56){
        const char *p=(const char*)b;
        if(equal(p,"/dev/snd/controlC0"))return 950;
        if(equal(p,"/dev/snd/pcmC0D0c")){
            // Never on a settings page, and a one-shot shows its view first.
            if(prefs || m11_dark || (m11_need_view && m11_need_view!=drawn_run))m11_bad_opens++;
            m11_opens++;return 951;
        }
        if(equal(p,"/dev/snd/pcmC0D0p")){m11_plays++;return 952;}
        return -2;
    }
    if(n==57){if(a==951)m11_closes++;return 0;}
    if(n==63)return a==951?pcm_read((short*)b,c):-11;
    if(n==29 && a==950)return mixer(b,c);
    if(n==29 && a==951){
        if(b==START){mic_since=m11_now;mic_given=0;}
        return 0;
    }
    if(n==29 && a==0 && b==0x4611){if(m11_blank_refused&(c?1:2))return c?-22:-5;m11_dark=c!=0;return 0;}
    if(n==29 && a==0 && b==0x4606 && (m11_pan_refuse==2 || (m11_pan_refuse==1 && logbook_sent))){
        if(m11_pan_refuse==1)m11_pan_refuse=0;
        m11_pan_refused++;return -5;
    }
    if(n==29){if(a==0 && b==0x4606){drawn_run=run_view;hint_keep();m11_blank_draws+=m11_dark;}return 0;}
    return call(n,a,b,c,0,0,0);
}
// The panel: framebuffer in memory, touches arrive as evdev events on a pipe.
int lab_init(void){
    shell_enabled=1;
    mem=(unsigned char*)frame_buffer;stride=5760;bytes=4;swap_rb=1;
    var[0]=1440;var[1]=2560;var[6]=32;fb=1;
    return 0;
}
int lab_serial(void){return -1;}
void m11_touch(int fd){
    inputs[0]=touch_fd=fd;ninputs=1;touch=dev_mode=1;
    x_axis=(struct axis){0,1439};y_axis=(struct axis){0,2559};
}
int m11_page(void){return prefs;}
int m11_off(void){return screen_off;}
int m11_run(void){return run_view;}
int m11_auto(void){return auto_on;}
int m11_wake(void){return wake_mode;}
int m11_words(void){return kws_words.count;}
int m11_view(void){return shell_view();}
int m11_heard(void){return wake_note==NOTE_HEARD;}
int m11_speaking(void){return lab_voice_listening() && cap.detector.speaking;}
const char *m11_state(void){return footer_now().state;}
const char *m11_hint(void){const char *h=footer_now().hint;return h?h:"";}
const char *m11_note(void){return note_text;}
const char *m11_page_text(void){return page_text;}
const char *m11_answer(void){return answer_text;}
const void *m11_frame(void){return frame_buffer;}
int m11_row(int i){return PREF_Y+PREF_H*i+PREF_H/2;}
// No sound of a finished or cancelled turn may survive in RAM.
int m11_wiped(void){
    if(clip_bytes)return 0;
    for(int i=0;i<FRAMES*2;i++)if(samples[i])return 0;
    return 1;
}
int m12_elapsed(void){return elapsed_seconds();}
