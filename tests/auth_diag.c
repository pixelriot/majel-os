#define _start boot_entry
#include "../boot/init.c"
#undef _start
#include "../boot/auth_diag.h"
static void check(int ok){if(!ok)sys(93,1,0,0);}
void _start(void){
    check(equal(auth_event("<3>CTRL-EVENT-SSID-TEMP-DISABLED id=0 ssid=\"private\" auth_failures=1 duration=10 reason=WRONG_KEY\n"),"WIFI AUTH WRONG_KEY\n"));
    check(equal(auth_event("<3>CTRL-EVENT-SSID-TEMP-DISABLED id=0 ssid=\" reason=WRONG_KEY\" reason=CONN_FAILED"),"WIFI AUTH TEMP_DISABLED\n"));
    check(equal(auth_event("<3>CTRL-EVENT-NETWORK-NOT-FOUND "),"WIFI AUTH NOT_FOUND\n"));
    check(equal(auth_event("<3>CTRL-EVENT-ASSOC-REJECT bssid=private status_code=1"),"WIFI AUTH ASSOC_REJECTED\n"));
    check(!auth_event("<3>unknown private") && !auth_event("ssid=CTRL-EVENT-NETWORK-NOT-FOUND"));
    check(equal(auth_state("ssid=wpa_state=SCANNING\nwpa_state=4WAY_HANDSHAKE\naddress=private\n"),"WIFI STATE 4WAY_HANDSHAKE\n"));
    check(!auth_state("wpa_state=SCANNING private\n"));
    int missing=0;
    check(!auth_final(0,&missing) && !auth_final("WIFI AUTH DISCONNECTED\n",&missing) && !missing);
    check(!auth_final("WIFI AUTH NOT_FOUND\n",&missing) && auth_final("WIFI AUTH NOT_FOUND\n",&missing));
    missing=0;check(auth_final("WIFI AUTH WRONG_KEY\n",&missing));
    sys(93,0,0,0);
}
