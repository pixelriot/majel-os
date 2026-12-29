// Host tool for the M09 tests: 48 kHz stereo S16_LE on stdin, the clip the
// service would hand to the transcriber on stdout (audio/wav16.h, normalized).
#include <stdio.h>
#include "../audio/wav16.h"
static short pcm[480000*2];
static unsigned char wav[320044];
int main(void){
    size_t n=fread(pcm,4,480000,stdin);
    int bytes=wav16(wav,sizeof wav,pcm,(int)n);
    if(bytes<=0)return 1;
    wav16_normalize(wav,bytes);
    return fwrite(wav,1,bytes,stdout)!=(size_t)bytes;
}
