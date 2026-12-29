#define _start boot_entry
#include "../boot/init.c"
#undef _start
static u32 pages[2][1440*2560];
static void check(int ok){ if(!ok)sys(93,1,0,0); }
static void frame(int page){
    mem=(unsigned char*)pages[page];
    stride=5760;
    render(27,60,0);
    check(sys(64,1,mem,sizeof pages[0])==sizeof pages[0]);
}
void _start(void){
    sample();
    check(prev_total>0 && ram>=0 && ram<=100);
    keys=touch=1;
    bat=91;ram=42;temp=278;cpu=37;count=61;
    for(int i=0;i<60;i++)history[i]=(i*i%61+7)/2;
    history[0]=cpu;
    frame(0);
    handle((struct event){.type=1,.code=115,.value=1});
    check(detail);
    frame(1);
    handle((struct event){.type=1,.code=114,.value=1});
    check(!detail);
    handle((struct event){.type=1,.code=330,.value=1});
    check(detail);
    handle((struct event){.type=1,.code=330,.value=0});
    check(detail);
    sys(93,0,0,0);
}
