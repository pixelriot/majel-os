// Use the same framebuffer ABI as init, but open read-only and never map it.
#define _start unused_init
#include "init.c"
#undef _start
static void number(u32 value) {
    char buf[12];
    int i=11;
    buf[i]='\n';
    do { buf[--i]='0'+value%10; value/=10; } while(value);
    sys(64,1,buf+i,12-i);
}
#define label(s,v) do { sys(64,1,s,sizeof(s)-1); number(v); } while(0)
void _start(void) {
    int fd=sys(56,-100,"/dev/graphics/fb0",0);
    if(fd<0) fd=sys(56,-100,"/dev/fb0",0);
    if(fd<0){label("open errno=", -fd);sys(93,1,0,0);}
    long rc=sys(29,fd,0x4600,var);
    if(!rc)rc=sys(29,fd,0x4602,fix);
    if(rc){label("ioctl errno=", -rc);sys(93,1,0,0);}
    label("width=",var[0]); label("height=",var[1]);
    label("virtual_width=",var[2]); label("virtual_height=",var[3]);
    label("xoffset=",var[4]); label("yoffset=",var[5]);
    label("bpp=",var[6]); label("stride=",fix[12]); label("size=",fix[6]);
    sys(93,0,0,0);
}
