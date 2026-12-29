// Feed the display process via a private pipe, never through argv or the network.
static int wifi_screen(const unsigned char *ip){
    int fds[2];
    if(sys(59,fds,0,0)<0)return 1;
    int ok=sys(64,fds[1],ip,4)==4 && sys(64,fds[1],link_token,32)==32;
    sys(57,fds[1],0,0);
    long pid=ok?call(220,17,0,0,0,0,0):-1;
    if(pid==0){
        sys(167,1,9,0);
        if(sys(173,0,0,0)==1 || sys(24,fds[0],0,0)<0 || sys(24,serial_fd,1,0)<0)
            sys(93,126,0,0);
        for(int fd=2;fd<64;fd++)sys(57,fd,0,0);
        open_rw("/dev/null");
        const char *args[]={"/sbin/screen",0};
        const char *env[]={"PATH=/bin:/sbin",0};
        sys(221,args[0],args,env);
        sys(93,127,0,0);
        __builtin_unreachable();
    }
    sys(57,fds[0],0,0);
    join_clear(link_token,sizeof link_token);
    if(pid<0)return 1;
    for(int i=0;i<600;i++){
        int status=0;
        if(call(260,pid,(long)&status,1,0,0,0)==pid){
            if(status){wifi_number("SCREEN EXIT ",status);return 1;}
            send_line("WIFI SCREEN SHOWN\n");
            for(int j=0;j<80;j++)join_pause();
            return 0;
        }
        join_pause();
    }
    join_stop(pid);
    send_line("WIFI SCREEN TIMEOUT\n");
    return 1;
}
