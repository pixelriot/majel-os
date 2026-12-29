// M10a: stopwatch, composition and catalog with an injected clock. Host
// build, no device, no network. Also compiled freestanding for aarch64 by
// tests/m10.sh to prove the headers need no libc.
#include "../boot/lab_tools.h"
#ifdef M10_FREESTANDING
static void report(const char *s){(void)s;}
static int failures;
static void fail(const char *what){(void)what;failures++;}
#else
#include <stdio.h>
#include <string.h>
static int failures;
static void fail(const char *what){printf("FAIL %s\n",what);failures++;}
static void report(const char *s){puts(s);}
#endif
#define CHECK(x) do{if(!(x))fail(#x);}while(0)
static int same(const char *a,const char *b){while(*a && *a==*b){a++;b++;}return *a==*b;}
static long long T;
static struct lab_state st;
static void reset_state(void){ws_clear(&st.ws);st.sw.state=SW_EMPTY;st.sw.kept_ms=st.sw.since_ms=0;}
static const char *call(const char *record){
    struct tool_call c;
    if(!tool_record_parse(record,&c))return "PARSE";
    return tool_run(&c,&st,T);
}
static void state_is(const char *want){
    char out[WS_STATE_MAX];
    CHECK(ws_state_record(&st.ws,st.sw.state,out)>0);
    if(!same(out,want)){fail(want);
#ifndef M10_FREESTANDING
        printf("  got %s\n",out);
#endif
    }
}
static void roundtrip(const char *record){
    struct tool_call c;
    char out[TOOL_RECORD_MAX],line[TOOL_RECORD_MAX];
    int i=0;
    const char *p="AI CALL ";while(*p)line[i++]=*p++;
    for(p=record;*p;)line[i++]=*p++;
    line[i++]='\n';line[i]=0;
    CHECK(tool_record_parse(record,&c));
    CHECK(tool_record(&c,out)==i && same(out,line));
}
int main(void){
    reset_state();
    T=1000;
    // Stopwatch transitions with an injected clock.
    CHECK(sw_elapsed(&st.sw,T)==0);
    CHECK(call("stopwatch pause")!=0 && st.sw.state==SW_EMPTY);          // not running
    CHECK(call("stopwatch resume")!=0 && st.sw.state==SW_EMPTY);
    CHECK(st.ws.count==0);                                                 // invalid: nothing shown
    CHECK(call("stopwatch reset")==0 && st.sw.state==SW_EMPTY);           // already zero
    CHECK(call("stopwatch start")==0 && st.sw.state==SW_RUNNING);
    state_is("S1 stopwatch balanced green running");
    T+=65000;
    CHECK(sw_elapsed(&st.sw,T)==65000);
    CHECK(call("stopwatch start")==0 && sw_elapsed(&st.sw,T)==65000);     // double start never resets
    CHECK(call("stopwatch reset")!=0 && sw_elapsed(&st.sw,T)==65000 && st.sw.state==SW_RUNNING);
    CHECK(call("stopwatch resume")==0 && st.sw.state==SW_RUNNING);
    T+=5000;
    CHECK(call("stopwatch pause")==0 && st.sw.state==SW_PAUSED && sw_elapsed(&st.sw,T)==70000);
    T+=3600000;                                                            // paused: time stands
    CHECK(sw_elapsed(&st.sw,T)==70000);
    CHECK(call("stopwatch pause")==0 && sw_elapsed(&st.sw,T)==70000);     // pause twice: same
    CHECK(call("stopwatch start")==0 && st.sw.state==SW_RUNNING);         // start continues
    T+=500;
    CHECK(sw_elapsed(&st.sw,T)==70500);
    CHECK(call("stopwatch pause")==0);
    CHECK(call("stopwatch reset")==0 && st.sw.state==SW_EMPTY && sw_elapsed(&st.sw,T)==0);
    CHECK(sw_elapsed(&st.sw,T-999999)==0);                                // clock never goes negative
    {struct stopwatch w={SW_RUNNING,10,5000};CHECK(sw_elapsed(&w,4000)==10);}
    char f[9];
    sw_format(0,f);CHECK(same(f,"00:00"));
    sw_format(65999,f);CHECK(same(f,"01:05"));
    sw_format(3600000,f);CHECK(same(f,"1:00:00"));
    sw_format(36000000LL*10,f);CHECK(same(f,"99:59:59"));
    sw_format(99LL*3600000+59*60000+59000,f);CHECK(same(f,"99:59:59"));
    report("Stopwatch transitions, double start, reset only paused, injected clock PASS");
    // Composition: display replaces everything, never touches the watch.
    reset_state();T=0;
    CHECK(call("stopwatch start")==0);
    T=12000;
    CHECK(call("display stopwatch,battery balanced keep")==0);
    state_is("S1 stopwatch,battery balanced green running");
    CHECK(call("display stopwatch focus_first keep")==0);
    state_is("S1 stopwatch focus_first green running");
    CHECK(sw_elapsed(&st.sw,T)==12000 && st.sw.state==SW_RUNNING);
    CHECK(call("display cpu,ram,battery balanced orange")==0);
    state_is("S1 cpu,ram,battery balanced orange running");
    CHECK(call("stopwatch show")==0);                                      // brings the watch back alone
    state_is("S1 stopwatch balanced orange running");
    CHECK(call("display stopwatch,cpu focus_first keep")==0);
    CHECK(call("stopwatch pause")==0);
    state_is("S1 stopwatch,cpu focus_first orange paused");                // already shown: kept
    ws_clear(&st.ws);
    state_is("S1 - balanced green paused");                                // home: composition gone, watch kept
    report("Composition replaced as a whole, watch shown by every action, state record PASS");
    // Records: exact canonical form only.
    roundtrip("stopwatch start");
    roundtrip("stopwatch show");
    roundtrip("display stopwatch balanced keep");
    roundtrip("display stopwatch,battery,ram focus_first white");
    static const char *const bad[]={
        "","stopwatch","stopwatch ","stopwatch start ","stopwatch  start","stopwatch START","stopwatch stop",
        "stopwatch start pause","stopwatch start,pause","Stopwatch start","timer start","display",
        "display stopwatch","display stopwatch balanced","display stopwatch balanced keep extra",
        "display stopwatch,stopwatch balanced keep","display stopwatch,battery,ram,cpu balanced keep",
        "display ,stopwatch balanced keep","display stopwatch, balanced keep","display stopwatch,,ram balanced keep",
        "display stopwatch balanced,focus_first keep","display stopwatch focus keep","display stopwatch balanced grey",
        "display disk balanced keep","display stopwatch balanced keep\n","display stopwatch balanced keep;reboot",
        "display stopwatch balanced kee","display stopwatch balanced keepx","stopwatch star","stopwatch startx",
        "VIEW RAM","AI CALL stopwatch start","stopwatch\tstart"};
    struct tool_call c;
    for(unsigned i=0;i<sizeof bad/sizeof bad[0];i++){
        if(tool_record_parse(bad[i],&c)){fail("accepted bad record");
#ifndef M10_FREESTANDING
            printf("  %s\n",bad[i]);
#endif
        }
    }
    char out[TOOL_RECORD_MAX];
    tool_init(&c,TOOL_DISPLAY);c.count=3;c.items[0]=0;c.items[1]=1;c.items[2]=2;c.layout=1;c.color=WS_PURPLE;
    int n=tool_record(&c,out);
    CHECK(n>0 && n<=TOOL_RECORD_MAX-1);
    c.items[2]=0;CHECK(tool_record(&c,out)<0);                             // duplicate item
    tool_init(&c,TOOL_STOPWATCH);CHECK(tool_record(&c,out)<0);              // missing action
    c.action=SW_ACTIONS;CHECK(tool_record(&c,out)<0);
    c.tool=TOOL_COUNT;c.action=0;CHECK(tool_record(&c,out)<0 && tool_run(&c,&st,0)!=0);
    // Longest possible record fits the documented bound with room to spare.
    tool_init(&c,TOOL_DISPLAY);c.count=3;c.items[0]=ITEM_STOPWATCH;c.items[1]=ITEM_BATTERY;c.items[2]=ITEM_RAM;
    c.layout=LAYOUT_FOCUS_FIRST;c.color=WS_PURPLE;
    CHECK(tool_record(&c,out)==(int)sizeof("AI CALL display stopwatch,battery,ram focus_first purple\n")-1);
    report("Typed call records: canonical form, extra, duplicate, unknown and malformed values rejected PASS");
    // State records for the model context.
    struct workspace w;int watch;
    CHECK(tool_state_parse("S1 stopwatch,battery focus_first orange running",&w,&watch) && w.count==2 &&
          w.items[1]==ITEM_BATTERY && w.layout==LAYOUT_FOCUS_FIRST && w.color==WS_ORANGE && watch==SW_RUNNING);
    CHECK(tool_state_parse("S1 - balanced green empty",&w,&watch) && w.count==0 && watch==SW_EMPTY);
    static const char *const badstate[]={"","S1","S1 ","S2 - balanced green empty","S1 - balanced keep empty",
        "S1 - balanced green stopped","S1 stopwatch,stopwatch balanced green empty","S1 -,ram balanced green empty",
        "S1 stopwatch balanced green empty ","S1 stopwatch  balanced green empty","S1 cpu,ram,battery,stopwatch balanced green empty",
        "S1 stopwatch balanced green running extra","S1 RAM balanced green empty"};
    for(unsigned i=0;i<sizeof badstate/sizeof badstate[0];i++)if(tool_state_parse(badstate[i],&w,&watch))fail(badstate[i]);
    struct workspace full={3,{ITEM_STOPWATCH,ITEM_BATTERY,ITEM_RAM},LAYOUT_FOCUS_FIRST,WS_PURPLE};
    char rec[WS_STATE_MAX];
    CHECK(ws_state_record(&full,SW_RUNNING,rec)>0 && tool_state_parse(rec,&w,&watch));
    report("State record for the model: names only, strict parse, longest form fits PASS");
    // Catalog: names, enums and limits the model sees are the validated ones.
    CHECK(tools[TOOL_STOPWATCH].param[0].count==5 && tools[TOOL_DISPLAY].param[0].max==3);
    CHECK(tools[TOOL_DISPLAY].param[2].count==10 && same(tools[TOOL_DISPLAY].param[2].values[9],"keep"));
    CHECK(tool_find("display",7)==TOOL_DISPLAY && tool_find("displa",6)<0 && tool_find("displayx",8)<0);
    report("Catalog values shared by schema and validation PASS");
    // Geometry: every composition, layout and watch state.
    {
        int combos=0;
        for(int n=1;n<=ITEMS_MAX;n++)for(int a=0;a<ITEM_COUNT;a++)for(int b=0;b<ITEM_COUNT;b++)for(int d=0;d<ITEM_COUNT;d++){
            int items[3]={a,b,d};
            if(!ws_valid(n,items,0,0))continue;
            if(n<3 && d)continue;
            if(n<2 && b)continue;
            for(int layout=0;layout<LAYOUT_COUNT;layout++)for(int watch=0;watch<3;watch++)for(int cells=5;cells<=7;cells+=2){
                struct workspace w;ws_clear(&w);ws_set(&w,n,items,layout,WS_GREEN);
                struct ws_geometry g;ws_geometry(&w,watch,cells,&g);
                combos++;
                CHECK(g.count==n);
                int area=0;
                for(int i=0;i<n;i++){
                    struct ws_rect *r=&g.box[i];
                    CHECK(r->y>=WS_TOP && r->y+r->h<=WS_BOTTOM && r->x>=0 && r->x+r->w<=1440);
                    CHECK(r->h>=360);                                       // every box readable
                    if(i)CHECK(g.box[i-1].y+g.box[i-1].h<=r->y);              // no overlap, top to bottom
                    int c=w.items[i]==ITEM_STOPWATCH?cells:4;
                    CHECK((c*6-1)*g.scale[i]<=r->w && 7*g.scale[i]<=r->h-WS_LABEL);
                    area+=r->h;
                }
                CHECK(area>=WS_BOTTOM-WS_TOP-2*WS_PAD-(n-1)*WS_GAP-2);
                if(layout==LAYOUT_FOCUS_FIRST && n>1)
                    for(int i=1;i<n;i++)CHECK(g.box[0].h>=g.box[i].h*3/2 && g.scale[0]>g.scale[i]);
                int has=ws_has(&w,ITEM_STOPWATCH);
                CHECK(has?g.keys>=1:g.keys==0);
                for(int k=0;k<g.keys;k++){
                    CHECK(g.key[k].h>=150 && g.key[k].w>=400);
                    int i=0;while(w.items[i]!=ITEM_STOPWATCH)i++;
                    struct ws_rect *r=&g.box[i];
                    CHECK(g.key[k].y>=r->y+WS_LABEL+7*g.scale[i] && g.key[k].y+g.key[k].h<=r->y+r->h);
                    if(k)CHECK(g.key[k-1].x+g.key[k-1].w<=g.key[k].x);
                    // Centre of each key selects exactly its action, gaps select none.
                    CHECK(ws_hit(&g,g.key[k].x+g.key[k].w/2,g.key[k].y+g.key[k].h/2)==g.key_action[k]);
                    CHECK(ws_hit(&g,g.key[k].x-1,g.key[k].y)!=g.key_action[k] || k==0);
                }
                CHECK(ws_hit(&g,720,WS_TOP+WS_PAD+8)==-1);                   // labels are no keys
                if(has){
                    int act[2],nk=ws_keys(watch,act);
                    CHECK(nk==g.keys && act[0]==(watch==SW_RUNNING?SW_PAUSE:watch==SW_PAUSED?SW_RESUME:SW_START));
                }
            }
        }
        CHECK(combos==(4+12+24)*2*3*2);
        struct workspace one;ws_clear(&one);int sw1[1]={ITEM_STOPWATCH};
        struct ws_geometry gb,gf;
        ws_set(&one,1,sw1,LAYOUT_BALANCED,WS_GREEN);ws_geometry(&one,SW_RUNNING,5,&gb);
        ws_set(&one,1,sw1,LAYOUT_FOCUS_FIRST,WS_GREEN);ws_geometry(&one,SW_RUNNING,5,&gf);
        CHECK(gf.scale[0]>gb.scale[0]);                                        // "make the clock bigger"
        struct ws_rect chip={WS_CHIP_X,WS_CHIP_Y,WS_CHIP_W,WS_CHIP_H};
        CHECK(chip.y>=WS_TOP && chip.y+chip.h<=WS_BOTTOM && chip.h>=150);
        CHECK((7*6-1)*7<=chip.w-40);                                           // "H:MM:SS" at scale 7 fits
        report("Composition geometry: inside the middle, no overlap, focus larger, keys inside and selectable PASS");
    }
    if(failures)return 1;
    report("M10 tools PASS");
    return 0;
}
