// M18-B, only with LAB_APP: one generated Lua program in the middle of the
// display, and its change while it runs. The service drives it and never waits:
// every pass writes and reads what is possible right now. The program runs in
// its own process, see lab_app_spawn.h. Its answers are data, checked here.
//
// Started by a spoken wish in the test of lab_app_trial.h (M19-A), or by a signed USB
// command with two prepared programs:
//   G S <length><source><length><source>   start the first, keep the second as
//                                          the answer to a later change
//   G C   the wish for a change. Its answer comes after APP_ANSWER_MS, as from
//         a model, without asking one
//   G ?   LAB APP <EMPTY|LOADING|RUNNING> <-|WAITING|LOADING|READY|SWITCHING> <last result>
//   G T   numbers of the test with spoken wishes
//   G H   end. Home on the display does the same
//
// The change: the second program starts next to the running one. When it is
// ready, the running one gets one last step, saves, the new one restores,
// must give the same values back and draws. Only a whole picture that is not
// empty replaces the old program. The picture stands still meanwhile, for at most
// APP_SWITCH_MS. A new touch during this puts the change off, any fault ends it,
// and the old program goes on.
#include "lab_app_spawn.h"
#include "lab_time.h"
#if defined(LAB_TEST) && !defined(LAB_RENDER)
// The PTY test has no display. The picture goes to a file.
static int app_view_on;
static int lab_app_visible(void){return app_view_on && !screen_off && !page;}
static int lab_app_held(void){return 0;}
static int lab_app_touch(int *x,int *y){
    FILE *f=fopen("app-touch","r");
    int kind=0;
    if(f){if(fscanf(f,"%d %d %d",&kind,x,y)!=3)kind=0;fclose(f);unlink("app-touch");}
    return kind;
}
static void lab_app_trial(const struct trial_view *v){(void)v;}
static void lab_app_view(const unsigned char *rgb,int fresh,const int *part){
    (void)fresh;(void)part;
    app_view_on=rgb!=NULL;
    if(!rgb){unlink("app-picture");return;}
    FILE *f=fopen("app-picture-new","wb");
    if(f){fwrite(rgb,1,360*480*3,f);fclose(f);rename("app-picture-new","app-picture");}
}
#else
extern int lab_app_visible(void),lab_app_held(void),lab_app_touch(int *x,int *y);
extern void lab_app_trial(const struct trial_view *v);
extern void lab_app_view(const unsigned char *rgb,int fresh,const int *part);
#endif
enum { APP_SOURCE=65536, APP_PICTURE=360*480*3, APP_RX=600000, APP_VALUES=8192, APP_FIELDS=16,
       APP_FRAME_MS=33, APP_REPLY_MS=2000, APP_ANSWER_MS=4000, APP_CHANGE_MS=30000,
       APP_SWITCH_MS=600 };                 // more than the 400 ms the engine allows one call
enum { SLOT_FREE, SLOT_LIVE, SLOT_DYING };
enum { ASK_NONE, ASK_LOAD, ASK_FRAME, ASK_PICTURE, ASK_SAVE, ASK_RESTORE };
static struct app_slot {
    int state,ask,in,out,lines,refused;
    pid_t pid;
    long limit;                         // the answer must be complete by then
    char tx[APP_SOURCE+64],rx[APP_RX];
    size_t tx_n,tx_at,rx_n,rx_at;       // rx_at: start of the first unread line
    unsigned long long hash,words;      // of the last frame: its picture, its text with places
    char values[APP_VALUES+1];          // checked lines of the last save()
    size_t values_n;
    char id[25];
    int count;
} app_slots[2];
static struct app_slot *app_now,*app_next;
static char app_source[2][APP_SOURCE];
static size_t app_size[2];
static int app_wanted;                  // a start that waits for a free slot
static unsigned char app_shown_rgb[APP_PICTURE];
static int app_has_picture;
static unsigned long long app_shown_hash;
static long long app_zero,app_epoch;
static double app_at;                   // time of the frame that was asked for last
static long app_frame_due;
static char app_touch_text[2048];
static size_t app_touch_n;
enum { CH_NONE, CH_WAIT, CH_SPAWN, CH_LOAD, CH_FIRST, CH_READY, CH_STEP, CH_SAVE, CH_RESTORE, CH_CHECK, CH_FRAME, CH_PICTURE };
static int app_change;
static long app_change_at,app_change_due,app_switch_due;
static double app_switch_at;
// M20: app_next is another program, not a new version. It takes nothing over, gets ready
// beside the running one and replaces it with its first picture. Its flag and its
// clock wait here until then. It is started only while the picture can be seen.
static int app_fresh,app_fresh_fixed;
static long long app_fresh_zero,app_fresh_epoch;
static char app_result[100]="NONE";     // of the last start or change, for USB
static const char *app_why;             // of the last fault, fixed text or app_reason
static char app_reason[80];

