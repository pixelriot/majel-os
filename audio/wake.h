// Local wake word "Computer" on the 48 kHz capture stream. Freestanding:
// no libc, no libm, no model file, no network. Runs on ARM64 in the renderer.
//
// Features: 20 band-pass filters (200 Hz to 6 kHz), log energy per 10 ms,
// 12 cepstral coefficients. Matching: DTW against three templates that the
// user teaches on the device. Templates hold features, never audio, and stay
// in RAM. The word must start a stretch of speech after a pause. A level
// alone never triggers: the spectral shape over time has to match.
//
// After the word, only the following instruction is cut out for the
// transcription. Room tone before the word and the word itself stay local.
#pragma once
enum {
    KWS_BANDS=20, KWS_CEPS=12, KWS_HOP=480,          // 10 ms frames at 48 kHz
    KWS_MIN_T=25, KWS_MAX_T=120, KWS_TEMPLATES=3,    // taught word 0.25 to 1.2 s
    KWS_SPAN=200,                                    // frames kept for a decision
    KWS_PRE=8,                                       // frames before the onset
    KWS_HISTORY=16, KWS_SLACK=16,                    // onset jitter allowed in DTW
    KWS_STARTUP=15,                                  // microphone transient
    KWS_END_QUIET=30,                                // 300 ms pause ends the word
    KWS_CMD_QUIET=80,                                // 800 ms pause ends the command
    KWS_CMD_WAIT=400,                                // 4 s to start the command
    KWS_CMD_MIN=8,                                   // 80 ms of speech is a command
    KWS_CMD_MAX=800,                                 // command at most 8 s
    KWS_TAIL=20,                                     // margin around the instruction
    KWS_EDGE=3                                       // search for the word end, +-30 ms
};
// Events returned by kws_feed().
enum { KWS_NONE, KWS_ONSET, KWS_HEARD, KWS_REJECTED, KWS_COMMAND, KWS_NO_COMMAND,
       KWS_SAMPLE, KWS_BAD_SAMPLE };
// Listener states.
enum { KWS_WAIT, KWS_SEGMENT, KWS_REJECT, KWS_AFTER, KWS_DONE };

static double kws_cos(double x){
    const double pi=3.14159265358979323846;
    while(x>pi)x-=2*pi;
    while(x<-pi)x+=2*pi;
    double x2=x*x,term=1,sum=1;
    for(int n=1;n<14;n++){term*=-x2/((2*n-1)*(2*n));sum+=term;}
    return sum;
}
// Natural log for x>0: exponent plus an atanh series on the mantissa.
static float kws_log(float x){
    union { float f; unsigned u; } v={x};
    int e=(int)((v.u>>23)&255)-127;
    v.u=(v.u&0x7fffffu)|0x3f800000u;
    float t=(v.f-1)/(v.f+1),t2=t*t;
    return e*0.69314718f+t*(2+t2*(2.f/3+t2*(2.f/5+t2*(2.f/7+t2*(2.f/9+t2*2.f/11)))));
}
static struct {
    float b0[KWS_BANDS],a1[KWS_BANDS],a2[KWS_BANDS],dct[KWS_CEPS][KWS_BANDS];
    int ready;
} kws_bank;
static void kws_setup(void){
    if(kws_bank.ready)return;
    // Geometric spacing, ratio 1.196. Constant Q 4 lets neighbours overlap.
    static const short centre[KWS_BANDS]={200,239,286,342,409,489,585,700,837,1002,
        1198,1433,1714,2050,2452,2932,3507,4194,5017,6000};
    const double pi=3.14159265358979323846;
    for(int b=0;b<KWS_BANDS;b++){
        double w=2*pi*centre[b]/48000,alpha=kws_cos(w-pi/2)/(2*4.0),a0=1+alpha;
        kws_bank.b0[b]=(float)(alpha/a0);
        kws_bank.a1[b]=(float)(-2*kws_cos(w)/a0);
        kws_bank.a2[b]=(float)((1-alpha)/a0);
    }
    for(int k=0;k<KWS_CEPS;k++)for(int n=0;n<KWS_BANDS;n++)
        kws_bank.dct[k][n]=(float)(kws_cos(pi*(k+1)*(n+0.5)/KWS_BANDS)*0.31622777);
    kws_bank.ready=1;
}

// Taught templates. Kept apart from the stream so a restart keeps them.
static struct {
    float f[KWS_TEMPLATES][KWS_MAX_T][KWS_CEPS];
    int len[KWS_TEMPLATES],count;
    float limit,spread;
} kws_words;
// Absolute ceiling for the consistency of the taught samples and the bounds
// of the derived limit. Calibrated on synthetic speech only.
#define KWS_LOUD 2.3f
#define KWS_CONSISTENT 2.2f
#define KWS_LIMIT_MIN 0.40f
#define KWS_LIMIT_MAX 1.6f

