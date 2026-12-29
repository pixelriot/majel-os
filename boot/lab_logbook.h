// M14: the logbook. Notes of the user, dated by the device, one file next to
// the profile in USERDATA. The model may add an entry and look entries up. It
// cannot change any. It may offer to delete the newest one: only a tap does it.
//
// Sealed like the Wi-Fi profile (scrypt and AES-256-GCM, a salt of its own),
// since 2.32 with the public OPEN_PIN: readable for anyone who has the phone. A
// book from before is resealed when its PIN is entered the last time. A file
// that cannot be opened, for example with another PIN, is never overwritten.
// An entry counts as saved only when it is on the disk.
//
// Plain text inside: one line per entry, "<10 digits UTC> <text>\n".
#define LOG_FILE "logbook.v1"
enum { LOG_MAX=262144, LOG_HEAD=36, LOG_TAG=16, LOG_FOUND=10, LOG_OUT=3000 };
enum { LOG_LOCKED, LOG_READY, LOG_FOREIGN, LOG_STORAGE };
static int log_state;
static unsigned char log_key[32],log_salt[16];
static char log_text[LOG_MAX+1];
static int log_used;
static unsigned char log_blob[LOG_HEAD+LOG_MAX+LOG_TAG];
static void log_lock(void){
    if(!log_state)return;
    log_state=LOG_LOCKED;
    OPENSSL_cleanse(log_key,sizeof log_key);
    OPENSSL_cleanse(log_text,log_used+1);
    log_used=0;
}
#ifndef LAB_TEST
static int log_mounted;                 // this mount is ours, never end another one
#endif
static int log_dir(void){
#ifndef LAB_TEST
    if(mounted || storage_mount(1))return -1;
    mounted=log_mounted=1;
#endif
    char id[33];
    int root=open(STORAGE_MOUNT,O_DIRECTORY|O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
    int dir=root<0 || storage_marker(root,0,id)?-1:openat(root,"tp-phone",O_DIRECTORY|O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
    if(root>=0)close(root);
    return dir;
}
static int log_close(int dir){
    if(dir>=0)close(dir);
#ifndef LAB_TEST
    if(log_mounted){
        log_mounted=0;
        if(umount(STORAGE_MOUNT))return 0;
        mounted=0;
    }
#endif
    return 1;
}
static int log_derive(const char *pin){
    return EVP_PBE_scrypt(pin,strlen(pin),log_salt,16,32768,8,1,67108864,log_key,32)==1;
}
// Every line dated and printable, nothing else.
static int log_valid(void){
    for(char *p=log_text,*end;*p;p=end+1){
        end=strchr(p,'\n');
        if(!end || end-p<12 || strspn(p,"0123456789")!=10 || p[10]!=' ')return 0;
        for(char *c=p;c<end;c++)if((unsigned char)*c<32 || *c==127)return 0;
    }
    return 1;
}
static int log_open(const char *pin,int plain){
    int part=0;
    EVP_CIPHER_CTX *ctx=EVP_CIPHER_CTX_new();
    int ok=ctx && log_derive(pin) &&
        EVP_DecryptInit_ex(ctx,EVP_aes_256_gcm(),NULL,log_key,log_blob+24)==1 &&
        EVP_DecryptUpdate(ctx,NULL,&part,log_blob,24)==1 &&
        EVP_DecryptUpdate(ctx,(unsigned char*)log_text,&part,log_blob+LOG_HEAD,plain)==1 && part==plain &&
        EVP_CIPHER_CTX_ctrl(ctx,EVP_CTRL_GCM_SET_TAG,16,log_blob+LOG_HEAD+plain)==1 &&
        EVP_DecryptFinal_ex(ctx,(unsigned char*)log_text+plain,&part)==1 && !part;
    EVP_CIPHER_CTX_free(ctx);
    log_used=plain;log_text[plain]=0;
    return ok && (int)strlen(log_text)==plain && log_valid();
}
static int log_write(int used);
// Right after the profile was opened with pin.
static void log_unlock(const char *pin){
    int reseal=0;
    log_lock();
    stt_b_pause();
    log_state=LOG_STORAGE;
    int dir=log_dir();
    if(dir<0){log_close(dir);return;}
    int fd=openat(dir,LOG_FILE,O_RDONLY|O_NONBLOCK|O_NOFOLLOW|O_CLOEXEC),size=0;
    if(fd<0){
        if(errno==ENOENT && RAND_bytes(log_salt,16)==1 && log_derive(OPEN_PIN))log_state=LOG_READY;
    }else{
        struct stat st;
        log_state=LOG_FOREIGN;
        if(!fstat(fd,&st) && S_ISREG(st.st_mode) && st.st_uid==geteuid() && st.st_nlink==1 && (st.st_mode&07777)==0600 &&
           st.st_size>=LOG_HEAD+LOG_TAG && st.st_size<=(long)sizeof log_blob){
            ssize_t n;
            while(size<st.st_size && (n=read(fd,log_blob+size,st.st_size-size))>0)size+=n;
            if(size==st.st_size && !memcmp(log_blob,"MAJELLB1",8)){
                int plain=size-LOG_HEAD-LOG_TAG;
                memcpy(log_salt,log_blob+8,16);
                if(log_open(OPEN_PIN,plain))log_state=LOG_READY;
                else if(strcmp(pin,OPEN_PIN) && log_open(pin,plain)){log_state=LOG_READY;reseal=1;}
            }
        }
        close(fd);
    }
    log_close(dir);
    if(reseal && (RAND_bytes(log_salt,16)!=1 || !log_derive(OPEN_PIN) || !log_write(log_used)))log_state=LOG_STORAGE;
    if(log_state!=LOG_READY){
        OPENSSL_cleanse(log_key,sizeof log_key);
        OPENSSL_cleanse(log_text,sizeof log_text);log_used=0;
    }
}
static int log_write(int used){
    int n=0,ok;
    memcpy(log_blob,"MAJELLB1",8);memcpy(log_blob+8,log_salt,16);
    EVP_CIPHER_CTX *ctx=EVP_CIPHER_CTX_new();
    ok=ctx && RAND_bytes(log_blob+24,12)==1 &&
        EVP_EncryptInit_ex(ctx,EVP_aes_256_gcm(),NULL,log_key,log_blob+24)==1 &&
        EVP_EncryptUpdate(ctx,NULL,&n,log_blob,24)==1 &&
        EVP_EncryptUpdate(ctx,log_blob+LOG_HEAD,&n,(unsigned char*)log_text,used)==1 && n==used &&
        EVP_EncryptFinal_ex(ctx,log_blob+LOG_HEAD+used,&n)==1 && !n &&
        EVP_CIPHER_CTX_ctrl(ctx,EVP_CTRL_GCM_GET_TAG,16,log_blob+LOG_HEAD+used)==1;
    EVP_CIPHER_CTX_free(ctx);
    if(!ok)return 0;
    int size=LOG_HEAD+used+LOG_TAG,dir=log_dir();
    ok=0;
    if(dir>=0){
        unlinkat(dir,".logbook-new",0);             // left by a power cut
        int fd=openat(dir,".logbook-new",O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);
        ok=fd>=0 && write(fd,log_blob,size)==size && !fsync(fd);
        if(fd>=0 && close(fd))ok=0;
        if(ok)ok=!renameat(dir,".logbook-new",dir,LOG_FILE) && !fsync(dir);
        if(!ok)unlinkat(dir,".logbook-new",0);
    }
    if(!log_close(dir))ok=0;
    return ok;
}
// Why the logbook cannot be used, or NULL.
static const char *log_why(void){
    switch(log_state){
    case LOG_READY:return NULL;
    case LOG_FOREIGN:return "LOGBOOK IS DAMAGED OR HAS AN OLDER PIN. IT WAS NOT CHANGED.";
    case LOG_STORAGE:return "LOGBOOK STORAGE ERROR. NOTHING SAVED. RESTART AND TRY AGAIN.";
    default:return "LOGBOOK LOCKED. CONNECT WI-FI FIRST.";
    }
}
// NULL when the entry is on the disk, otherwise the reason. Nothing half.
static const char *log_add(const char *text,long utc){
    const char *why=log_why();
    if(why)return why;
    int need=11+strlen(text)+1;
    if(!text[0] || strchr(text,'\n') || utc<1000000000L || utc>9999999999L)return "NOTHING SAVED";
    if(log_used+need>LOG_MAX)return "LOGBOOK FULL. NOTHING SAVED.";
    stt_b_pause();
    snprintf(log_text+log_used,need+1,"%010ld %s\n",utc,text);
    if(!log_write(log_used+need)){
        OPENSSL_cleanse(log_text+log_used,need+1);
        return "LOGBOOK STORAGE ERROR. NOTHING SAVED.";
    }
    log_used+=need;
    return NULL;
}
// Start of the newest entry, -1 if there is none.
static int log_last(void){
    int at=log_used-1;
    if(at<0)return -1;
    while(at && log_text[at-1]!='\n')at--;
    return at;
}
// NULL when the newest entry is gone from the disk. On failure it stays.
static const char *log_drop(void){
    const char *why=log_why();
    int at=log_last();
    if(why)return why;
    if(at<0)return "LOGBOOK IS EMPTY.";
    stt_b_pause();
    if(!log_write(at))return "LOGBOOK STORAGE ERROR. NOTHING DELETED.";
    OPENSSL_cleanse(log_text+at,log_used-at);
    log_used=at;
    return NULL;
}
// Lower case for ASCII and the German capitals, so Ä matches ä.
static int log_fold(const unsigned char **p){
    int c=*(*p)++;
    if(c==0xc3 && **p>=0x80 && **p<=0x9e && **p!=0x97){int d=*(*p)++;return 0x100|d|0x20;}
    if(c==0xc3 && **p){int d=*(*p)++;return 0x100|d;}
    return c>='A' && c<='Z'?c+32:c;
}
// Bounded by end in both strings: UTF-8 was checked when it was stored.
static int log_has(const char *line,int n,const char *word,int k){
    const unsigned char *end=(const unsigned char*)line+n,*wend=(const unsigned char*)word+k;
    for(const unsigned char *s=(const unsigned char*)line;s<end;s++){
        const unsigned char *x=s,*y=(const unsigned char*)word;
        int same=1;
        while(same && y<wend){if(x>=end)same=0;else same=log_fold(&x)==log_fold(&y);}
        if(same)return 1;
    }
    return 0;
}
// Up to LOG_FOUND entries for the model: most matching words first, then the
// newest, written oldest first. No words: the newest. words are separated by
// spaces and match inside longer words. Returns the number of entries.
static int log_find(const char *words,int period,long utc,char *out,int cap){
    static const int days[PERIODS]={1,7,31,366,0};
    struct {int at,n,hits;} best[LOG_FOUND];
    int count=0,total=0,used=0;
    long from=days[period]?local_midnight(utc)-86400L*(days[period]-1):0;
    for(int at=0;at<log_used;){
        int n=strchr(log_text+at,'\n')-(log_text+at),hits=0,any=0;
        if(atol(log_text+at)>=from){
            for(const char *w=words;*w;){
                int k=strcspn(w," ");
                if(k){any=1;hits+=log_has(log_text+at+11,n-11,w,k);}
                w+=k;while(*w==' ')w++;
            }
            if(hits || !any){
                total++;
                // Drop the weakest, on a tie the oldest. Order stays by date.
                if(count==LOG_FOUND){
                    int low=0;
                    for(int i=1;i<count;i++)if(best[i].hits<best[low].hits)low=i;
                    if(best[low].hits<=hits){
                        for(int i=low;i<count-1;i++)best[i]=best[i+1];
                        count--;
                    }
                }
                if(count<LOG_FOUND){best[count].at=at;best[count].n=n;best[count].hits=hits;count++;}
            }
        }
        at+=n+1;
    }
    // The newest have room first. 60 for the line in front.
    int first=count,room=cap-60;
    while(first && best[first-1].n+20<room){first--;room-=best[first].n+20;}
    used=snprintf(out,cap,"%d matching entries, %d shown.",total,count-first);
    for(int i=first;i<count;i++){
        char when[32];
        local_time(atol(log_text+best[i].at),when);
        used+=snprintf(out+used,cap-used," [%s] %.*s",when,best[i].n-11,log_text+best[i].at+11);
    }
    return count-first;
}
