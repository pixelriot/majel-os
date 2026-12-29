#include "panel.h"

void _start(void){
    for(;;){
        show("CLEAR\nTITLE MAJEL OS\nCOLOR CYAN\n"
             "TEXT 01 / 03   ON DEVICE\n"
             "TEXT GALAXY S7 EDGE / ARM64\n"
             "TEXT LINUX 3.18.140\n"
             "TEXT INITRAMFS > PID 1 > LAB\n"
             "BAR CPU CPU\nBAR MEMORY RAM\nBAR BATTERY BAT\n"
             "BUTTON TAP FOR RUNTIME\nSHOW\n");
        wait_tap();
        show("CLEAR\nTITLE RUNTIME\nCOLOR ORANGE\n"
             "TEXT 02 / 03   DEVELOPMENT\n"
             "TEXT HOST / COMPILE AND SIGN\n"
             "TEXT USB > VERIFY > LOAD\n"
             "TEXT ARM64 PROGRAM IN RAM\n"
             "TEXT TOUCH > PROGRAM > VIEW\n"
             "TEXT VIEW > FRAMEBUFFER\n"
             "GRAPH CPU CPU\n"
             "BUTTON TAP FOR NETWORK\nSHOW\n");
        wait_tap();
        show("CLEAR\nTITLE NETWORK\nCOLOR GREEN\n"
             "TEXT 03 / 03   WIFI TESTS\n"
             "TEXT SIGNED USB REQUEST\n"
             "TEXT LAB > NETWORK WORKER\n"
             "TEXT WPA2 > DHCP > DNS\n"
             "TEXT TLS > API.OPENAI.COM\n"
             "TEXT CERTIFICATE CHECK\n"
             "TEXT HTTP 401 EXPECTED\n"
             "TEXT PIN > STAY ONLINE\n"
             "BUTTON TAP FOR SYSTEM\nSHOW\n");
        wait_tap();
    }
}
