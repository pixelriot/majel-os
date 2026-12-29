// Display the console temporarily using the inactive recovery page.
#define _start boot_entry
#include "init.c"
#undef _start
enum { height=2560, page_size=5760*height };
static u32 saved[page_size/4];
static int preview(int fd) {
    if(var[0]!=1440 || var[1]!=height || var[2]!=1440 || var[3]!=height*2 ||
       var[4] || (var[5]!=0 && var[5]!=height) || var[6]!=32 ||
       stride!=5760 || fix[6]!=2*page_size) return 2;
    u32 original=var[5];
    var[5]=height-original;
    mem += original ? -page_size : page_size;
    u32 *pixels=(u32*)mem;
    for(usize i=0;i<page_size/4;i++) saved[i]=pixels[i];
    int status=console(fd,1);
    var[5]=original;
    if(sys(29,fd,0x4606,var)<0) status=4;
    for(usize i=0;i<page_size/4;i++) pixels[i]=saved[i];
    if(keys)sys(64,1,"EVIOCGRAB OK\n",13);
    else sys(64,1,"AUTO VIEW\n",10);
    return status;
}
void _start(void) {
    int fb=display();
    int rc=fb?preview(fb-1):1;
    sys(93,rc,0,0);
}
