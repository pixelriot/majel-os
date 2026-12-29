// The host of runtime.c, unchanged, with three more commands so that a running
// program can hand its values to its successor.
//   A s            one step and one picture at the absolute time s, replies like F
//   S              the values: STATE id count, one line per value, END, or
//                  NOSTATE <reason>. The program itself is never harmed by it.
//   R s id count   values for a freshly loaded program at the time s, one line per
//                  value follows. Reply RESTORED, any fault ends this host.
// Values: i name integer, n name hexfloat, b name 0|1, t name x<bytes in hex>
// Usage: host program.lua seed epoch start
#include <lauxlib.h>
#include <lualib.h>
#include <stdarg.h>
#include <stdio.h>
#include <sys/wait.h>
static lua_State *live;
static char *live_line(char *line,int n,FILE *f);
// Three seams instead of a second copy of the runtime: keep the state, read
// commands through live_line, and run a main of our own first.
#define lua_newstate(f,ud) (live=lua_newstate(f,ud))
#define fgets(s,n,f) live_line(s,n,f)
#define main plain_main
#include "runtime.c"
#undef main
#undef fgets
#undef lua_newstate

enum { FIELDS=16, NAME=24, TEXT=64, REPLY=8192 };
static struct { char name[NAME+1]; char type; int seen; } field[FIELDS];
static int fields=-1;
static char state_id[NAME+1];

static void refuse(const char *f,...){
    char why[300];va_list a;
    va_start(a,f);vsnprintf(why,sizeof why,f,a);va_end(a);
    die(why);
}
static int plain(const char *s,size_t n,const char *more){
    if(!n || n>NAME || strlen(s)!=n)return 0;
    for(;*s;s++)if(!((*s>='a' && *s<='z') || (*s>='A' && *s<='Z') || (*s>='0' && *s<='9') || strchr(more,*s)))return 0;
    return 1;
}
static int raw(lua_State *L,const char *name){lua_pushstring(L,name);return lua_rawget(L,-2);}
// Read once after loading, a program cannot change its declaration later.
static void declare(lua_State *L){
    size_t n;
    fields=0;
    lua_pushglobaltable(L);
    if(raw(L,"STATE")==LUA_TNIL){lua_pop(L,2);return;}
    if(!lua_istable(L,-1))refuse("STATE is not a table");
    if(raw(L,"id")!=LUA_TSTRING || !plain(lua_tolstring(L,-1,&n),lua_rawlen(L,-1),"-_."))refuse("STATE.id is not a short name");
    strcpy(state_id,lua_tostring(L,-1));lua_pop(L,1);
    if(raw(L,"fields")!=LUA_TTABLE)refuse("STATE.fields is not a table");
    for(lua_pushnil(L);lua_next(L,-2);lua_pop(L,1)){
        if(fields==FIELDS)refuse("STATE has more than %d fields",FIELDS);
        if(lua_type(L,-2)!=LUA_TSTRING || !plain(lua_tolstring(L,-2,&n),lua_rawlen(L,-2),"_"))refuse("STATE has a field without a short name");
        const char *t=lua_type(L,-1)==LUA_TSTRING?lua_tostring(L,-1):"";
        field[fields].type=!strcmp(t,"number")?'n':!strcmp(t,"boolean")?'b':!strcmp(t,"text")?'t':0;
        if(!field[fields].type)refuse("STATE field %s is not number, boolean or text",lua_tostring(L,-2));
        strcpy(field[fields++].name,lua_tostring(L,-2));
    }
    if(!fields)refuse("STATE declares no fields");
    lua_pop(L,3);
    if(!has(L,"save") || !has(L,"restore"))refuse("STATE needs the functions save() and restore(values)");
    lua_pop(L,2);
}
static int find(const char *name){
    for(int i=0;i<fields;i++)if(!strcmp(field[i].name,name))return i;
    return -1;
}
static void fresh(void){steps=draws=pixels=0;texts_n=0;timer(CPU_MS);}

