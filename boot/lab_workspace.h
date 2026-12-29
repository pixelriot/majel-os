// M10a: the composition of the workspace between the rails. Owned by the
// service, drawn by the renderer from a copy. No libc. Items come from a fixed
// set and show local measurements only; the model chooses selection, order,
// layout and colour, never values or coordinates.
#ifndef LAB_WORKSPACE_H
#define LAB_WORKSPACE_H
#include "lab_stopwatch.h"
enum { ITEM_STOPWATCH, ITEM_BATTERY, ITEM_RAM, ITEM_CPU, ITEM_COUNT, ITEMS_MAX=3 };
enum { LAYOUT_BALANCED, LAYOUT_FOCUS_FIRST, LAYOUT_COUNT };
// Colours follow the panel palette (boot/panel.h); COLOR_KEEP only in calls.
enum { WS_GREEN, WS_ORANGE, WS_RED, WS_BLUE, WS_YELLOW, WS_CYAN, WS_PURPLE, WS_PINK, WS_WHITE,
       WS_COLORS, WS_KEEP=WS_COLORS };
static const char *const ws_item_names[ITEM_COUNT]={"stopwatch","battery","ram","cpu"};
static const char *const ws_layout_names[LAYOUT_COUNT]={"balanced","focus_first"};
static const char *const ws_color_names[WS_COLORS+1]={"green","orange","red","blue","yellow","cyan",
    "purple","pink","white","keep"};
static const char *const sw_state_names[]={"empty","running","paused"};
struct workspace { int count, items[ITEMS_MAX], layout, color; };
// ask_reset: a spoken reset waits for a tap on RESET, for the display only.
struct lab_state { struct workspace ws; struct stopwatch sw; int ask_reset; };
LAB_FN void ws_clear(struct workspace *w){
    w->count=0;w->layout=LAYOUT_BALANCED;w->color=WS_GREEN;
    for(int i=0;i<ITEMS_MAX;i++)w->items[i]=-1;
}
LAB_FN int ws_has(const struct workspace *w,int item){
    for(int i=0;i<w->count;i++)if(w->items[i]==item)return 1;
    return 0;
}
// 1 to 3 different known items, known layout, colour from the palette or keep.
LAB_FN int ws_valid(int count,const int *items,int layout,int color){
    if(count<1 || count>ITEMS_MAX || layout<0 || layout>=LAYOUT_COUNT || color<0 || color>WS_KEEP)return 0;
    for(int i=0;i<count;i++){
        if(items[i]<0 || items[i]>=ITEM_COUNT)return 0;
        for(int j=0;j<i;j++)if(items[j]==items[i])return 0;
    }
    return 1;
}
// Replaces the whole composition. Never touches a measurement or the watch.
LAB_FN int ws_set(struct workspace *w,int count,const int *items,int layout,int color){
    if(!ws_valid(count,items,layout,color))return 0;
    w->count=count;
    for(int i=0;i<ITEMS_MAX;i++)w->items[i]=i<count?items[i]:-1;
    w->layout=layout;
    if(color!=WS_KEEP)w->color=color;
    return 1;
}
// Every stopwatch action shows the watch: a composition without it becomes
// the watch alone, colour kept.
LAB_FN void ws_show_watch(struct workspace *w){
    if(ws_has(w,ITEM_STOPWATCH))return;
    int one[1]={ITEM_STOPWATCH};
    ws_set(w,1,one,LAYOUT_BALANCED,WS_KEEP);
}
LAB_FN int ws_put(char *out,int n,int cap,const char *s){
    while(*s && n<cap-1)out[n++]=*s++;
    out[n]=0;
    return *s?cap:n;
}
// Compact state for the model: "S1 <items|-> <layout> <colour> <watch>",
// e.g. "S1 stopwatch,battery focus_first orange running". Names only, no
// values. Returns the length or -1 if it does not fit.
enum { WS_STATE_MAX=64 };
LAB_FN int ws_state_record(const struct workspace *w,int watch,char out[WS_STATE_MAX]){
    int n=ws_put(out,0,WS_STATE_MAX,"S1 ");
    if(!w->count)n=ws_put(out,n,WS_STATE_MAX,"-");
    for(int i=0;i<w->count && n<WS_STATE_MAX;i++){
        if(i)n=ws_put(out,n,WS_STATE_MAX,",");
        n=ws_put(out,n,WS_STATE_MAX,ws_item_names[w->items[i]]);
    }
    const char *rest[]={ws_layout_names[w->layout],ws_color_names[w->color],
        sw_state_names[watch>=0 && watch<=SW_PAUSED?watch:0]};
    for(int i=0;i<3 && n<WS_STATE_MAX;i++){n=ws_put(out,n,WS_STATE_MAX," ");n=ws_put(out,n,WS_STATE_MAX,rest[i]);}
    return n<WS_STATE_MAX?n:-1;
}
// M10c geometry of the composition, shared by drawing, touch and tests.
// Only the middle of the shell belongs to it: y from WS_TOP up to but
// excluding WS_BOTTOM. Items are stacked top to bottom without overlap.
// focus_first gives the first item clearly more space; with one item it
// draws larger. The stopwatch box carries its keys at the bottom.
enum { WS_TOP=256, WS_BOTTOM=2176, WS_PAD=32, WS_GAP=32, WS_LEFT=104, WS_WIDTH=1232,
       WS_LABEL=72, WS_KEY_H=160, WS_KEY_GAP=32, WS_KEYS_MAX=2,
       WS_CHIP_X=360, WS_CHIP_Y=1920, WS_CHIP_W=720, WS_CHIP_H=170 };
