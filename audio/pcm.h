#include "alsa.h"

enum { CTL_WRITE=0xc4c85513U, HW_PARAMS=0xc2604111U, PREPARE=0x4140,
       START=0x4142, DROP=0x4143, RATE=48000 };
#if defined(GALAXY_MIC) || defined(LAB_VOICE)
#define PCM_ENDPOINT
#endif
#ifdef PCM_ENDPOINT
enum { FRAMES=RATE*10 };
#else
enum { FRAMES=RATE*5 };
#endif
struct interval {u32 min,max,flags;};
struct hw {
    u32 flags,mask[8][8];
    struct interval intervals[21];
    u32 rmask,cmask,info,msbits,num,den;
    usize fifo; char reserved[64];
};
_Static_assert(sizeof(struct hw)==608,"snd_pcm_hw_params");
static struct hw params;
static struct control_info metadata;
static struct control_value setting;
static short samples[FRAMES*2];
#ifdef PCM_ENDPOINT
#include "endpoint.h"
static int voice_frames,wake_seconds,wake_budget;
// Set by the active listening mode: the caller consumes the buffer itself.
static int capture_stream;
#endif
#ifdef GALAXY_MIC
static int voice_feedback(struct endpoint *e);
#endif
static struct route {
    u32 id;const char *name;u32 type,target;const char *choice;
    long saved; int dirty;
    int stereo_switch; // Boolean pair packed as left bit 0, right bit 1.
} route[]={
    {539,"IN1R Mux",3,0,"A"},
    {30,"IN1R HPF Switch",1,1,0},
    {517,"Main Mic Switch",1,1,0},
    {587,"LHPF1 Input 1",3,9,"IN1R"},
    {643,"AIF1TX1 Input 1",3,56,"LHPF1"},
    {647,"AIF1TX2 Input 1",3,56,"LHPF1"}
};
enum { STEPS=sizeof(route)/sizeof(route[0]) };
static void error(const char *where,long code){
    string(where);put('=');decimal(code);put(' ');
}
static long access_value(int fd,struct route *s,int write,long v){
    setting.id.num=s->id;
    if(s->stereo_switch){
        setting.data.integers[0]=v&1;
        setting.data.integers[1]=(v>>1)&1;
    }else if(s->type==3)setting.data.items[0]=v;
    else setting.data.integers[0]=v;
    long rc=sys(29,fd,write?CTL_WRITE:CTL_READ,&setting);
    if(rc<0)return rc;
    if(s->stereo_switch){
        long left=setting.data.integers[0],right=setting.data.integers[1];
        if((left!=0 && left!=1) || (right!=0 && right!=1))return -22;
        return left | (right<<1);
    }
    return s->type==3?(long)setting.data.items[0]:setting.data.integers[0];
}
static int set_checked(int fd,struct route *s,long v){
    long ret=access_value(fd,s,1,v);
    if(ret>=0)ret=access_value(fd,s,0,0);
    if(ret==v)return 1;
    error(s->name,ret);
    return 0;
}
// Validate IDs, metadata and enum strings against this device's audio.txt,
// then set every value that differs. Shared by capture and playback routes.
static int route_apply(int fd,struct route *list,int count){
    for(int i=0;i<count;i++){
        struct route *s=&list[i];
        metadata.id.num=s->id;
        metadata.value.choice.item=s->choice?s->target:0;
        long rc=sys(29,fd,CTL_INFO,&metadata);
        if(rc<0 || !equal(metadata.id.name,s->name) || metadata.count!=(s->stereo_switch?2u:1u) ||
           (s->stereo_switch && (s->type!=1 || s->target>3)) ||
           metadata.type!=s->type || (metadata.access&3)!=3 ||
           (s->choice && !equal(metadata.value.choice.name,s->choice))){
            error("control mismatch",s->id);error("ioctl",rc);return 0;
        }
        s->saved=access_value(fd,s,0,0);
        if(s->saved<0){error(s->name,s->saved);return 0;}
    }
    for(int i=0;i<count;i++){
        struct route *s=&list[i];
        if(s->saved==s->target)continue;
        s->dirty=1;
        if(!set_checked(fd,s,s->target))return 0;
    }
    return 1;
}
// Restore in reverse order. Returns 0 if a value could not be restored.
static int route_restore(int fd,struct route *list,int count){
    int restored=1;
    for(int i=count-1;i>=0;i--){
        struct route *s=&list[i];
        if(s->dirty && !set_checked(fd,s,s->saved))restored=0;
        s->dirty=0;
    }
    return restored;
}
static int configure(int fd){return route_apply(fd,route,STEPS);}
static void exact(int index,u32 n){
    params.intervals[index-8]=(struct interval){n,n,4};
}
// 48 kHz, stereo, S16_LE, RW interleaved, periods of 1024 frames (21 ms).
static long pcm_params(int fd,int periods){
    // HW_PARAMS writes negotiated constraints back. Start fresh on each open.
    for(usize i=0;i<sizeof(params);i++)((volatile unsigned char*)&params)[i]=0;
    params.mask[0][0]=1<<3;params.mask[1][0]=1<<2;params.mask[2][0]=1;
    for(int i=0;i<12;i++)params.intervals[i].max=~0U;
    exact(10,2);exact(11,RATE);exact(13,1024);exact(15,periods);
    params.rmask=~0U;
    return sys(29,fd,HW_PARAMS,&params);
}
// Asks for the given buffer and takes half of it, down to 4 periods, when the
// driver refuses. Returns the number of periods or a negative error.
static long pcm_setup(int fd,int periods){
    long rc=pcm_params(fd,periods);
    while(rc<0 && periods>4){periods/=2;rc=pcm_params(fd,periods);}
    if(rc<0){error("HW_PARAMS",rc);return rc;}
    rc=sys(29,fd,PREPARE,0);
    if(rc<0){error("PREPARE",rc);return rc;}
    return periods;
}
// One capture at a time. capture_open() configures the mixer and starts the
// PCM, capture_pump() performs one bounded read and capture_close() always
// drops the PCM and restores every mixer value it changed.
#ifndef PCM_CLOCK
#define PCM_CLOCK millis()
#endif
// 341 ms: a full redraw of the screen between two reads must fit. With 85 ms
// it did not always. An overrun burst ends listening, a bounded clip earlier.
enum { CAP_PERIODS=16, CAP_XRUNS=2, STREAM_XRUNS=5 };
enum { CAP_DONE=0, CAP_MORE=1, CAP_IDLE=2, CAP_GAP=3, CAP_FAIL=-1 };
static struct capture {
    int ctrl,fd,xruns,timeout,restored,periods;
    long pos,start,last,last_xrun;
#ifdef PCM_ENDPOINT
    struct endpoint detector;
    int next_feedback;
#endif
} cap={-1,-1};
static int capture_open(void){
    used=0;
    cap=(struct capture){.ctrl=-1,.fd=-1,.restored=1};
    cap.ctrl=sys(56,-100,"/dev/snd/controlC0",2);
    if(cap.ctrl<0){error("control open",cap.ctrl);return 0;}
    if(!configure(cap.ctrl))return 0;
    cap.fd=sys(56,-100,"/dev/snd/pcmC0D0c",2048|2);
    if(cap.fd<0){error("pcm open",cap.fd);return 0;}
    cap.periods=pcm_setup(cap.fd,CAP_PERIODS);
    if(cap.periods<0)return 0;
    long rc=sys(29,cap.fd,START,0);
    if(rc<0){error("START",rc);return 0;}
    cap.start=cap.last=PCM_CLOCK;
    cap.timeout=FRAMES*1000/RATE+2500;
#ifdef PCM_ENDPOINT
    cap.detector=(struct endpoint){.wait_seconds=wake_seconds};
    cap.timeout+=wake_budget*1000;
    cap.next_feedback=4*WINDOW;
    voice_frames=0;
#endif
    return 1;
}
// CAP_MORE after new data, CAP_IDLE when ALSA has nothing yet, CAP_DONE when
// the buffer is full or the endpoint decided, CAP_FAIL with a reason in output.
static int capture_pump(void){
    if(cap.pos>=(long)sizeof(samples))return CAP_DONE;
    long now=PCM_CLOCK;
#ifdef PCM_ENDPOINT
    // Continuous listening has no overall limit, only a stalled device fails.
    if(capture_stream){
        if(cap.start<0 || now<cap.last || now-cap.last>2500){error("stalled bytes",cap.pos);return CAP_FAIL;}
    }else
#endif
    if(cap.start<0 || now<cap.start || now-cap.start>cap.timeout){error("timeout bytes",cap.pos);return CAP_FAIL;}
    long n=sizeof(samples)-cap.pos;
    if(n>4096)n=4096;
    long got=sys(63,cap.fd,(char*)samples+cap.pos,n);
    if(got>0){
        cap.pos+=got;
#ifdef PCM_ENDPOINT
        cap.last=now;
        if(capture_stream)return CAP_MORE;
        voice_frames=endpoint_update(&cap.detector,cap.pos/(2*sizeof(short)));
        if(voice_frames>=0)return CAP_DONE;
        cap.pos=compact_wait(&cap.detector,cap.pos);
#endif
        return cap.pos>=(long)sizeof(samples)?CAP_DONE:CAP_MORE;
    }
    if(got==-32){
#ifdef PCM_ENDPOINT
        // A long-running listener can recover from isolated overruns.
        // Keep the existing retry limit for bursts and bounded recordings.
        if(capture_stream && now-cap.last_xrun>=2500)cap.xruns=0;
#endif
        cap.last_xrun=now;
        int most=CAP_XRUNS;
#ifdef PCM_ENDPOINT
        if(capture_stream)most=STREAM_XRUNS;
#endif
        if(++cap.xruns<=most){
            long rc=sys(29,cap.fd,PREPARE,0);
            if(rc<0){error("XRUN PREPARE",rc);return CAP_FAIL;}
            rc=sys(29,cap.fd,START,0);
            if(rc<0){error("XRUN START",rc);return CAP_FAIL;}
#ifdef PCM_ENDPOINT
            if(capture_stream)return CAP_GAP;
#endif
            return CAP_MORE;
        }
    }
    if(got!=-11 && got!=-4){error("PCM read",got);if(got==-32)error("periods",cap.periods);return CAP_FAIL;}
    return CAP_IDLE;
}
// Safe to call in any state and more than once. Returns 0 if a mixer value
// could not be restored.
static int capture_close(void){
    if(cap.fd>=0){
        sys(29,cap.fd,DROP,0);
        sys(57,cap.fd,0,0);
        cap.fd=-1;
    }
    if(cap.ctrl<0)return cap.restored;
    int restored=route_restore(cap.ctrl,route,STEPS);
    sys(57,cap.ctrl,0,0);
    cap.ctrl=-1;
    cap.restored=restored;
    string(restored?"restore=OK":"restore=FAILED");
    return restored;
}
// Blocking capture for the recovery tool and the USB voice experiment.
__attribute__((unused)) static int run_capture(void){
    int ok=capture_open();
    while(ok){
        int status=capture_pump();
        if(status==CAP_DONE){error("xruns",cap.xruns);break;}
        if(status==CAP_FAIL){ok=0;break;}
        if(status==CAP_IDLE){long ts[]={0,3000000};sys(101,ts,0,0);continue;}
#ifdef GALAXY_MIC
        if(cap.detector.frames+cap.detector.skipped>=cap.next_feedback){
            int feedback=voice_feedback(&cap.detector);
            if(feedback<0){error("mic stopped",feedback);ok=0;break;}
            if(!feedback){voice_frames=0;error("xruns",cap.xruns);break;}
            cap.detector.peak=0;
            cap.next_feedback+=4*WINDOW;
        }
#endif
    }
    int restored=capture_close();
    return ok && restored;
}
