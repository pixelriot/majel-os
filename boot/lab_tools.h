// M10a: catalog of the local functions. One entry per function: stable name,
// purpose, allowed arguments and the local handler. wifi/api.h builds the
// model's function tools from it, the API client and the service validate
// against the same values, touch and validated model calls run the same
// handler. Shaped like an MCP tool list (name, description, input schema) so
// it can be offered over MCP later; for M10 it stays inside the process.
// No libc: the service, the renderer, the API client and the browser
// simulator all include it.
//
// Typed record from the API client to the service, one line, separate from
// AI TEXT, at most TOOL_RECORD_MAX bytes including "AI CALL " and LF:
//   AI CALL stopwatch <start|pause|resume|reset|show>
//   AI CALL display <item>[,<item>[,<item>]] <balanced|focus_first> <colour|keep>
//   AI CALL logbook_add <text>
//   AI CALL logbook_undo
//   AI CALL logbook_search <today|week|month|year|all>[ <words>]
// Free text is UTF-8 without control characters and always the last argument.
// Tokens separated by one space, items by one comma, nothing else. The
// service parses it again with tool_record_parse() before anything runs.
#ifndef LAB_TOOLS_H
#define LAB_TOOLS_H
#include "lab_workspace.h"
// M20: with programs the catalog has one more function. It only names the wish, the
// service asks for the program itself, see lab_app_trial.h.
//   AI CALL build_program <new|change> <wish>
#if defined(LAB_APP) || defined(GALAXY_APP)
#define TOOLS_BUILD
enum { BUILD_NEW, BUILD_CHANGE, BUILD_KINDS };
static const char *const build_names[BUILD_KINDS]={"new","change"};
#endif
enum { TOOL_STOPWATCH, TOOL_DISPLAY, TOOL_LOG_ADD, TOOL_LOG_SEARCH, TOOL_LOG_UNDO,
#ifdef TOOLS_BUILD
       TOOL_BUILD,
#endif
       TOOL_COUNT, TOOL_TEXT_MAX=400, TOOL_RECORD_MAX=460 };
