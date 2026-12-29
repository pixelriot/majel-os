// M11 second local engine: Parakeet TDT 0.6B v3 Q4_K_M. Include from lab_stt.h.
//
// The files arrive as kinds 'B' and 'N' over the same signed upload and stay
// in USERDATA as engine-b and model-b. M12: an installed Parakeet is selected
// at start; stt_b_scan() only looks at presence and size, usable is the RAM
// copy after its check. Selecting PARAKEET copies the files once into RAM (/run/stt-b) and checks the pinned
// SHA-256 on the way. Copy and check run in short steps of the main loop, so
// touch, recovery and USB keep working. Selecting WHISPER, an error or a
// changed hash removes the RAM copy again.
//
// The selection never changes by itself: while PARAKEET is selected but not
// ready, LOCAL is unavailable and the reason is shown once. No fallback to Whisper
// and none to the cloud.
#include <sys/statvfs.h>
// STT_B_LOAD_MS: working time of the copy without pauses, 1.8 s on the Galaxy.
enum { STT_B_LOAD_MS=60000, STT_B_STEP_MS=20, STT_B_BLOCK=262144, STT_B_WORKER_MIB=512, STT_B_RESERVE_MIB=512, STT_B_COPY_MIN_MIB=468 };
#define STT_MIB 1048576L
static int stt_engine;                  // selected local engine
static int stt_b_state,stt_b_installed;
static int stt_b_broken;                // files there, but not both with the pinned size
static int stt_unreadable;              // a model could not be looked for: not the same as none
static int stt_b_mounted;               // the loader holds the mount between two steps
static long stt_b_copy_ms=-1;
static int stt_b_notice;                // loading failed, the user has not been told yet
static struct { int src,dst,which; long pos,total,started,worked; EVP_MD_CTX *md; } stt_b_load={.src=-1,.dst=-1};
static const char *const stt_b_names[2]={"engine","model"};

