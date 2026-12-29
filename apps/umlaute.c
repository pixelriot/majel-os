#include "panel.h"

void _start(void){
    for(;;){
        show("CLEAR\nTITLE GRÜSSE AUS KÖLN\nCOLOR CYAN\n"
             "TEXT Ä Ö Ü   ä ö ü   ß ẞ\n"
             "TEXT FÜNF GRÜNE BÄUME\n"
             "TEXT DIE STRAßE NACH MÜNCHEN\n"
             "TEXT Ä Ö Ü   ä ö ü\n"
             "BAR BATTERY BAT\nBUTTON TAP FOR SYSTEM\nSHOW\n");
        wait_tap();
        show("CLEAR\nTITLE SYSTEM\nCOLOR ORANGE\nBAR CPU CPU\nBAR MEMORY RAM\nBAR BATTERY BAT\nTEXT TAP TO RETURN\nSHOW\n");
        wait_tap();
    }
}
