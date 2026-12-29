// Exercise the probe's enumeration loop without a sound card or any device access.
#define _start unused_boot
#include "../boot/init.c"
#undef _start
#undef sys
static long mock(long n,long a,long b,long c);
#define sys(n,a,b,c) mock(n,(long)(a),(long)(b),(long)(c))
#define AUDIO_TEST
#include "../audio/probe.c"
static long mock(long n,long a,long b,long c){
    if(n==93)return call(93,a,0,0,0,0,0);
    if(n==56)return equal((char*)b,"/dev/snd/controlC0") && !c ? 50 : -2;
    if(n==57)return 0;
    if(n!=29 || a!=50)return -1;
    if(b==CTL_LIST){
        struct control_list *l=(void*)c;
        l->count=65;l->used=l->offset?1:64;
        for(u32 i=0;i<l->used;i++){
            int id=l->offset+i+1;
            l->ids[i].num=id;
            label(l->ids[i].name,id==65?"AIF1TX1 Input 1":id==1?"Main Mic Switch":"Other",43);
        }
    }else if(b==CTL_INFO){
        struct control_info *v=(void*)c;
        v->access=v->count=1;
        if(v->id.num==1){v->type=1;v->value.range[1]=1;}
        else {
            v->type=3;v->value.choice.items=2;
            label(v->value.choice.name,v->value.choice.item?"IN1L":"None",63);
        }
    }else if(b==CTL_READ){
        ((struct control_value*)c)->data.integers[0]=1;
    }else return -1;
    return 0;
}
