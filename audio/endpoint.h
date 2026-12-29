// One channel of interleaved stereo. Keep the original PCM for transcription.
enum { WINDOW=RATE/50, WAIT_FRAMES=RATE*5, QUIET_WINDOWS=45 };
struct endpoint {
    int wait_seconds, skipped, onset_frame;
    int frames, dc, noise, onset, speaking, quiet, peak;
};

// Let a short "Computer ..." lead into the request without reopening ALSA.
static int quiet_limit(const struct endpoint *e){
    return e->wait_seconds && e->frames-e->quiet*WINDOW-e->onset_frame<RATE ? 75 : QUIET_WINDOWS;
}

// In wake mode keep at least 600 ms of lead-in, including the 250 ms
// trimmed by SoX. Preserve unread partial windows across compaction.
static long compact_wait(struct endpoint *e,long bytes){
    if(!e->wait_seconds || e->speaking || e->frames<RATE)return bytes;
    int drop=e->frames-30*WINDOW;
    long kept=bytes-drop*4;
    for(long i=0;i<kept;i++)((char*)samples)[i]=((char*)samples)[i+drop*4];
    e->frames-=drop;
    e->skipped+=drop;
    return kept;
}

// Consume complete 20 ms windows even when ALSA splits them across reads.
// Return -1 while recording, 0 on silence, or the exact frame count to send.
static int endpoint_update(struct endpoint *e,int available){
    while(e->frames+WINDOW<=available){
        long sum=0;
        for(int i=0;i<WINDOW;i++){
            int delta=samples[2*e->frames++]*256-e->dc;
            e->dc+=delta>>7;
            sum+=delta<0?-delta:delta;
        }
        int level=sum/(WINDOW*256);
        // Ignore the microphone startup transient, then learn the room floor.
        if(e->frames<=13*WINDOW)continue;
        if(level>e->peak)e->peak=level;
        if(!e->speaking){
            if(e->frames==14*WINDOW || level<e->noise)e->noise=level;
            int threshold=e->noise*3+6;
            if(level>=threshold)e->onset++;
            else e->onset=0;
            if(e->onset>=4){
                e->speaking=1;
                e->onset_frame=e->frames;
            }
            else if(e->frames+e->skipped>=(e->wait_seconds?e->wait_seconds*RATE:WAIT_FRAMES) && !e->onset)return 0;
        }else{
            if(level>=e->noise*2+4)e->quiet=0;
            else {e->quiet++;if(e->quiet>=quiet_limit(e))return e->frames;}
        }
        if(e->frames==FRAMES)return e->frames;
    }
    return -1;
}