enum { ARG_ONE, ARG_LIST, ARG_TEXT };       // ARG_TEXT: min 0 may be empty
enum { PERIOD_TODAY, PERIOD_WEEK, PERIOD_MONTH, PERIOD_YEAR, PERIOD_ALL, PERIODS };
static const char *const period_names[PERIODS]={"today","week","month","year","all"};
static const char *const sw_action_names[SW_ACTIONS]={"start","pause","resume","reset","show"};
struct tool_param {
    const char *name,*about;
    int kind,min,max,count;                 // ARG_LIST: min..max different values
    const char *const *values;
};
struct tool_call { int tool,action,count,items[ITEMS_MAX],layout,color; char text[TOOL_TEXT_MAX+1]; };
// Handler results: 0 done; otherwise a short English note, state unchanged.
typedef const char *(*tool_handler)(const struct tool_call *,struct lab_state *,long long now);
LAB_FN const char *run_stopwatch(const struct tool_call *c,struct lab_state *s,long long now){
    int r=sw_apply(&s->sw,c->action,now);
    if(r!=SW_OK && r!=SW_SAME)return sw_note(r);
    ws_show_watch(&s->ws);
    return 0;
}
LAB_FN const char *run_display(const struct tool_call *c,struct lab_state *s,long long now){
    (void)now;
    return ws_set(&s->ws,c->count,c->items,c->layout,c->color)?0:"VIEW NOT AVAILABLE";
}
// The service runs the logbook itself, see boot/lab_logbook.h.
LAB_FN const char *run_logbook(const struct tool_call *c,struct lab_state *s,long long now){
    (void)c;(void)s;(void)now;
    return "NOT AVAILABLE";
}
static const struct tool {
    const char *name,*purpose;
    int params;
    struct tool_param param[3];
    tool_handler run;
} tools[TOOL_COUNT]={
    {"stopwatch","Control the single stopwatch on this device and show it. start never resets a running "
     "stopwatch; reset works only when it is paused, and a measured time is cleared only after the user taps RESET. Every action shows the stopwatch.",1,
     {{"action","What to do with the stopwatch.",ARG_ONE,1,1,SW_ACTIONS,sw_action_names}},run_stopwatch},
    {"display","Replace the whole composition of the screen with 1 to 3 different elements, top to bottom. "
     "Values are measured on the device; this only chooses elements, order, layout and colour and never "
     "changes the stopwatch.",3,
     {{"items","Elements in order from top to bottom.",ARG_LIST,1,ITEMS_MAX,ITEM_COUNT,ws_item_names},
      {"layout","balanced shares the space evenly; focus_first gives the first element clearly more space.",
       ARG_ONE,1,1,LAYOUT_COUNT,ws_layout_names},
      {"color","Colour of the elements, or keep for the current one.",ARG_ONE,1,1,WS_COLORS+1,ws_color_names}},
     run_display},
    {"logbook_add","Write one new entry into the user's personal logbook on this device. Date and time are added by the "
     "device. Only when the user asks to write something down.",1,
     {{"text","The entry in the user's language and words, complete sentences, without the request itself. "
       "At most 350 characters.",ARG_TEXT,1,1,0,0}},run_logbook},
    {"logbook_search","Look up entries in the user's personal logbook. The result comes back once, then answer from it.",2,
     {{"period","How far back to look, counted from today.",ARG_ONE,1,1,PERIODS,period_names},
      {"words","Up to six search words separated by spaces, matched inside longer words. Use word stems and "
       "synonyms in the language of the entries. Empty for the newest entries.",ARG_TEXT,0,1,0,0}},run_logbook},
    {"logbook_undo","Offer to delete the newest logbook entry. The device shows it and deletes it only when the user "
     "taps DELETE.",0,{{0,0,0,0,0,0,0}},run_logbook},
#ifdef TOOLS_BUILD
    {"build_program","Build one small interactive program for this screen, for example a game or a tool, or change the one that is "
     "running. Only when the user clearly wants to have, use or play it now. Not for questions about games or programs, not when "
     "the user declines, and not for what another function already does.",2,
     {{"kind","new for a new program. change only if a program is on the screen now and the user wants that one different.",
       ARG_ONE,1,1,BUILD_KINDS,build_names},
      {"wish","What the user wants, in their language and close to their words, understandable without the conversation. "
       "Add only what earlier turns settled. No invented details. At most 350 characters.",ARG_TEXT,1,1,0,0}},run_logbook},
#endif
};
LAB_FN int tool_same(const char *a,int n,const char *b){
    int i=0;
    while(i<n && b[i] && a[i]==b[i])i++;
    return i==n && !b[i];
}
// Index of the value s[0..n) in a parameter, -1 if it is not allowed.
LAB_FN int tool_value(const struct tool_param *p,const char *s,int n){
    for(int i=0;i<p->count;i++)if(tool_same(s,n,p->values[i]))return i;
    return -1;
}
LAB_FN int tool_find(const char *s,int n){
    for(int i=0;i<TOOL_COUNT;i++)if(tool_same(s,n,tools[i].name))return i;
    return -1;
}
// Stores value v of parameter k of tool t in the call. ARG_LIST appends.
LAB_FN int tool_store(struct tool_call *c,int k,int v){
    if(c->tool==TOOL_STOPWATCH || c->tool==TOOL_LOG_SEARCH){c->action=v;return 1;}
#ifdef TOOLS_BUILD
    if(c->tool==TOOL_BUILD){c->action=v;return 1;}
#endif
    if(c->tool!=TOOL_DISPLAY)return 0;
    if(k==0){
        if(c->count>=ITEMS_MAX)return 0;
        for(int i=0;i<c->count;i++)if(c->items[i]==v)return 0;
        c->items[c->count++]=v;return 1;
    }
    if(k==1)c->layout=v;else c->color=v;
    return 1;
}
// Free text: no control characters, no space at either end, bounded.
LAB_FN int tool_text(const char *s,int empty){
    int n=0;
    while(s[n]){
        if((unsigned char)s[n]<32 || s[n]==127 || n>=TOOL_TEXT_MAX)return 0;
        n++;
    }
    return n?s[0]!=' ' && s[n-1]!=' ':empty;
}
LAB_FN int tool_store_text(struct tool_call *c,const char *s,int empty){
    if(!tool_text(s,empty))return 0;
    int n=0;
    while(s[n]){c->text[n]=s[n];n++;}
    c->text[n]=0;
    return 1;
}
LAB_FN void tool_init(struct tool_call *c,int tool){
    c->text[0]=0;
    c->tool=tool;c->action=-1;c->count=0;c->layout=-1;c->color=-1;
    for(int i=0;i<ITEMS_MAX;i++)c->items[i]=-1;
}
// A complete, valid call: every parameter set, list sizes in range.
LAB_FN int tool_complete(const struct tool_call *c){
    if(c->tool==TOOL_STOPWATCH)return c->action>=0 && c->action<SW_ACTIONS;
    if(c->tool==TOOL_LOG_UNDO)return 1;
    if(c->tool==TOOL_LOG_ADD)return tool_text(c->text,0);
    if(c->tool==TOOL_LOG_SEARCH)return c->action>=0 && c->action<PERIODS && tool_text(c->text,1);
#ifdef TOOLS_BUILD
    if(c->tool==TOOL_BUILD)return c->action>=0 && c->action<BUILD_KINDS && tool_text(c->text,0);
#endif
    return c->tool==TOOL_DISPLAY && ws_valid(c->count,c->items,c->layout,c->color);
}
// Parses the record after "AI CALL " (no LF). 1 only for an exact match.
LAB_FN int tool_record_parse(const char *s,struct tool_call *c){
    int n=0;
    while(s[n] && s[n]!=' ')n++;
    int t=tool_find(s,n);
    if(t<0)return 0;
    tool_init(c,t);
    s+=n;
    for(int k=0;k<tools[t].params;k++){
        const struct tool_param *p=&tools[t].param[k];
        // Text is the rest of the line. Empty text has no space before it.
        if(p->kind==ARG_TEXT){
            if(!*s)return p->min==0 && tool_complete(c);
            return *s==' ' && s[1] && tool_store_text(c,s+1,0) && tool_complete(c);
        }
        if(*s++!=' ')return 0;
        for(int item=0;;item++){
            n=0;
            while(s[n] && s[n]!=' ' && s[n]!=',')n++;
            int v=n?tool_value(p,s,n):-1;
            if(v<0 || !tool_store(c,k,v))return 0;
            s+=n;
            if(*s!=',')break;
            if(p->kind!=ARG_LIST || item+2>p->max)return 0;
            s++;
        }
    }
    return !*s && tool_complete(c);
}
// Canonical record "AI CALL ...\n". Returns its length, -1 if invalid.
LAB_FN int tool_record(const struct tool_call *c,char out[TOOL_RECORD_MAX]){
    if(c->tool<0 || c->tool>=TOOL_COUNT || !tool_complete(c))return -1;
    int n=ws_put(out,0,TOOL_RECORD_MAX,"AI CALL ");
    n=ws_put(out,n,TOOL_RECORD_MAX,tools[c->tool].name);
    if(c->tool==TOOL_STOPWATCH){
        n=ws_put(out,n,TOOL_RECORD_MAX," ");n=ws_put(out,n,TOOL_RECORD_MAX,sw_action_names[c->action]);
    }else if(c->tool==TOOL_LOG_ADD || c->tool==TOOL_LOG_SEARCH){
        if(c->tool==TOOL_LOG_SEARCH){n=ws_put(out,n,TOOL_RECORD_MAX," ");n=ws_put(out,n,TOOL_RECORD_MAX,period_names[c->action]);}
        if(c->text[0]){n=ws_put(out,n,TOOL_RECORD_MAX," ");n=ws_put(out,n,TOOL_RECORD_MAX,c->text);}
#ifdef TOOLS_BUILD
    }else if(c->tool==TOOL_BUILD){
        n=ws_put(out,n,TOOL_RECORD_MAX," ");n=ws_put(out,n,TOOL_RECORD_MAX,build_names[c->action]);
        n=ws_put(out,n,TOOL_RECORD_MAX," ");n=ws_put(out,n,TOOL_RECORD_MAX,c->text);
#endif
    }else if(c->tool==TOOL_DISPLAY){
        for(int i=0;i<c->count;i++){
            n=ws_put(out,n,TOOL_RECORD_MAX,i?",":" ");n=ws_put(out,n,TOOL_RECORD_MAX,ws_item_names[c->items[i]]);
        }
        n=ws_put(out,n,TOOL_RECORD_MAX," ");n=ws_put(out,n,TOOL_RECORD_MAX,ws_layout_names[c->layout]);
        n=ws_put(out,n,TOOL_RECORD_MAX," ");n=ws_put(out,n,TOOL_RECORD_MAX,ws_color_names[c->color]);
    }
    n=ws_put(out,n,TOOL_RECORD_MAX,"\n");
    return n<TOOL_RECORD_MAX?n:-1;
}
// Runs a validated call once. Returns 0 or the note to show.
LAB_FN const char *tool_run(const struct tool_call *c,struct lab_state *s,long long now){
    if(c->tool<0 || c->tool>=TOOL_COUNT || !tool_complete(c))return "NOT AVAILABLE";
    return tools[c->tool].run(c,s,now);
}
// Since 2.27: a model call never clears a measured time. Noise can swallow the
// "not" of a spoken sentence, and it could turn a spoken yes around as well, so
// only the RESET key does it. Shows the stopwatch and asks. 1: asked, not run.
LAB_FN int tool_asks(const struct tool_call *c,struct lab_state *s){
    s->ask_reset=c->tool==TOOL_STOPWATCH && c->action==SW_RESET && s->sw.state==SW_PAUSED && s->sw.kept_ms>0;
    if(s->ask_reset)ws_show_watch(&s->ws);
    return s->ask_reset;
}
// Parses ws_state_record() output strictly: items (or -), layout, colour
// without keep, watch state. Used by the API client before it describes
// the state to the model.
LAB_FN int tool_state_parse(const char *s,struct workspace *w,int *watch){
    if(s[0]!='S' || s[1]!='1' || s[2]!=' ')return 0;
    s+=3;
    ws_clear(w);
    struct tool_call c;tool_init(&c,TOOL_DISPLAY);
    if(s[0]=='-' && s[1]==' ')s+=2;
    else{
        for(;;){
            int n=0;
            while(s[n] && s[n]!=' ' && s[n]!=',')n++;
            int v=n?tool_value(&tools[TOOL_DISPLAY].param[0],s,n):-1;
            if(v<0 || !tool_store(&c,0,v))return 0;
            s+=n;
            if(*s==' '){s++;break;}
            if(*s++!=',')return 0;
        }
    }
    const char *const *sets[3]={ws_layout_names,ws_color_names,sw_state_names};
    int counts[3]={LAYOUT_COUNT,WS_COLORS,3},got[3];
    for(int k=0;k<3;k++){
        int n=0,v=-1;
        while(s[n] && s[n]!=' ')n++;
        for(int i=0;i<counts[k];i++)if(tool_same(s,n,sets[k][i]))v=i;
        if(v<0)return 0;
        got[k]=v;s+=n;
        if(k<2 && *s++!=' ')return 0;
    }
    if(*s)return 0;
    w->count=c.count;
    for(int i=0;i<ITEMS_MAX;i++)w->items[i]=c.items[i];
    w->layout=got[0];w->color=got[1];*watch=got[2];
    return 1;
}
#endif
