// Fixed-function worker for a single signed network job. No program or key in argv.
#define GALAXY_WIFI
#define GALAXY_JOIN
#define GALAXY_INTERNET
#define GALAXY_HTTPS
#define GALAXY_LAB_NET
static int use_api,stay_online,join_quick;
#define _start unused_start
#include "init.c"
#undef _start

static int job(void){
    char request[160];
    int used=0;
    while(used<sizeof request-1){
        long n=sys(63,0,request+used,1);
        if(n==-4)continue;
        if(n<0)return 1;
        if(!n)break;
        if(request[used]=='\n'){use_api=1;break;}
        used+=n;
    }
    request[used]=0;
    if(used==sizeof request-1 || length(request)!=used)return 1;
    serial_fd=1;
    if(used==15 && prefix(request,use_api?"ASK2 ":"LIVE ")){
        for(int i=0;i<10;i++){
            if(request[5+i]<'0' || request[5+i]>'9')return 1;
            verify_time[i]=request[5+i];
        }
        send_line("WIFI REUSED\n");
        return internet_probe();
    }
    int scan=equal(request,"SCAN");
    if(use_api){
        if(!prefix(request,"ASK1 "))return 1;
        request[0]='H';request[1]='T';request[2]='P';request[3]='S';
    }
    // The network of a scanned code: as AUTO, but gives up early.
    if(!use_api && prefix(request,"CODE ")){
        join_quick=1;
        request[0]='A';request[1]='U';request[2]='T';request[3]='O';
    }
    stay_online=!use_api && prefix(request,"AUTO ");
    if(stay_online){
        if(!join_parse(request+5))return 1;
        join_clear(request,sizeof request);
    }else if(!scan){
        command(request);
        join_clear(request,sizeof request);
        if(wifi_requested!=3)return 1;
    }
    send_line("WIFI START\n");
    int sock=sys(198,2,2,0);
    if(sock<0)return 1;
    int failed=wifi_cycle(sock,scan);
    sys(57,sock,0,0);
    join_clear(join_config,sizeof join_config);
    return failed;
}

void _start(void){
    sys(93,job(),0,0);
    __builtin_unreachable();
}
