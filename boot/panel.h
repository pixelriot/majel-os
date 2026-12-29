// Fixed allocation. CLEAR begins a draft. SHOW swaps it into view atomically.
enum { LINE, BAR, GRAPH, LIVE_CPU=-1, LIVE_RAM=-2, LIVE_BAT=-3 };
struct row { int kind,n; char label[26]; int values[60]; };
struct panel {
    char title[26],button[21];
    int used,height,chart;
    u32 rgb;
    struct row rows[12];
};
static struct panel panels[2],*visible=panels,*draft=panels+1;
static int startup,editing,invalid,remote,dev_mode,quit_requested;
static int listen_requested,stop_mic,active_voice,keep_listening;
enum { MODE_X=756, MODE_Y=76, MODE_W=564, MODE_H=176 };
static int mode_hit(int x,int y){
    return dev_mode && x>=MODE_X && x<MODE_X+MODE_W && y>=MODE_Y && y<MODE_Y+MODE_H;
}

static int prefix(const char *s,const char *p){
    while(*p)if(*p++!=*s++)return 0;
    return 1;
}
static int equal(const char *a,const char *b){return prefix(a,b) && !a[length(b)];}
static int label(char *out,const char *s,int max){
    int n=length(s);
    if(!n || n>max)return 0;
    for(int i=0;i<=n;i++)out[i]=s[i];
    return 1;
}
static int percent(char **p,int *out){
    char *start=*p;
    int v=0;
    while(**p>='0' && **p<='9'){
        v=v*10+*(*p)++-'0';
        if(v>100)return 0;
    }
    if(start==*p || (**p && **p!=' '))return 0;
    *out=v;
    return 1;
}
static const struct {const char *name;u32 rgb;} palette[]={
    {"GREEN",0x76ff76},{"ORANGE",0xff922f},{"RED",0xff4242},{"BLUE",0x388bff},
    {"YELLOW",0xffdf28},{"CYAN",0x20e5eb},{"PURPLE",0xbc83ff},{"PINK",0xff79be},
    {"WHITE",0xffffff}
};
static int add_row(char *line){
    if(equal(line,"CHART")){draft->chart=1;return 1;}
    if(prefix(line,"COLOR ")){
        for(usize i=0;i<sizeof palette/sizeof palette[0];i++){
            if(equal(line+6,palette[i].name)){draft->rgb=palette[i].rgb;return 1;}
        }
        return 0;
    }
    if(prefix(line,"TITLE "))return label(draft->title,line+6,25);
    if(prefix(line,"BUTTON "))return label(draft->button,line+7,20);
    if(draft->used>=12)return 0;
    struct row *r=&draft->rows[draft->used];
    int h;
    if(prefix(line,"TEXT ")){
        r->kind=LINE;h=120;
        if(!label(r->label,line+5,25))return 0;
    }else{
        int graph=prefix(line,"GRAPH ");
        if(!graph && !prefix(line,"BAR "))return 0;
        r->kind=graph?GRAPH:BAR;
        h=graph?480:220;
        char *name=line+(graph?6:4),*p=name;
        while(*p && *p!=' ')p++;
        if(!*p)return 0;
        *p++=0;
        if(!label(r->label,name,14))return 0;
        r->n=0;
        if(equal(p,"CPU"))r->n=LIVE_CPU;
        else if(!graph && equal(p,"RAM"))r->n=LIVE_RAM;
        else if(!graph && equal(p,"BAT"))r->n=LIVE_BAT;
        else{
            do{
                if(r->n==60 || !percent(&p,&r->values[r->n]))return 0;
                r->n++;
            }while(*p && *p++);
            if(graph?r->n<2:r->n!=1)return 0;
        }
    }
    draft->height+=h;
    draft->used++;
    return draft->height<=1320;
}
#ifdef GALAXY_WIFI
static int wifi_requested;
#endif
#ifdef GALAXY_JOIN
#include "join_packet.h"
#endif
#ifdef GALAXY_HTTPS
static char verify_time[11];
#endif
static void command(char *line){
#ifdef GALAXY_HTTPS
    if(prefix(line,"HTPS ") && !wifi_requested){
        for(int i=0;i<10;i++){
            if(line[5+i]<'0' || line[5+i]>'9')return;
            verify_time[i]=line[5+i];
        }
        if(line[15]==' ' && join_parse(line+16))wifi_requested=3;
    }
    return;
#elif defined(GALAXY_INTERNET)
    if(prefix(line,"INET ") && !wifi_requested && join_parse(line+5))wifi_requested=3;
    return;
#elif defined(GALAXY_SCREEN)
    if(prefix(line,"VIEW ") && !wifi_requested && link_parse(line+5))wifi_requested=3;
    return;
#elif defined(GALAXY_JOIN)
    if(prefix(line,"LINK ") && !wifi_requested && link_parse(line+5))wifi_requested=3;
    if(prefix(line,"JOIN ") && !wifi_requested && join_parse(line+5))wifi_requested=3;
    return;
#endif
#ifdef GALAXY_WIFI
    if(equal(line,"WIFI SCAN")){wifi_requested=2;return;}
    if(equal(line,"WIFI TEST")){wifi_requested=1;return;}
#endif
    if(dev_mode && (equal(line,"ACTIVE") || equal(line,"PASSIVE"))){
        active_voice=equal(line,"ACTIVE");
        changed=1;
        return;
    }
    if(active_voice && equal(line,"KEEP")){keep_listening=1;return;}
    if(dev_mode && equal(line,"STOPMIC")){stop_mic=1;return;}
    if(dev_mode && equal(line,"LISTEN")){stop_mic=0;listen_requested=1;return;}
    if(dev_mode && prefix(line,"WAKE ")){
        char *p=line+5;
        int seconds;
        if(percent(&p,&seconds) && !*p && seconds>=1 && seconds<=15){
            stop_mic=0;listen_requested=seconds+1;
        }else send_line("ERR MIC WAIT\n");
        return;
    }
    if(equal(line,"SCREENSHOT")){shot_requested=1;return;}
    if(equal(line,"SWAP")){
        swap_rb=!swap_rb;changed=1;
        send_line(swap_rb?"ACK SWAP ON\n":"ACK SWAP OFF\n");return;
    }
    if(equal(line,"EXIT")){quit_requested=1;send_line("ACK EXIT\n");return;}
    if(equal(line,"DEV")){dev_mode=1;changed=1;send_line("ACK DEV\n");return;}
    if(equal(line,"SYSTEM")){startup=editing=remote=0;changed=1;send_line("ACK SYSTEM\n");return;}
    if(equal(line,"CLEAR")){
        draft->used=draft->height=draft->chart=0;
        draft->rgb=0x76ff76;
        draft->button[0]=draft->title[0]=0;
        editing=1;invalid=0;return;
    }
    if(equal(line,"SHOW")){
        if(!editing || invalid){send_line("ERR FRAME\n");editing=0;return;}
        struct panel *old=visible;visible=draft;draft=old;
        editing=0;remote=changed=1;send_line("ACK SHOW\n");return;
    }
    if(editing){
        if(!invalid && !add_row(line)){invalid=1;send_line("ERR ROW\n");}
        return;
    }
    if(prefix(line,"TEXT ") && label(message,line+5,25)){
        remote=0;changed=1;send_line("ACK TEXT\n");return;
    }
    send_line("ERR COMMAND\n");
}
static void draw_graph(const struct row *r,int y){
    int n=r->n==LIVE_CPU?60:r->n;
    for(int j=0;j<=3;j++)rect(120,y+100*j,1200,3,dim);
    int prev=-1;
    for(int i=0;i<n;i++){
        int idx=count-60+i;
        int v=r->n==LIVE_CPU?(idx<0?-1:history[idx%60]):r->values[i];
        if(v>=0){
            int x=120+1188*i/(n-1);
            if(prev>=0){
                int start=120+1188*(i-1)/(n-1);
                int last=prev*3;
                for(int k=1;k<=x-start;k++){
                    int next=prev*3+(v-prev)*3*k/(x-start);
                    int hi=next>last?next:last,lo=next<last?next:last;
                    rect(start+k,y+300-hi,7,hi-lo+7,accent);
                    last=next;
                }
            }
            if(i==n-1)rect(x-5,y+295-v*3,17,17,ink);
        }
        prev=v;
    }
}
enum { BUTTON_X=120, BUTTON_Y=1900, BUTTON_W=1200, BUTTON_H=220 };
static int button_hit(int x,int y){
    return x>=BUTTON_X && x<BUTTON_X+BUTTON_W && y>=BUTTON_Y && y<BUTTON_Y+BUTTON_H;
}
static void draw_panel(void){
    const char *title=visible->title;
    int size=length(title)>20?8:length(title)>14?10:14;
    text(120,375,size,ink,title);
    int y=560;
    for(int i=0;i<visible->used;i++){
        const struct row *r=&visible->rows[i];
        if(r->kind==LINE){text(120,y,8,mid,r->label);y+=120;}
        if(r->kind==BAR){
            int v=r->n==LIVE_CPU?cpu:r->n==LIVE_RAM?ram:r->n==LIVE_BAT?bat:r->values[0];
            meter(y,r->label,v);y+=220;
        }
        if(r->kind==GRAPH){
            text(120,y,8,mid,r->label);
            draw_graph(r,y+95);y+=480;
        }
    }
    if(visible->chart){
        for(int i=0;i<9;i++){
            int x=120+410*(i%3),top=610+395*(i/3);
            rect(x,top,365,220,pixel(palette[i].rgb));
            text(x,top+255,8,ink,palette[i].name);
        }
        text(120,1860,8,mid,swap_rb?"R/B SWAPPED":"R/B DEFAULT");
    }
    if(visible->button[0]){
        rect(BUTTON_X,BUTTON_Y,BUTTON_W,BUTTON_H,accent);
        text(180,1980,8,black,visible->button);
        text(1220,1980,8,black,">");
    }
#ifndef WIFI_RENDERER
    text(120,2220,7,mid,"HOLD VOL+ AND VOL- TO EXIT");
#endif
}
