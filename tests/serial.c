#define _start boot_entry
#include "../boot/init.c"
#undef _start
void _start(void){
    serial_fd=open_serial("/proc/self/fd/0");
    if(serial_fd<0)sys(93,1,0,0);
    keys=touch=1;
    for(int i=0;i<200;i++){
        pump_usb(i%20==0);
        if(changed){
            if(message[0]!='H' || message[11]!='Y' || message[12]!=0)sys(93,2,0,0);
            handle((struct event){.type=1,.code=115,.value=1});
            handle((struct event){.type=1,.code=114,.value=1});
            handle((struct event){.type=1,.code=330,.value=1});
            sys(93,0,0,0);
        }
        long ts[]={0,10000000};
        sys(101,ts,0,0);
    }
    sys(93,3,0,0);
}
