// Host for one generated Lua program: draw, touch, time and its own values,
// nothing else. The same rules are meant for the Galaxy later, there in a
// process of its own. Usage: host program.lua seed epoch, commands on stdin:
//   D|M|U x y   finger down, moved, up       F ms   one step and one picture
//   P           the picture, 360*480*3 bytes
// Reply to F: STEP hash instructions kib draws, TEXT ... lines, END. A program
// that fails ends the host with one line ERROR <reason>.
#include <lauxlib.h>
#include <lualib.h>
#include <math.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include "../boot/glyphs.h"
static const unsigned char font[256][7]={
#include "font.inc"
 ['=']={0,0,31,0,31,0,0},['*']={0,10,4,31,4,10,0},['(']={2,4,8,8,8,4,2},[')']={8,4,2,2,2,4,8},
 ['\'']={4,4,8,0,0,0,0},['"']={10,10,0,0,0,0,0},['#']={10,31,10,10,31,10,0},['_']={0,0,0,0,0,0,31},
 [';']={0,6,6,0,6,2,4},['[']={14,8,8,8,8,8,14},[']']={14,2,2,2,2,2,14},['&']={8,20,20,8,21,18,13},
 ['|']={4,4,4,4,4,4,4},[0xd7]={0,17,10,4,10,17,0},[0xf7]={0,4,0,31,0,4,0},[0xb0]={6,9,9,6,0,0,0},
};
enum { W=360, H=480, MEMORY=4<<20, STEPS=5000000, SLICE=1000, DRAWS=5000, CPU_MS=400, SOURCE=65536 };
static uint32_t screen[W*H];
static size_t used,peak;
static long steps,draws,pixels;
static double now_s;
static time_t epoch;
static char texts[65536];
static size_t texts_n;
static void die(const char *why){
    char line[400];int n=0;
    line[n++]='E';line[n++]='R';line[n++]='R';line[n++]='O';line[n++]='R';line[n++]=' ';
    for(;*why && n<390;why++)line[n++]=*why<32?' ':*why;
    line[n++]='\n';
    fflush(stdout);
    if(write(1,line,n)){}
    _exit(3);
}
static void too_slow(int s){(void)s;die("TOO SLOW: one step used too much time");}
static void *limited(void *ud,void *p,size_t old,size_t n){
    (void)ud;
    if(!p)old=0;
    if(!n){free(p);used-=old;return NULL;}
    if(used-old+n>MEMORY)return NULL;
    void *q=realloc(p,n);
    if(q){used+=n-old;if(used>peak)peak=used;}
    return q;
}
static void count(lua_State *L,lua_Debug *d){
    (void)d;
    steps+=SLICE;
    if(steps>STEPS)luaL_error(L,"TOO SLOW: more than %d instructions in one step",STEPS);
}
static int whole(lua_State *L,int i){
    double v=luaL_checknumber(L,i);
    if(!(v>-1e6 && v<1e6))luaL_argerror(L,i,"number out of range");
    return (int)floor(v+.5);
}
static uint32_t colour(lua_State *L,int i,uint32_t none){
    static const struct { const char *name; uint32_t rgb; } names[]={
        {"black",0},{"white",0xefefef},{"gray",0x94a3b2},{"dark",0x26343d},{"amber",0xffaf63},{"orange",0xe78c42},
        {"red",0xff4242},{"green",0x76ff76},{"blue",0x4a8cff},{"cyan",0x42e7de},{"yellow",0xffe066},{"purple",0xb07cff},{"pink",0xff7ab8}};
    if(lua_isnoneornil(L,i))return none;
    const char *s=luaL_checkstring(L,i);
    for(unsigned k=0;k<sizeof names/sizeof *names;k++)if(!strcmp(s,names[k].name))return names[k].rgb;
    char *end;
    unsigned long v=s[0]=='#' && strlen(s)==7?strtoul(s+1,&end,16):0;
    if(s[0]!='#' || strlen(s)!=7 || *end)luaL_argerror(L,i,"unknown color, use a palette name or \"#rrggbb\"");
    return (uint32_t)v;
}
static void drawn(lua_State *L){if(++draws>DRAWS)luaL_error(L,"TOO MANY DRAW CALLS: more than %d in one picture",DRAWS);}
static void box(lua_State *L,int x,int y,int w,int h,uint32_t c){
    int x1=x+w,y1=y+h;
    if(x<0)x=0;
    if(y<0)y=0;
    if(x1>W)x1=W;
    if(y1>H)y1=H;
    if(x>=x1 || y>=y1)return;
    if((pixels+=(long)(x1-x)*(y1-y))>40L*W*H)luaL_error(L,"TOO MANY PIXELS in one picture");
    for(int j=y;j<y1;j++)for(int i=x;i<x1;i++)screen[j*W+i]=c;
}
static int l_clear(lua_State *L){drawn(L);box(L,0,0,W,H,colour(L,1,0));return 0;}
static int l_rect(lua_State *L){
    drawn(L);box(L,whole(L,1),whole(L,2),whole(L,3),whole(L,4),colour(L,5,0xefefef));return 0;
}
static int l_circle(lua_State *L){
    int x=whole(L,1),y=whole(L,2),r=whole(L,3);uint32_t c=colour(L,4,0xefefef);
    drawn(L);
    if(r>1000)r=1000;
    for(int j=-r;j<=r;j++){int w=(int)sqrt((double)r*r-j*j+.25*r);if(w>r)w=r;box(L,x-w,y+j,2*w+1,1,c);}
    return 0;
}
static int l_line(lua_State *L){
    double x=luaL_checknumber(L,1),y=luaL_checknumber(L,2),dx=luaL_checknumber(L,3)-x,dy=luaL_checknumber(L,4)-y;
    uint32_t c=colour(L,5,0xefefef);int w=lua_isnoneornil(L,6)?2:whole(L,6);
    drawn(L);
    double n=fmax(fabs(dx),fabs(dy));
    if(!(n<4000 && fabs(x)<1e5 && fabs(y)<1e5))luaL_error(L,"line out of range");
    if(w<1)w=1;
    if(w>60)w=60;
    for(int i=0;i<=(int)n;i++){double t=n>0?i/n:0;box(L,(int)floor(x+dx*t)-w/2,(int)floor(y+dy*t)-w/2,w,w,c);}
    return 0;
}
// One line in capitals. Letters are 5 by 7 dots, a dot is size pixels.
static void put(lua_State *L,const char *s,int x,int y,int size,uint32_t c,int align){
    const unsigned char *p=(const unsigned char*)s;
    unsigned char cell[128];int n=0,missing=0;
    while(*p && n<127){
        if(p[0]==0xc3 && (p[1]==0x97 || p[1]==0xb7)){cell[n++]=p[1]==0x97?0xd7:0xf7;p+=2;continue;}
        if(p[0]==0xc2 && p[1]==0xb0){cell[n++]=0xb0;p+=2;continue;}
        const unsigned char *was=p;
        int v=next_cell(&p);
        if(v<0){missing=1;if(p==was)p++;while((*p&0xc0)==0x80)p++;v='?';}
        if(v>='a' && v<='z')v-=32;
        cell[n++]=(unsigned char)v;
    }
    int width=n?n*6*size-size:0;
    x-=align==1?width/2:align==2?width:0;
    if(width && texts_n<sizeof texts-700){
        texts_n+=sprintf(texts+texts_n,"TEXT %d %d %d %d %d %06X %d ",x,y,width,7*size,size,c,missing);
        for(const char *q=s;*q && q<s+300;q++)texts[texts_n++]=*q<32 && *q>=0?' ':*q;
        texts[texts_n++]='\n';
    }
    for(int k=0;k<n;k++,x+=6*size){
        int g=cell[k];
        if(g==GL_AE || g==GL_OE || g==GL_UE){
            box(L,x+size,y-2*size,size,size,c);box(L,x+3*size,y-2*size,size,size,c);
            g=g==GL_AE?'A':g==GL_OE?'O':'U';
        }
        for(int j=0;j<7;j++)for(int i=0;i<5;i++)if(font[g][j]&(16>>i))box(L,x+i*size,y+j*size,size,size,c);
    }
}
static int cells(const char *s){int n=0;for(;*s;s++)n+=(*s&0xc0)!=0x80;return n;}
static int dot(lua_State *L,int i){int v=lua_isnoneornil(L,i)?2:whole(L,i);return v<1?1:v>20?20:v;}
static int l_text(lua_State *L){
    static const char *const how[]={"left","center","right",NULL};
    int x=whole(L,2),y=whole(L,3),size=dot(L,4);uint32_t c=colour(L,5,0xefefef);
    int align=luaL_checkoption(L,6,"left",how);
    luaL_checkany(L,1);drawn(L);
    put(L,luaL_tolstring(L,1,NULL),x,y,size,c,align);
    return 0;
}
static int l_textwidth(lua_State *L){
    int size=dot(L,2),n=cells(luaL_tolstring(L,1,NULL));
    lua_pushinteger(L,n?n*6*size-size:0);return 1;
}
static int l_button(lua_State *L){
    int x=whole(L,2),y=whole(L,3),w=whole(L,4),h=whole(L,5);uint32_t c=colour(L,6,0xffaf63);
    const char *s=luaL_tolstring(L,1,NULL);
    int n=cells(s),size=n?(w-12)/(n*6):1;
    drawn(L);
    if(size>(h-8)/7)size=(h-8)/7;
    if(size>4)size=4;
    if(size<1)size=1;
    box(L,x,y,w,h,c);
    int light=((c>>16&255)*3+(c>>8&255)*6+(c&255))/10;
    put(L,s,x+w/2,y+(h-7*size)/2,size,light>110?0:0xefefef,1);
    return 0;
}
static int l_inside(lua_State *L){
    double v[6];
    for(int i=0;i<6;i++)v[i]=luaL_checknumber(L,i+1);
    lua_pushboolean(L,v[0]>=v[2] && v[0]<v[2]+v[4] && v[1]>=v[3] && v[1]<v[3]+v[5]);return 1;
}
static int l_now(lua_State *L){lua_pushnumber(L,now_s);return 1;}
static int l_clock(lua_State *L){
    time_t t=epoch+(time_t)now_s;struct tm *m=gmtime(&t);
    const struct { const char *name; int v; } f[]={{"year",m->tm_year+1900},{"month",m->tm_mon+1},{"day",m->tm_mday},
        {"hour",m->tm_hour},{"min",m->tm_min},{"sec",m->tm_sec},{"weekday",m->tm_wday?m->tm_wday:7}};
    lua_createtable(L,0,7);
    for(int i=0;i<7;i++){lua_pushinteger(L,f[i].v);lua_setfield(L,-2,f[i].name);}
    return 1;
}
// string.format with %d and a value like 3.7 is an error in Lua 5.4, the most
// likely slip in a clock or a score. Here it is rounded down instead.
static int l_format(lua_State *L){
    int n=lua_gettop(L),arg=1;
    const char *f=luaL_checkstring(L,1);
    for(;*f;f++){
        if(*f!='%')continue;
        if(*++f=='%')continue;
        while(*f && strchr("-+ #0123456789.",*f))f++;
        if(!*f)break;
        if(++arg<=n && strchr("dixXoc",*f) && lua_isnumber(L,arg)){
            double v=lua_tonumber(L,arg);
            if(!lua_tointegerx(L,arg,NULL) && fabs(v)<9e15){lua_pushinteger(L,(lua_Integer)floor(v));lua_replace(L,arg);}
        }
    }
    lua_pushvalue(L,lua_upvalueindex(1));lua_insert(L,1);
    lua_call(L,n,1);
    return 1;
}
static int l_nothing(lua_State *L){(void)L;return 0;}
static void timer(int ms){struct itimerval t={{0,0},{ms/1000,ms%1000*1000}};setitimer(ITIMER_VIRTUAL,&t,NULL);}
static void failed(lua_State *L){
    const char *s=lua_tostring(L,-1);
    die(s?s:"error without a message");
}
static int has(lua_State *L,const char *name){
    if(lua_getglobal(L,name)==LUA_TFUNCTION)return 1;
    lua_pop(L,1);return 0;
}
static void run(lua_State *L,int args){if(lua_pcall(L,args,0,0))failed(L);}
int main(int argc,char **argv){
    static char source[SOURCE+1];
    if(argc!=4)return 2;
    FILE *f=fopen(argv[1],"rb");
    size_t size=f?fread(source,1,sizeof source,f):0;
    if(!f)return 2;
    fclose(f);
    if(size>SOURCE)die("PROGRAM TOO LONG");
    epoch=atoll(argv[3]);
    struct rlimit core={0,0},cpu={600,600};
    setrlimit(RLIMIT_CORE,&core);setrlimit(RLIMIT_CPU,&cpu);
    signal(SIGVTALRM,too_slow);
    lua_State *L=lua_newstate(limited,NULL);
    if(!L)return 2;
    static const luaL_Reg libs[]={{"_G",luaopen_base},{"math",luaopen_math},{"string",luaopen_string},{"table",luaopen_table},{"utf8",luaopen_utf8},{NULL,NULL}};
    for(const luaL_Reg *l=libs;l->name;l++){luaL_requiref(L,l->name,l->func,1);lua_pop(L,1);}
    // No code from text, no files, no way to catch the limits, no byte code.
    static const char *const gone[]={"dofile","loadfile","load","pcall","xpcall","collectgarbage","warn"};
    for(unsigned i=0;i<sizeof gone/sizeof *gone;i++){lua_pushnil(L);lua_setglobal(L,gone[i]);}
    lua_getglobal(L,"string");lua_pushnil(L);lua_setfield(L,-2,"dump");
    lua_getfield(L,-1,"format");lua_pushcclosure(L,l_format,1);lua_setfield(L,-2,"format");lua_pop(L,1);
    lua_getglobal(L,"math");lua_getfield(L,-1,"randomseed");lua_pushinteger(L,atoll(argv[2]));lua_call(L,1,0);
    lua_pushcfunction(L,l_nothing);lua_setfield(L,-2,"randomseed");lua_pop(L,1);
    static const luaL_Reg api[]={{"clear",l_clear},{"rect",l_rect},{"circle",l_circle},{"line",l_line},{"text",l_text},
        {"textwidth",l_textwidth},{"button",l_button},{"inside",l_inside},{"now",l_now},{"clock",l_clock},{"print",l_nothing},{NULL,NULL}};
    for(const luaL_Reg *a=api;a->name;a++){lua_pushcfunction(L,a->func);lua_setglobal(L,a->name);}
    lua_pushinteger(L,W);lua_setglobal(L,"W");lua_pushinteger(L,H);lua_setglobal(L,"H");
    lua_sethook(L,count,LUA_MASKCOUNT,SLICE);
    timer(CPU_MS);
    if(luaL_loadbufferx(L,source,size,"=program","t"))failed(L);
    run(L,0);
    timer(0);
    if(!has(L,"draw"))die("the program defines no function draw()");
    lua_pop(L,1);
    puts("READY");fflush(stdout);
    char line[80];
    static struct { char kind; double x,y; } queue[64];int queued=0;
    while(fgets(line,sizeof line,stdin)){
        double a=0,b=0;
        if(strchr("DMU",line[0]) && sscanf(line+1,"%lf %lf",&a,&b)==2){
            if(queued<64){queue[queued].kind=line[0];queue[queued].x=a;queue[queued++].y=b;}
        }else if(line[0]=='F' && sscanf(line+1,"%lf",&a)==1 && a>=0 && a<=1000){
            steps=draws=pixels=0;texts_n=0;
            timer(CPU_MS);
            now_s+=a/1000;
            for(int i=0;i<queued;i++)if(has(L,"touch")){
                lua_pushstring(L,queue[i].kind=='D'?"down":queue[i].kind=='M'?"move":"up");
                lua_pushnumber(L,queue[i].x);lua_pushnumber(L,queue[i].y);run(L,3);
            }
            queued=0;
            if(has(L,"update")){lua_pushnumber(L,a/1000);run(L,1);}
            if(has(L,"draw"))run(L,0);else die("the program removed its function draw()");
            timer(0);
            uint64_t h=1469598103934665603u;
            for(int i=0;i<W*H;i++)h=(h^screen[i])*1099511628211u;
            printf("STEP %016llx %ld %zu %ld\n",(unsigned long long)h,steps,peak>>10,draws);
            fwrite(texts,1,texts_n,stdout);
            puts("END");fflush(stdout);
        }else if(line[0]=='P'){
            static unsigned char out[W*H*3];
            for(int i=0;i<W*H;i++){out[3*i]=screen[i]>>16;out[3*i+1]=screen[i]>>8;out[3*i+2]=screen[i];}
            fwrite(out,1,sizeof out,stdout);fflush(stdout);
        }else return 2;
    }
    return 0;
}
