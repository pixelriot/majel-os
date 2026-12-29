// Live picture of the display on the computer, for showing MAJEL to others.
// Started by a signed USB command (L). A process of its own reads the memory of
// the display and sends only what changed, so touch, sound and programs do not
// wait for it. It has no other files, no rights and no way to the network.
// The service passes its packets on to USB between other work and is the only
// writer there. LIVE in the header says so as long as it runs. It ends without
// a sign of life (~) from the computer for LIVE_KEEP, on "." and with the cable.
// Dark or locked, nothing is read: the computer gets one D.
//
// On the line, between ordinary text lines: 0x01, flags, length (16 bit, little
// endian), data. Flag 1: last packet of a message. A message is D, K (nothing
// new, at least every LIVE_SIGN, so the computer notices an end), or F, number
// of areas (16), of runs (32), areas (x, y, width, height, 16 bit each), runs
// (length 16 bit, red, green, blue). An area holds one row, shown height times.
#include "mirror.h"
#include <grp.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/syscall.h>
enum { LIVE_PACK=8192, LIVE_KEEP=3000, LIVE_FRAME=20, LIVE_SIGN=500, LIVE_UID=65530, LIVE_PASS=65536, LIVE_RUNS=SHOT_W*SHOT_H };
static struct mirror *live;
static pid_t live_pid;
static int live_fd=-1;
static long live_seen;
static unsigned char live_out[4+LIVE_PACK];
static int live_n,live_at;
static int live_stuck;                  // USB took nothing for a while: wait no more, end it

