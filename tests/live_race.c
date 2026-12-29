// The reader of the live picture against a renderer that clears the display and
// then draws, as the real one does. Packets go to standard output, live_view.py
// decodes them. Whole pictures have one colour; a program changes one part.
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
enum { SHOT_W=1440, SHOT_H=2560, SHOT_BYTES=SHOT_W*SHOT_H*4 };
static unsigned *display;
static int usb=-1,boot_on,power_closing,screen_off,locked;
struct mirror;
static struct mirror *mirror_test;
static void lab_shot_rows(unsigned *to,int a,int b){memcpy(to,display+a*SHOT_W,(b-a)*SHOT_W*4L);}
static void lab_mirror(struct mirror *m){mirror_test=m;}
static void lab_live(int on){(void)on;}
static void reply(const char *s){(void)s;}
static long now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec*1000+t.tv_nsec/1000000;}
static int shot_send(const char *s,int n,long limit){(void)limit;return write(usb,s,n)==n;}
static void OPENSSL_cleanse(void *p,size_t n){memset(p,0,n);}
static unsigned lab_shot_color(unsigned v){return v;}
#include "../boot/lab_live.h"
// A program's picture at three times its size, handed over beside the display.
static unsigned shown[480][360];
static void program(int from,int to,unsigned seed){
    for(int y=from;y<to;y++)for(int x=0;x<360;x++)shown[y][x]=(x/9+y/7+seed)%5*0x203040+seed%7;
    for(int y=from*3;y<to*3;y++)for(int x=0;x<1080;x++)((volatile unsigned*)display)[(300+y)*SHOT_W+180+x]=shown[y/3][x/3];
    memcpy(live->app,shown,sizeof shown);                // as lab_app_view() does
    live->app_x=180;live->app_y=300;
    mirror_part(live,300+from*3,300+to*3,3);
}
static void fill(int from,int to,unsigned color){
    if(to-from==2560)for(int y=0;y<480;y++)for(int x=0;x<360;x++)shown[y][x]=color;
    for(int i=from*SHOT_W;i<to*SHOT_W;i++)((volatile unsigned*)display)[i]=color;}
int main(void){
    (void)live_pump;(void)live_step;(void)live_job;(void)live_reply;
    display=mmap(NULL,SHOT_BYTES,PROT_READ|PROT_WRITE,MAP_SHARED|MAP_ANONYMOUS,-1,0);
    live=mmap(NULL,sizeof *live,PROT_READ|PROT_WRITE,MAP_SHARED|MAP_ANONYMOUS,-1,0);
    int pair[2];
    if(socketpair(AF_UNIX,SOCK_SEQPACKET,0,pair))return 1;
    pid_t reader=fork();
    if(!reader){close(pair[0]);live_main(pair[1]);_exit(0);}
    close(pair[1]);
    pid_t draw=fork();
    if(!draw){
        long end=now()+(getenv("PARTS")?300:8000);
        for(unsigned i=1;now()<end;i++){
            mirror_begin(live);fill(0,2560,0);fill(0,2560,0x010101*(i%200+20));mirror_end(live,0,2560);
            for(int k=0;k<6;k++){usleep(9000);fill(2000,2100,0x010101*(i%200+20)+k+1);mirror_end(live,2000,2100);program(k*40,k*40+200,i+k);}
            usleep(20000);
        }
        mirror_begin(live);fill(0,2560,0);fill(0,2560,0x123456);mirror_end(live,0,2560);
        // Program under a new page, footer beside it, program over that page.
        program(0,10,3);program(400,410,4);usleep(60000);
        if(getenv("PARTS")){int g=open("build/live-test/final",O_WRONLY|O_CREAT|O_TRUNC,0600);if(write(g,display,SHOT_BYTES)!=SHOT_BYTES)_exit(1);usleep(500000);_exit(0);}
        program(0,480,5);usleep(30000);
        program(10,300,8);fill(900,1000,0x778899);mirror_end(live,900,1000);usleep(60000);
        fill(2300,2400,0x99);mirror_end(live,2300,2400);program(200,470,11);fill(250,310,0x55);mirror_end(live,250,310);program(0,20,12);
        int f=open("build/live-test/final",O_WRONLY|O_CREAT|O_TRUNC,0600);
        if(write(f,display,SHOT_BYTES)!=SHOT_BYTES)_exit(1);
        usleep(500000);
        _exit(0);
    }
    unsigned char packet[4+LIVE_PACK];
    for(;;){
        struct pollfd p={pair[0],POLLIN,0};
        if(poll(&p,1,200)==0){if(waitpid(draw,NULL,WNOHANG)==draw)break;continue;}
        ssize_t n=recv(pair[0],packet,sizeof packet,0);
        if(n<=0 || fwrite(packet,1,n,stdout)!=(size_t)n)break;
    }
    kill(reader,SIGKILL);
    return 0;
}
