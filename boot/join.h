// Only built into the WPA test image. /run is a private directory in initramfs.
#define WPA_FILE "/run/wpa.conf"
static long join_spawn_io(const char **argv,int keep){
    long pid=call(220,17,0,0,0,0,0);
    if(pid)return pid;
    sys(167,1,9,0); // PR_SET_PDEATHSIG, SIGKILL
    if(sys(173,0,0,0)==1)sys(93,126,0,0);
    for(int fd=keep;fd<64;fd++)sys(57,fd,0,0);
    for(int fd=keep;fd<3;fd++)if(open_rw("/dev/null")!=fd)sys(93,125,0,0);
    const char *env[]={"PATH=/bin:/sbin",0};
    sys(221,argv[0],argv,env);
    sys(93,127,0,0);
    __builtin_unreachable();
}
static long join_spawn(const char **argv){return join_spawn_io(argv,0);}
static void join_pause(void){
    long ts[]={0,100000000};
    sys(101,ts,0,0);
}
static void join_stop(long pid){
    if(pid<=0)return;
    sys(129,pid,15,0);
    for(int i=0;i<12;i++){
        long rc=call(260,pid,0,1,0,0,0);
        if(rc==pid || rc==-10)return;
        join_pause();
    }
    sys(129,pid,9,0);
    call(260,pid,0,0,0,0,0);
}
#ifdef GALAXY_INTERNET
#include "internet.h"
#include "auth_diag.h"
#elif defined(GALAXY_SCREEN)
#include "screen.h"
#else
#include "roundtrip.h"
#endif
static int join_dhcp(int sock){
    static const char *args[]={"/bin/busybox","udhcpc","-f","-n","-q","-i","wlan0",
        "-s","/sbin/lease","-t","3","-T","3","-o","-O","subnet",
#ifdef GALAXY_INTERNET
        "-O","router","-O","dns",
#endif
        0};
    long pid=join_spawn(args);
    if(pid<0){wifi_number("DHCP SPAWN ",pid);return 1;}
    for(int i=0;i<130;i++){
        int status=0;
        if(call(260,pid,(long)&status,1,0,0,0)==pid){
            if(status){wifi_number("DHCP EXIT ",status);return 1;}
            struct {char name[16];unsigned short family,port;unsigned char ip[4],pad[16];} req={.name="wlan0"};
            long rc=sys(29,sock,0x8915,&req); // SIOCGIFADDR
            if(rc<0 || req.family!=2 || !req.ip[0] || req.ip[0]==127 || req.ip[0]>=224){
                wifi_number("NO IPV4 ",rc);return 1;
            }
            send_line("WIFI IPV4 OK\n");
#ifdef GALAXY_INTERNET
            return internet_probe();
#elif defined(GALAXY_SCREEN)
            return wifi_screen(req.ip);
#else
            return link_token[0]?link_test(req.ip):0;
#endif
        }
        join_pause();
    }
    join_stop(pid);
    send_line("WIFI DHCP TIMEOUT\n");
    return 1;
}
static int join_complete(const char *reply){
    for(int i=0;reply[i];i++)
        if((!i || reply[i-1]=='\n') && prefix(reply+i,"wpa_state=COMPLETED\n"))return 1;
    return 0;
}
#ifdef GALAXY_LAB_NET
#include "online.h"
#endif
static int join_status(int sock,long pid){
    struct local_addr {unsigned short family;char name[108];};
    static const struct local_addr local={1,"/run/check"},peer={1,"/run/ctrl/wlan0"};
    int fd=sys(198,1,2|2048,0); // AF_UNIX, SOCK_DGRAM|SOCK_NONBLOCK
    int failed=1,connected=0;
    if(fd<0 || sys(200,fd,&local,sizeof local)<0){send_line("WIFI CTRL ERROR\n");goto done;}
#ifdef GALAXY_INTERNET
    const char *last_event=0,*last_state=0;
    int reports=0;
#ifdef GALAXY_LAB_NET
    int missing=0,final=0;
#endif
    const int ticks=350;
#else
    const int ticks=250;
#endif
    for(int i=0;i<ticks;i++){
        int status=0;
        if(call(260,pid,(long)&status,1,0,0,0)==pid){
            wifi_number("SUPPLICANT EXIT ",status);pid=0;goto done;
        }
        if(!connected && sys(203,fd,&peer,sizeof peer)==0){
            connected=1;
#ifdef GALAXY_INTERNET
            sys(64,fd,"ATTACH",6);
#endif
            sys(35,-100,WPA_FILE,0);
            send_line("WIFI CLIENT READY\n");
        }
        if(connected){
            static char reply[4096];
            if(i%3==0)sys(64,fd,"STATUS",6);
            // Drain unsolicited events as well as requested STATUS replies.
            for(int j=0;j<16;j++){
                long n=sys(63,fd,reply,sizeof(reply)-1);
                if(n<=0)break;
                reply[n]=0;
                int event=reply[0]=='<';
                int complete=!event && join_complete(reply);
#ifdef GALAXY_INTERNET
                const char *notice=event?auth_event(reply):auth_state(reply);
                const char **last=event?&last_event:&last_state;
                if(notice && notice!=*last && reports<32){
                    send_line(notice);
                    *last=notice;
                    reports++;
                }
#ifdef GALAXY_LAB_NET
                if(event && join_quick)final|=auth_final(notice,&missing);
#endif
#endif
                join_clear(reply,n);
                if(complete){
                    send_line("WIFI WPA2 OK\n");
#ifdef GALAXY_LAB_NET
                    if(stay_online){
                        failed=join_online(sock,pid,fd);
                        if(failed==2)pid=0;
                    }else
#endif
                    failed=join_dhcp(sock);
                    goto done;
                }
            }
        }
#ifdef GALAXY_LAB_NET
        if(final)goto done;
#endif
        join_pause();
    }
    send_line(connected?"WIFI AUTH TIMEOUT\n":"WIFI CTRL TIMEOUT\n");
done:
    if(fd>=0)sys(57,fd,0,0);
    join_stop(pid);
    sys(35,-100,"/run/check",0);
    return failed;
}
static int wifi_join(int sock){
    int file=call(56,-100,(long)WPA_FILE,1|64|128,0600,0,0);
    if(file<0){wifi_number("CONFIG ",file);return 1;}
    int size=length(join_config);
    int ok=size>0 && sys(64,file,join_config,size)==size;
    join_clear(join_config,sizeof join_config);
    sys(57,file,0,0);
    int failed=1;
    if(ok){
        static const char *args[]={"/sbin/wpa_supplicant","-iwlan0","-Dnl80211","-c" WPA_FILE,0};
        long pid=join_spawn(args);
        if(pid>0)failed=join_status(sock,pid);
        else wifi_number("SPAWN ",pid);
    }else send_line("WIFI CONFIG ERROR\n");
    sys(35,-100,WPA_FILE,0);
    return failed;
}
