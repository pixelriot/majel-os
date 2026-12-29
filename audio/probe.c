// Freestanding ARM64 recovery utility. No PCM opens or mixer writes.
#ifndef AUDIO_TEST
#define _start unused_boot
#include "../boot/init.c"
#undef _start
#endif

#include "alsa.h"
static struct control_id ids[64];
static struct control_list list;
static struct control_info info;
static struct control_value value;
static void flush(void){
    output[used++]='\n';
    if(!write_all(1,output,used,millis()+3000))sys(93,1,0,0);
    used=0;
}
static int relevant(const char *s){
    if(prefix(s,"HPOUT3") || prefix(s,"RCV ") || prefix(s,"AIF1RX1 ") ||
       prefix(s,"DSP5 Firmware") || prefix(s,"SPK Switch") || prefix(s,"Speaker Gain"))return 1;
    for(;*s;s++){
        if(prefix(s,"Mic")||prefix(s,"MIC")||prefix(s,"ADC")||
           prefix(s,"AIF1TX")||prefix(s,"IN1")||prefix(s,"IN2")||
           prefix(s,"IN3")||prefix(s,"IN4")||prefix(s,"Capture"))return 1;
    }
    return 0;
}
static void inspect(int fd,struct control_id *id){
    id->name[43]=0;
    decimal(id->num);put(' ');string(id->name);
    if(id->index){put('#');decimal(id->index);}
    if(!relevant(id->name)){flush();return;}
    info.id.num=id->num;
    info.value.choice.item=0;
    long err=sys(29,fd,CTL_INFO,&info);
    if(err){string(" info errno=");decimal(-err);flush();return;}
    string(" type=");decimal(info.type);string(" channels=");decimal(info.count);
    if(info.type==1 || info.type==2){
        string(" range=");decimal(info.value.range[0]);string("..");decimal(info.value.range[1]);
    }
    if(info.type==3){string(" options=");decimal(info.value.choice.items);}
    if(info.type>=1 && info.type<=3 && (info.access&1) && info.count<=128){
        value.id.num=id->num;
        err=sys(29,fd,CTL_READ,&value);
        if(err){string(" read errno=");decimal(-err);}
        else{
            string(" current=");
            for(u32 j=0;j<info.count;j++){
                if(j)put(',');
                decimal(info.type==3?(long)value.data.items[j]:value.data.integers[j]);
            }
        }
    }
    // Read named enum choices, never set the selected item.
    if(info.type==3 && (prefix(id->name,"AIF1TX1 ")||prefix(id->name,"AIF1TX2 ")||
                       prefix(id->name,"HPOUT3L Input 1")||info.value.choice.items<=12)){
        u32 n=info.value.choice.items;
        for(u32 j=0;j<n && j<256;j++){
            info.value.choice.item=j;
            if(sys(29,fd,CTL_INFO,&info))break;
            info.value.choice.name[63]=0;
            if(used>1900)flush();
            put(' ');decimal(j);put('=');string(info.value.choice.name);
        }
    }
    flush();
}
void _start(void){
    char path[]="/dev/snd/controlC0";
    int cards=0;
    for(int i=0;i<8;i++){
        path[sizeof(path)-2]='0'+i;
        int fd=sys(56,-100,path,0);
        if(fd<0){
            if(i==0 || fd!=-2){string(path);string(" open errno=");decimal(-fd);flush();}
            continue;
        }
        cards++;
        string("Card ");decimal(i);flush();
        list.ids=ids;list.space=64;list.offset=0;
        do{
            long rc=sys(29,fd,CTL_LIST,&list);
            if(rc){string("list errno=");decimal(-rc);flush();break;}
            if(!list.used || list.used>64)break;
            for(u32 j=0;j<list.used;j++)inspect(fd,&ids[j]);
            list.offset+=list.used;
        }while(list.offset<list.count && list.offset<8192);
        string("Controls: ");decimal(list.offset);flush();
        sys(57,fd,0,0);
    }
    sys(93,cards?0:2,0,0);
}