// MemAvailable in MiB, -1 if it cannot be read.
static long stt_mem_available(void){
#ifdef LAB_TEST
    int fd=open("meminfo-test",O_RDONLY|O_CLOEXEC);
    if(fd<0)fd=open("/proc/meminfo",O_RDONLY|O_CLOEXEC);
#else
    int fd=open("/proc/meminfo",O_RDONLY|O_CLOEXEC);
#endif
    if(fd<0)return -1;
    char buf[2048];
    ssize_t n=read(fd,buf,sizeof buf-1);
    close(fd);
    if(n<=0)return -1;
    buf[n]=0;
    long kib;
    const char *p=strstr(buf,"MemAvailable:");
    return p && sscanf(p+13,"%ld kB",&kib)==1 && kib>=0?kib/1024:-1;
}
static long stt_b_copy_mib(void){
    long mib=(stt_files[2].size+stt_files[3].size+STT_MIB-1)/STT_MIB;
    return mib<STT_B_COPY_MIN_MIB?STT_B_COPY_MIN_MIB:mib;
}
// Room for the rest of the RAM copy, the worker and the reserve. What is
// already copied is gone from MemAvailable and is not counted again.
static int stt_b_memory(long copied){
    long have=stt_mem_available(),left=stt_b_copy_mib()-copied/STT_MIB;
    return have>=0 && have>=left+STT_B_WORKER_MIB+STT_B_RESERVE_MIB;
}
static int stt_b_run_memory(void){
    long have=stt_mem_available();
    return have>=0 && have>=STT_B_WORKER_MIB+STT_B_RESERVE_MIB;
}
static int stt_b_mount(void){
#ifndef LAB_TEST
    if(stt_b_mounted)return 1;
    if(mounted || storage_mount(0))return 0;
    mounted=1;
#endif
    stt_b_mounted=1;
    return 1;
}
// Release source file and mount. The next step opens both again and goes on
// at the same place. Before every other use of USERDATA and at the end.
static void stt_b_pause(void){
    if(stt_b_load.src>=0)close(stt_b_load.src);
    stt_b_load.src=-1;
    if(stt_a.src>=0)close(stt_a.src);
    if(stt_c.src>=0)close(stt_c.src);
    stt_a.src=stt_c.src=-1;
    if(!stt_b_mounted)return;
    stt_b_mounted=0;
#ifndef LAB_TEST
    if(!umount(STORAGE_MOUNT))mounted=0;
#endif
}
static int stt_open(int file){
    if(!stt_b_mount()){stt_unreadable=1;return -1;}
    int root=open(STORAGE_MOUNT,O_DIRECTORY|O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
    int dir=root<0?-1:stt_dir(root,0);
    int fd=dir<0?-1:openat(dir,stt_files[file].name,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
    if(fd<0 && (root<0 || errno!=ENOENT))stt_unreadable=1;
    if(dir>=0)close(dir);
    if(root>=0)close(root);
    return fd;
}
static int stt_b_open(int which){return stt_open(2+which);}
static int stt_b_ram(void){return open(STT_RAM_B,O_DIRECTORY|O_RDONLY|O_NOFOLLOW|O_CLOEXEC);}
// Both files present with the pinned size. The hash is checked when loading.
static void stt_b_scan(void){
    int found=0;
    stt_b_installed=1;
    for(int i=0;i<2;i++){
        int fd=stt_b_open(i);
        if(fd<0 || !stt_plain(fd,stt_files[2+i].size))stt_b_installed=0;
        if(fd>=0){found=1;close(fd);}
    }
    stt_b_broken=found && !stt_b_installed;
    stt_b_pause();
    if(stt_b_state==STT_READY || stt_b_state==STT_LOADING)return;
    if(!stt_b_installed)stt_b_state=STT_MISSING;
    else if(stt_b_state==STT_MISSING)stt_b_state=STT_INSTALLED;
}
// Remove a finished or partial RAM copy and everything the loader holds.
static void stt_b_drop(int state){
    stt_b_pause();
    if(stt_b_load.dst>=0)close(stt_b_load.dst);
    EVP_MD_CTX_free(stt_b_load.md);
    memset(&stt_b_load,0,sizeof stt_b_load);
    stt_b_load.src=stt_b_load.dst=-1;
    int ram=stt_b_ram();
    if(ram>=0){
        for(int i=0;i<2;i++){
            char tmp[16];
            snprintf(tmp,sizeof tmp,".%s-new",stt_b_names[i]);
            unlinkat(ram,tmp,0);unlinkat(ram,stt_b_names[i],0);
        }
        close(ram);
    }
    stt_b_state=state;
    stt_b_notice=stt_engine==ENGINE_PARAKEET && state!=STT_INSTALLED && state!=STT_MISSING;
}
static void stt_b_begin(void){
    struct stat st;
    stt_b_drop(STT_INSTALLED);
    stt_b_scan();
    if(!stt_b_installed)return;
    if(!stt_b_memory(0)){stt_b_drop(STT_MEMORY);return;}
    if((mkdir(STT_RAM_B,0711) && errno!=EEXIST) || lstat(STT_RAM_B,&st) || !S_ISDIR(st.st_mode) ||
       st.st_uid!=geteuid() || (st.st_mode&07777)!=0711){stt_b_drop(STT_STORAGE);return;}
    stt_b_load.started=now();
    stt_b_state=STT_LOADING;
}
static int stt_b_percent(void){
    return stt_b_state==STT_READY?100:stt_b_state!=STT_LOADING?0:
        (int)(stt_b_load.total*100/(stt_files[2].size+stt_files[3].size));
}
// One bounded step: at most about STT_B_STEP_MS of reading, hashing, copying.
static void stt_b_copy_step(void){
    static unsigned char block[STT_B_BLOCK];
    if(stt_b_state!=STT_LOADING)return;
    const struct stt_file *f=&stt_files[2+stt_b_load.which];
    const char *name=stt_b_names[stt_b_load.which];
    char tmp[16];
    snprintf(tmp,sizeof tmp,".%s-new",name);
    if(!stt_b_memory(stt_b_load.total)){stt_b_drop(STT_MEMORY);return;}
    if(stt_b_load.src<0){
        stt_b_load.src=stt_b_open(stt_b_load.which);
        if(stt_b_load.src<0){stt_b_drop(STT_STORAGE);return;}
        if(!stt_plain(stt_b_load.src,f->size)){stt_b_drop(STT_DAMAGED);return;}
        if(lseek(stt_b_load.src,stt_b_load.pos,SEEK_SET)<0){stt_b_drop(STT_STORAGE);return;}
    }
    if(stt_b_load.dst<0){
        int ram=stt_b_ram();
        stt_b_load.dst=ram<0?-1:openat(ram,tmp,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);
        if(ram>=0)close(ram);
        stt_b_load.md=EVP_MD_CTX_new();
        if(stt_b_load.dst<0 || !stt_b_load.md || EVP_DigestInit_ex(stt_b_load.md,EVP_sha256(),NULL)!=1){
            stt_b_drop(STT_STORAGE);return;
        }
    }
    long until=now()+STT_B_STEP_MS;
    size_t cap=sizeof block;
#ifdef LAB_TEST
    // 'slow-load' keeps the copy running long enough to interrupt it.
    if(!access("slow-load",F_OK)){cap=4096;until=0;}
#endif
    do{
        ssize_t n=read(stt_b_load.src,block,cap);
        if(n<0 && errno==EINTR)continue;
        if(n<0){stt_b_drop(STT_STORAGE);return;}
        if(!n)break;
        if(EVP_DigestUpdate(stt_b_load.md,block,n)!=1){stt_b_drop(STT_STORAGE);return;}
        for(ssize_t w=0;w<n;){
            ssize_t m=write(stt_b_load.dst,block+w,n-w);
            if(m<0 && errno==EINTR)continue;
            if(m<=0){stt_b_drop(STT_MEMORY);return;}
            w+=m;
        }
        stt_b_load.pos+=n;stt_b_load.total+=n;
    }while(stt_b_load.pos<f->size && now()<until);
    if(stt_b_load.pos<f->size){
        struct stat st;                 // shortened meanwhile: never finishes
        if(fstat(stt_b_load.src,&st) || st.st_size!=f->size)stt_b_drop(STT_DAMAGED);
        return;
    }
    unsigned char digest[32];
    unsigned len=0;
    int ok=stt_b_load.pos==f->size && EVP_DigestFinal_ex(stt_b_load.md,digest,&len)==1 && len==32 &&
        stt_hash_ok(digest,f->sha) && !fchmod(stt_b_load.dst,stt_b_load.which?0444:0555);
    if(close(stt_b_load.dst))ok=0;
    stt_b_load.dst=-1;
    int ram=stt_b_ram();
    if(ok && (ram<0 || renameat(ram,tmp,ram,name)))ok=0;
    if(ram>=0)close(ram);
    if(!ok){stt_b_drop(STT_DAMAGED);return;}
    EVP_MD_CTX_free(stt_b_load.md);stt_b_load.md=NULL;
    close(stt_b_load.src);stt_b_load.src=-1;stt_b_load.pos=0;
    if(++stt_b_load.which==2){
        stt_b_pause();
        stt_b_copy_ms=now()-stt_b_load.started;
        stt_b_state=STT_READY;
    }
}
// Pauses for PIN, USB, sound or programs do not count against the limit.
static void stt_b_step(void){
    if(stt_b_state!=STT_LOADING)return;
    long t=now(),limit=STT_B_LOAD_MS;
#ifdef LAB_TEST
    if(!access("short-load",F_OK))limit=0;   // first full millisecond of work
#endif
    stt_b_copy_step();
    if(stt_b_state!=STT_LOADING)return;
    stt_b_load.worked+=now()-t;
    if(stt_b_load.worked>limit)stt_b_drop(STT_TIMEOUT);
}
// Why Parakeet cannot be used, with the way out. Whisper is never chosen here.
static const char *stt_b_why(void){
    switch(stt_b_state){
    case STT_LOADING:return "PARAKEET IS LOADING / WAIT";
    case STT_MEMORY:return "NOT ENOUGH MEMORY FOR PARAKEET. CHOOSE WHISPER BASE IN SETTINGS.";
    case STT_DAMAGED:return "PARAKEET FILES DAMAGED. INSTALL AGAIN OR CHOOSE WHISPER BASE IN SETTINGS.";
    case STT_TIMEOUT:return "PARAKEET LOADING TOOK TOO LONG. CHOOSE WHISPER BASE IN SETTINGS.";
    default:return "PARAKEET NOT READY. CHOOSE WHISPER BASE IN SETTINGS.";
    }
}
// The same for the engine that is selected.
static const char *engine_why(void){
    if(stt_engine==ENGINE_PARAKEET)return stt_b_why();
    if(stt_engine==ENGINE_TINY)return stt_c_state==STT_LOADING?"TINYASR IS LOADING / WAIT":
        stt_c_state==STT_DAMAGED?"TINYASR FILES DAMAGED. INSTALL AGAIN OR CHOOSE ANOTHER ENGINE IN SETTINGS.":
        "TINYASR NOT READY. CHOOSE ANOTHER ENGINE IN SETTINGS.";
    return stt_state==STT_LOADING?"WHISPER IS LOADING / WAIT":
        stt_state==STT_DAMAGED?"LOCAL MODEL DAMAGED / INSTALL AGAIN":"NO LOCAL MODEL / INSTALL VIA USB";
}
static const char *const engine_names[]={"WHISPER","PARAKEET","TINYASR"};
static int engine_state_of(int engine){
    return engine==ENGINE_PARAKEET?stt_b_state:engine==ENGINE_TINY?stt_c_state:stt_state;
}
static int engine_usable(int engine){return engine==ENGINE_WHISPER?stt_ready():engine_state_of(engine)==STT_READY;}
static int engine_state(void){return engine_state_of(stt_engine);}
static int engine_ready(void){return engine_usable(stt_engine);}
// Whether a tap in the settings can choose tinyasr.
static int engine_tiny(void){return stt_c_state==STT_READY || stt_c_state==STT_LOADING;}
// Change in the settings, or at start. Leaving Parakeet frees its RAM copy;
// the installed files stay. Returns 0 if the engine is not installed.
static int engine_select(int engine){
    if(engine==ENGINE_PARAKEET?!stt_b_installed:engine==ENGINE_TINY && stt_c_state==STT_MISSING)return 0;
    stt_engine=engine;
    if(engine!=ENGINE_PARAKEET)stt_b_drop(stt_b_installed?STT_INSTALLED:STT_MISSING);
    else if(stt_b_state!=STT_READY)stt_b_begin();
    return 1;
}
// The next one in the settings: Whisper, Parakeet, tinyasr, Whisper. What is not
// installed is left out. Without any other engine Whisper stays.
static int engine_next(void){
    if(stt_engine==ENGINE_WHISPER && stt_b_installed)return ENGINE_PARAKEET;
    return stt_engine!=ENGINE_TINY && engine_tiny()?ENGINE_TINY:ENGINE_WHISPER;
}
