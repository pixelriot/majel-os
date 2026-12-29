// M12: silence before and after speech, left out of the clip for Parakeet. Needs
// RATE, samples and audio/endpoint.h. Included by lab_voice.h and tests/trim_lead.c.
//
// Numbers only, to see on the device why voice_trim() keeps the beginning. -1: not
// looked at. floor: level the detector took for the room. early: loudest of the
// first windows it ignores (100 to 260 ms). early_ms: end of the switch-on sound,
// 0 if none. first_ms: first sound after it. onset_ms: the detector recognized
// speech.
enum { LEAD_FLOOR, LEAD_EARLY, LEAD_EARLY_MS, LEAD_FIRST_MS, LEAD_ONSET_MS, LEAD_COUNT };
static int voice_lead[LEAD_COUNT]={-1,-1,-1,-1,-1};
static void voice_lead_reset(void){for(int i=0;i<LEAD_COUNT;i++)voice_lead[i]=-1;}
void lab_voice_lead(int out[LEAD_COUNT]){for(int i=0;i<LEAD_COUNT;i++)out[i]=voice_lead[i];}
// The computing time of Parakeet grows with the length of the clip, also for
// silence. Leave out only what is clearly silence: more than TRIM_KEEP before the
// first and after the last 20 ms window that reaches the detector's low "still
// speaking" level. Any doubt keeps the audio: a restless room, no quiet floor, or
// little to gain. The scan sees every window, so soft beginnings and endings count
// as speech. M12.1: in a louder room (floor above TRIM_ROOM_MAX) soft speech can hide
// below that level, so nothing is left out there. In a quiet room 100 ms on average
// above one and a half times the floor (soft_sound) already count as sound, and before
// the first loud sound they keep the whole beginning. 600 ms: with 400 ms the model
// lost a "nicht" more often (tests/m12_trim.py).
//
// The microphone of the Galaxy makes a sound when it is switched on: level 69 to 90
// at 100 ms, in a quiet room still above the floor after 260 ms. It is ignored only
// if it is quiet (TRIM_HEAD_MAX), only fades, is nearly gone after 200 ms (measured
// below 18, TRIM_HEAD_LATE), is over after TRIM_HEAD_END windows and
// TRIM_GAP windows without any sound follow. Otherwise it may be a word: keep all.
// Not told apart: a syllable that begins within 50 ms of the microphone opening and is
// followed by such a pause (tests/trim_lead.py counts it).
enum { TRIM_KEEP=RATE*3/5, TRIM_MIN=RATE/5, TRIM_SETTLE=5, TRIM_SKIP=13,
       TRIM_HEAD_MAX=140, TRIM_HEAD_LATE=24, TRIM_HEAD_END=30, TRIM_GAP=30,
       TRIM_ROOM_MAX=4, TRIM_SOFT=5 };
// Sum of TRIM_SOFT windows in 1/256 of a level against the floor of the room.
static int soft_sound(long sum,int floor){return sum>=(floor*3+4)*(long)(128*TRIM_SOFT);}
static int voice_trim(const struct endpoint *e,int frames,int *start){
    int dc=0,first=-1,last=-1,n=frames/WINDOW;
    int head=TRIM_SETTLE,low=TRIM_HEAD_MAX;     // end of the switch-on sound, quietest so far
    long recent[TRIM_SOFT]={0},soft=0;          // the last windows, without the switch-on sound
    int count=0;
    *start=0;
    voice_lead[LEAD_FLOOR]=e->noise;
    voice_lead[LEAD_EARLY]=voice_lead[LEAD_EARLY_MS]=0;
    voice_lead[LEAD_ONSET_MS]=e->onset_frame/(RATE/1000);
    for(int w=0;w<n;w++){
        long sum=0;
        for(int i=0;i<WINDOW;i++){
            int delta=samples[2*(w*WINDOW+i)]*256-dc;
            dc+=delta>>7;
            sum+=delta<0?-delta:delta;
        }
        int level=sum/(WINDOW*256);
        if(w<TRIM_SETTLE)continue;
        sum/=WINDOW;
        if(w<TRIM_SKIP && level>voice_lead[LEAD_EARLY])voice_lead[LEAD_EARLY]=level;
        int sound=level>=e->noise*2+4;
        if(first<0 && w<TRIM_HEAD_END && level<=(w==TRIM_SETTLE?low:low+low/4+4) &&
           (w<10 || !sound || level<=TRIM_HEAD_LATE)){
            if(level<low)low=level;
            if(sound){head=w+1;voice_lead[LEAD_EARLY_MS]=head*20;}
            continue;
        }
        soft+=sum-recent[count%TRIM_SOFT];
        recent[count++%TRIM_SOFT]=sum;
        int doubt=count>=TRIM_SOFT && soft_sound(soft,e->noise);
        if(!sound && !doubt)continue;
        if(first<0){
            voice_lead[LEAD_FIRST_MS]=w*20;
            first=!sound || w<TRIM_SKIP || w-head<TRIM_GAP?0:w;
        }
        last=w;
    }
    if(e->noise>TRIM_ROOM_MAX || first<0 || last<0)return frames;
    int from=first*WINDOW-TRIM_KEEP,to=(last+1)*WINDOW+TRIM_KEEP;
    if(from<0)from=0;
    if(to>frames)to=frames;
    if(frames-(to-from)<TRIM_MIN)return frames;
    *start=from;
    return to-from;
}
