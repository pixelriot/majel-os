#include "panel.h"
void _start(void){
    int view=0;
    for(;;){
        if(view)show("CLEAR\nTITLE SYSTEM\nCOLOR ORANGE\nBAR CPU CPU\nBAR MEMORY RAM\nBAR BATTERY BAT\nBUTTON RETURN TO MAJEL\nSHOW\n");
        else show("CLEAR\nTITLE MAJEL\nCOLOR CYAN\nTEXT OPERATING SYSTEM 2.7\nTEXT COMPUTER READY\nBUTTON SYSTEM STATUS\nSHOW\n");
        wait_tap();
        view=!view;
    }
}
