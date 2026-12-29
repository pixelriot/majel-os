// M13: SETTINGS, POWER in the service. Include from lab.c after the page
// functions. Only touches on the display lead here: no USB command, no
// recognised speech and no model answer has a way to it.
//
// A wish needs its row on the POWER page and then the key on a page of its
// own. After that nothing new starts: jobs end, USERDATA is released, and the
// exit code tells PID 1 what to do. If something does not end in time nothing
// happens and the reason is shown. Both volume keys work all the time.
#ifdef LAB_TEST
enum { POWER_LIMIT=1500 };
#else
enum { POWER_LIMIT=5000 };              // for jobs to end and storage to close
#endif
enum { POWER_GUARD=500, POWER_ASK=30000, POWER_LEFT=400 };
static int power_wish,power_closing;
static long power_since,power_left=-POWER_LEFT;
// Back from the question. Its keys lie over rows of the settings: for a moment
// every touch counts as the second half of the last one.
static void power_leave(void){page_show(PAGE_MAIN);power_left=now();}
static int power_settling(void){return now()-power_left<POWER_LEFT;}
static void power_ask(int wish){
    power_wish=wish;power_since=now();
    lab_power(wish,0);
    page_show(PAGE_CONFIRM);
}
static void power_begin(void){
    if(power_closing || !power_wish || now()-power_since<POWER_GUARD)return;    // second half of a double tap
    power_closing=1;power_since=now();
    mic_off();
    lab_speak_stop();
    OPENSSL_cleanse(speak_text,sizeof speak_text);
    if(worker && (transcribing || speaking || voice_asking || touch_request))home_cancel=user_cancel=speak_cancelled=1;
    lab_power(power_wish,1);
    lab_render();
}
// One pass while closing. 1: everything ended, leave with the wish.
static int power_step(void){
    if(worker)finish_job(1);
    if(!worker)settings_save();         // a change of the last moment
    if(!worker && !camera && storage_release())return 1;
    if(now()-power_since<POWER_LIMIT)return 0;
    power_closing=0;
    lab_power(POWER_NONE,0);
    page_show(PAGE_POWER);
    lab_answer(worker || camera?"A TASK DID NOT END. NOTHING WAS DONE. TRY AGAIN OR HOLD BOTH VOLUME KEYS FOR RECOVERY.":
        "STORAGE IS BUSY. NOTHING WAS DONE. TRY AGAIN OR HOLD BOTH VOLUME KEYS FOR RECOVERY.");
    return 0;
}
static void power_event(int event){
    switch(event){
    case TAP_PAGE_POWER:if(page==PAGE_MAIN)page_show(PAGE_POWER);break;
    case TAP_POWER_RESTART:case TAP_POWER_OFF:case TAP_POWER_RECOVERY:
        if(page==PAGE_POWER)power_ask(event-TAP_POWER_RESTART+POWER_RESTART);
        break;
    case TAP_POWER_CONFIRM:if(page==PAGE_CONFIRM)power_begin();break;
    case TAP_POWER_CANCEL:if(page==PAGE_CONFIRM)power_leave();break;
    }
}
