// Wireless Extensions, native LP64 iwreq/iw_point. No SSID filter or credentials.
struct wifi_scan_req {
    char name[16];
    unsigned char *data;
    unsigned short length,flags;
};
_Static_assert(sizeof(struct wifi_scan_req)==32,"arm64 iwreq");

static int wifi_cells(const unsigned char *data,int size){
    int cells=0;
    for(int pos=0;pos<size;){
        if(size-pos<4)return -1;
        const unsigned char *event=data+pos;
        int len=event[0]+256*event[1],type=event[2]+256*event[3];
        if(len<4 || len>size-pos)return -1;
        if(type==0x8b15){ // SIOCGIWAP, one per BSS
            if(len<20)return -1;
            cells++;
        }
        pos+=len;
    }
    return cells;
}

static int wifi_scan(int sock){
    static unsigned char data[65535];
    struct wifi_scan_req scan={.name="wlan0"};
    long rc=sys(29,sock,0x8b18,&scan); // SIOCSIWSCAN
    wifi_number("SCAN START ",rc);
    if(rc<0)return 1;
    for(int i=0;i<60;i++){
        long ts[]={0,250000000};
        sys(101,ts,0,0);
        scan.data=data;
        scan.length=sizeof data;
        scan.flags=0;
        rc=sys(29,sock,0x8b19,&scan); // SIOCGIWSCAN
        if(rc==-11)continue; // EAGAIN while scan is pending
        if(rc<0){wifi_number("SCAN READ ",rc);return 1;}
        int cells=wifi_cells(data,scan.length);
        if(cells<0){send_line("WIFI SCAN INVALID\n");return 1;}
        wifi_number("CELLS ",cells);
        return 0;
    }
    send_line("WIFI SCAN TIMEOUT\n");
    return 1;
}
