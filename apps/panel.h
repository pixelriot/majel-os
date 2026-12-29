#pragma once
// Static ARM64 program. Views go to stdout, taps arrive on stdin.
static long io(long syscall,long fd,const char *buf,long size){
    register long x0 asm("x0")=fd,x1 asm("x1")=(long)buf,x2 asm("x2")=size,x8 asm("x8")=syscall;
    asm volatile("svc 0":"+r"(x0):"r"(x1),"r"(x2),"r"(x8):"memory","cc");
    return x0;
}
#define show(s) io(64,1,s,sizeof(s)-1)
static void wait_tap(void){
    char c=0;
    do{if(io(63,0,&c,1)!=1)io(93,0,0,0);}while(c!='\n');
}
