// M10a: one stopwatch in RAM. Pure state machine, no libc, no clock of its
// own: every call gets the current time in milliseconds. The service passes
// CLOCK_BOOTTIME (includes suspend); tests and the browser simulator pass
// their own clock. No frame counting, no waiting. After a restart it is empty.
#ifndef LAB_STOPWATCH_H
#define LAB_STOPWATCH_H
// Unused helpers must not break -Wall -Werror builds that include only part.
#ifndef LAB_FN
#define LAB_FN static __attribute__((unused))
#endif
enum { SW_EMPTY, SW_RUNNING, SW_PAUSED };           // empty = 0 and stopped
enum { SW_START, SW_PAUSE, SW_RESUME, SW_RESET, SW_SHOW, SW_ACTIONS };
// Results. SW_OK and SW_SAME change nothing invalid; the others leave the
// state as it was and name the reason in a short English note.
enum { SW_OK, SW_SAME, SW_NOT_RUNNING, SW_NOT_PAUSED, SW_RESET_NEEDS_PAUSE, SW_BAD };
struct stopwatch { int state; long long kept_ms, since_ms; };
LAB_FN long long sw_elapsed(const struct stopwatch *w,long long now){
    long long t=w->kept_ms;
    if(w->state==SW_RUNNING && now>w->since_ms)t+=now-w->since_ms;
    return t;
}
// Double start never resets: start on a running watch is SW_SAME, on a
// paused one it continues. Reset only when paused, afterwards 0 and empty.
LAB_FN int sw_apply(struct stopwatch *w,int action,long long now){
    switch(action){
    case SW_START:
        if(w->state==SW_RUNNING)return SW_SAME;
        w->since_ms=now;w->state=SW_RUNNING;return SW_OK;
    case SW_PAUSE:
        if(w->state!=SW_RUNNING)return w->state==SW_PAUSED?SW_SAME:SW_NOT_RUNNING;
        w->kept_ms=sw_elapsed(w,now);w->state=SW_PAUSED;return SW_OK;
    case SW_RESUME:
        if(w->state==SW_RUNNING)return SW_SAME;
        if(w->state!=SW_PAUSED)return SW_NOT_PAUSED;
        w->since_ms=now;w->state=SW_RUNNING;return SW_OK;
    case SW_RESET:
        if(w->state==SW_EMPTY)return SW_SAME;
        if(w->state!=SW_PAUSED)return SW_RESET_NEEDS_PAUSE;
        w->kept_ms=w->since_ms=0;w->state=SW_EMPTY;return SW_OK;
    case SW_SHOW:return SW_OK;
    default:return SW_BAD;
    }
}
LAB_FN const char *sw_note(int result){
    static const char *const notes[]={"","","STOPWATCH IS NOT RUNNING","STOPWATCH IS NOT PAUSED",
        "PAUSE BEFORE RESET","NOT AVAILABLE"};
    return result>=0 && result<=SW_BAD?notes[result]:notes[SW_BAD];
}
// "MM:SS" below an hour, "H:MM:SS" up to 99 hours, then "99:59:59".
// out needs 9 bytes.
LAB_FN void sw_format(long long ms,char out[9]){
    long long s=ms/1000;
    if(s>99*3600+59*60+59)s=99*3600+59*60+59;
    int h=(int)(s/3600),m=(int)(s/60%60),sec=(int)(s%60),n=0;
    if(h){
        if(h>=10)out[n++]='0'+h/10;
        out[n++]='0'+h%10;out[n++]=':';
    }
    out[n++]='0'+m/10;out[n++]='0'+m%10;out[n++]=':';
    out[n++]='0'+sec/10;out[n++]='0'+sec%10;out[n]=0;
}
#endif
