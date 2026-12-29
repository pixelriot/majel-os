#define _start boot_entry
#include "../boot/init.c"
#undef _start
static u32 screen[1440*2560];
void _start(void){
    mem=(unsigned char*)screen;stride=5760;
    var[0]=1440;var[1]=2560;var[6]=32;
    var[8]=16;var[11]=8;
    serial_fd=open_serial("/proc/self/fd/0");
    if(serial_fd<0)sys(93,1,0,0);
    command("CLEAR");command("CHART");command("TITLE COLOR TEST");command("SHOW");
    render(555,600,0);
    for(int i=0;i<200;i++){
        pump_usb(i%20==0);
        if(shot_requested){
            if(!capture(serial_fd))sys(93,2,0,0);
            for(usize j=0;j<sizeof(screen);){
                long n=sys(64,1,mem+j,sizeof(screen)-j);
                if(n<=0)sys(93,3,0,0);
                j+=n;
            }
            sys(93,0,0,0);
        }
        long ts[]={0,10000000};
        sys(101,ts,0,0);
    }
    sys(93,4,0,0);
}