static long long app_ms(void){
#ifdef LAB_CLOCK
    return now();
#else
    return boot_ms();
#endif
}
// Multiples of 2^-20 s: both programs compute with them without rounding.
static void trial_end(void),trial_shown(void),trial_fail(int call,const char *why),trial_hush(void),trial_job(void);
static int trial_step(void),trial_on(void);
static long app_day(void);
static struct trial_view trial;
static int app_fixed;                   // the program on screen cannot hand over its values
static double app_time(void){return (double)((app_ms()-app_zero)*1048576/1000)/1048576;}
// Text that a program had a say in: capitals, digits and a few signs.
static void app_plain(char *to,size_t room,const char *from){
    size_t n=0;
    for(;*from && n+1<room;from++){
        unsigned char c=*from;
        if(c>='a' && c<='z')c-=32;
        to[n++]=(c>='A' && c<='Z') || (c>='0' && c<='9') || strchr(" .:,-+/()'",c)?c:'?';
    }
    to[n]=0;
}
static void app_say(const char *a,const char *b){
    char line[180];
    snprintf(line,sizeof line,"%s%s%s",a,b?": ":"",b?b:"");
    app_plain(app_result,sizeof app_result,line);
}
static void app_drop(struct app_slot *p){
    if(!p || p->state!=SLOT_LIVE)return;
    close(p->in);close(p->out);
    p->in=p->out=-1;
    app_kill(p->pid);
    p->state=SLOT_DYING;p->ask=ASK_NONE;
    p->tx_n=p->rx_n=p->values_n=0;
}
// Everything of the program ends here: processes, sources, values, picture.
static void app_end(void){
    int had=app_now || app_next || app_wanted || app_size[0] || app_size[1] || trial.phase==TRIAL_CHECKING;
    trial_end();
    app_drop(app_now);app_drop(app_next);
    app_now=app_next=NULL;app_wanted=app_change=CH_NONE;
    app_fresh=0;
    app_touch_n=0;app_size[0]=app_size[1]=0;
    if(!had)return;
    memset(app_source,0,sizeof app_source);memset(app_shown_rgb,0,sizeof app_shown_rgb);
    for(int i=0;i<2;i++){memset(app_slots[i].tx,0,sizeof app_slots[i].tx);memset(app_slots[i].rx,0,sizeof app_slots[i].rx);
        memset(app_slots[i].values,0,sizeof app_slots[i].values);}
    app_has_picture=0;
    lab_app_view(NULL,1,NULL);
}
static void app_collect(void){
    for(int i=0;i<2;i++)if(app_slots[i].state==SLOT_DYING && app_reap(&app_slots[i].pid)){
        app_slots[i].state=SLOT_FREE;app_slots[i].pid=0;
        if(app_slots[!i].state==SLOT_FREE)app_adopt(0);
    }
}
static int app_ask(struct app_slot *p,int what,const char *text,size_t n){
    if(p->ask || n>sizeof p->tx)return 0;
    memcpy(p->tx,text,n);
    p->tx_n=n;p->tx_at=p->rx_n=p->rx_at=0;p->lines=p->refused=0;
    p->ask=what;p->limit=now()+APP_REPLY_MS;
    return 1;
}
static int app_ask_frame(struct app_slot *p,double at,const char *touches,size_t n){
    static char text[sizeof app_touch_text+64];
    memcpy(text,touches,n);
    n+=snprintf(text+n,64,"A %.17g\n",at);
    return app_ask(p,ASK_FRAME,text,n);
}
// A free slot, a process in it and its source on the way. NULL: none is free yet.
static struct app_slot *app_begin(int which,double at){
    struct app_slot *p=app_slots[0].state==SLOT_FREE?&app_slots[0]:app_slots[1].state==SLOT_FREE?&app_slots[1]:NULL;
    if(!p)return NULL;
    unsigned seed=1;
    RAND_bytes((unsigned char*)&seed,sizeof seed);
    stt_b_pause();                      // an inherited file would keep USERDATA mounted
    p->pid=app_spawn(p-app_slots,seed&0x7fffffff,app_epoch,at,&p->in,&p->out);
    if(p->pid<0){
        p->pid=0;app_why="NO PROCESS";
        if(app_slots[0].state==SLOT_FREE && app_slots[1].state==SLOT_FREE)app_adopt(0);
        return NULL;
    }
    p->state=SLOT_LIVE;p->ask=ASK_NONE;p->hash=0;
    char head[32];
    int n=snprintf(head,sizeof head,"L %zu\n",app_size[which]);
    static char text[APP_SOURCE+32];
    memcpy(text,head,n);memcpy(text+n,app_source[which],app_size[which]);
    app_ask(p,ASK_LOAD,text,n+app_size[which]);
    return p;
}
static int app_name(const char *s,const char *more){
    size_t n=strlen(s);
    if(!n || n>24)return 0;
    for(;*s;s++)if(!((*s>='a' && *s<='z') || (*s>='A' && *s<='Z') || (*s>='0' && *s<='9') || strchr(more,*s)))return 0;
    return 1;
}
// One value as the engine writes it. It goes on to the next program, so
// nothing passes that is not exactly one well-formed line.
static int app_value(const char *line){
    char kind=line[0],name[25];
    const char *v=strchr(line+2,' ');
    if(!kind || line[1]!=' ' || !v || v-line-2>24)return 0;
    memcpy(name,line+2,v-line-2);name[v-line-2]=0;
    size_t n=strlen(++v);
    if(!app_name(name,"_") || !n)return 0;
    if(kind=='b')return !strcmp(v,"0") || !strcmp(v,"1");
    if(kind=='i'){
        if(*v=='-'){v++;n--;}
        return n>0 && n<=19 && strspn(v,"0123456789")==n;
    }
    if(kind=='n'){
        if(*v=='-')v++;
        if(strncmp(v,"0x",2) || strlen(v)>40)return 0;
        v+=2;
        size_t m=strspn(v,"0123456789abcdef.");
        return m && v[m]=='p' && (v[m+1]=='+' || v[m+1]=='-') && v[m+2] && strspn(v+m+2,"0123456789")==strlen(v+m+2);
    }
    return kind=='t' && *v=='x' && n<=129 && n%2 && strspn(v+1,"0123456789abcdef")==n-1;
}
static int app_fault(const char *why){app_why=why;return -1;}
// "TEXT x y w h size colour missing text": place and text as one number. Their sum
// does not depend on the order in which a program draws.
static unsigned long long app_word(const char *line){
    unsigned long long h=14695981039346656037u;
    for(int field=0;*line;line++){
        if(field<3 || field>=8)h=(h^(unsigned char)*line)*1099511628211u;
        if(*line==' ')field++;
    }
    return h;
}
// A complete line of the answer. 1: answer complete, 0: more to come, -1: fault.
static int app_line(struct app_slot *p,char *line){
    if(!strncmp(line,"ERROR ",6)){app_plain(app_reason,sizeof app_reason,line+6);return app_fault(app_reason);}
    int first=!p->lines++;
    switch(p->ask){
    case ASK_LOAD:return !strcmp(line,"READY")?1:app_fault("WRONG ANSWER");
    case ASK_RESTORE:return !strcmp(line,"RESTORED")?1:app_fault("WRONG ANSWER");
    case ASK_FRAME:
        if(first){
            char end;
            p->words=0;
            return strncmp(line,"STEP ",5) || sscanf(line+5,"%16llx %*d %*u %*d%c",&p->hash,&end)!=1?app_fault("WRONG ANSWER"):0;
        }
        if(!strcmp(line,"END"))return 1;
        if(strncmp(line,"TEXT ",5))return app_fault("WRONG ANSWER");
        p->words+=app_word(line);
        return 0;
    case ASK_SAVE:
        if(first){
            char end;
            p->values_n=0;
            if(!strncmp(line,"NOSTATE ",8)){app_plain(app_reason,sizeof app_reason,line+8);app_why=app_reason;p->refused=1;return 1;}
            if(sscanf(line,"STATE %24s %d%c",p->id,&p->count,&end)!=2 || !app_name(p->id,"-_.") || p->count<1 || p->count>APP_FIELDS)
                return app_fault("WRONG ANSWER");
            return 0;
        }
        if(p->lines==p->count+2)return !strcmp(line,"END")?1:app_fault("WRONG ANSWER");
        size_t n=strlen(line);
        if(!app_value(line) || p->values_n+n+1>APP_VALUES)return app_fault("WRONG VALUE");
        memcpy(p->values+p->values_n,line,n);p->values_n+=n;
        p->values[p->values_n++]='\n';p->values[p->values_n]=0;
        return 0;
    }
    return app_fault("WRONG ANSWER");
}
// Writes what the pipe takes now.
static int app_send(struct app_slot *p){
    while(p->tx_at<p->tx_n){
        ssize_t n=write(p->in,p->tx+p->tx_at,p->tx_n-p->tx_at);
        if(n>0){p->tx_at+=n;continue;}
        if(n<0 && errno==EINTR)continue;
        if(n<0 && errno==EPIPE)p->tx_at=p->tx_n;      // the reason comes on the other pipe
        else if(n<0 && errno!=EAGAIN)return app_fault("WRITE ERROR");
        break;
    }
    return 0;
}
// Moves what can be moved now. 1: the answer is complete, 0: not yet, -1: this
// program is lost, app_why says why.
static int app_pump(struct app_slot *p){
    int ended=0;
    if(app_send(p))return -1;
    while(p->rx_n<sizeof p->rx){
        ssize_t n=read(p->out,p->rx+p->rx_n,sizeof p->rx-p->rx_n);
        if(n>0){p->rx_n+=n;continue;}
        if(n<0 && errno==EINTR)continue;
        if(n<0 && errno!=EAGAIN)return app_fault("READ ERROR");
        ended=!n;
        break;
    }
    if(p->rx_n==sizeof p->rx)return app_fault("TOO MUCH OUTPUT");
    if(!p->ask)return p->rx_n?app_fault("OUTPUT WITHOUT A QUESTION"):ended?app_fault("PROCESS ENDED"):0;
    int done=0;
    if(p->ask==ASK_PICTURE)done=p->rx_n<APP_PICTURE?0:p->rx_n==APP_PICTURE?1:app_fault("PICTURE TOO LONG");
    else while(!done){
        char *line=p->rx+p->rx_at,*end=memchr(line,'\n',p->rx_n-p->rx_at);
        if(!end)break;
        *end=0;p->rx_at=end+1-p->rx;
        if(strlen(line)!=(size_t)(end-line))return app_fault("WRONG ANSWER");
        done=app_line(p,line);
        if(done>0 && p->rx_at!=p->rx_n)return app_fault("WRONG ANSWER");
    }
    if(done>0){p->ask=ASK_NONE;p->rx_n=p->rx_at=0;return 1;}        // a picture stays in rx until the next question
    if(done<0)return -1;
    if(ended)return app_fault("PROCESS ENDED");
    if(now()>=p->limit)return app_fault("NO ANSWER IN TIME");
    return 0;
}
// The same values, in any order.
static int app_same(const struct app_slot *a,const struct app_slot *b){
    if(strcmp(a->id,b->id) || a->count!=b->count || a->values_n!=b->values_n)return 0;
    for(const char *x=a->values;*x;x+=strcspn(x,"\n")+1){
        size_t n=strcspn(x,"\n")+1;
        const char *y=b->values;
        while(*y && strncmp(x,y,n))y+=strcspn(y,"\n")+1;
        if(!*y)return 0;
    }
    return 1;
}
// Shows the picture in p->rx, as little as possible of it.
static void app_show(struct app_slot *p,int fresh){
    const unsigned char *from=(unsigned char*)p->rx;
    int top=-1,bottom=0,left=360,right=0;
    for(int y=0;y<480;y++){
        const unsigned char *a=from+y*1080,*b=app_shown_rgb+y*1080;
        if(!memcmp(a,b,1080))continue;
        if(top<0)top=y;
        bottom=y;
        int l=0,r=1079;
        while(a[l]==b[l])l++;
        while(a[r]==b[r])r--;
        if(l/3<left)left=l/3;
        if(r/3>right)right=r/3;
    }
    int whole=fresh || !app_has_picture;
    memcpy(app_shown_rgb,from,APP_PICTURE);
    app_shown_hash=p->hash;app_has_picture=1;
    int part[4]={left,top,right-left+1,bottom-top+1};
    if(whole || top>=0)lab_app_view(app_shown_rgb,fresh,whole?NULL:part);
}
// The values of one program go to the other, at one moment.
static void app_give(struct app_slot *to,const struct app_slot *from,double at){
    static char text[APP_VALUES+100];
    int n=snprintf(text,sizeof text,"R %.17g %s %d\n%s",at,from->id,from->count,from->values);
    app_ask(to,ASK_RESTORE,text,n);
}
static int trial_change_fail(const char *why);
static void app_change_fail(const char *why){
    app_drop(app_next);
    app_next=NULL;app_change=CH_NONE;
    app_say(app_fresh?"START FAILED":"CHANGE FAILED",why);
    app_fresh=0;
    if(!trial_change_fail(why))lab_note("CHANGE FAILED");
}
// The running program is beyond help. There is no way back to an older one.
static void app_lost(void){
    char why[80];
    snprintf(why,sizeof why,"%s",app_why);
    app_end();
    app_say("PROGRAM ENDED",why);
    trial_hush();
    lab_answer("PROGRAM ENDED WITH AN ERROR.");
}
static int app_switching(void){return app_change>=CH_STEP;}
static void app_touched(void){
    int x=0,y=0,kind;
    while(app_touch_n+32<sizeof app_touch_text && (kind=lab_app_touch(&x,&y))){
        // The touch belongs to the picture that was on screen. The change waits.
        if(app_switching()){app_drop(app_next);app_next=NULL;app_change=CH_SPAWN;}
        app_touch_n+=snprintf(app_touch_text+app_touch_n,32,"%c %d %d\n","DMU"[kind-1],x,y);
    }
}
// The answer of the running program is complete.
static void app_now_done(int what){
    if(what==ASK_LOAD){app_ask_frame(app_now,app_at=app_time(),"",0);return;}
    if(what==ASK_FRAME && app_change!=CH_STEP){
        if(!app_has_picture || app_now->hash!=app_shown_hash)app_ask(app_now,ASK_PICTURE,"P\n",2);
        return;
    }
    if(what==ASK_PICTURE){
        int first=!app_has_picture;
        if(first)app_say("RUNNING",NULL);
        app_show(app_now,first);
        if(first)trial_shown();
        return;
    }
    if(what==ASK_FRAME){app_ask(app_now,ASK_SAVE,"S\n",2);app_change=CH_SAVE;return;}
    if(what!=ASK_SAVE || app_change!=CH_SAVE)return;        // put off meanwhile
    if(app_now->refused){app_change_fail(app_why);return;}
    app_give(app_next,app_now,app_switch_at);
    app_change=CH_RESTORE;
}
static void app_next_done(int what){
    if(what==ASK_LOAD && app_fresh){
        long long kept=app_zero;
        app_zero=app_fresh_zero;app_switch_at=app_time();app_zero=kept;
        app_ask_frame(app_next,app_switch_at,"",0);app_change=CH_FIRST;
    }
    else if(what==ASK_LOAD)app_change=CH_READY;
    else if(what==ASK_RESTORE){app_ask(app_next,ASK_SAVE,"S\n",2);app_change=CH_CHECK;}
    else if(what==ASK_SAVE){
        if(app_next->refused || !app_same(app_now,app_next)){app_change_fail(app_next->refused?app_why:"VALUES DID NOT ARRIVE");return;}
        app_ask_frame(app_next,app_switch_at,"",0);app_change=CH_FRAME;
    }else if(what==ASK_FRAME){app_ask(app_next,ASK_PICTURE,"P\n",2);if(!app_fresh)app_change=CH_PICTURE;}
    else if(what==ASK_PICTURE){
        const char *p=app_next->rx;
        if(!memcmp(p,p+3,APP_PICTURE-3)){app_change_fail("EMPTY PICTURE");return;}
        if(app_fresh){app_change=CH_READY;return;}      // stays in rx, app_replace() shows it
        struct app_slot *old=app_now;
        app_now=app_next;app_next=NULL;app_change=CH_NONE;
        app_at=app_switch_at;
        app_show(app_now,1);
        app_drop(old);
        app_say("CHANGED",NULL);
        // M20: the next change starts from what is on screen.
        memcpy(app_source[0],app_source[1],sizeof app_source[0]);app_size[0]=app_size[1];
        lab_note("PROGRAM CHANGED");
        trial_shown();
    }
}
// The other program has its first picture. Picture, source, clock and flag change in one
// step. It began at zero when its process did, as on an empty desktop. Touches so far were meant for the old one.
static void app_replace(void){
    struct app_slot *old=app_now;
    app_now=app_next;app_next=NULL;app_change=CH_NONE;app_fresh=0;
    memcpy(app_source[0],app_source[1],sizeof app_source[0]);app_size[0]=app_size[1];
    app_size[1]=0;app_touch_n=0;
    app_fixed=app_fresh_fixed;app_epoch=app_fresh_epoch;
    app_zero=app_fresh_zero;app_at=app_switch_at;app_frame_due=0;
    app_show(app_now,1);
    app_drop(old);
    app_say("RUNNING",NULL);
    trial_shown();
}
// The built-in stopwatch and composition lie unseen under the program. Nothing
// changes them meanwhile, neither the footer nor a call of the model.
static int app_alone(void);
static void app_refuse_call(void){
    if(!call_ready || !app_alone() || (pending_call.tool!=TOOL_STOPWATCH && pending_call.tool!=TOOL_DISPLAY))return;
    // The call is kept until its worker has ended, passes later. As text it only gets shown.
    call_ready=0;
    snprintf(answer_text,sizeof answer_text,"NOT WHILE A PROGRAM RUNS.");
}
// Once per pass of the service, before anything can skip the rest of it.
static void app_step(void){
    app_collect();
    app_refuse_call();
    if(child || locked || stage_until || power_closing){app_end();return;}
    if(!trial_step())return;
    if(app_wanted){
        app_why=NULL;
        struct app_slot *p=app_begin(0,0);
        if(p){app_now=p;app_wanted=0;}
        else if(app_why)app_lost();
        else if(now()>=app_change_at+APP_REPLY_MS){app_why="OLD PROGRAM DOES NOT END";app_lost();}
    }
    if(!app_now)return;
    app_touched();
    // One question at a time, but as many answers as are there already.
    for(int i=0;i<4 && app_now;i++){
        int what=app_now->ask,r=app_pump(app_now);
        if(r<0){app_lost();return;}
        if(!r)break;
        app_now_done(what);
    }
    for(int i=0;i<4 && app_next;i++){
        int what=app_next->ask,r=app_pump(app_next);
        if(r<0){app_change_fail(app_why);break;}
        if(!r)break;
        app_next_done(what);
    }
    long t=now();
    if(app_fresh && !lab_app_visible()){
        // Behind the settings or in the dark it waits as a source, not as a process.
        app_drop(app_next);app_next=NULL;
        app_change=CH_SPAWN;app_change_due=t+APP_CHANGE_MS;
    }
    if(app_change>=CH_WAIT && app_change<CH_READY && t>=app_change_due)app_change_fail("TOOK TOO LONG");
    // The picture stands still during the switch, so all of it together has a limit.
    if(app_switching() && t>=app_switch_due)app_change_fail("SWITCH TOOK TOO LONG");
    if(app_change==CH_WAIT && t>=app_change_at)app_change=CH_SPAWN;
    if(app_change==CH_SPAWN && (!app_fresh || lab_app_visible())){
        app_why=NULL;
        long long kept=app_epoch;
        if(app_fresh){app_epoch=app_fresh_epoch=app_day();app_fresh_zero=app_ms();}
        app_next=app_begin(1,app_fresh?0:app_time());
        app_epoch=kept;
        if(app_next)app_change=CH_LOAD;
        else if(app_why)app_change_fail(app_why);
    }
    if(app_fresh && app_change==CH_READY)app_replace();
    // In the dark, behind the settings or an answer it stands still. Its time goes on.
    if(app_now->ask || !lab_app_visible())return;
    if(app_change==CH_READY && !lab_app_held() && !app_touch_n){
        app_at=app_switch_at=app_time();app_switch_due=t+APP_SWITCH_MS;
        app_ask_frame(app_now,app_at,"",0);app_change=CH_STEP;
    }else if(!app_switching() && (app_touch_n || t>=app_frame_due)){
        app_ask_frame(app_now,app_at=app_time(),app_touch_text,app_touch_n);
        app_touch_n=0;app_frame_due=t+APP_FRAME_MS;
    }
    if(app_now->ask && app_send(app_now))app_lost();         // off it goes in the same pass
}
static int app_start(const unsigned char *data,size_t size){
    uint32_t n[2];
    size_t at[2];
    for(int i=0;i<2;i++){
        if(size<4)return 0;
        memcpy(&n[i],data,4);n[i]=ntohl(n[i]);
        data+=4;size-=4;
        if(!n[i] || n[i]>APP_SOURCE || n[i]>size)return 0;
        at[i]=i?at[0]+n[0]+4:0;
        data+=n[i];size-=n[i];
    }
    if(size)return 0;
    data-=n[0]+n[1]+4;
    app_end();
    for(int i=0;i<2;i++){memcpy(app_source[i],data+at[i],n[i]);app_size[i]=n[i];}
    app_zero=app_ms();
    long utc=utc_now();
    struct tm tm=utc?local_tm(utc):(struct tm){0};
    app_epoch=utc?utc+tm.tm_gmtoff:0;
    app_wanted=1;app_change_at=now();app_frame_due=0;
    app_say("LOADING",NULL);
    return 1;
}
static int app_request(void){
    if(trial_on() || !app_now || !app_has_picture || app_change || !app_size[1])return 0;
    app_change=CH_WAIT;
    app_change_at=now()+APP_ANSWER_MS;app_change_due=now()+APP_CHANGE_MS;
    app_say("CHANGE ASKED FOR",NULL);
    lab_note("CHANGING PROGRAM");
    return 1;
}
static void app_job(const unsigned char *data,size_t size){
    char op=size?data[0]:0;
    if(op=='?' && size==1){
        static const char *const change[CH_STEP]={[CH_NONE]="-",[CH_WAIT]="WAITING",[CH_SPAWN]="LOADING",[CH_LOAD]="LOADING",[CH_FIRST]="LOADING",[CH_READY]="READY"};
        char line[160];
        snprintf(line,sizeof line,"LAB APP %s %s %s\n",app_now && app_has_picture?"RUNNING":app_now || app_wanted?"LOADING":"EMPTY",
            app_switching()?"SWITCHING":change[app_change],app_result);
        reply(line);
    }else if(op=='T' && size==1)trial_job();
    else if(op=='H' && size==1){app_end();app_say("ENDED",NULL);reply("LAB APP END\n");}
    else if(op=='C' && size==1)reply(app_request()?"LAB APP CHANGE\n":"LAB BUSY\n");
    else if(op=='S'){
        if(child || locked || stage_until || page || run || power_closing || screen_off || boot_on || trial_on())reply("LAB BUSY\n");
        else reply(app_start(data+1,size-1)?"LAB APP START\n":"LAB ERROR\n");
    }else reply("LAB ERROR\n");
}
#include "lab_app_trial.h"
static int trial_on(void){return trial.on;}
static int app_alone(void){return app_now || app_wanted || trial.on;}
static int trial_change_fail(const char *why){
    if(!trial.on)return 0;
    app_size[1]=0;
    trial_fail(1,why);
    return 1;
}
enum { APP_POLL=4 };
// What the service waits for beside its other files. Returns its longest wait.
static int app_poll(struct pollfd *fds,int longest){
    for(int i=0;i<2;i++){
        struct app_slot *p=&app_slots[i];
        int live=p->state==SLOT_LIVE;
        fds[2*i]=(struct pollfd){live?p->out:-1,POLLIN,0};
        fds[2*i+1]=(struct pollfd){live && p->tx_at<p->tx_n?p->in:-1,POLLOUT,0};
        if(p->state==SLOT_DYING && longest>5)longest=5;
    }
    if(app_now && !app_now->ask && !app_switching() && lab_app_visible()){
        long left=app_frame_due-now();
        if(left<longest)longest=left<1?1:left;
    }
    return longest;
}