struct kws {
    // Filter bank state.
    float x1,x2,dc,y1[KWS_BANDS],y2[KWS_BANDS],acc[KWS_BANDS];
    int fill;
    long frame;                 // frames completed since the stream began
    // Level detector on the frame energy, natural log units.
    float noise,energy,level;
    int loud,quiet;
    // Recent frames before an onset, then the segment from seg_start.
    float hist[KWS_HISTORY][KWS_CEPS],hist_e[KWS_HISTORY];
    float seg[KWS_SPAN][KWS_CEPS],seg_e[KWS_SPAN];
    int n,state,training;
    long seg_start,first_loud,last_loud,wake_end,cmd_first,cmd_start,cmd_end;
    int cmd_loud;
    float score,best;           // last decision, for the screen
};
static void kws_reset(struct kws *k,int training){
    for(usize i=0;i<sizeof *k;i++)((volatile char*)k)[i]=0;
    k->training=training;
    k->score=k->best=-1;
    kws_setup();
}
static float kws_distance(const float *a,const float *b){
    float d=0;
    for(int i=0;i<KWS_CEPS;i++){float v=a[i]-b[i];d+=v<0?-v:v;}
    return d/KWS_CEPS;
}
// Align template t (T frames) with x (n frames), symmetric DTW, weights 2 on
// the diagonal and 1 otherwise, so the weight of a path is T plus the frames
// of x it covers. The template start may match x[0..slack]. With whole set the
// path ends at x[n-1], otherwise its length must stay between 0.6 T and 1.6 T.
// Returns the normalised cost or 1e9, *end is the last matched frame of x.
static float kws_dtw(const float (*t)[KWS_CEPS],int T,const float (*x)[KWS_CEPS],int n,
                     int slack,int whole,int *end){
    static float row[2][KWS_SPAN];
    static short from[2][KWS_SPAN];
    const float inf=1e30f;
    if(T<1 || n<1 || n>KWS_SPAN)return 1e9f;
    for(int i=0;i<T;i++){
        float *cur=row[i&1],*prev=row[(i&1)^1];
        short *cs=from[i&1],*ps=from[(i&1)^1];
        int lo=i/2,hi=2*i+slack+2;
        if(hi>n-1)hi=n-1;
        for(int j=0;j<n;j++){
            cur[j]=inf;cs[j]=0;
            if(j<lo || j>hi)continue;
            float d=kws_distance(t[i],x[j]),best=inf;
            int s=0;
            if(!i && j<=slack){best=2*d;s=j;}
            if(i && j && prev[j-1]<inf && prev[j-1]+2*d<best){best=prev[j-1]+2*d;s=ps[j-1];}
            if(i && prev[j]<inf && prev[j]+d<best){best=prev[j]+d;s=ps[j];}
            if(j && cur[j-1]<inf && cur[j-1]+d<best){best=cur[j-1]+d;s=cs[j-1];}
            cur[j]=best;cs[j]=s;
        }
    }
    float *last=row[(T-1)&1];
    short *ls=from[(T-1)&1];
    float result=1e9f;
    for(int j=whole?n-1:0;j<n;j++){
        if(last[j]>=inf)continue;
        int covered=j-ls[j]+1;
        if(!whole && (covered*10<T*6 || covered*10>T*16))continue;
        float score=last[j]/(T+covered);
        if(score<result){result=score;if(end)*end=j;}
    }
    return result;
}
// Speech frames between the first and last loud frame, two frames margin.
static int kws_trim(const struct kws *k,int *from){
    int a=(int)(k->first_loud-k->seg_start)-2,b=(int)(k->last_loud-k->seg_start)+2;
    if(a<0)a=0;
    if(b>k->n-1)b=k->n-1;
    *from=a;
    return b-a+1;
}
// Store one taught sample. Returns KWS_SAMPLE or KWS_BAD_SAMPLE.
static int kws_take_sample(struct kws *k){
    int from,len=kws_trim(k,&from);
    if(len<KWS_MIN_T || len>KWS_MAX_T || kws_words.count>=KWS_TEMPLATES)return KWS_BAD_SAMPLE;
    int w=kws_words.count++;
    for(int i=0;i<len;i++)for(int c=0;c<KWS_CEPS;c++)kws_words.f[w][i][c]=k->seg[from+i][c];
    kws_words.len[w]=len;
    return KWS_SAMPLE;
}
static void kws_forget(void){
    for(usize i=0;i<sizeof kws_words;i++)((volatile char*)&kws_words)[i]=0;
}
// After three samples: every pair must match. The limit for listening
// follows from how far the user's own samples spread. Returns 1 if usable.
static int kws_learn(void){
    if(kws_words.count!=KWS_TEMPLATES)return 0;
    float spread=0;
    for(int a=0;a<KWS_TEMPLATES;a++)for(int b=0;b<KWS_TEMPLATES;b++){
        if(a==b)continue;
        float d=kws_dtw((const float(*)[KWS_CEPS])kws_words.f[a],kws_words.len[a],
                        (const float(*)[KWS_CEPS])kws_words.f[b],kws_words.len[b],2,1,0);
        if(d>spread)spread=d;
    }
    kws_words.spread=spread;
    float limit=spread*1.3f;
    kws_words.limit=limit<KWS_LIMIT_MIN?KWS_LIMIT_MIN:limit>KWS_LIMIT_MAX?KWS_LIMIT_MAX:limit;
    if(spread>KWS_CONSISTENT){kws_forget();kws_words.spread=spread;return 0;}
    return 1;
}
// The DTW end of the word is only good to about +-15 ms. Refine it to the
// first strong spectral change near it (at least 0.6 of the strongest within
// +-30 ms, then its peak): frame i straddles the change when its neighbours
// differ most. The word ends in i at the latest, so the first frame after
// the word is i+1. The first strong change and not the strongest, because a
// quiet first sound of the instruction (h, the closure of k) is followed by
// a bigger jump. Returns a segment index.
static int kws_boundary(const struct kws *k,int end){
    float d[2*KWS_EDGE+1],most=0;
    for(int j=0;j<=2*KWS_EDGE;j++){
        int i=end-KWS_EDGE+j;
        d[j]=i<1 || i+1>=k->n?0:kws_distance(k->seg[i-1],k->seg[i+1]);
        if(d[j]>most)most=d[j];
    }
    for(int j=0;j<=2*KWS_EDGE;j++){
        if(most<=0 || d[j]<most*0.6f)continue;
        // Take the peak of this first strong change.
        while(j<2*KWS_EDGE && d[j+1]>d[j])j++;
        return end-KWS_EDGE+j+1;
    }
    return end;
}
// Decide on the collected segment: at least two of three templates must
// match. Sets wake_end to the first frame after the word.
static int kws_decide(struct kws *k){
    int matches=0,best_end=-1;
    float best=1e9f;
    for(int w=0;w<kws_words.count;w++){
        int end=-1;
        float s=kws_dtw((const float(*)[KWS_CEPS])kws_words.f[w],kws_words.len[w],
                        (const float(*)[KWS_CEPS])k->seg,k->n,KWS_PRE+KWS_SLACK,0,&end);
        if(s<=kws_words.limit)matches++;
        if(s<best){best=s;best_end=end;}
    }
    k->score=best;
    if(matches<2 || best_end<0)return 0;
    k->wake_end=k->seg_start+kws_boundary(k,best_end+1);
    return 1;
}
// One completed 10 ms frame: cepstra, level and the listener state.
static int kws_frame(struct kws *k){
    float le[KWS_BANDS],total=0,c[KWS_CEPS];
    for(int b=0;b<KWS_BANDS;b++){
        float ms=k->acc[b]/KWS_HOP;
        total+=ms;
        le[b]=kws_log(ms+4.0f);
        k->acc[b]=0;
    }
    for(int i=0;i<KWS_CEPS;i++){
        float s=0;
        for(int b=0;b<KWS_BANDS;b++)s+=kws_bank.dct[i][b]*le[b];
        c[i]=s;
    }
    float e=kws_log(total+4.0f);
    long f=k->frame++;
    k->energy=e;
    if(f<KWS_STARTUP)return KWS_NONE;
    // Room floor: follows quieter frames quickly and louder ones slowly,
    // only while nobody speaks. A single quiet frame does not set it.
    if(f==KWS_STARTUP)k->noise=e;
    else if(e<k->noise)k->noise+=(e-k->noise)*0.2f;
    else if(k->state==KWS_WAIT || k->state==KWS_REJECT || k->loud==0){
        float rise=(e-k->noise)*0.02f;
        k->noise+=rise>0.01f?0.01f:rise;
    }
    // Loud: about 10 dB over the floor. Quiet: below about 6.5 dB.
    int loud=e>k->noise+KWS_LOUD,quiet=e<k->noise+1.5f;
    float lv=e-k->noise;
    k->level=lv<0?0:lv;
    k->loud=loud?k->loud+1:0;
    k->quiet=quiet?k->quiet+1:0;
    if(loud)k->last_loud=f;
    for(int i=0;i<KWS_CEPS;i++)k->hist[f%KWS_HISTORY][i]=c[i];
    k->hist_e[f%KWS_HISTORY]=e;
    if(k->state==KWS_WAIT){
        if(k->loud<3)return KWS_NONE;
        // Onset: three loud frames. Start the segment KWS_PRE frames earlier.
        k->first_loud=f-2;
        k->seg_start=k->first_loud-KWS_PRE;
        if(k->seg_start<f-KWS_HISTORY+1)k->seg_start=f-KWS_HISTORY+1;
        if(k->seg_start<KWS_STARTUP)k->seg_start=KWS_STARTUP;
        k->n=0;
        for(long g=k->seg_start;g<=f;g++,k->n++){
            for(int i=0;i<KWS_CEPS;i++)k->seg[k->n][i]=k->hist[g%KWS_HISTORY][i];
            k->seg_e[k->n]=k->hist_e[g%KWS_HISTORY];
        }
        k->state=KWS_SEGMENT;
        return KWS_ONSET;
    }
    if(k->state==KWS_SEGMENT){
        if(k->n<KWS_SPAN){
            for(int i=0;i<KWS_CEPS;i++)k->seg[k->n][i]=c[i];
            k->seg_e[k->n++]=e;
        }
        int ended=k->quiet>=KWS_END_QUIET;
        if(k->training){
            if(!ended && k->n<KWS_SPAN)return KWS_NONE;
            int r=kws_take_sample(k);
            k->state=ended?KWS_WAIT:KWS_REJECT;
            k->loud=0;
            return r;
        }
        int longest=0;
        for(int w=0;w<kws_words.count;w++)if(kws_words.len[w]>longest)longest=kws_words.len[w];
        int need=longest*16/10+KWS_PRE+KWS_SLACK;
        if(need>KWS_SPAN)need=KWS_SPAN;
        if(!ended && k->n<need)return KWS_NONE;
        if(!kws_decide(k)){k->state=ended?KWS_WAIT:KWS_REJECT;k->loud=0;return KWS_REJECTED;}
        // Count the speech already heard after the word.
        k->cmd_loud=0;k->cmd_first=-1;
        for(long g=k->wake_end;g<k->seg_start+k->n;g++)
            if(k->seg_e[g-k->seg_start]>k->noise+KWS_LOUD){
                if(k->cmd_first<0)k->cmd_first=g;
                k->cmd_loud++;
            }
        k->state=KWS_AFTER;
        return KWS_HEARD;
    }
    if(k->state==KWS_REJECT){
        if(k->quiet>=KWS_END_QUIET){k->state=KWS_WAIT;k->loud=0;}
        return KWS_NONE;
    }
    if(k->state==KWS_AFTER){
        if(loud && f>=k->wake_end){
            if(k->cmd_first<0)k->cmd_first=f;
            k->cmd_loud++;
        }
        long since=f-k->wake_end;
        int done=k->cmd_loud>=KWS_CMD_MIN && (k->quiet>=KWS_CMD_QUIET || since>=KWS_CMD_MAX);
        if(done){
            // Right after the word, or shortly before the instruction if
            // the user paused. Never earlier than the end of the word.
            k->cmd_start=k->wake_end;
            if(k->cmd_first-KWS_TAIL>k->cmd_start)k->cmd_start=k->cmd_first-KWS_TAIL;
            k->cmd_end=k->last_loud+KWS_TAIL;
            if(k->cmd_end>f+1)k->cmd_end=f+1;
            k->state=KWS_DONE;
            return KWS_COMMAND;
        }
        if(k->cmd_loud<KWS_CMD_MIN && since>=KWS_CMD_WAIT){k->state=KWS_DONE;return KWS_NO_COMMAND;}
    }
    return KWS_NONE;
}
// Feed interleaved stereo, left channel. Stops after the first event and
// reports the frames consumed so the caller can act and continue.
static int kws_feed(struct kws *k,const short *stereo,int frames,int *used){
    int event=KWS_NONE,i=0;
    for(;i<frames && event==KWS_NONE && k->state!=KWS_DONE;i++){
        float s=stereo[2*i];
        k->dc+=(s-k->dc)*(1.0f/256);
        float x=s-k->dc;
        for(int b=0;b<KWS_BANDS;b++){
            float y=kws_bank.b0[b]*(x-k->x2)-kws_bank.a1[b]*k->y1[b]-kws_bank.a2[b]*k->y2[b];
            k->y2[b]=k->y1[b];k->y1[b]=y;
            k->acc[b]+=y*y;
        }
        k->x2=k->x1;k->x1=x;
        if(++k->fill==KWS_HOP){k->fill=0;event=kws_frame(k);}
    }
    *used=i;
    return event;
}
// Earliest stream frame (in 48 kHz frames) the caller still has to keep.
static long kws_keep(const struct kws *k){
    long f=k->state==KWS_WAIT?k->frame-KWS_HISTORY:
           k->state==KWS_REJECT?k->frame:
           k->state==KWS_SEGMENT?k->seg_start:k->wake_end;
    if(f<0)f=0;
    return f*KWS_HOP;
}
