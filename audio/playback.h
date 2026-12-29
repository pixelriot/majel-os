// Spoken replies through the earpiece (receiver). Include after pcm.h.
//
// Route from the device's mixer_paths_0.xml, path "media-handset": the codec
// drives the earpiece directly through HPOUT3. The loudspeaker path
// ("media-speaker") needs DSP5 firmware and the external amplifier on AIF4,
// which this Linux does not load, so it is not used.
// One playback at a time, never together with a capture. Nonblocking: the
// caller pumps play_pump() from its event loop. play_close() always drops
// the PCM and restores every mixer value it changed.
static struct route speaker_route[]={
    // Galaxy mixer_paths_0.xml, gain-media-handset. One mono source.
    {239,"HPOUT3L Input 1 Volume",2,23,0},
    {627,"HPOUT3L Input 1",3,20,"AIF1RX1"},
    {261,"HPOUT3 Digital Switch",1,3,0,.stereo_switch=1},
    {516,"RCV Switch",1,1,0}
};
enum { SPEAKER_STEPS=sizeof(speaker_route)/sizeof(speaker_route[0]),
       PLAY_CHUNK=1024, PLAY_BUFFER=4*1024, PLAY_STALL=2000 };
enum { PLAY_DONE=0, PLAY_MORE=1, PLAY_IDLE=2, PLAY_FAIL=-1 };
// Input: 24 kHz mono S16 as delivered by the speech service.
static struct playback {
    int ctrl,fd,underruns,restored;
    const short *pcm;
    int count,next;            // input samples and the next one to convert
    int chunk_bytes,chunk_sent;
    long last,drained_at;
} play={-1,-1};
static short play_chunk[PLAY_CHUNK*2];
static int play_open(const short *pcm,int count){
    used=0;
    play=(struct playback){.ctrl=-1,.fd=-1,.restored=1,.pcm=pcm,.count=count};
    if(!pcm || count<1){error("no audio",count);return 0;}
    play.ctrl=sys(56,-100,"/dev/snd/controlC0",2);
    if(play.ctrl<0){error("control open",play.ctrl);return 0;}
    if(!route_apply(play.ctrl,speaker_route,SPEAKER_STEPS))return 0;
    play.fd=sys(56,-100,"/dev/snd/pcmC0D0p",2048|2);
    if(play.fd<0){error("pcm open",play.fd);return 0;}
    if(pcm_setup(play.fd,4)<0)return 0;
    // The default start threshold starts the stream with the first write.
    play.last=PCM_CLOCK;
    return 1;
}
// 24 kHz mono to 48 kHz stereo: every input sample, then the midpoint.
static void play_fill(void){
    int frames=0;
    while(frames<PLAY_CHUNK && play.next<play.count){
        int a=play.pcm[play.next],b=play.next+1<play.count?play.pcm[play.next+1]:a;
        short mid=(short)((a+b)/2);
        play_chunk[2*frames]=play_chunk[2*frames+1]=(short)a;
        play_chunk[2*frames+2]=play_chunk[2*frames+3]=mid;
        frames+=2;play.next++;
    }
    play.chunk_bytes=frames*4;play.chunk_sent=0;
}
// PLAY_MORE after progress, PLAY_IDLE when the device is full, PLAY_DONE once
// everything was written and has had time to play, PLAY_FAIL with a reason.
static int play_pump(void){
    if(play.fd<0)return PLAY_FAIL;
    long now=PCM_CLOCK;
    if(play.drained_at)return now>=play.drained_at?PLAY_DONE:PLAY_IDLE;
    if(play.chunk_sent==play.chunk_bytes){
        if(play.next>=play.count){
            play.drained_at=now+PLAY_BUFFER*1000/RATE+80;
            return PLAY_IDLE;
        }
        play_fill();
    }
    if(now<play.last || now-play.last>PLAY_STALL){error("stalled frames",play.next);return PLAY_FAIL;}
    long got=sys(64,play.fd,(char*)play_chunk+play.chunk_sent,play.chunk_bytes-play.chunk_sent);
    if(got>0){play.chunk_sent+=got;play.last=now;return PLAY_MORE;}
    if(got==-32 && ++play.underruns<=3){
        if(sys(29,play.fd,PREPARE,0)>=0)return PLAY_MORE;
    }
    if(got!=-11 && got!=-4){error("PCM write",got);return PLAY_FAIL;}
    return PLAY_IDLE;
}
// Safe in any state and more than once. Stops the sound at once.
static int play_close(void){
    if(play.fd>=0){
        sys(29,play.fd,DROP,0);
        sys(57,play.fd,0,0);
        play.fd=-1;
    }
    for(usize i=0;i<sizeof play_chunk;i++)((volatile char*)play_chunk)[i]=0;
    play.pcm=0;play.count=play.next=play.chunk_bytes=play.chunk_sent=0;
    if(play.ctrl<0)return play.restored;
    int restored=route_restore(play.ctrl,speaker_route,SPEAKER_STEPS);
    sys(57,play.ctrl,0,0);
    play.ctrl=-1;
    play.restored=restored;
    return restored;
}
