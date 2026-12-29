#define _start boot_entry
#include "../boot/init.c"
#undef _start
static u32 screen[1440*2560];
static void check(int ok){ if(!ok)sys(93,1,0,0); }
static void frame(void){
    render(572,600,0);
    check(sys(64,1,screen,sizeof screen)==sizeof screen);
}
void _start(void){
    mem=(unsigned char*)screen;stride=5760;
    var[0]=1440;var[1]=2560;var[6]=32;
    var[8]=16;var[11]=8;var[14]=0;
    count=60;cpu=37;ram=42;bat=91;touch=keys=1;
    for(int i=0;i<60;i++)history[i]=i*i%61+7;
    serial_fd=open_serial("/proc/self/fd/0");
    check(serial_fd>=0);
    int stage=-1;
    for(int i=0;i<300;i++){
        pump_usb(i%20==0);
        if(stage==-1 && remote){
            check(equal(visible->title,"COMPUTER") && visible->used==1);
            check(equal(visible->rows[0].label,"READY") && equal(visible->button,"SPEAK"));
            send_line("KEY DOWN\n");
            stage=0;
        }else if(stage==0 && remote && equal(visible->title,"SYSTEM")){
            check(dev_mode && visible->used==5 && visible->height==1260);
            frame();
            struct panel *original=visible;
            command("CLEAR");
            char bad[]="BAR BROKEN 101";
            command(bad);
            command("SHOW");
            check(visible==original && visible->used==5);
            handle((struct event){.type=3,.code=53,.value=2048});
            handle((struct event){.type=3,.code=54,.value=3216});
            handle((struct event){.type=1,.code=330,.value=1});
            handle((struct event){.type=0,.code=0});
            stage=1;
        }else if(stage==1 && equal(visible->title,"CPU HISTORY")){
            frame();
            command("CLEAR");
            command("TITLE SYSTEM");
            command("COLOR ORANGE");
            char bar[]="BAR RAM RAM";
            command(bar);
            command("BUTTON SYSTEM");
            command("SHOW");
            ram=41;
            frame();
            check(screen[156*1440+120]==0xff2f92ff);
            var[8]=0;var[14]=16;
            check(pixel(0xff922f)==0xffff922f);
            var[8]=16;var[14]=0;
            command("CLEAR");command("TITLE COLOR TEST");command("CHART");command("SHOW");
            frame();
            check(screen[610*1440+940]==0xff4242ff);
            check(screen[1005*1440+120]==0xffff8b38);
            command("SWAP");
            render(500,600,0);
            check(screen[610*1440+940]==0xffff4242);
            check(screen[1005*1440+120]==0xff388bff);
            command("EXIT");
            check(quit_requested);
            sys(93,0,0,0);
        }
        long ts[]={0,10000000};
        sys(101,ts,0,0);
    }
    sys(93,2,0,0);
}
