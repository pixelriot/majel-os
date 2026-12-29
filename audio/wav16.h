#pragma once
static void wav16_put(unsigned char *p,unsigned v,int bytes){
    for(int i=0;i<bytes;i++)p[i]=(unsigned char)(v>>(8*i));
}
// Decimate 48 kHz stereo by three. Symmetric 97-tap Blackman-windowed
// sinc at 7 kHz, Q15, normalized for unity DC gain. Clamp at the edges.
static int wav16(unsigned char *dst,int capacity,const short *stereo,int frames){
    static const short left[49]={
        0,0,0,0,1,2,3,-1,-6,-9,-3,9,19,14,-8,-33,-37,-7,42,70,
        41,-37,-108,-102,0,134,187,84,-125,-282,-227,47,356,429,
        136,-361,-672,-465,226,928,1008,178,-1154,-1979,-1268,
        1310,5002,8260,9564
    };
    if(!dst || !stereo || frames<1 || frames>480000)return 0;
    int count=(frames+2)/3,bytes=count*2;
    if(capacity<44+bytes)return 0;
    wav16_put(dst,0x46464952u,4);              // "RIFF"
    wav16_put(dst+4,(unsigned)(36+bytes),4);
    wav16_put(dst+8,0x45564157u,4);            // "WAVE"
    wav16_put(dst+12,0x20746d66u,4);           // "fmt "
    wav16_put(dst+16,16,4);
    wav16_put(dst+20,1,2);                     // PCM
    wav16_put(dst+22,1,2);                     // mono
    wav16_put(dst+24,16000,4);
    wav16_put(dst+28,32000,4);
    wav16_put(dst+32,2,2);
    wav16_put(dst+34,16,2);
    wav16_put(dst+36,0x61746164u,4);           // "data"
    wav16_put(dst+40,(unsigned)(bytes),4);
    for(int i=0;i<count;i++){
        int pos=i*3;
        long long total=(long long)left[48]*(stereo[2*pos]+stereo[2*pos+1]);
        for(int j=1;j<=48;j++){
            int a=pos>=j?2*(pos-j):0;
            int b=pos+j<frames?2*(pos+j):2*(frames-1);
            total+=(long long)left[48-j]*(stereo[a]+stereo[a+1]+stereo[b]+stereo[b+1]);
        }
        long long value=(total+32768)>>16;
        int v=value>32767?32767:value< -32768?-32768:(int)value;
        dst[44+i*2]=(unsigned char)v;
        dst[45+i*2]=(unsigned char)((unsigned short)v>>8);
    }
    return 44+bytes;
}
// Raise quiet speech to about -3 dBFS, like the earlier SoX path (gain -n -3).
// Never attenuates and adds at most 24 dB. Returns the gain in Q8.
static int wav16_normalize(unsigned char *wav,int bytes){
    if(!wav || bytes<46)return 256;
    int peak=0;
    for(int i=44;i+1<bytes;i+=2){
        int v=(short)(unsigned short)(wav[i] | wav[i+1]<<8);
        if(v<0)v=-v;
        if(v>peak)peak=v;
    }
    if(!peak)return 256;
    int gain=23197*256/peak;
    if(gain>4096)gain=4096;
    if(gain<=256)return 256;
    for(int i=44;i+1<bytes;i+=2){
        long v=((long)(short)(unsigned short)(wav[i] | wav[i+1]<<8)*gain+128)>>8;
        int c=v>32767?32767:v< -32768?-32768:(int)v;
        wav[i]=(unsigned char)c;
        wav[i+1]=(unsigned char)((unsigned short)c>>8);
    }
    return gain;
}
