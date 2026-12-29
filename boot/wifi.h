// One-shot test in the dedicated RAM image. Never select a board variant here.
struct wifi_ifreq { char name[16]; unsigned short flags; char rest[22]; };
_Static_assert(sizeof(struct wifi_ifreq)==40,"arm64 ifreq");
static void wifi_number(const char *label,long n){
    char b[24];int i=sizeof(b);
    b[--i]=0;b[--i]='\n';
    long v=n<0?-n:n;
    do {b[--i]='0'+v%10;v/=10;}while(v);
    if(n<0)b[--i]='-';
    send_line("WIFI ");send_line(label);send_line(b+i);
}
static void wifi_log(int fd){
    // No raw log lines, addresses, SSIDs or calibration data go over USB.
    static char buf[8192];
    static const char *tokens[]={
        "CHIP 4359 C0","Adding _plus","bcmdhd_sta.bin_c0_plus_blob",
        "nvram.txt_c0_plus","nvram.txt_murata_c0_plus","nvram_net.txt",
        "Failed to open firmware file","dongle nvram file download failed",
        "Firmware up:","Firmware version =","dhd_bus_init failed","bcmdhd_clm.blob"
    };
    unsigned seen=0;
    for(int i=0;i<512;i++){
        long n=sys(63,fd,buf,sizeof(buf)-1);
        if(n==-32)continue;
        if(n<=0)break;
        buf[n]=0;
        for(int j=0;buf[j];j++){
            for(unsigned k=0;k<sizeof(tokens)/sizeof(tokens[0]);k++){
                if(!(seen&(1U<<k)) && prefix(buf+j,tokens[k])){
                    seen|=1U<<k;
                    send_line("WIFI LOG ");send_line(tokens[k]);send_line("\n");
                }
            }
        }
    }
}
#if !defined(GALAXY_JOIN) || defined(GALAXY_LAB_NET)
#include "wifi_scan.h"
#endif
#ifdef GALAXY_JOIN
#include "join.h"
#endif
static int wifi_cycle(int sock,int scan){
    struct wifi_ifreq req={.name="wlan0"};
    long rc=sys(29,sock,0x8913,&req); // SIOCGIFFLAGS
    if(rc<0){wifi_number("GET ",rc);return 1;}
    unsigned short original=req.flags;
    if(original&1){send_line("WIFI ALREADY UP - SKIP\n");return 1;}
    req.flags=original|1;
    rc=sys(29,sock,0x8914,&req); // SIOCSIFFLAGS
    wifi_number("UP ",rc);
    long readback=sys(29,sock,0x8913,&req);
    int up=readback==0 && (req.flags&1);
    wifi_number("IFF_UP ",readback<0?readback:up);
    int failed=rc!=0 || !up;
#ifdef GALAXY_LAB_NET
    if(!failed)failed=scan?wifi_scan(sock):wifi_join(sock);
    if(!scan){
        // A later job must not inherit the previous DHCP address.
        struct {char name[16];unsigned short family;char zero[22];} clear={.name="wlan0",.family=2};
        sys(29,sock,0x8916,&clear);
    }
#elif defined(GALAXY_JOIN)
    if(!failed)failed=wifi_join(sock);
#else
    if(!failed && scan)failed=wifi_scan(sock);
#endif
    req.flags=original;
    long down=sys(29,sock,0x8914,&req);
    wifi_number("DOWN ",down);
    long final=sys(29,sock,0x8913,&req);
    int off=final==0 && !(req.flags&1);
    wifi_number("IFF_DOWN ",final<0?final:off);
    return failed || down!=0 || !off;
}
static int wifi_probe(int scan){
    int sock=sys(198,2,2,0); // AF_INET, SOCK_DGRAM
    if(sock<0){wifi_number("SOCKET ",sock);return 1;}
    int log=sys(56,-100,"/dev/kmsg",2048);
    if(log>=0 && sys(62,log,0,2)<0){sys(57,log,0,0);log=-1;}
    int status=wifi_cycle(sock,scan);
    sys(57,sock,0,0);
    if(log>=0){wifi_log(log);sys(57,log,0,0);}
    return status;
}
static void wifi_test(int scan){
    send_line("WIFI START\n");
    // Run driver ioctls in a child so PID 1 can return to recovery on timeout.
    long pid=call(220,17,0,0,0,0,0); // clone(SIGCHLD), private address space
    if(!pid){sys(93,wifi_probe(scan),0,0);__builtin_unreachable();}
    if(pid<0){wifi_number("CLONE ",pid);return;}
#ifdef GALAXY_JOIN
    join_clear(join_config,sizeof join_config);
#endif
#ifdef GALAXY_SCREEN
    join_clear(link_token,sizeof link_token);
    for(int i=0;i<1150;i++){
#elif defined(GALAXY_INTERNET)
    for(int i=0;i<850;i++){
#else
    for(int i=0;i<(scan==2?500:300);i++){
#endif
        int status=0;
        long done=call(260,pid,(long)&status,1,0,0,0); // wait4, WNOHANG
        if(done==pid){send_line(status?"WIFI FAIL\n":"WIFI PASS\n");return;}
        if(done<0 && done!=-4){wifi_number("WAIT ",done);break;}
        long ts[]={0,100000000};sys(101,ts,0,0);
    }
    sys(129,pid,9,0);
    send_line("WIFI TIMEOUT\n");
}
