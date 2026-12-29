#define _start unused_boot
#include "../boot/init.c"
#undef _start
#undef sys
static long mock(long n,long a,long b,long c);
#define sys(n,a,b,c) mock(n,(long)(a),(long)(b),(long)(c))
#define AUDIO_TEST
#include "../audio/record.c"
static int current[900],failure,writes;
static void check(int ok){if(!ok)call(93,1,0,0,0,0,0);}
static long mock(long n,long a,long b,long c){
    if(n==56)return equal((char*)b,"/dev/snd/pcmC0D0c")?51:50;
    if(n==57 || n==101)return 0;
    if(n==63 && a==51)return failure==3?-5:c;
    if(n!=29)return -1;
    if(a==51){
        if(b==HW_PARAMS){
            check(params.intervals[3].min==48000 && params.intervals[2].min==2);
            return failure==2?-22:0;
        }
        return 0;
    }
    if(b==CTL_INFO){
        struct control_info *v=(void*)c;
        for(int i=0;i<STEPS;i++){
            struct route *s=&route[i];
            if(v->id.num!=s->id)continue;
            v->type=s->type;v->access=3;v->count=1;
            label(v->id.name,s->name,43);
            if(s->choice)label(v->value.choice.name,s->choice,63);
            if(failure==4 && i==4)v->id.name[0]='X';
            return 0;
        }
        return -1;
    }
    struct control_value *v=(void*)c;
    int id=v->id.num;
    if(b==CTL_READ)v->data.integers[0]=current[id];
    else if(b==CTL_WRITE){
        writes++;
        if(failure==1 && writes==3)return -5;
        current[id]=v->data.integers[0];
    }else return -1;
    return 0;
}
void _start(void){
    for(failure=0;failure<=4;failure++){
        writes=0;used=0;
        int ok=run_capture();
        check(ok==(failure==0));
        check(failure!=4 || writes==0);
        for(int i=0;i<900;i++)check(!current[i]);
    }
    call(93,0,0,0,0,0,0);
}
