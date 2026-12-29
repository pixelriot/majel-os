// One profile in the already provisioned USERDATA directory. Since 2.32 it is
// sealed with OPEN_PIN and opens without a question. The keypad is left for a
// profile from before: its PIN is asked once, then everything is resealed.
#define WIFI_FILE "wifi.v1"
#define BLOB_SIZE 187
#define FULL_SIZE (BLOB_SIZE+AI_SIZE)
static unsigned char profile[FULL_SIZE];
static int profile_size;
static char digits[13];
static int locked,attempts;
enum { NORMAL, OLD_PIN };
static int stage;
static long retry_at,last_digit;
#if defined(LAB_TEST) && !defined(LAB_RENDER)
static void lab_pad(int count,int wait,int step){}
#else
extern void lab_pad(int count,int wait,int step);
#endif
static void keypad(int show){
    stage=show && !memcmp(profile,"MAJEL01",8)?OLD_PIN:NORMAL;
    OPENSSL_cleanse(digits,sizeof digits);
    locked=show;
    last_digit=now();
    lab_pad(show?0:-1,now()<retry_at,stage);
    lab_render();
}
// M13: why the last read failed, NULL without an error. Nothing set up yet is
// no error.
static const char *profile_why;
static int profile_file(int op,const unsigned char *data){
    int ok=0,dir=-1;
    profile_why=NULL;
    char id[33];
    unsigned char blob[FULL_SIZE]={0};
    int size=0;
#ifndef LAB_TEST
    if(mounted){profile_why="MOUNT";return 0;}
    if((profile_why=storage_mount(op!='J')))return 0;
    mounted=1;
#endif
    int root=open(STORAGE_MOUNT,O_DIRECTORY|O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
    if(root<0){profile_why="OPEN";goto done;}
    if((profile_why=storage_marker(root,0,id))){
        if(!strcmp(profile_why,"EMPTY"))profile_why=NULL;
        goto done;
    }
    dir=openat(root,"tp-phone",O_DIRECTORY|O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
    if(dir<0)goto done;
    int fd=openat(dir,WIFI_FILE,O_RDONLY|O_NONBLOCK|O_NOFOLLOW|O_CLOEXEC);
    if(fd>=0){
        struct stat st;
        int valid=!fstat(fd,&st) && S_ISREG(st.st_mode) && st.st_uid==geteuid() &&
            st.st_nlink==1 && (st.st_mode&07777)==0600 && (st.st_size==BLOB_SIZE || st.st_size==FULL_SIZE) &&
            read(fd,blob,sizeof blob)==st.st_size &&
            ((st.st_size==BLOB_SIZE && !memcmp(blob,"MAJEL01",8)) || !memcmp(blob,"MAJEL02",8)) &&
            (st.st_size==BLOB_SIZE || !memcmp(blob+BLOB_SIZE,"MAJELAI",8));
        close(fd);
        // A scanned network that works also replaces a damaged file.
        if(!valid && op=='Q' && !profile_size)goto write;
        if(!valid)profile_why="PROFILE";
        if(!valid || op=='P')goto done;
        size=st.st_size;
        if(op!='J' && op!='F' && (size!=profile_size || memcmp(blob,profile,size)))goto done;
    }else if(errno!=ENOENT || (op!='P' && (op!='Q' || profile_size))){
        if(errno!=ENOENT)profile_why="PROFILE";
        goto done;
    }
write:
    if(op=='P' || op=='R' || op=='K' || op=='E' || op=='Q'){
        if(op=='Q'){                                // the whole record, size as loaded
            size=profile_size==FULL_SIZE?FULL_SIZE:BLOB_SIZE;
            memset(blob,0,sizeof blob);
            memcpy(blob,data,size);
        }else if(op=='R'){                                // the same record, resealed
            memcpy(blob,data,size);
        }else if(op=='K'){
            memcpy(blob+BLOB_SIZE,data,AI_SIZE);
            size=FULL_SIZE;
        }else{
            if(op!='E')memcpy(blob,data,BLOB_SIZE);
            memset(blob+BLOB_SIZE,0,AI_SIZE);
            size=BLOB_SIZE;
        }
        fd=openat(dir,".wifi-new",O_EXCL|O_NOFOLLOW|O_WRONLY|O_CREAT|O_CLOEXEC,0600);
        if(fd<0)goto done;
        ok=write(fd,blob,size)==size && !fsync(fd);
        if(close(fd) || !ok || renameat(dir,".wifi-new",dir,WIFI_FILE)){
            unlinkat(dir,".wifi-new",0);
            ok=0;goto done;
        }
        ok=!fsync(dir);
    }else if(op=='F'){
        ok=!unlinkat(dir,WIFI_FILE,0) && !fsync(dir);
        size=0;memset(blob,0,sizeof blob);
    }else ok=1;
done:
    if(dir>=0)close(dir);
    if(root>=0)close(root);
#ifndef LAB_TEST
    if(umount(STORAGE_MOUNT))ok=0;
    else mounted=0;
#endif
    if(ok){
        profile_size=size;memcpy(profile,blob,sizeof blob);
        // A new, replaced or removed profile must not keep the previous name.
        if(op=='P' || op=='F')wifi_profile();
    }
    return ok;
}
// The record that pin just opened, resealed with OPEN_PIN. An AI part that does not open is kept as it is.
static int reseal_profile(const char *pin,unsigned char *plain){
    unsigned char blob[FULL_SIZE]="MAJEL02",part[AI_PLAIN]={0};
    unsigned char *ai=blob+BLOB_SIZE;
    int ok=envelope(1,OPEN_PIN,blob,plain,135);
    if(ok && profile_size==FULL_SIZE){
        memcpy(ai,profile+BLOB_SIZE,AI_SIZE);
        if(envelope(0,pin,ai,part,AI_PLAIN))ok=envelope(1,OPEN_PIN,ai,part,AI_PLAIN);
    }
    OPENSSL_cleanse(part,sizeof part);
    return ok && profile_file('R',blob);
}
// Opens profile, key and logbook and joins the network. 0: not with this PIN.
static int open_profile(const char *pin){
    unsigned char plain[135]={0};
    int old=strcmp(pin,OPEN_PIN)!=0;
    if(!envelope(0,pin,profile,plain,135) || plain[134] || memcmp(plain,"AUTO ",5)){
        OPENSSL_cleanse(plain,sizeof plain);
        return 0;
    }
    attempts=0;retry_at=0;
    forget_session();
    const char *error=NULL;
    int setup=stage_until>now();
    stage_until=0;
    if(setup || profile_size==FULL_SIZE){
        unsigned char *ai=setup?staged:profile+BLOB_SIZE;
        if(!unlock_assistant(ai,pin) && !(old && unlock_assistant(ai,OPEN_PIN)))
            error="AI LOCKED / CHECK CLOCK OR REPEAT AI SETUP";
        else if(setup && !profile_file('K',staged)){forget_session();error="AI SAVE FAILED";}
    }
    // The logbook first: after a power cut in between, the old PIN opens the
    // profile once more and the logbook already opens without it.
    log_unlock(pin);
    if(old && (log_state==LOG_STORAGE || !reseal_profile(pin,plain)))error="PIN NOT REMOVED / STORAGE ERROR. IT IS ASKED AGAIN.";
    keypad(0);
    network_job(plain,strlen((char*)plain),1);
    OPENSSL_cleanse(plain,sizeof plain);
    if(error)lab_answer(error);
    return 1;
}
// Without a question. Only a profile from before 2.32 opens the keypad.
static int join_tries;
static long join_at;
static void wifi_connect(void){
    if(!open_profile(OPEN_PIN)){join_tries=0;keypad(1);}
}
static void unlock_wifi(void){
    if(open_profile(digits))return;
    if(attempts<5)attempts++;
    retry_at=now()+(1000L<<attempts);
    keypad(1);
}
// After a start: the radio may need a moment, so up to three attempts.
static void join_step(void){
    if(!join_tries)return;
    if(resident || locked || !profile_size){join_tries=0;return;}
    if(worker || child || stage_until){join_at=now()+3000;return;}
    if(now()<join_at)return;
    join_tries--;
    join_at=now()+3000;
    wifi_connect();
}
// 0..8 = digits 1..9, 9 = delete, 10 = zero, 11 = OK, 12 = skip.
static void pin_key(int index){
    if(!locked)return;
    if(index==12){stage_until=0;keypad(0);return;}
    if(now()<retry_at || worker)return;
    int n=strlen(digits);
    if(index==11){
        if(stage==OLD_PIN?n>=8:n==4)unlock_wifi();
        return;
    }
    if(index==9){if(n)digits[n-1]=0;}
    else if(n<(stage==OLD_PIN?12:4))digits[n]=index==10?'0':'1'+index;
    last_digit=now();
    lab_pad(strlen(digits),0,stage);
    lab_render();
}
static void profile_job(int op,const unsigned char *data,size_t size){
    if(op=='P'?(size!=BLOB_SIZE || memcmp(data,"MAJEL02",8)):size!=0){
        reply("LAB ERROR\n");return;
    }
    if(op!='W'){
        if(worker || (resident && (op=='J'||op=='P'))){reply("LAB BUSY\n");return;}
        if(op!='O' && !profile_file(op,data)){reply("LAB PROFILE ERROR\n");return;}
        stage_until=0;
        forget_session();
        if(op=='O'||op=='F')disconnect_wifi();
        join_tries=0;
        if(op=='P' || op=='J')wifi_connect();else keypad(0);
    }
    reply(connecting?"LAB WIFI CONNECTING\n":resident?"LAB WIFI ONLINE\n":
          locked?"LAB WIFI LOCKED\n":profile[0]?"LAB WIFI SAVED\n":"LAB WIFI EMPTY\n");
}
