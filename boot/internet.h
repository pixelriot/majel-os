static int internet_probe(void){
    int fd=sys(56,-100,"/run/gateway",0);
    if(fd<0){send_line("WIFI GATEWAY FAIL\n");return 1;}
    sys(57,fd,0,0);
    send_line("WIFI GATEWAY OK\n");
    fd=sys(56,-100,"/etc/resolv.conf",0);
    char c;
    int configured=fd>=0 && sys(63,fd,&c,1)==1;
    if(fd>=0)sys(57,fd,0,0);
    if(!configured){send_line("WIFI DNS CONFIG FAIL\n");return 1;}
    static const char *args[]={"/sbin/internet",
#ifdef GALAXY_HTTPS
        verify_time,
#endif
        0};
#ifdef GALAXY_LAB_NET
    static const char *ai_args[]={"/sbin/internet",verify_time,"ai",0};
    long pid=use_api?join_spawn_io(ai_args,2):join_spawn(args);
    int limit=use_api?350:210;
#else
    long pid=join_spawn(args);
    int limit=210;
#endif
    if(pid<=0){send_line("WIFI INTERNET ERROR\n");return 1;}
    for(int i=0;i<limit;i++){
        int status=0;
        long rc=call(260,pid,(long)&status,1,0,0,0);
        if(rc==pid){
            if(status==(10<<8))send_line("WIFI DNS FAIL\n");
            else if(status==(11<<8))send_line("WIFI DNS NONPUBLIC\n");
            else if(!status || status==(12<<8)){
                send_line("WIFI DNS OK\n");
                send_line(status?"WIFI TCP443 FAIL\n":"WIFI TCP443 OK\n");
#ifdef GALAXY_HTTPS
#ifdef GALAXY_LAB_NET
                if(!status && use_api)send_line("WIFI TLS VERIFIED\nWIFI HTTP 200\n");
                else
#endif
                if(!status)send_line("WIFI TLS VERIFIED\nWIFI HTTP 401\n");
#ifdef GALAXY_LAB_NET
            }else if(use_api && !(status&255) && status>=(21<<8) && status<=(26<<8)){
                static const char *errors[]={"WIFI HTTP 401\n","WIFI HTTP 403\n","WIFI HTTP 404\n",
                    "WIFI HTTP 429\n","WIFI API INVALID\n","WIFI API INPUT\n"};
                send_line("WIFI DNS OK\nWIFI TCP443 OK\nWIFI TLS VERIFIED\n");
                send_line(errors[(status>>8)-21]);
#endif
            }else if(!(status&255) && status>=(13<<8) && status<=(20<<8)){
                static const char *errors[]={"WIFI TLS CONFIG FAIL\n","WIFI TLS DATE FAIL\n",
                    "WIFI TLS HOST FAIL\n","WIFI TLS CHAIN FAIL\n","WIFI TLS HANDSHAKE FAIL\n",
                    "WIFI HTTP IO FAIL\n","WIFI HTTP UNEXPECTED\n","WIFI CLOCK FAIL\n"};
                int code=status>>8;
                if(code!=20)send_line("WIFI DNS OK\nWIFI TCP443 OK\n");
                if(code==18 || code==19)send_line("WIFI TLS VERIFIED\n");
                send_line(errors[code-13]);
#endif
            }else wifi_number("INTERNET EXIT ",status);
            return status!=0;
        }
        join_pause();
    }
    join_stop(pid);
    send_line("WIFI INTERNET TIMEOUT\n");
    return 1;
}
