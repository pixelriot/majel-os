// Separate executable, sharing the device's framebuffer and panel definitions.
#define WIFI_RENDERER
#define _start unused_boot
#include "init.c"
#undef _start

int show_screen(char *frame,int size){
    if(size<12 || size>2048 || frame[size-1]!='\n')return 0;
    int start=0;
    for(int i=0;i<size;i++){
        if(frame[i]!='\n'){
            if(frame[i]<32 || frame[i]>126)return 0;
            continue;
        }
        if(i==start || i-start>271)return 0;
        frame[i]=0;
        char *row=frame+start;
        if(!start){
            if(!equal(row,"CLEAR"))return 0;
            command("CLEAR");
        }else if(i==size-1){
            if(!equal(row,"SHOW") || !draft->title[0] || !draft->used)return 0;
            command("SHOW");
        }else if(!(prefix(row,"TITLE ") || prefix(row,"COLOR ") || prefix(row,"TEXT ") ||
                   prefix(row,"BAR ") || prefix(row,"GRAPH ")) || !add_row(row))return 0;
        start=i+1;
    }
    if(!remote)return 0;
#ifdef SCREEN_FIXTURE
    static u32 screen[1440*2560];
    mem=(unsigned char*)screen;stride=5760;var[8]=16;var[11]=8;
    render(10,10,0);
    return screen[156*1440+120]==accent;
#else
    static int fb;
    if(!fb)fb=display();
    if(!fb || var[0]!=1440 || var[1]!=2560 || var[6]!=32 || stride!=5760)return 0;
    sample();
    render(10,10,0);
    return sys(29,fb-1,0x4606,var)>=0;
#endif
}

static int new_press(struct event e){
    return e.type==1 && e.code==330 && e.value==1;
}

// Only forward a fresh BTN_TOUCH down edge. No positions or other keys.
int wait_for_tap(void){
#ifdef SCREEN_FIXTURE
    return !new_press((struct event){.type=1,.code=330,.value=0}) &&
           !new_press((struct event){.type=1,.code=115,.value=1}) &&
           new_press((struct event){.type=1,.code=330,.value=1});
#else
    if(touch_fd<0)discover(0);
    if(touch_fd<0)return -1;
    long end=millis()+12000;
    while(millis()<end){
        struct event batch[64];
        long n=sys(63,touch_fd,batch,sizeof batch);
        if(n<0 && n!=-11 && n!=-4)return -1;
        for(int i=0;i<n/(long)sizeof(*batch);i++)
            if(new_press(batch[i]))return 1;
        long ts[]={0,15000000};
        sys(101,ts,0,0);
    }
    return 0;
#endif
}
