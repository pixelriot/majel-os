#define _start boot_entry
#include "../boot/init.c"
#undef _start
#include "../boot/join_packet.h"
static int scenario,flags,dhcp,removed,stopped;
static void check(int ok){if(!ok)call(93,1,0,0,0,0,0);}
static long mock(long n,long a,long b,long c,long d,long e,long f){
    if(n==220)return ++dhcp==1?77:78;
    if(n==260){
        if(a==78 && scenario!=4){
            *(int*)b=scenario==3?256:0;
            return a;
        }
        if(a==77 && scenario==2){*(int*)b=256;return a;}
        if(stopped==a)return a;
        return 0;
    }
    if(n==129){stopped=a;return 0;}
    if(n==56){check(c==(1|64|128) && d==0600);return 12;}
    if(n==35){if(equal((char*)b,"/run/wpa.conf"))removed++;return 0;}
    if(n==64){
        if(a==12)check(prefix((char*)b,"ctrl_interface="));
        else check(a==13 && c==6);
        return c;
    }
    if(n==198)return 13;
    if(n==200 || n==203 || n==57 || n==101)return 0;
    if(n==63){
        const char *s=scenario==1?"wpa_state=SCANNING\n":"ssid=test\nwpa_state=COMPLETED\n";
        int i=0;
        while(s[i]){((char*)b)[i]=s[i];i++;}
        return i;
    }
    if(n==29){
        check(a==42 && equal((char*)c,"wlan0"));
        unsigned short *field=(void*)(c+16);
        if(b==0x8913)*field=flags;
        else if(b==0x8914)flags=*field;
        else if(b==0x8915){*field=2;((unsigned char*)c)[20]=scenario==5?0:192;}
        else check(0);
        return 0;
    }
    check(0);return -1;
}
#undef sys
#define call(n,a,b,c,d,e,f) mock(n,(long)(a),(long)(b),(long)(c),(long)(d),(long)(e),(long)(f))
#define sys(n,a,b,c) call(n,a,b,c,0,0,0)
#define GALAXY_JOIN
#include "../boot/wifi.h"
#undef call
void _start(void){
    check(!join_complete("ssid=wpa_state=COMPLETED\n"));
    check(!join_complete("wpa_state=COMPLETEDX\n"));
    check(!join_parse("aa abc") && !join_parse("00\npsk=abc"));
    for(scenario=0;scenario<6;scenario++){
        flags=0x1002;dhcp=removed=stopped=0;
        check(join_parse("616263 0000000000000000000000000000000000000000000000000000000000000000"));
        check(wifi_cycle(42,2)==(scenario!=0));
        check(flags==0x1002 && removed && !join_config[0]);
        check(dhcp==((scenario==1 || scenario==2)?1:2));
        if(scenario!=2)check(stopped==77);
    }
    call(93,0,0,0,0,0,0);
}