struct ws_rect { int x,y,w,h; };
struct ws_geometry {
    int count,keys;
    struct ws_rect box[ITEMS_MAX],key[WS_KEYS_MAX];
    int key_action[WS_KEYS_MAX];    // SW_START, SW_PAUSE, SW_RESUME or SW_RESET
    int scale[ITEMS_MAX];           // glyph scale of the big value in each box
};
LAB_FN int ws_inside(const struct ws_rect *r,int x,int y){
    return x>=r->x && x<r->x+r->w && y>=r->y && y<r->y+r->h;
}
// Largest glyph scale for cells characters in a w x h area, at most cap.
LAB_FN int ws_fit(int cells,int w,int h,int cap){
    int s=cap;
    if(cells>0 && (cells*6-1)*s>w)s=w/(cells*6-1);
    if(7*s>h)s=h/7;
    return s<1?1:s;
}
// Keys of the stopwatch in the order they are drawn.
LAB_FN int ws_keys(int watch,int action[WS_KEYS_MAX]){
    if(watch==SW_RUNNING){action[0]=SW_PAUSE;return 1;}
    if(watch==SW_PAUSED){action[0]=SW_RESUME;action[1]=SW_RESET;return 2;}
    action[0]=SW_START;return 1;
}
// time_cells: length of the current time text, 5 for MM:SS, 7 for H:MM:SS.
LAB_FN void ws_geometry(const struct workspace *w,int watch,int time_cells,struct ws_geometry *g){
    int n=w->count<0?0:w->count>ITEMS_MAX?ITEMS_MAX:w->count;
    int top=WS_TOP+WS_PAD,space=WS_BOTTOM-WS_PAD-top-(n>1?(n-1)*WS_GAP:0);
    int focus=w->layout==LAYOUT_FOCUS_FIRST;
    g->count=n;g->keys=0;
    for(int i=0;i<n;i++){
        int h=space/n;
        if(focus && n>1)h=i==0?space*(n==2?2:1)/(n==2?3:2):space/(n==2?3:2*(n-1));
        if(i==n-1)h=WS_BOTTOM-WS_PAD-top;
        g->box[i].x=WS_LEFT;g->box[i].y=top;g->box[i].w=WS_WIDTH;g->box[i].h=h;
        int cap=focus && i==0?40:24,item=w->items[i];
        int room=h-WS_LABEL-(item==ITEM_STOPWATCH?WS_KEY_H+WS_KEY_GAP:item==ITEM_CPU && h>=780?300:112)-16;
        g->scale[i]=ws_fit(item==ITEM_STOPWATCH?time_cells:4,WS_WIDTH,room,cap);
        if(item==ITEM_STOPWATCH){
            g->keys=ws_keys(watch,g->key_action);
            int kw=(WS_WIDTH-(g->keys-1)*WS_KEY_GAP)/g->keys;
            for(int k=0;k<g->keys;k++){
                g->key[k].x=WS_LEFT+k*(kw+WS_KEY_GAP);g->key[k].y=top+h-WS_KEY_H;
                g->key[k].w=kw;g->key[k].h=WS_KEY_H;
            }
        }
        top+=h+WS_GAP;
    }
}
// Stopwatch action of a tap on the composition, -1 for none.
LAB_FN int ws_hit(const struct ws_geometry *g,int x,int y){
    for(int k=0;k<g->keys;k++)if(ws_inside(&g->key[k],x,y))return g->key_action[k];
    return -1;
}
#endif
