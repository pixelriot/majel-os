// M10c renderer checks on ARM64 (QEMU), freestanding like shell/arm.c: when a
// running stopwatch needs a redraw every second, which taps reach it, notes,
// and the longest time in every box. Writes the frames it checks to stdout.
#include "../boot/lab_display.c"
static u32 screen[1440*2560];
#define check(ok) do{if(!(ok))sys(93,__LINE__,0,0);}while(0)
static void frame(void){shell_draw();check(sys(64,1,mem,sizeof screen)==sizeof screen);}
static struct lab_state st;
static void show(int n,int a,int b,int c,int layout,int color){
    int items[3]={a,b,c};
    ws_clear(&st.ws);
    if(n)check(ws_set(&st.ws,n,items,layout,color));
    lab_workspace(&st,0);
}
static int count_tone(u32 tone,int y0,int y1){
    int n=0;
    for(int y=y0;y<y1;y++)for(int x=0;x<1440;x++)if(screen[y*1440+x]==tone)n++;
    return n;
}
void _start(void){
    mem=(unsigned char*)screen;stride=5760;swap_rb=1;shell_enabled=1;
    online=1;bat=84;cpu=31;ram=62;
    lab_speech(0,0);lab_intelligence(1);lab_home(HOME_READY);
    st.sw.state=SW_RUNNING;st.sw.kept_ms=0;st.sw.since_ms=WS_CLOCK-(99LL*3600+59*60+58)*1000;
    // Visible running stopwatch: in the composition or as the desktop time.
    show(1,ITEM_STOPWATCH,0,0,LAYOUT_FOCUS_FIRST,WS_ORANGE);
    check(lab_clock_visible());
    frame();                                                    // 1: 99:59:58, the longest time, focus
    check(count_tone(pixel(0xff922f),WS_TOP,WS_BOTTOM)>0 && count_tone(pixel(0xff922f),0,WS_TOP)==0);
    show(0,0,0,0,0,0);
    check(lab_clock_visible() && shell_tap(WS_CHIP_X+WS_CHIP_W/2,WS_CHIP_Y+WS_CHIP_H/2,0)==TAP_SW_OPEN);
    // Hidden: other items only, settings, a status, an answer, teaching, PIN pad, paused.
    show(2,ITEM_RAM,ITEM_CPU,0,LAYOUT_BALANCED,WS_BLUE);
    check(!lab_clock_visible());
    frame();                                                    // 2: RAM and CPU, no watch
    show(3,ITEM_CPU,ITEM_STOPWATCH,ITEM_BATTERY,LAYOUT_FOCUS_FIRST,WS_CYAN);
    check(lab_clock_visible());
    frame();                                                    // 3: three items, CPU in focus with history
    prefs=1;check(!lab_clock_visible());prefs=0;
    lab_answer("WIFI DISCONNECTED");check(!lab_clock_visible() && shown.sw.state==SW_RUNNING);
    // Status and errors never reset the watch; the composition returns with the next state.
    lab_workspace(&st,0);check(lab_clock_visible() && shown.ws.count==3);
    wake_mode=WAKE_TEACH;check(!lab_clock_visible());wake_mode=WAKE_OFF;
    pad_count=0;check(!lab_clock_visible());pad_count=-1;
    st.sw.state=SW_PAUSED;st.sw.kept_ms=65000;lab_workspace(&st,0);
    check(!lab_clock_visible());
    frame();                                                    // 4: paused in a three-item layout
    // A spoken reset asks: another picture. Only the stopwatch, CPU is live.
    static u32 plain[1440*2560];
    for(int i=0;i<1440*2560;i++)plain[i]=screen[i];
    st.ask_reset=1;lab_workspace(&st,0);shell_draw();
    int changed=0;for(int i=1440*1200;i<1440*1660;i++)changed+=plain[i]!=screen[i];
    check(changed>10000);
    frame();                                                    // 5: the question
    st.ask_reset=0;lab_workspace(&st,0);shell_draw();
    for(int i=1440*1200;i<1440*1660;i++)check(plain[i]==screen[i]);
    // Notes: short, in the footer, the composition stays; at most 31 bytes kept.
    lab_note("PAUSE BEFORE RESET");
    check(PCM_CLOCK<note_until && shown.ws.count==3);
    frame();                                                    // 6: note in the footer
    lab_note("0123456789012345678901234567890123456789");
    int n=0;while(note_text[n])n++;
    check(n==31);
    // Footer target before recording, by INTELLIGENCE and TRANSCRIPTION.
    answer_at=shell_since=PCM_CLOCK-1000;                         // past the 400 ms tap guard
    lab_intelligence(0);check(shell_tap(720,2300,0)==TAP_ASK_VOICE);
    sys(93,0,0,0);
}
