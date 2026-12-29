#define _start boot_entry
#include "../boot/init.c"
#undef _start
#undef sys
static long mock(long n,long a,long b,long c);
#define sys(n,a,b,c) mock(n,(long)(a),(long)(b),(long)(c))
#include "../boot/wifi.h"
static int flags,mode,writes,reads;
static void check(int ok){if(!ok)call(93,1,0,0,0,0,0);}
static long mock(long n,long a,long b,long c){
    if(n==198)return 42;
    if(n==56)return -2;
    if(n==57)return 0;
    if(n==101 && ((long*)a)[1]==250000000)return 0;
    if(n==93 || n==101 || n==129)return call(n,a,b,c,0,0,0);
    check(n==29 && a==42);
    struct wifi_ifreq *r=(void*)c;
    check(equal(r->name,"wlan0"));
    if(b==0x8b18 || b==0x8b19){
        check(flags==0x1003 && writes==1);
        struct wifi_scan_req *scan=(void*)c;
        if(b==0x8b18){
            check(!scan->data && !scan->length && !scan->flags);
            reads=0;
            return mode==5?-95:0;
        }
        check(scan->length==65535 && !scan->flags);
        if(++reads<3 || mode==6)return -11;
        if(mode==7)return -7;
        unsigned char events[56]={24,0,21,139,[24]=8,[26]=1,[32]=24,[34]=21,[35]=139};
        for(int i=0;i<56;i++)scan->data[i]=events[i];
        scan->length=mode==8?55:mode==9?0:56;
        return 0;
    }
    if(b==0x8913){
        if(mode==2 && writes==1)return -5;
        r->flags=flags;return 0;
    }
    check(b==0x8914);
    writes++;
    if(mode==1 && writes==1)return -2;
    if(mode==3 && writes==2)return -5;
    flags=r->flags;
    return 0;
}
void _start(void){
    for(mode=0;mode<5;mode++){
        flags=mode==4?0x1003:0x1002;
        writes=0;
        check(wifi_cycle(42,0)==(mode!=0));
        check(flags==((mode>=3)?0x1003:0x1002));
        check(writes==(mode==4?0:2));
    }
    unsigned char bad[]={0,0,0,0};
    check(wifi_cells(bad,4)==-1 && wifi_cells(bad,3)==-1);
    for(mode=5;mode<=9;mode++){
        flags=0x1002;writes=0;
        check(wifi_cycle(42,1)==(mode!=9));
        check(flags==0x1002 && writes==2);
        if(mode==6)check(reads==60);
    }
    serial_fd=1;
    flags=0x1002;mode=0;writes=0;
    wifi_test(1);
    call(93,0,0,0,0,0,0);
}
