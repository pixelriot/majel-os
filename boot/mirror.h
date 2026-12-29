// Shared by the renderer, the service and the process that sends the live
// picture to the computer (lab_live.h). The renderer draws straight into the
// memory of the display. These counters tell the reader what changed and
// whether it read a picture that was being drawn from scratch at that moment.
//   seq   odd while a whole picture is drawn, one step of 2 per finished picture
//   whole counts the begun whole pictures
//   rows  the rows a picture changed, for the last MIRROR_ROWS pictures. With
//         scale only the picture of a program changed: it is in app, as words of
//         the display. Reading the display itself takes 50 ms for all of it.
//   dark  set by the service: the display is off or locked, nothing may be read
#ifndef MIRROR_H
#define MIRROR_H
enum { MIRROR_ROWS=16, MIRROR_APP_W=360, MIRROR_APP_H=480 };
struct mirror {
    unsigned seq,whole,dark;
    struct {unsigned short from,to,scale;} rows[MIRROR_ROWS];
    unsigned short app_x,app_y;
    unsigned app[MIRROR_APP_H][MIRROR_APP_W];
};
#define MIRROR_GET(at) __atomic_load_n(&(at),__ATOMIC_SEQ_CST)
#define MIRROR_SET(at,value) __atomic_store_n(&(at),(value),__ATOMIC_SEQ_CST)
static inline void mirror_begin(struct mirror *m){
    if(!m)return;
    MIRROR_SET(m->whole,m->whole+1);
    MIRROR_SET(m->seq,m->seq|1);
}
static inline void mirror_part(struct mirror *m,int from,int to,int scale){
    if(!m)return;
    unsigned next=(m->seq|1)+1;
    // A whole picture that was begun stays one, whatever ends it.
    if(m->seq&1){from=0;to=2560;scale=0;}
    m->rows[next/2%MIRROR_ROWS].from=from;m->rows[next/2%MIRROR_ROWS].to=to;
    m->rows[next/2%MIRROR_ROWS].scale=scale;
    MIRROR_SET(m->seq,next);
}
static inline void mirror_end(struct mirror *m,int from,int to){mirror_part(m,from,to,0);}
#endif
