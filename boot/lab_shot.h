// Screenshot over the signed USB line. S copies the picture that is on the display
// right now, R<row> sends it from that row on, about 32 KiB per request, so touch and
// audio are never kept waiting for the whole picture. The copy lives in memory only
// until the last row is sent, or 15 s without a request. Every copy is announced.
// 2.40: so there is none while the display is off, and switching it off ends one.
//   LAB SHOT D <run length, colour>...   up to 32 runs of 6+6 hex digits
//   LAB SHOT R <n>                       the row above n more times
enum { SHOT_W=1440, SHOT_H=2560, SHOT_BYTES=SHOT_W*SHOT_H*4, SHOT_PART=32768, SHOT_KEEP=15000 };
static unsigned *shot_copy;
static long shot_at;
static void shot_drop(void){
    if(!shot_copy)return;
    OPENSSL_cleanse(shot_copy,SHOT_BYTES);
    free(shot_copy);
    shot_copy=NULL;
}
static int shot_send(const char *s,int n,long limit){
    if(usb<0)return 0;
    while(n>0){
        ssize_t sent=write(usb,s,n);
        if(sent>0){s+=sent;n-=sent;continue;}
        if(sent<0 && errno!=EAGAIN && errno!=EINTR)return 0;
        if(now()>=limit)return 0;
        struct pollfd p={usb,POLLOUT,0};
        poll(&p,1,20);
    }
    return 1;
}
static void live_whole(void);
static void shot_rows(int row){
    char line[11+32*12+2];
    long limit=now()+1000;
    int sent=0;
    live_whole();
    while(row<SHOT_H && sent<SHOT_PART){
        const unsigned *p=shot_copy+(size_t)row*SHOT_W;
        int n=0,same=0;
        for(int x=0;x<SHOT_W;){
            int start=x++;
            while(x<SHOT_W && p[x]==p[start])x++;
            if(!n)n=sprintf(line,"LAB SHOT D ");
            n+=sprintf(line+n,"%06X%06X",x-start,p[start]&0xffffff);
            if(n<11+32*12 && x<SHOT_W)continue;
            line[n++]='\n';
            if(!shot_send(line,n,limit)){shot_drop();return;}
            sent+=n;n=0;
        }
        while(++row<SHOT_H && !memcmp(p,shot_copy+(size_t)row*SHOT_W,SHOT_W*4))same++;
        if(!same)continue;
        n=sprintf(line,"LAB SHOT R %d\n",same);
        if(!shot_send(line,n,limit)){shot_drop();return;}
        sent+=n;
    }
    int n=row<SHOT_H?sprintf(line,"LAB SHOT NEXT %d\n",row):sprintf(line,"LAB SHOT END\n");
    if(!shot_send(line,n,limit) || row>=SHOT_H)shot_drop();
}
static void shot_job(const unsigned char *data,size_t size){
    if(screen_off){reply("LAB ERROR\n");return;}
    char text[8]={0};
    if(size && size<sizeof text)memcpy(text,data,size);
    if(text[0]=='S' && size==1){
        if(!shot_copy)shot_copy=malloc(SHOT_BYTES);
        if(!shot_copy){reply("LAB ERROR\n");return;}
        lab_shot(shot_copy);
        shot_at=now();
        reply("LAB SHOT 1440 2560\n");
        lab_note("SCREENSHOT VIA USB");
        return;
    }
    int row=text[0]=='R'?atoi(text+1):-1;
    if(!shot_copy || row<0 || row>=SHOT_H){reply("LAB ERROR\n");return;}
    shot_at=now();
    shot_rows(row);
}
static void shot_step(void){if(shot_copy && now()-shot_at>SHOT_KEEP)shot_drop();}
