#define GALAXY_MIC
#define _start boot_entry
#include "../boot/init.c"
#undef _start
void _start(void){
    command("DEV");
    command("LISTEN");
    if(!listen_requested)sys(93,1,0,0);
    long pos=0;
    while(pos<(long)sizeof(samples)){
        long n=sys(63,0,(char*)samples+pos,sizeof(samples)-pos);
        if(n<=0)sys(93,2,0,0);
        pos+=n;
    }
    struct endpoint detector={0};
    for(int available=0;available<FRAMES;){
        available+=1024;
        if(available>FRAMES)available=FRAMES;
        int count=endpoint_update(&detector,available);
        if(count>=0)sys(93,!stream_voice(1,count),0,0);
    }
    sys(93,3,0,0);
}
