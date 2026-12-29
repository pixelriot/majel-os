// M14: long answers on ARM64 (QEMU). Nothing may be drawn into the footer.
#include "../boot/lab_display.c"
static u32 screen[1440*2560];
#define check(ok) do{if(!(ok))sys(93,__LINE__,0,0);}while(0)
static void frame(void){shell_draw();check(sys(64,1,mem,sizeof screen)==sizeof screen);}
static int ink_rows(int y0,int y1){int n=0;for(int y=y0;y<y1;y++)for(int x=0;x<1440;x++)n+=screen[y*1440+x]==ink;return n;}
void _start(void){
    mem=(unsigned char*)screen;stride=5760;swap_rb=1;shell_enabled=1;
    online=1;bat=84;cpu=31;ram=62;
    lab_speech(0,0);lab_intelligence(1);lab_home(HOME_READY);
    const char *q="WARUM ENTFERNT SICH DER MOND VON DER ERDE UND WAS PASSIERT DANN?";
    lab_asking(q,1);
    lab_qa("DER MOND L\xd6ST GEZEITEN AUS. SIE BREMSEN DIE ERDE UND SCHIEBEN DEN MOND WEITER HINAUS, ETWA VIER ZENTIMETER IM JAHR. "
        "DIE TAGE WERDEN DADURCH GANZ LANGSAM L\xc4NGER. GANZ VERLIEREN WIRD DIE ERDE IHN NICHT, DENN VORHER BL\xc4HT SICH DIE SONNE ZU EINEM ROTEN RIESEN AUF. "
        "DAS DAUERT NOCH RUND F\xdcNF MILLIARDEN JAHRE. BIS DAHIN BLEIBT ER UNSER N\xc4" "CHSTER NACHBAR IM WELTALL UND WIRD IMMER KLEINER AM HIMMEL.");
    check(length(answer_text)>350);
    frame();check(!ink_rows(2060,2170));
    lab_asking(q,1);lab_qa("SAVED IN LOGBOOK: REIFEN AM FAHRRAD GEWECHSELT, DAS \xd6L FEHLT NOCH.");frame();
    lab_asking("WANN HABE ICH DIE REIFEN GEWECHSELT?",0);lab_logbook(1);lab_home(HOME_ASKING);frame();
    // The offer: longest entry clear of the button, only the button deletes.
    char big[ANSWER_MAX+1];
    for(int i=0;i<ANSWER_MAX;i++)big[i]=i%9==8?' ':'M';
    big[ANSWER_MAX]=0;
    lab_logbook(0);lab_home(HOME_READY);lab_log_ask(big);shell_draw();check(!ink_rows(DELETE_Y-20,DELETE_Y+40));
    lab_log_ask("WED 2026-12-23 11:20: REIFEN AM FAHRRAD GEWECHSELT, DAS \xd6L FEHLT NOCH.");frame();
    check(shell_tap(400,1970,0)==TAP_OTHER);                      // too soon
    answer_at=shell_since=PCM_CLOCK-1000;
    check(shell_tap(400,1970,0)==TAP_LOG_DELETE && shell_tap(1200,1970,0)==TAP_HOME && shell_tap(720,1970,0)==TAP_OTHER && shell_tap(400,1970,1)==TAP_OTHER && shell_tap(1200,400,0)==TAP_OTHER);
    lab_qa("NEU");answer_at=shell_since=PCM_CLOCK-1000;check(shell_tap(400,1970,0)==TAP_OTHER);
    sys(93,0,0,0);
}
