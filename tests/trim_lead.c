// Real endpoint detector and voice_trim() on raw mono 48 kHz S16 clips.
// stdin: repeated <int frames><samples>. stdout per clip: end start length lead...
#include <stdio.h>
enum { RATE=48000, FRAMES=RATE*10 };
static short samples[FRAMES*2];
#include "../audio/endpoint.h"
#include "../boot/lab_trim.h"
int main(void){
    int n;
    while(fread(&n,4,1,stdin)==1){
        static short mono[FRAMES];
        if(n<0 || n>FRAMES || fread(mono,2,n,stdin)!=(size_t)n)return 1;
        for(int i=0;i<n;i++)samples[2*i]=samples[2*i+1]=mono[i];
        struct endpoint e={0};
        int end=endpoint_update(&e,n),start=0,length=0,lead[LEAD_COUNT];
        voice_lead_reset();
        if(end>0)length=voice_trim(&e,end,&start);
        lab_voice_lead(lead);
        printf("%d %d %d %d %d %d %d %d\n",end,start,length,lead[0],lead[1],lead[2],lead[3],lead[4]);
    }
    return 0;
}