// Runs in a forked copy: whatever save() does or breaks, the program goes on.
static void save_copy(lua_State *L,int out){
    static char reply[REPLY];size_t n,used_n=0;
    if(dup2(out,1)<0)_exit(4);
    fresh();
    if(!has(L,"save"))die("the program removed its function save()");
    if(lua_pcall(L,0,1,0))failed(L);
    if(!lua_istable(L,-1))die("save() returned no table");
    used_n=snprintf(reply,sizeof reply,"STATE %s %d\n",state_id,fields);
    int count=0;
    for(lua_pushnil(L);lua_next(L,-2);lua_pop(L,1),count++){
        int i=lua_type(L,-2)==LUA_TSTRING?find(lua_tostring(L,-2)):-1,t=lua_type(L,-1);
        if(i<0)die("save() returned a value that STATE does not declare");
        const char *name=field[i].name;char *to=reply+used_n;size_t room=sizeof reply-used_n;
        if(field[i].type=='n' && lua_isinteger(L,-1))used_n+=snprintf(to,room,"i %s %lld\n",name,(long long)lua_tointeger(L,-1));
        else if(field[i].type=='n' && t==LUA_TNUMBER){
            if(!isfinite(lua_tonumber(L,-1)))refuse("value %s is not finite",name);
            used_n+=snprintf(to,room,"n %s %a\n",name,lua_tonumber(L,-1));
        }else if(field[i].type=='b' && t==LUA_TBOOLEAN)used_n+=snprintf(to,room,"b %s %d\n",name,lua_toboolean(L,-1));
        else if(field[i].type=='t' && t==LUA_TSTRING){
            const char *s=lua_tolstring(L,-1,&n);
            if(n>TEXT)refuse("text %s is longer than %d bytes",name,TEXT);
            used_n+=snprintf(to,room,"t %s x",name);
            for(size_t k=0;k<n;k++)used_n+=snprintf(reply+used_n,sizeof reply-used_n,"%02x",(unsigned char)s[k]);
            reply[used_n++]='\n';
        }else refuse("value %s has the wrong type",name);
    }
    if(count!=fields)die("save() left out a declared value");
    memcpy(reply+used_n,"END\n",4);used_n+=4;
    _exit(write(1,reply,used_n)==(ssize_t)used_n?0:4);
}
static void save(lua_State *L){
    static char reply[REPLY+1];size_t n=0;ssize_t got;int p[2],status=0;
    if(!fields){puts("NOSTATE the program declares no STATE");fflush(stdout);return;}
    fflush(stdout);
    if(pipe(p)){puts("NOSTATE no pipe");fflush(stdout);return;}
    pid_t child=fork();
    if(!child){close(p[0]);save_copy(L,p[1]);}
    close(p[1]);
    while(child>0 && n<REPLY && (got=read(p[0],reply+n,REPLY-n))>0)n+=got;
    close(p[0]);
    if(child>0)waitpid(child,&status,0);
    reply[n]=0;
    if(child>0 && WIFEXITED(status) && !WEXITSTATUS(status) && n)fwrite(reply,1,n,stdout);
    else{
        reply[strcspn(reply,"\n")]=0;
        printf("NOSTATE %s\n",!strncmp(reply,"ERROR ",6)?reply+6:"save() ended without an answer");
    }
    fflush(stdout);
}
static void restore(lua_State *L,double at,const char *id,int count){
    char line[256],type,name[NAME+1],value[2*TEXT+2],end;
    if(!fields)refuse("the program declares no STATE");
    if(strcmp(id,state_id))refuse("STATE is %s, the running program has %s",state_id,id);
    if(count!=fields)refuse("STATE has %d fields, the running program has %d",fields,count);
    fresh();now_s=at;
    if(!has(L,"restore"))die("the program removed its function restore()");
    lua_createtable(L,0,fields);
    while(count--){
        if(!fgets(line,sizeof line,stdin) || sscanf(line,"%c %24s %129s %c",&type,name,value,&end)!=3)die("STATE line is broken");
        int i=find(name);
        if(i<0 || field[i].seen++)refuse("STATE does not declare %s",name);
        if(field[i].type!=(type=='i'?'n':type))refuse("STATE field %s has another type",name);
        if(type=='i')lua_pushinteger(L,strtoll(value,NULL,10));
        else if(type=='n')lua_pushnumber(L,strtod(value,NULL));
        else if(type=='b')lua_pushboolean(L,value[0]=='1');
        else{
            char s[TEXT];size_t n=strlen(value)/2;
            for(size_t k=0;k<n;k++){unsigned b=0;sscanf(value+1+2*k,"%2x",&b);s[k]=(char)b;}
            lua_pushlstring(L,s,n);
        }
        lua_setfield(L,-2,name);
    }
    run(L,1);timer(0);
    puts("RESTORED");fflush(stdout);
}
static char *live_line(char *line,int n,FILE *f){
    double at;char id[NAME+1];int count;
    if(fields<0)declare(live);
    while(fgets(line,n,f)){
        if(line[0]=='S')save(live);
        else if(line[0]=='R' && sscanf(line+1,"%lf %24s %d",&at,id,&count)==3 && at>=now_s && at<1e9)restore(live,at,id,count);
        else if(line[0]=='A' && sscanf(line+1,"%lf",&at)==1 && at>=now_s && at<1e9){
            // now() lands exactly on s, also after a pause without pictures.
            // Only dt is limited to a second. Exact because s is a multiple of 2^-20.
            double dt=at-now_s>1?1:at-now_s;
            now_s=at-dt;
            snprintf(line,n,"F %.17g\n",dt*1000);
            return line;
        }else return line;
    }
    return NULL;
}
int main(int argc,char **argv){
    if(argc!=5)return 2;
    now_s=atof(argv[4]);
    return plain_main(4,argv);
}
