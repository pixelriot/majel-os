// One bounded UDP exchange on the DHCP address. No general command listener.
struct link_addr {
    unsigned short family;
    unsigned char port[2],ip[4],pad[8];
};
_Static_assert(sizeof(struct link_addr)==16,"sockaddr_in");
static int link_exchange(int fd,const unsigned char *ip){
    struct link_addr local={.family=2},peer;
    for(int i=0;i<4;i++)local.ip[i]=ip[i];
    unsigned size=sizeof local;
    if(sys(200,fd,&local,size)<0 || sys(204,fd,&local,&size)<0 ||
       size!=sizeof local || local.family!=2)return 1;
    char address[]="WIFI PEER 000000000000\n";
    for(int i=0;i<6;i++){
        unsigned octet=i<4?local.ip[i]:local.port[i-4];
        address[10+2*i]="0123456789abcdef"[octet>>4];
        address[11+2*i]="0123456789abcdef"[octet&15];
    }
    send_line(address);
    char request[48],response[44]="HELLO HOST ";
    for(int i=0;i<32;i++)response[11+i]=link_token[i];
    int replies=0;
    for(int i=0;i<60;i++){
        size=sizeof peer;
        long n=call(207,fd,(long)request,sizeof request,0,(long)&peer,(long)&size);
        if(n==45 && size==sizeof peer && peer.family==2){
            request[n]=0;
            if(prefix(request,"HELLO GALAXY ") && equal(request+13,link_token)){
                if(call(206,fd,(long)response,43,0,(long)&peer,size)==43){
                    if(!replies)i=49; // Stay available briefly for a lost reply.
                    if(++replies==3)break;
                }
            }
        }
        join_pause();
    }
    return !replies;
}
static int link_test(const unsigned char *ip){
    int fd=sys(198,2,2|2048,0);
    if(fd<0){wifi_number("UDP SOCKET ",fd);return 1;}
    int failed=link_exchange(fd,ip);
    sys(57,fd,0,0);
    send_line(failed?"WIFI UDP FAIL\n":"WIFI UDP SENT\n");
    return failed;
}