// ---- in the process of its own
static int live_send(int fd,const unsigned char *data,size_t size){
    unsigned char packet[4+LIVE_PACK];
    while(size){
        size_t n=size<LIVE_PACK?size:LIVE_PACK;
        packet[0]=1;packet[1]=n==size;packet[2]=n&255;packet[3]=n>>8;
        memcpy(packet+4,data,n);
        ssize_t sent;
        while((sent=send(fd,packet,4+n,MSG_NOSIGNAL))<0 && errno==EINTR){}
        if(sent!=(ssize_t)(4+n))return 0;
        data+=n;size-=n;
    }
    return 1;
}
static void live_pause(int ms){struct timespec t={0,ms*1000000L};nanosleep(&t,NULL);}
static size_t live_put(unsigned char *at,unsigned value,int bytes){
    for(int i=0;i<bytes;i++)at[i]=value>>(8*i);
    return bytes;
}
static unsigned char *live_run(unsigned char *at,unsigned count,unsigned color){
    at+=live_put(at,count,2);
    color=lab_shot_color(color);
    *at++=color>>16;*at++=color>>8;*at++=color;
    return at;
}
// Sixteen bytes at a time: memcmp() of musl takes 90 ms for a picture.
static int live_differ(const unsigned *a,const unsigned *b){
    const unsigned long long *p=(const void*)a,*q=(const void*)b;
    for(int i=0;i<SHOT_W/2;i+=8)
        if((p[i]^q[i])|(p[i+1]^q[i+1])|(p[i+2]^q[i+2])|(p[i+3]^q[i+3])|(p[i+4]^q[i+4])|(p[i+5]^q[i+5])|(p[i+6]^q[i+6])|(p[i+7]^q[i+7]))return 1;
    return 0;
}
// The small cores read the display three times as fast as the large ones, which
// are faster at everything else.
static void live_cores(int large){
#if defined __aarch64__ && !defined LAB_TEST
    unsigned long set=large?0xf0:0x0f;
    syscall(SYS_sched_setaffinity,0,sizeof set,&set);           // refused: only slower
#else
    (void)large;
#endif
}
// The rows from..to of a program's picture, over what is left and right of it:
// in the rows a..b that was just read into new, elsewhere it is in old.
static void live_app(const unsigned *old,unsigned *new,int from,int to,int scale,int a,int b){
    int left=live->app_x,top=live->app_y;
    if(scale<1 || left+MIRROR_APP_W*scale>SHOT_W || from<top || to>top+MIRROR_APP_H*scale)return;
    for(int y=from;y<to;y++){
        unsigned *row=new+(size_t)y*SHOT_W;
        if(y<a || y>=b)memcpy(row,old+(size_t)y*SHOT_W,SHOT_W*4);
        const unsigned *p=live->app[(y-top)/scale];
        for(int x=0,at=left;x<MIRROR_APP_W;x++)for(int k=0;k<scale;k++)row[at++]=p[x];
    }
}
// What is different between two pictures in the rows from..to. Afterwards old
// is the new picture there. 0: nothing.
static size_t live_encode(unsigned *old,const unsigned *new,int from,int to,unsigned char *out){
    static unsigned short area[SHOT_H][4];
    unsigned areas=0,runs=0,run=0,color=0;
    enum { HEAD=7 };
    // The areas come first on the line: runs start behind the largest number of them.
    unsigned char *base=out+HEAD+sizeof area,*at=base;
    for(int y=from;y<to;){
        const unsigned *row=new+(size_t)y*SHOT_W;
        int next=y,left=SHOT_W,right=-1;
        do{
            const unsigned *a=old+(size_t)next*SHOT_W;
            if(live_differ(a,row)){
                int l=0,r=SHOT_W-1;
                while(a[l]==row[l])l++;
                while(a[r]==row[r])r--;
                if(l<left)left=l;
                if(r>right)right=r;
            }
        }while(++next<to && !live_differ(new+(size_t)next*SHOT_W,row));
        if(right>=0){
            unsigned short *p=area[areas++];
            p[0]=left;p[1]=y;p[2]=right-left+1;p[3]=next-y;
            for(int x=left;x<=right;x++){
                if(run && row[x]==color && run<65535){run++;continue;}
                if(run){at=live_run(at,run,color);runs++;}
                run=1;color=row[x];
            }
            for(int i=y;i<next;i++)memcpy(old+(size_t)i*SHOT_W+left,row+left,(size_t)(right-left+1)*4);
        }
        y=next;
    }
    if(!areas)return 0;
    at=live_run(at,run,color);runs++;
    unsigned char *p=out;
    *p++='F';p+=live_put(p,areas,2);p+=live_put(p,runs,4);
    for(unsigned i=0;i<areas;i++)for(int k=0;k<4;k++)p+=live_put(p,area[i][k],2);
    memmove(p,base,at-base);
    return p-out+(at-base);
}
static void live_main(int fd){
    size_t frame=SHOT_BYTES,most=7+SHOT_H*8+(size_t)LIVE_RUNS*5;
    unsigned char *all=mmap(NULL,2*frame+most,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    if(all==MAP_FAILED)return;
    unsigned *old=(unsigned*)all,*new=(unsigned*)(all+frame);
    unsigned char *out=all+2*frame;
    unsigned sent=0;
    int fresh=1,dark=0,torn=0;
    long sign=now();
    for(;;){
        if(now()-sign>=LIVE_SIGN){
            if(!live_send(fd,(const unsigned char*)"K",1))return;
            sign=now();
        }
        if(MIRROR_GET(live->dark)){
            // What was read before does not stay here either.
            if(!dark){memset(all,0,2*frame+most);memset(live->app,0,sizeof live->app);if(!live_send(fd,(const unsigned char*)"D",1))return;}
            dark=fresh=1;
            char any;
            if(!recv(fd,&any,1,MSG_DONTWAIT))return;            // the service is gone
            live_pause(50);
            continue;
        }
        dark=0;
        unsigned whole=MIRROR_GET(live->whole),seq=MIRROR_GET(live->seq);    // in this order
        if((!fresh && seq==sent) || ((seq&1) && torn<50)){
            if(seq&1)torn++;
            char any;
            if(!recv(fd,&any,1,MSG_DONTWAIT))return;
            live_pause(4);
            continue;
        }
        long begun=now();
        int from=0,to=SHOT_H,first=SHOT_H,last=0,scale=0;     // of the display, of a program
        seq&=~1u;
        if(!fresh && seq-sent<=2*(MIRROR_ROWS-2)){
            from=SHOT_H;to=0;
            for(unsigned s=sent+2;s!=seq+2;s+=2){
                int a=live->rows[s/2%MIRROR_ROWS].from,b=live->rows[s/2%MIRROR_ROWS].to,k=live->rows[s/2%MIRROR_ROWS].scale;
                if(k){
                    if(a<first)first=a;
                    if(b>last)last=b;
                    scale=k;
                    continue;
                }
                if(a<from)from=a;
                if(b>to)to=b;
                // Drawn over the program's picture: that one is on the display.
                if(a<last && b>first){
                    if(first<from)from=first;
                    if(last>to)to=last;
                    first=SHOT_H;last=scale=0;
                }
            }
            // Overwritten by newer ones meanwhile: read everything.
            if(to>SHOT_H || last>SHOT_H || (from>=to && first>=last) || MIRROR_GET(live->seq)-sent>2*(MIRROR_ROWS-2)){from=0;to=SHOT_H;first=SHOT_H;last=0;}
        }
        if(from<to){
            live_cores(0);
            lab_shot_rows(new+(size_t)from*SHOT_W,from,to);
            live_cores(1);
        }
        if(first<last){
            live_app(old,new,first,last,scale,from,to);
            if(first<to && last>from){                          // one range then
                if(first<from)from=first;
                if(last>to)to=last;
                first=SHOT_H;last=0;
            }
        }
        // Drawn from scratch meanwhile: half of it may be black. Read again, but
        // not for ever. A program that changes a part is put right by its next picture.
        if(MIRROR_GET(live->dark))continue;
        if(MIRROR_GET(live->whole)!=whole && torn<50){torn+=5;continue;}
        torn=0;
        size_t n=from<to?live_encode(old,new,from,to,out):0;
        if(n && !live_send(fd,out,n))return;
        n=first<last?live_encode(old,new,first,last,out):0;
        if(n && !live_send(fd,out,n))return;
        sent=seq;fresh=0;
        long left=LIVE_FRAME-(now()-begun);
        live_pause(left<2?2:left>LIVE_FRAME?LIVE_FRAME:left);
    }
}

// ---- in the service
static void live_end(const char *why){
    if(live_fd<0)return;
    close(live_fd);live_fd=-1;
    if(live_pid>0){
        kill(live_pid,SIGKILL);
        while(waitpid(live_pid,NULL,0)<0 && errno==EINTR){}
    }
    live_pid=0;
    lab_mirror(NULL);
    OPENSSL_cleanse(live->app,sizeof live->app);
    lab_live(0);
    // The computer counts bytes: a packet that was begun is completed.
    if(!live_stuck && live_at && live_at<live_n)shot_send((const char*)live_out+live_at,live_n-live_at,now()+200);
    OPENSSL_cleanse(live_out,sizeof live_out);
    live_n=live_at=0;
    if(why)reply(why);
}
// Before any other output: only between two packets.
static void live_whole(void){
    if(live_fd<0 || live_stuck || !live_at || live_at>=live_n)return;
    int at=live_at,n=live_n;
    live_at=live_n=0;
    if(!shot_send((const char*)live_out+at,n-at,now()+200))live_stuck=1;
}
// 1: sent. While the picture runs the line is often full, so wait for room.
static int live_reply(const char *s){
    if(live_fd<0)return 0;
    live_whole();
    if(live_stuck)return 0;
    if(!shot_send(s,strlen(s),now()+200))live_stuck=1;
    return 1;
}
static void live_job(const unsigned char *data,size_t size){
    if(size!=1 || data[0]!='1' || boot_on || power_closing){reply("LAB ERROR\n");return;}
    live_end(NULL);
    if(!live){
        void *p=mmap(NULL,sizeof *live,PROT_READ|PROT_WRITE,MAP_SHARED|MAP_ANONYMOUS,-1,0);
        if(p==MAP_FAILED){reply("LAB ERROR\n");return;}
        live=p;
    }
    int pair[2];
    if(socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,pair)){reply("LAB ERROR\n");return;}
    MIRROR_SET(live->seq,(live->seq|1)+1);
    MIRROR_SET(live->dark,screen_off || locked);
    pid_t parent=getpid(),pid=fork();
    if(!pid){
        if(dup2(pair[1],0)<0)_exit(1);
        for(int fd=1;fd<1024;fd++)close(fd);
        setpriority(PRIO_PROCESS,0,5);
        if(!geteuid() && (setgroups(0,NULL) || setgid(LIVE_UID) || setuid(LIVE_UID)))_exit(1);
        prctl(PR_SET_PDEATHSIG,SIGKILL);                 // setuid would clear it
        if(getppid()!=parent)_exit(1);
        prctl(PR_SET_NO_NEW_PRIVS,1,0,0,0);
        prctl(PR_SET_DUMPABLE,0,0,0,0);
        struct rlimit none={0,0};
#ifndef LAB_TEST                        // there a file stands for the display
        setrlimit(RLIMIT_NOFILE,&none);
#endif
        setrlimit(RLIMIT_CORE,&none);
        live_main(0);
        _exit(0);
    }
    close(pair[1]);
    if(pid<0){close(pair[0]);reply("LAB ERROR\n");return;}
    live_pid=pid;live_fd=pair[0];live_seen=now();
    live_n=live_at=live_stuck=0;
    reply("LAB LIVE 1440 2560\n");
    lab_mirror(live);
    lab_live(1);
}
static void live_step(void){
    if(live_fd<0)return;
#if defined LAB_TEST && !defined LAB_RENDER
    static long picture;
    struct stat st;
    if(mirror_test && !stat("picture",&st) && st.st_mtim.tv_nsec!=picture){picture=st.st_mtim.tv_nsec;mirror_end(live,0,SHOT_H);}
#endif
    MIRROR_SET(live->dark,screen_off || locked);
    if(usb<0 || live_stuck || now()-live_seen>LIVE_KEEP)live_end("LAB LIVE OFF\n");
}
// Packets of the process to USB, as much as it takes right now.
static void live_pump(void){
    for(int sent=0;live_fd>=0 && usb>=0 && sent<LIVE_PASS;){
        if(live_at>=live_n){
            ssize_t n=recv(live_fd,live_out,sizeof live_out,MSG_DONTWAIT);
            if(n<0 && (errno==EAGAIN || errno==EINTR))return;
            if(n<=4){live_end("LAB LIVE OFF\n");return;}
            live_n=n;live_at=0;
        }
        ssize_t n=write(usb,live_out+live_at,live_n-live_at);
        if(n<=0)return;
        live_at+=n;sent+=n;
    }
}
