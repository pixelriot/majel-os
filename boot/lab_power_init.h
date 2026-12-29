// M13: PID 1 of the lab image. Starts the service, waits for its end and
// carries out what a person confirmed on the display. Include from init.c.
//
//   service ends with                  PID 1
//   exit code of a confirmed wish      restart or power off, once
//   crash, signal, any other code      recovery
//   wish, but USERDATA stays mounted   recovery
//   wish refused by the kernel         service again, it names the failure
//
// The last line starts no loop: every restart or power off needs its own
// confirmation, and a service that then fails to start means recovery.
#include "lab_boot.h"
#include "lab_power.h"
static void power_pause(int ms){long ts[]={ms/1000,ms%1000*1000000L};sys(101,ts,0,0);}
static void boot_centre(int y,int s,u32 c,const char *line){
    text(720-(length(line)*6-1)*s/2,y,s,c,line);
}
// A service that ended by itself may have left the panel off, see lab_screen().
static void power_light(int fb){
    sys(29,fb,0x4611,0);
    int light=sys(56,-100,"/sys/class/backlight/panel/brightness",1);
    if(light>=0){sys(64,light,"128\n",4);sys(57,light,0,0);}
}
static void power_show(int fb,const char *title,const char *line){
    rect(0,0,1440,2560,black);
    boot_centre(1130,12,pixel(0xffaf63),title);
    boot_centre(1290,7,mid,line);
    sys(29,fb,0x4606,var);
}
// start: when the first picture was drawn. failed: a wish the kernel refused.
static long power_service(long start,int failed){
    long pid=call(220,17,0,0,0,0,0);
    if(pid)return pid;
    static char since[]="MAJEL_START=0000000";
    static char refused[]="MAJEL_POWER=0";
    if(start<0 || start>9999999)start=0;
    for(int i=18;i>=12;i--){since[i]='0'+start%10;start/=10;}
    refused[12]='0'+failed;
    for(int i=0;i<64;i++)sys(57,i,0,0);
    for(int i=0;i<3;i++)if(open_rw("/dev/null")!=i)sys(93,126,0,0);
    const char *args[]={"/sbin/lab",0},*env[]={since,refused,0};
    sys(221,args[0],args,env);
    sys(93,127,0,0);
    return -1;
}
// Status of the child, or -1 if it cannot be known.
static int power_wait(long pid){
    int status=0;
    long r;
    while((r=call(260,pid,(long)&status,0,0,0,0))==-4){}
    return r==pid?status:-1;
}
// End what the service left behind and give USERDATA back. An unmount writes
// everything first. Bounded: three seconds, then 0.
static int power_release(void){
    for(int i=0;i<30;i++){
        sys(129,-1,9,0);
        while(call(260,-1,0,1,0,0,0)>0){}
        long r=sys(39,"/run/storage/data",0,0);
        if(!r || r==-22 || r==-2)return 1;      // released, not mounted, never used
        power_pause(100);
    }
    return 0;
}
// From a child: when the kernel comes back from a failed power off it ends the
// calling process, and the end of PID 1 would be a kernel panic with restart.
static void power_reboot(int wish){
    long pid=call(220,17,0,0,0,0,0);
    if(!pid){
        call(142,0xfee1dead,672274793,wish==POWER_OFF?0x4321fedc:0x01234567,0,0,0);
        sys(93,1,0,0);
    }
    if(pid>0)power_wait(pid);
}
// Returns when recovery is due.
static void power_run(int fb,long start){
    int failed=POWER_NONE;
    for(;;){
        long pid=power_service(start,failed);
        int status=pid>0?power_wait(pid):-1;
        int wish=power_wanted(status);
        int crashed=wish==POWER_RECOVERY && status;
        if(crashed)power_light(fb);
        power_show(fb,wish==POWER_RESTART?"RESTARTING":wish==POWER_OFF?"POWERING OFF":"RECOVERY",
            crashed?"MAJEL STOPPED UNEXPECTEDLY":"CLOSING STORAGE");
        if(!power_release()){
            power_show(fb,"RECOVERY","STORAGE DID NOT CLOSE");
            return;
        }
        if(wish==POWER_RECOVERY)return;
        power_reboot(wish);
        failed=wish;
    }
}
