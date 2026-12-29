// Fixed 1440x2560 canvas, 32-bit pixels.
enum { ink=0xffeeeeee, green=0xff76ff76, mid=0xff999999, dim=0xff303030, black=0xff000000 };
static u32 accent=green;
// Observed S7 panel order is opposite to the reported red/blue fields.
// Converting between RGB and the physical layout is its own inverse.
static int swap_rb;
static u32 exchange_rb(u32 rgb){
    return (rgb&255)<<16|(rgb&0xff00)|((rgb>>16)&255);
}
static u32 physical_rgb(u32 value){
    if(var[8]==16 && var[11]==8 && var[14]==0)return exchange_rb(value);
    return value&0xffffff;
}
static u32 pixel(u32 rgb){
    return 0xff000000|physical_rgb(swap_rb?exchange_rb(rgb):rgb);
}
#include "glyphs.h"
static const unsigned char font[256][7]={
 [GL_SHARP_S]={14,17,17,22,17,17,22},
 ['A']={14,17,17,31,17,17,17},['B']={30,17,17,30,17,17,30},
 ['C']={15,16,16,16,16,16,15},['D']={30,17,17,17,17,17,30},
 ['E']={31,16,16,30,16,16,31},['F']={31,16,16,30,16,16,16},
 ['G']={15,16,16,23,17,17,15},['H']={17,17,17,31,17,17,17},
 ['I']={31,4,4,4,4,4,31},['J']={7,2,2,2,2,18,12},
 ['K']={17,18,20,24,20,18,17},['L']={16,16,16,16,16,16,31},
 ['M']={17,27,21,21,17,17,17},['N']={17,25,25,21,19,19,17},
 ['O']={14,17,17,17,17,17,14},['P']={30,17,17,30,16,16,16},
 ['Q']={14,17,17,17,21,18,13},['R']={30,17,17,30,20,18,17},
 ['S']={15,16,16,14,1,1,30},['T']={31,4,4,4,4,4,4},
 ['U']={17,17,17,17,17,17,14},['V']={17,17,17,17,17,10,4},
 ['W']={17,17,17,21,21,21,10},['X']={17,17,10,4,10,17,17},
 ['Y']={17,17,10,4,4,4,4},['Z']={31,1,2,4,8,16,31},
 ['0']={14,17,19,21,25,17,14},['1']={4,12,4,4,4,4,14},
 ['2']={14,17,1,2,4,8,31},['3']={30,1,1,14,1,1,30},
 ['4']={2,6,10,18,31,2,2},['5']={31,16,16,30,1,1,30},
 ['6']={14,16,16,30,17,17,14},['7']={31,1,2,4,8,8,8},
 ['8']={14,17,17,14,17,17,14},['9']={14,17,17,15,1,1,14},
 ['%']={25,25,2,4,8,19,19},['.']={0,0,0,0,0,6,6},['/']={1,1,2,4,8,16,16},
 ['+']={0,4,4,31,4,4,0},['-']={0,0,0,31},['>']={0,16,8,4,8,16},['<']={0,4,8,16,8,4},
 [',']={0,0,0,0,6,2,4},['?']={14,17,1,2,4,0,4},['!']={4,4,4,4,4,0,4},[':']={0,6,6,0,6,6,0},
};
static void rect(int x,int y,int w,int h,u32 c){
    if(x<0 || y<0 || w<1 || h<1 || x>1440-w || y>2560-h)return;
    for(int j=y;j<y+h;j++){
        u32 *row=(u32*)(mem+j*stride);
        for(int i=x;i<x+w;i++)row[i]=c;
    }
}
static int text(int x,int y,int s,u32 c,const char *str){
    while(*str){
        unsigned letter=(unsigned char)*str++;
        if(letter==GL_AE || letter==GL_OE || letter==GL_UE){
            rect(x+s,y-2*s,s,s,c);
            rect(x+3*s,y-2*s,s,s,c);
            letter=letter==GL_AE?'A':letter==GL_OE?'O':'U';
        }
        const unsigned char *g=font[letter];
        for(int j=0;j<7;j++)for(int i=0;i<5;i++)
            if(g[j]&(16>>i))rect(x+i*s,y+j*s,s,s,c);
        x+=6*s;
    }
    return x;
}
static int num(int x,int y,int s,u32 c,int n){
    if(n<0)return text(x,y,s,c,"--");
    char b[12]={0}; int i=11;
    do {b[--i]='0'+n%10;n/=10;}while(n);
    return text(x,y,s,c,b+i);
}
static int cpu=-1,ram=-1,bat=-1,temp=-1,history[60],count,detail;
static usize prev_total,prev_idle;
static char buf[4096];
static int readfile(const char *path){
    int fd=sys(56,-100,path,0);
    if(fd<0)return 0;
    long n=sys(63,fd,buf,sizeof(buf)-1);
    sys(57,fd,0,0);
    if(n<=0)return 0;
    buf[n]=0;return 1;
}
static usize parse(char **p){
    usize n=0;
    while(**p==' ' || **p=='\t')(*p)++;
    while(**p>='0' && **p<='9')n=n*10+*(*p)++-'0';
    return n;
}
static int field(const char *key){
    for(char *p=buf;*p;p++){
        if(p!=buf && p[-1]!='\n')continue;
        int i=0;while(key[i] && key[i]==p[i])i++;
        if(!key[i]){p+=i;return parse(&p);}
    }
    return -1;
}
static void sample(void){
    cpu=ram=bat=temp=-1;
    if(readfile("/proc/stat")){
        char *p=buf+4;
        usize total=0,idle=0;
        for(int i=0;i<8;i++){
            usize n=parse(&p);total+=n;
            if(i==3 || i==4)idle+=n;
        }
        usize dt=total-prev_total,di=idle-prev_idle;
        if(prev_total && total>prev_total && di<=dt)cpu=100-(di*100+dt/2)/dt;
        prev_total=total;prev_idle=idle;
    }
    history[count++%60]=cpu;
    if(readfile("/proc/meminfo")){
        int total=field("MemTotal:"),avail=field("MemAvailable:");
        if(total>0 && avail>=0 && avail<=total)ram=(total-avail)*100/total;
    }
    if(readfile("/sys/class/power_supply/battery/capacity"))bat=field("");
    if(readfile("/sys/class/power_supply/battery/temp") && buf[0]!='-')temp=field("");
}
static void meter(int y,const char *name,int val){
    text(120,y,10,ink,name);
    int end=num(1020,y,10,ink,val);
    text(end,y,10,mid,"%");
    rect(120,y+120,1200,16,dim);
    if(val>=0 && val<=100)rect(120,y+120,12*val,16,accent);
}
#include "link.h"
static int keys,touch;
static void render(int left,int duration,int recovery){
    accent=remote ? pixel(visible->rgb) : green;
    rect(0,0,1440,2560,black);
    rect(120,156,32,32,accent);
    text(182,144,8,ink,"S7 / LINUX");
    if(dev_mode){
        rect(MODE_X,MODE_Y,MODE_W,MODE_H,active_voice?accent:dim);
        text(785,140,7,active_voice?black:ink,active_voice?"MIC ACTIVE >":"MIC PASSIVE>");
    }else text(942,144,8,mid,recovery?"PREVIEW":"PID 1");
    rect(120,275,1200,3,dim);
    int end;
    if(remote)draw_panel();
    else if(startup){
        text(120,375,14,ink,"COMPUTER");
        text(120,560,8,mid,usb_error?"USB ERROR":dev_mode?"CONNECTING":message);
    }
    else {
    text(120,390,10,mid,detail?"CPU / LAST 60 S":"CPU / LIVE");
    end=num(110,555,32,ink,cpu);
    text(end+12,653,18,accent,"%");
    int base=detail?1780:1180,scale=detail?9:3,peak=-1;
    for(int i=0;i<60;i++){
        int j=count-60+i;
        int value=j<0?-1:history[j%60];
        rect(120+i*20,base,14,5,dim);
        if(value<0)continue;
        if(value>peak)peak=value;
        rect(120+i*20,base-value*scale,14,5+value*scale,accent);
    }
    if(detail){
        text(120,1900,10,mid,"PEAK");
        end=num(1020,1900,10,ink,peak);
        text(end,1900,10,mid,"%");
    }else{
        meter(1310,"RAM",ram);
        meter(1560,"BATTERY",bat);
        text(120,1810,10,mid,"BAT TEMP");
        end=num(960,1810,10,ink,temp<0?-1:temp/10);
        if(temp>=0){text(end,1810,10,ink,".");end=num(end+60,1810,10,ink,temp%10);}
        text(end+30,1810,10,mid,"C");
    }
    rect(120,2070,1200,3,dim);
    text(120,2170,8,accent,keys?"VOL+ CPU   VOL- SYSTEM":"AUTO VIEW");
    if(!recovery){
        if(usb_error){
            text(120,2260,8,mid,"USB ERROR");
            num(640,2260,8,ink,usb_error);
        }else text(120,2260,8,ink,serial_fd<0?"USB / OPENING":message);
    }
    }
#ifdef LAB_RENDERER
    text(120,2380,7,mid,"DEV / RAM");
    text(980,2380,7,accent,"V 2.39");
    rect(120,2470,1200,6,accent);
#elif defined(WIFI_RENDERER)
    text(120,2380,7,mid,"WIFI / TLS 1.3");
    text(880,2380,7,accent,"CONNECTED");
    rect(120,2470,1200,6,accent);
#else
    text(120,2380,7,mid,recovery?"BACK TO MENU":"REBOOT TO RECOVERY");
    end=num(1130,2380,7,ink,left);
    text(end+12,2380,7,mid,"S");
    rect(120,2470,1200*left/duration,6,accent);
#endif
}

