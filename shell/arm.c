#include "../boot/lab_display.c"
static u32 screen[1440*2560];
// Exit code: the line of the failed check.
#define check(ok) do{if(!(ok))sys(93,__LINE__,0,0);}while(0)
// The row of a setting on its page, see pref_first().
static int row(int i){if(prefs==PAGE_SPEECH)i-=PREF_ROWS;return PREF_Y+PREF_H*i+PREF_H/2;}
// Without the short lock after the tap before.
static int tapped(int x,int y,int asleep){shell_since=0;return shell_tap(x,y,asleep);}
void _start(void){
    mem=(unsigned char*)screen;stride=5760;swap_rb=1;shell_enabled=1;
    online=1;bat=84;cpu=31;ram=62;
    lab_speech(1,1);lab_intelligence(0);lab_home(HOME_READY);
    shell_draw();
    check(sys(64,1,mem,sizeof screen)==sizeof screen);
    // OFF: the mic key goes to the service, which offers the stopwatch.
    check(shell_tap(720,2300,0)==TAP_ASK_VOICE);
    // M11: the gear only reports. The page appears when the service says so.
    check(tapped(1260,128,0)==TAP_SETTINGS_OPEN && !prefs);
    lab_page(PAGE_MAIN);shell_since=0;
    check(tapped(710,row(PREF_INPUT),0)==TAP_INPUT && prefs==PAGE_MAIN);   // a wish: also without INTELLIGENCE
    check(tapped(710,row(PREF_INPUT),0)==TAP_INPUT);
    check(tapped(710,row(PREF_REPLIES),0)==TAP_OTHER);
    check(tapped(710,row(PREF_INTELLIGENCE),0)==TAP_INTELLIGENCE);
    check(tapped(710,row(PREF_WIFI),0)==TAP_PAGE_WIFI && tapped(710,row(PREF_POWER),0)==TAP_PAGE_POWER);
    check(tapped(710,row(PREF_SPEECH),0)==TAP_PAGE_SPEECH && prefs==PAGE_MAIN);
    lab_page(PAGE_SPEECH);
    check(tapped(710,row(PREF_ENGINE),0)==TAP_OTHER);                      // Parakeet not installed
    lab_engine(ENGINE_WHISPER,1,0);
    check(tapped(710,row(PREF_ENGINE),0)==TAP_ENGINE);
    check(tapped(710,row(PREF_TRANSCRIPTION),0)==TAP_MODE_OPENAI);
    check(tapped(710,row(PREF_WAKE),0)==TAP_TEACH);
    check(tapped(710,PREF_Y+PREF_H*SPEECH_ROWS+20,0)==TAP_OTHER && tapped(1260,128,0)==TAP_PAGE_BACK);
    lab_page(PAGE_MAIN);
    check(tapped(710,2300,0)==TAP_OTHER && tapped(10,2180,0)==TAP_OTHER); // footer never records here
    lab_intelligence(1);
    check(tapped(710,2300,0)==TAP_OTHER);
    lab_answer("STATUS");check(prefs==PAGE_MAIN && page_text[0] && !answer_text[0]);
    lab_page(PAGE_SPEECH);
    check(tapped(710,row(PREF_TESTS),0)==TAP_PAGE_TESTS && prefs==PAGE_SPEECH);
    lab_page(PAGE_TESTS);shell_since=0;
    check(tapped(710,row(0),0)==TAP_TEXT_ONLY && tapped(710,row(1),0)==TAP_SPEAK);
    check(tapped(710,row(2),0)==TAP_PAGE_HARDWARE && tapped(1260,128,0)==TAP_PAGE_BACK);
    check(tapped(710,2300,0)==TAP_OTHER);
    lab_page(PAGE_MAIN);shell_since=0;
    check(tapped(1260,128,0)==TAP_SETTINGS_CLOSE);
    // The whole strip is one touch area, its upper edge included.
    lab_page(PAGE_NONE);shell_since=answer_at=0;
    check(tapped(10,AUDIO_Y,0)==TAP_ASK_VOICE && tapped(1430,2550,0)==TAP_ASK_VOICE);
    lab_input_mode(1);check(tapped(720,2300,0)==TAP_LISTEN);
    wake_mode=WAKE_LISTEN;check(tapped(720,2300,0)==TAP_LISTEN_STOP && tapped(1260,128,0)==TAP_SETTINGS_OPEN);
    wake_mode=WAKE_OFF;lab_input_mode(0);
    check(shell_tap(720,120,0)==TAP_HOME);
    // The Wi-Fi is the symbol's business: the footer names neither state nor way out.
    int away[]={HOME_OFFLINE,HOME_JOINING,HOME_EMPTY};
    for(int i=0;i<3;i++){lab_home(away[i]);struct footer f=footer_now();check(equal(f.state,"MIC OFF") && !f.hint && !f.run);}
    check(tapped(720,2300,0)==TAP_ASK_VOICE);
    lab_home(HOME_NO_KEY);check(equal(footer_now().hint,"API KEY NOT READY"));
    lab_home(HOME_OFFLINE);check(tapped(720,2300,0)==TAP_ASK_FACT);
    lab_home(HOME_READY);
    // "<" leads back on every page below the settings, not on the settings, not at once.
    for(int page=PAGE_MAIN;page<=PAGE_SPEECH;page++){
        lab_page(page);check(shell_tap(130,400,0)==TAP_OTHER);
        check(tapped(130,400,0)==(page==PAGE_MAIN?TAP_OTHER:TAP_PAGE_BACK) && tapped(130,400,1)==TAP_OTHER);
        check(tapped(1200,400,0)==TAP_OTHER && tapped(130,PREF_Y-20,0)==TAP_OTHER);
    }
    lab_page(PAGE_NONE);
    // Every line of the settings fits into its row in every state.
    for(int page=PAGE_MAIN;page<=PAGE_SPEECH;page+=page==PAGE_MAIN?PAGE_TESTS-PAGE_MAIN:PAGE_SPEECH-PAGE_TESTS){
        prefs=page;
        for(int m=0;m<256;m++){
            speech_local=m&1;intelligence=m>>1&1;engine=m>>2&1;engine_b=m>>3&1;engine_broken=m>>4&1;speech_model=m>>5&7;
            for(int k=0;k<pref_rows();k++){
                int i=pref_first()+k;
                check(length(pref_note(i))<=29 && length(pref_name(i))*54+length(pref_value(i))*48<=1136);
                // An arrow exactly where a page opens, never beside a value.
                const char *v=pref_value(i);int arrow=0;
                for(int c=0;v[c];c++)arrow|=v[c]=='>';
                check(arrow==pref_opens(i) && (!arrow || length(v)==1));
            }
        }
    }
    prefs=PAGE_NONE;speech_local=1;intelligence=1;engine=engine_broken=0;engine_b=1;speech_model=STT_READY;
    lab_shell_reset();check(!prefs && speech_local);
    // M10: stopwatch keys inside the composition, time value on the desktop.
    struct lab_state st;
    ws_clear(&st.ws);st.sw.state=SW_RUNNING;st.sw.kept_ms=0;st.sw.since_ms=WS_CLOCK-5000;
    lab_workspace(&st,0);
    check(shell_tap(720,1000,0)==TAP_OTHER && shell_tap(720,WS_CHIP_Y-8,0)==TAP_OTHER);
    check(shell_tap(WS_CHIP_X+20,WS_CHIP_Y+20,0)==TAP_SW_OPEN && lab_clock_visible());
    ws_show_watch(&st.ws);lab_workspace(&st,0);
    check(shell_tap(720,WS_BOTTOM-WS_PAD-WS_KEY_H/2,0)==TAP_SW_PAUSE && lab_clock_visible());
    check(shell_tap(WS_CHIP_X+20,WS_CHIP_Y+20,0)!=TAP_SW_OPEN);      // the chip only exists on the desktop
    st.sw.state=SW_PAUSED;lab_workspace(&st,0);
    check(shell_tap(300,WS_BOTTOM-WS_PAD-WS_KEY_H/2,0)==TAP_SW_RESUME && !lab_clock_visible());
    check(shell_tap(1100,WS_BOTTOM-WS_PAD-WS_KEY_H/2,0)==TAP_SW_RESET);
    lab_answer("STATUS");check(shell_tap(720,WS_BOTTOM-WS_PAD-WS_KEY_H/2,0)!=TAP_SW_RESUME && shown.sw.state==SW_PAUSED);
    lab_home(HOME_TRANSCRIBING);
    check(shell_tap(720,2300,0)==TAP_CANCEL_TRANSCRIPTION);
    check(shell_tap(720,120,0)==TAP_HOME);
    sys(93,0,0,0);
}
