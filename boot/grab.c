// Standalone recovery capture via adb exec-out. Never draw or change fb state.
#define _start boot_entry
#include "init.c"
#undef _start
void _start(void){
    int ok=display() && capture(1);
    sys(93,!ok,0,0);
}
