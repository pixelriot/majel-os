// M12: the clips a transcriber gets, cut by the real capture code
// (boot/lab_voice.h, audio/endpoint.h) from synthetic speech. Linked with
// tests/m11_render.c, ARM64 under QEMU, no device.
//   m12_clip <raw 48 kHz stereo S16> <out for Whisper> <out for Parakeet> ...
// Both outputs come from the same samples; only the silence may differ.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../boot/lab_home_states.h"
long m11_now=100000;
long m11_clock(void){return m11_now;}
extern int lab_init(void),lab_voice_begin(int),lab_voice_listening(void),lab_take_clip(unsigned char *,int);
extern void lab_voice_step(void),lab_speech(int,int),lab_engine(int,int,int),m11_room(const short *,long),m11_say(const short *,long),m11_hush(void);
extern void lab_voice_handoff(long *,int *,int *,int *);
static short raw[48000*30*2],still[4800*2];
static unsigned char wav[320044];
int main(int argc,char **argv){
    lab_init();
    for(int i=0;i<9600;i++)still[i]=(short)((i*7919)%5-2);
    for(int a=1;a+2<argc;a+=3){
        FILE *f=fopen(argv[a],"rb");
        if(!f)return 2;
        long n=(long)fread(raw,4,48000*30,f);fclose(f);
        for(int engine=0;engine<2;engine++){
            lab_speech(1,STT_READY);lab_engine(engine,1,100);
            m11_now+=5000;                      // the guard between two recordings
            m11_room(still,4800);
            if(!lab_voice_begin(1))return 3;
            m11_say(raw,n);
            for(int i=0;lab_voice_listening() && i<3000;i++){m11_now+=10;lab_voice_step();}
            m11_hush();
            long ended;int pause,trimmed,cut;
            lab_voice_handoff(&ended,&pause,&trimmed,&cut);
            int bytes=lab_take_clip(wav,sizeof wav);
            if(bytes<=44){printf("NOCLIP %s %d\n",argv[a],engine);continue;}
            f=fopen(argv[a+1+engine],"wb");
            if(!f || fwrite(wav,1,bytes,f)!=(size_t)bytes || fclose(f))return 4;
            printf("CLIP %s %d %d %d %d\n",argv[a+1+engine],(bytes-44)/32,pause,trimmed,cut);
        }
    }
    return 0;
}