// Linux evdev on arm64. Read nonblocking, with bounded work per frame.
struct event {long sec,usec; unsigned short type,code; int value;};
static int inputs[32],ninputs;
#ifdef LAB_RENDERER
static int power_key;                   // 2.39: pressed since the last look
#endif
static int vol_up,vol_down,tap_pending,slot,touch_fd=-1;
enum { MT_X=53, MT_Y=54 };
// The hero2lte sec_ts and stm touch controllers both use 12-bit coordinates.
struct axis { int min,max; };
static struct axis x_axis={0,4095},y_axis={0,4095};
static int px=-1,py=-1;
static void axis_limits(int fd,int code,struct axis *range){
    int info[6];
    // EVIOCGABS(code) = _IOR('E', 0x40 + code, struct input_absinfo)
    usize request=0x80184500UL | (0x40+code);
    if(sys(29,fd,request,info)>=0 && info[2]>info[1])
        *range=(struct axis){info[1],info[2]};
}
static int scale_axis(int raw,struct axis range,int pixels){
    if(raw<range.min || raw>range.max)return -1;
    long span=(long)range.max-range.min;
    return (((long)raw-range.min)*(pixels-1)+span/2)/span;
}
static void discover(int recovery){
    char path[24]="/dev/input/event";
    for(int i=0;i<32;i++){
        int pos=16;
        if(i>=10)path[pos++]='0'+i/10;
        path[pos++]='0'+i%10;path[pos]=0;
        int fd=sys(56,-100,path,2048);
        if(fd<0)continue;
        unsigned char bits[64]={0};
        sys(29,fd,0x80404521UL,bits); // EVIOCGBIT(EV_KEY,64)
        int volume=(bits[14]&12)==12; // KEY_VOLUMEDOWN 114, KEY_VOLUMEUP 115
        int screen=!recovery && (bits[41]&4); // BTN_TOUCH 330
        int power=0;
#ifdef LAB_RENDERER
        power=(bits[14]&16)!=0;          // KEY_POWER 116, beside the volume keys or alone
#endif
        if(volume && recovery && sys(29,fd,0x40044590,1))volume=0; // EVIOCGRAB
        if(screen){
            touch_fd=fd;
            axis_limits(fd,MT_X,&x_axis);
            axis_limits(fd,MT_Y,&y_axis);
        }
        if(volume || screen || power){
            inputs[ninputs++]=fd;
            keys|=volume;touch|=screen!=0;
        }else sys(57,fd,0,0);
    }
}
static void handle(struct event e){
    if(e.type==3 && touch){
        if(e.code==47)slot=e.value;
        if(!slot && e.code==MT_X)px=scale_axis(e.value,x_axis,1440);
        if(!slot && e.code==MT_Y)py=scale_axis(e.value,y_axis,2560);
    }
    if(e.type==0 && e.code==0 && tap_pending){
        tap_pending=0;
#ifdef LAB_RENDERER
        taps=1;
#endif
        if(mode_hit(px,py))send_line("MIC TOGGLE\n");
        else if(remote && visible->button[0] && button_hit(px,py))
            send_line("BUTTON 1\n");
        else if(!remote){detail=!detail;changed=1;send_line("TAP\n");}
        else send_line("TAP\n");
    }
    if(e.type!=1)return;
    if(e.code==115)vol_up=e.value!=0;
    if(e.code==114)vol_down=e.value!=0;
    if(e.value!=1)return;
#ifdef LAB_RENDERER
    if(e.code==116)power_key=1;
#endif
    if(startup && !dev_mode && (e.code==114 || e.code==115 || e.code==330)){
        startup=0;changed=1;
    }
    if(e.code==115 && keys){detail=1;send_line("KEY UP\n");}
    if(e.code==114 && keys){detail=0;send_line("KEY DOWN\n");}
    if(e.code==330 && touch){
        if(remote || dev_mode)tap_pending=1;
        else {detail=!detail;send_line("TAP\n");}
    }
}
static long millis(void){
    long ts[2];
    if(sys(113,1,ts,0))return -1;
    return ts[0]*1000+ts[1]/1000000;
}
static void read_inputs(void){
    for(int i=0;i<ninputs;i++){
        struct event batch[32];
        long n=sys(63,inputs[i],batch,sizeof batch);
        for(int j=0;j<n/(long)sizeof(struct event);j++){
            if(inputs[i]==touch_fd || (batch[j].type==1 && batch[j].code!=330))handle(batch[j]);
        }
    }
}
#ifdef GALAXY_MIC
#include "voice.h"
#endif
#ifdef GALAXY_WIFI
#include "wifi.h"
#endif
static int console(int fd,int recovery){
    if(var[0]!=1440 || var[1]!=2560 || var[6]!=32 || stride!=5760)return 2;
    startup=!recovery;
    discover(recovery);
    if(!recovery)usb_error=configure_usb();
    int duration=recovery?20:60;
    long start=millis(),held=-1;
    if(start<0)return 5;
    int last=-1,view=-1;
    for(;;){
        long now=millis();
        if(now<start)return 5;
        int sec=(now-start)/1000;
        if(sec>=duration)break;
        read_inputs();
        if(!recovery){
            pump_usb(last!=sec);
#ifdef GALAXY_WIFI
            if(wifi_requested){
#ifdef GALAXY_JOIN
#ifdef GALAXY_HTTPS
                text(120,900,8,ink,"HTTPS / CERTIFICATE TEST");
#elif defined(GALAXY_INTERNET)
                text(120,900,8,ink,"INTERNET / DNS / TCP");
#elif defined(GALAXY_SCREEN)
                text(120,900,8,ink,"WIFI / DISPLAY TEST");
#else
                text(120,900,8,ink,link_token[0]?"WLAN / ROUND TRIP":"WPA2 / DHCP TEST");
#endif
                sys(29,fd,0x4606,var);
                wifi_test(2);
#else
                command("CLEAR");command("TITLE WIFI TEST");command(wifi_requested==2?"TEXT WLAN0 / SCANNING":"TEXT WLAN0 / UP AND DOWN");command("SHOW");
                render(duration-sec,duration,0);
                sys(29,fd,0x4606,var);
                wifi_test(wifi_requested==2);
#endif
                sleep1();
                break;
            }
#endif
            if(dev_mode)duration=600;
            if(vol_up && vol_down){
                if(held<0)held=now;
                if(now-held>=2000)quit_requested=1;
            }else held=-1;
            if(quit_requested)break;
        }
        if(!keys && !touch)detail=(sec/5)%2;
        if(last!=sec || view!=detail || changed){
            changed=0;
            if(last!=sec)sample();
            render(duration-sec,duration,recovery);
            if(sys(29,fd,0x4606,var)<0)return 3;
            last=sec;view=detail;
        }
#ifdef GALAXY_MIC
        if(!recovery && listen_requested){
            wake_seconds=listen_requested-1;
            wake_budget=active_voice && wake_seconds?duration-sec-20:wake_seconds;
            listen_requested=0;
            if(stop_mic)send_line("VOICE SILENCE\n");
            else if(duration-sec<20+wake_seconds)send_line("ERR MIC TIMEOUT\n");
            else voice_record(fd);
            changed=1;
        }
#endif
        if(!recovery && shot_requested){
            shot_requested=0;
            if(!capture(serial_fd))send_line("\nERR SHOT\n");
        }
        long ts[]={0,50000000};
        sys(101,ts,0,0);
    }
    return 0;
}
