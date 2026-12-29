#define _start boot_entry
#include "../boot/init.c"
#undef _start

static void check(int ok){if(!ok)sys(93,1,0,0);}
static void tap(int x,int y){
    handle((struct event){.type=1,.code=330,.value=1});
    handle((struct event){.type=3,.code=MT_X,.value=x});
    handle((struct event){.type=3,.code=MT_Y,.value=y});
    handle((struct event){.type=0});
    handle((struct event){.type=1,.code=330,.value=0});
    handle((struct event){.type=0});
}
void _start(void){
    check(scale_axis(0,x_axis,1440)==0 && scale_axis(4095,y_axis,2560)==2559);
    check(scale_axis(100,(struct axis){100,200},1440)==0);
    check(scale_axis(101,(struct axis){0,100},1440)==-1);
    check(!button_hit(119,2000) && !button_hit(720,1899));
    check(button_hit(120,1900) && button_hit(1319,2119));
    check(!button_hit(1320,2000) && !button_hit(720,2120));
    serial_fd=open_serial("/proc/self/fd/0");
    check(serial_fd>=0);
    touch=1;
    int tapped=0;
    for(int i=0;i<200;i++){
        pump_usb(i%20==0);
        if(remote && !tapped){
            check(equal(visible->button,"SPEAK"));
            tap(2048,2000); // Would have been a false hit without scaling.
            check(!button_hit(px,py));
            tap(2048,3216);
            check(px==720 && py==2010 && button_hit(px,py));
            tapped=1;
        }
        if(listen_requested && tapped){
            send_line("VOICE LISTENING\n");
            sys(93,0,0,0);
        }
        long ts[]={0,10000000};
        sys(101,ts,0,0);
    }
    sys(93,2,0,0);
}
