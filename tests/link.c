#define _start boot_entry
#define GALAXY_JOIN
#define GALAXY_WIFI
#include "../boot/init.c"
#undef _start
void _start(void){
    serial_fd=1;
    static const unsigned char ip[]={127,0,0,1};
    if(link_parse("bad 01 ab") || !link_parse("0123456789abcdef0123456789abcdef 616263 0000000000000000000000000000000000000000000000000000000000000000"))
        sys(93,2,0,0);
    sys(93,link_test(ip),0,0);
}
