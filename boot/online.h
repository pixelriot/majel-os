// The resident session owns wpa_supplicant and a renewing DHCP client.
// No network service listens on WLAN. Only signed lab requests start probes.
static int online_file(const char *path){
    int fd=sys(56,-100,path,0);
    if(fd<0)return 0;
    char c;
    int ok=sys(63,fd,&c,1)==1;
    sys(57,fd,0,0);
    return ok;
}
static int join_online(int sock,long supplicant,int ctrl){
    static const char *args[]={"/bin/busybox","udhcpc","-f","-n","-i","wlan0",
        "-s","/sbin/lease","-t","3","-T","3","-o","-O","subnet","-O","router","-O","dns",0};
    long dhcp=join_spawn(args);
    if(dhcp<=0){send_line("WIFI DHCP TIMEOUT\n");return 1;}
    int ready=0,silence=0,missing=0;
    static char reply[4096];
    for(unsigned tick=0;;tick++){
        int status=0;
        if(call(260,dhcp,(long)&status,1,0,0,0)==dhcp){dhcp=0;break;}
        if(call(260,supplicant,(long)&status,1,0,0,0)==supplicant){
            join_stop(dhcp);
            return 2; // already reaped
        }
        if(!(tick%20))sys(64,ctrl,"STATUS",6);
        long n=sys(63,ctrl,reply,sizeof(reply)-1);
        if(n>0){
            reply[n]=0;
            if(reply[0]!='<' && join_complete(reply))silence=0;
            join_clear(reply,n);
        }
        if(++silence>70)break;
        if(!ready && online_file("/run/lease-ready")){
            struct {char name[16];unsigned short family,port;unsigned char ip[4],pad[16];} req={.name="wlan0"};
            if(sys(29,sock,0x8915,&req) || req.family!=2 || !req.ip[0] || req.ip[0]==127 ||
               req.ip[0]>=224 || !online_file("/etc/resolv.conf"))break;
            send_line("WIFI IPV4 OK\nWIFI GATEWAY OK\nWIFI ONLINE\n");
            ready=1;
        }
        if(!ready && tick>140)break;
        if(ready){
            if(online_file("/run/lease-ready"))missing=0;
            else if(++missing>30)break;
        }
        join_pause();
    }
    if(dhcp>0)join_stop(dhcp);
    if(!ready)send_line("WIFI DHCP TIMEOUT\n");
    return 1;
}
