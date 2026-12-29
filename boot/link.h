// Samsung's legacy android_usb gadget. Only called by PID 1, never by recovery.
static int serial_fd=-1,usb_error,changed;
static char message[26]="WAITING FOR HOST";
static int length(const char *s){int i=0;while(s[i])i++;return i;}
static int attr(const char *path,const char *value){
    long fd=sys(56,-100,path,1);
    if(fd<0)return 0;
    int n=length(value);
    long result=sys(64,fd,value,n);
    sys(57,fd,0,0);
    return result==n;
}
#define GADGET "/sys/class/android_usb/android0/"
static int configure_usb(void){
    if(!attr(GADGET "enable","0"))return 1;
    if(!attr(GADGET "idVendor","04e8") || !attr(GADGET "idProduct","6860"))return 2;
    if(!attr(GADGET "iProduct","TP-HERO2LTE"))return 3;
    if(!attr(GADGET "functions","acm"))return 4;
    if(!attr(GADGET "enable","1"))return 5;
    return 0;
}
static int open_serial(const char *path){
    int fd=sys(56,-100,path,2|256|2048); // O_RDWR, O_NOCTTY, O_NONBLOCK
    if(fd<0)return -1;
    struct {u32 in,out,ctl,local;unsigned char line,cc[19];} t;
    if(sys(29,fd,0x5401,&t)<0)goto fail;
    t.in=t.out=t.local=0;
    t.ctl=(t.ctl&~0x170U)|0x8b0U; // CLOCAL, CREAD, 8N1
    t.cc[5]=0;t.cc[6]=1;
    if(sys(29,fd,0x5402,&t)<0)goto fail;
    return fd;
fail:
    sys(57,fd,0,0);return -1;
}
static void send_line(const char *s){
    if(serial_fd>=0)sys(64,serial_fd,s,length(s));
}
#include "capture.h"
static int shot_requested;
#include "panel.h"
static void receive(void){
    static char line[272];
    static int n,bad;
    char data[512];
    long got=sys(63,serial_fd,data,sizeof data);
    for(int i=0;i<got;i++){
        char c=data[i];
        if(c=='\r')continue;
        if(c=='\n'){
            line[n]=0;
            if(bad){invalid=1;send_line("ERR LINE\n");}
            else if(n)command(line);
#ifdef GALAXY_JOIN
            join_clear(line,sizeof line);
#endif
            n=bad=0;
        }else if(c<32 || c>126 || n>=271)bad=1;
        else line[n++]=c;
    }
#ifdef GALAXY_JOIN
    join_clear(data,sizeof data);
#endif
}
static void pump_usb(int tick){
    if(usb_error)return;
    if(serial_fd<0 && tick)serial_fd=open_serial("/dev/ttyGS0");
    if(serial_fd<0)return;
#ifdef GALAXY_HTTPS
    if(tick)send_line("TP-HERO2LTE HTTPS 1\n");
#elif defined(GALAXY_INTERNET)
    if(tick)send_line("TP-HERO2LTE INTERNET 1\n");
#elif defined(GALAXY_SCREEN)
    if(tick)send_line("TP-HERO2LTE SCREEN 1\n");
#elif defined(GALAXY_JOIN)
    if(tick)send_line("TP-HERO2LTE WPA2 1\n");
#else
    if(tick)send_line("TP-HERO2LTE 1\n");
#endif
    receive();
}
