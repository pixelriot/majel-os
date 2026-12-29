// live.c for the Galaxy. Same runtime, same protocol, two
// differences that its sandbox needs:
//   1. With "-" as program the source comes first on stdin, as the line
//      "L <bytes>" and then exactly that many bytes. No file has to be opened.
//   2. The copy that runs save() dies with this process and has its own small
//      limit of processor time, so that none is ever left behind.
// Usage: engine -|program.lua seed epoch start
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
static FILE *program_open(const char *path,const char *mode);
static pid_t copy_process(void);
// Two seams, everything else is the unchanged source of live.c.
#define fopen(path,mode) program_open(path,mode)
#define fork() copy_process()
#include "live.c"
#undef fork
#undef fopen

static FILE *program_open(const char *path,const char *mode){
    static char text[SOURCE+1];
    char line[32],end;long n=-1;
    if(strcmp(path,"-"))return fopen(path,mode);
    if(!fgets(line,sizeof line,stdin) || sscanf(line,"L %ld%c",&n,&end)!=2 || end!='\n' || n<0)die("PROGRAM is broken");
    if(!n)die("PROGRAM is empty");
    if(n>SOURCE)die("PROGRAM TOO LONG");
    if(fread(text,1,n,stdin)!=(size_t)n)die("PROGRAM is broken");
    return fmemopen(text,n,"rb");
}
static pid_t copy_process(void){
    pid_t host=getpid(),pid=fork();
    if(pid)return pid;
    struct rlimit cpu={1,2};
    if(prctl(PR_SET_PDEATHSIG,SIGKILL,0,0,0) || getppid()!=host || setrlimit(RLIMIT_CPU,&cpu))_exit(4);
    return 0;
}
