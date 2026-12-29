// M09 local speech-to-text. Include after lab_storage.h and lab_network.h.
//
// Engine and model live in USERDATA under tp-phone/stt/ (0700, files 0600).
// They arrive in signed USB chunks (op 'U'), are written to a staging file
// and replace the last valid file only after the pinned length and SHA-256
// match. At service start the verified files are copied once into RAM
// (/run/stt), again checked against the pinned values from the boot image.
// USERDATA stays noexec; only the RAM copy is executed.
//
// The worker gets one 16 kHz mono WAV on stdin and nothing else: no key, no
// network (own network namespace, socket calls refused), no devices (empty
// chroot), no inherited descriptors, own unprivileged UID, bounded memory
// and CPU time. Without a valid model MAJEL keeps working, LOCAL is offered
// as unavailable.
#ifdef LAB_TEST
#if __has_include("stt-manifest.inc")
#include "stt-manifest.inc"
#else
// No test manifest: nothing matches, LOCAL never becomes ready.
#define STT_ENGINE_SIZE 1
#define STT_ENGINE_SHA256 "0000000000000000000000000000000000000000000000000000000000000000"
#define STT_MODEL_SIZE 1
#define STT_MODEL_SHA256 "0000000000000000000000000000000000000000000000000000000000000000"
#endif
#if __has_include("stt-manifest-b.inc")
#include "stt-manifest-b.inc"
#else
#define STT_B_ENGINE_SIZE 1
#define STT_B_ENGINE_SHA256 STT_ENGINE_SHA256
#define STT_B_MODEL_SIZE 1
#define STT_B_MODEL_SHA256 STT_MODEL_SHA256
#endif
#if __has_include("stt-manifest-c.inc")
#include "stt-manifest-c.inc"
#else
#define STT_C_ENGINE_SIZE 1
#define STT_C_ENGINE_SHA256 STT_ENGINE_SHA256
#define STT_C_MODEL_SIZE 1
#define STT_C_MODEL_SHA256 STT_MODEL_SHA256
#endif
#define STT_RAM "run-stt"
#define STT_RAM_B "run-stt-b"
#define STT_RAM_C "run-stt-c"
#else
#include "../stt/manifest.h"
#include "../stt/manifest_parakeet.h"
#include "../stt/manifest_tinyasr.h"
#define STT_RAM "/run/stt"
#define STT_RAM_B "/run/stt-b"
#define STT_RAM_C "/run/stt-c"
#include <stddef.h>
#include <sys/syscall.h>
#endif
#include <sys/resource.h>
enum { STT_UID=65533, STT_THREADS=4, STT_LIMIT_MS=30000, STT_CHUNK=1048576 };
static const struct stt_file { char kind; const char *name; long size; const char *sha; } stt_files[6]={
    {'E',"engine",STT_ENGINE_SIZE,STT_ENGINE_SHA256},
    {'M',"model",STT_MODEL_SIZE,STT_MODEL_SHA256},
    // M11: Parakeet, see lab_stt_parakeet.h.
    {'B',"engine-b",STT_B_ENGINE_SIZE,STT_B_ENGINE_SHA256},
    {'N',"model-b",STT_B_MODEL_SIZE,STT_B_MODEL_SHA256},
    // tinyasr: small, loaded at start like the first engine.
    {'C',"engine-c",STT_C_ENGINE_SIZE,STT_C_ENGINE_SHA256},
    {'O',"model-c",STT_C_MODEL_SIZE,STT_C_MODEL_SHA256},
};
static int stt_state,stt_ram[2],stt_c_state,stt_c_ram[2];
// Measurements of one local run. No text, no audio. -1: not measured.
// M12: stt_run belongs to the run in progress. It becomes stt_stat as a whole
// when its worker has ended, so a status never mixes two runs and a refused
// recording leaves the last run as it was. The points in time:
//   ended    the detector decided that the utterance is over. The last sound
//            was pause_ms earlier.
//   started  the service took the clip (latency and worker_ms count from here)
//   start    ended to worker started
//   load, infer  measured by the worker itself
//   text     ended to checked transcript, after the worker ended cleanly
//   show     ended to transcript drawn on the display
struct stt_run {
    long ended,started,latency,load,infer,rss_kb,worker_ms;
    int bat0,bat1,temp0,temp1,code,engine,threads;
    long mem_mib;                        // MemAvailable right before the run
    long clip_ms,trim_ms,pause_ms,start_ms,text_ms,show_ms;
    int lead[5];                         // beginning of the recording, see lab_voice.h
};
#define STT_RUN_NONE {.latency=-1,.load=-1,.infer=-1,.rss_kb=-1,.worker_ms=-1, \
    .bat0=-1,.bat1=-1,.temp0=-1,.temp1=-1,.mem_mib=-1,.clip_ms=-1,.trim_ms=-1,.pause_ms=-1, \
    .start_ms=-1,.text_ms=-1,.show_ms=-1,.lead={-1,-1,-1,-1,-1}}
static const struct stt_run stt_run_none=STT_RUN_NONE;
static struct stt_run stt_run=STT_RUN_NONE,stt_stat=STT_RUN_NONE;
static int stt_runs,stt_fails;
static int stt_ready(void){return stt_ram[0] && stt_ram[1];}

static int stt_read_int(const char *path){
    char buf[32];
    int fd=open(path,O_RDONLY|O_CLOEXEC);
    if(fd<0)return -1;
    ssize_t n=read(fd,buf,sizeof buf-1);
    close(fd);
    if(n<=0)return -1;
    buf[n]=0;
    return atoi(buf);
}
// Battery percent and the hottest thermal zone in tenths of a degree.
static void stt_sensors(int *bat,int *temp){
    *bat=stt_read_int("/sys/class/power_supply/battery/capacity");
    int best=-1;
    for(int i=0;i<16;i++){
        char path[64];
        snprintf(path,sizeof path,"/sys/class/thermal/thermal_zone%d/temp",i);
        int t=stt_read_int(path);
        if(t<0)continue;
        if(t>1000)t/=100;        // millidegrees
        if(t>best)best=t;
    }
    *temp=best;
}
static int stt_hash_ok(const unsigned char *digest,const char *hex){
    char got[65];
    for(int i=0;i<32;i++)snprintf(got+2*i,3,"%02x",digest[i]);
    return !CRYPTO_memcmp(got,hex,64);
}
// Copy from src to dst and hash at once. Returns bytes copied or -1.
static long stt_copy(int src,int dst,unsigned char digest[32]){
    static unsigned char buf[65536];
    EVP_MD_CTX *ctx=EVP_MD_CTX_new();
    long total=0;
    int ok=ctx && EVP_DigestInit_ex(ctx,EVP_sha256(),NULL)==1;
    while(ok){
        ssize_t n=read(src,buf,sizeof buf);
        if(n<0 && errno==EINTR)continue;
        if(n<=0){ok=!n;break;}
        ok=EVP_DigestUpdate(ctx,buf,n)==1;
        for(ssize_t w=0;ok && w<n;){
            ssize_t m=dst>=0?write(dst,buf+w,n-w):n-w;
            if(m<0 && errno==EINTR)continue;
            if(m<=0){ok=0;break;}
            w+=m;
        }
        total+=n;
    }
    unsigned len=0;
    if(ok)ok=EVP_DigestFinal_ex(ctx,digest,&len)==1 && len==32;
    EVP_MD_CTX_free(ctx);
    return ok?total:-1;
}
// Our own regular file, one link, mode 0600 and the pinned size.
static int stt_plain(int fd,long size){
    struct stat st;
    return !fstat(fd,&st) && S_ISREG(st.st_mode) && st.st_uid==geteuid() && st.st_nlink==1 &&
        (st.st_mode&07777)==0600 && st.st_size==size;
}
// tp-phone/stt below a mounted, verified lab directory. On failure errno is
// ENOENT only if nothing was ever installed.
static int stt_dir(int root,int create){
    char id[33];
    const char *why=storage_marker(root,0,id);
    if(why){errno=strcmp(why,"EMPTY")?EIO:ENOENT;return -1;}
    int lab=openat(root,"tp-phone",O_DIRECTORY|O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
    if(lab<0)return -1;
    if(create && mkdirat(lab,"stt",0700) && errno!=EEXIST){close(lab);return -1;}
    int dir=openat(lab,"stt",O_DIRECTORY|O_RDONLY|O_NOFOLLOW|O_CLOEXEC),error=errno;
    close(lab);
    struct stat st;
    if(dir>=0 && (fstat(dir,&st) || st.st_uid!=geteuid() || (st.st_mode&07777)!=0700)){close(dir);dir=-1;error=EIO;}
    errno=error;
    return dir;
}
// M13: loader of a small engine, see stt_load_step() below: Whisper Base and
// tinyasr. first is its place in stt_files. stt_b_pause() closes the sources
// as well.
static struct stt_small {
    const int first; const char *const dir; int *const state,*const ram;
    int src,dst,which,damaged; long pos,total; EVP_MD_CTX *md;
} stt_a={0,STT_RAM,&stt_state,stt_ram,.src=-1,.dst=-1},
  stt_c={4,STT_RAM_C,&stt_c_state,stt_c_ram,.src=-1,.dst=-1};
static const char *stt_name(int state){
    static const char *const names[STT_STATES]={"MISSING","READY","DAMAGED","STORAGE","LOADING","MEMORY","INSTALLED","TIMEOUT"};
    return names[state];
}
static const char *stt_state_name(void){return stt_name(stt_state);}

#include "lab_stt_parakeet.h"
// Copy the verified files into RAM. A valid RAM copy is identical to every
// other valid one (pinned hash) and is kept; only missing ones are loaded.
// M13: in short steps of the main loop, as for Parakeet, so that the PIN
// keypad, touch, recovery and USB work from the first picture on.
static void stt_small_end(struct stt_small *l,int ok){
    const struct stt_file *f=&stt_files[l->first+l->which];
    const char *name=stt_b_names[l->which];             // in RAM, the same for every engine
    char tmp[16];
    unsigned char digest[32];
    unsigned len=0;
    snprintf(tmp,sizeof tmp,".%s-new",name);
    int ram=open(l->dir,O_DIRECTORY|O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
    if(ok)ok=ram>=0 && l->pos==f->size && EVP_DigestFinal_ex(l->md,digest,&len)==1 && len==32 &&
        stt_hash_ok(digest,f->sha) && !fchmod(l->dst,l->which?0444:0555);
    if(l->src>=0)close(l->src);
    if(l->dst>=0 && close(l->dst))ok=0;
    EVP_MD_CTX_free(l->md);
    l->src=l->dst=-1;l->md=NULL;l->pos=0;
    if(ok && !renameat(ram,tmp,ram,name))l->ram[l->which]=1;
    else{if(ram>=0)unlinkat(ram,tmp,0);l->damaged=1;}
    if(ram>=0)close(ram);
    l->which++;
}
static void stt_load_begin(struct stt_small *l){
    struct stat st;
    if(l->src>=0)close(l->src);
    if(l->dst>=0)close(l->dst);
    EVP_MD_CTX_free(l->md);
    l->src=l->dst=-1;l->md=NULL;
    l->which=l->damaged=0;l->pos=l->total=0;
    *l->state=STT_STORAGE;
    if(l->ram[0] && l->ram[1]){*l->state=STT_READY;return;}
    if((mkdir(l->dir,0711) && errno!=EEXIST) || lstat(l->dir,&st) || !S_ISDIR(st.st_mode) ||
       st.st_uid!=geteuid() || (st.st_mode&07777)!=0711)return;
    *l->state=STT_LOADING;
}
// least: bytes to copy in total before the time limit of a step counts.
static void stt_load_step(struct stt_small *l,long least){
    static unsigned char block[STT_B_BLOCK];
    if(*l->state!=STT_LOADING)return;
    long until=now()+STT_B_STEP_MS;
    size_t cap=sizeof block;
#ifdef LAB_TEST
    // 'slow-whisper' and 'slow-tinyasr' keep the copy running long enough to interrupt it.
    if(!access(l==&stt_a?"slow-whisper":"slow-tinyasr",F_OK)){cap=1024;until=least=0;}
#endif
    do{
        while(l->which<2 && l->ram[l->which])l->which++;
        if(l->which==2){
            stt_b_pause();
            *l->state=l->ram[0] && l->ram[1]?STT_READY:l->damaged?STT_DAMAGED:STT_MISSING;
            return;
        }
        const struct stt_file *f=&stt_files[l->first+l->which];
        if(l->src<0){
            if(!stt_b_mount()){*l->state=STT_STORAGE;return;}
            l->src=stt_open(l->first+l->which);
            if(l->src<0 && !l->pos){l->which++;continue;}
            if(l->src<0 || !stt_plain(l->src,f->size) || lseek(l->src,l->pos,SEEK_SET)<0){stt_small_end(l,0);continue;}
        }
        if(l->dst<0){
            char tmp[16];
            snprintf(tmp,sizeof tmp,".%s-new",stt_b_names[l->which]);
            int ram=open(l->dir,O_DIRECTORY|O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
            if(ram>=0){
                unlinkat(ram,tmp,0);
                l->dst=openat(ram,tmp,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);
                close(ram);
            }
            l->md=EVP_MD_CTX_new();
            if(l->dst<0 || !l->md || EVP_DigestInit_ex(l->md,EVP_sha256(),NULL)!=1){stt_small_end(l,0);continue;}
        }
        ssize_t n=read(l->src,block,cap);
        if(n<0 && errno==EINTR)continue;
        int ok=n>0 && EVP_DigestUpdate(l->md,block,n)==1;
        for(ssize_t w=0;ok && w<n;){
            ssize_t m=write(l->dst,block+w,n-w);
            if(m<0 && errno==EINTR)continue;
            if(m<=0)ok=0;
            else w+=m;
        }
        if(!ok){stt_small_end(l,!n);continue;}
        l->pos+=n;l->total+=n;
        if(l->pos>=f->size)stt_small_end(l,1);
    }while(now()<until || l->total<least);
}
static int stt_small_percent(const struct stt_small *l){
    return *l->state==STT_READY?100:*l->state!=STT_LOADING?0:
        (int)(l->total*100/(stt_files[l->first].size+stt_files[l->first+1].size));
}
// Progress of the selected engine.
static int engine_loaded(void){
    return stt_engine==ENGINE_PARAKEET?stt_b_percent():stt_small_percent(stt_engine==ENGINE_TINY?&stt_c:&stt_a);
}
// All at once, for a signed USB command and after an upload.
static void stt_load(struct stt_small *l){
    stt_load_begin(l);
    while(*l->state==STT_LOADING)stt_load_step(l,0);
}
#include "lab_stt_spawn.h"
// Start the worker of one engine. The larger limit comes only with a RAM copy
// of Parakeet that matched the pinned hashes. Returns the stdin pipe or -1;
// stdout becomes netfd.
static int stt_spawn(int engine){
    int in,out;
    if(!engine_usable(engine))return -1;
    stt_b_pause();
    pid_t pid=stt_exec_box(engine,&in,&out);
    if(pid<0)return -1;
    worker=pid;netfd=out;
    return in;
}

// M11: a file of several hundred MB is hashed chunk by chunk while it arrives,
// because reading it back at the end would block touch and recovery. The
// loader checks the stored bytes again before anything is executed.
static struct { int which; long pos; EVP_MD_CTX *md; } stt_up;
static int stt_up_add(int which,long offset,const unsigned char *data,size_t size){
    if(!offset){
        EVP_MD_CTX_free(stt_up.md);
        stt_up.md=EVP_MD_CTX_new();stt_up.which=which;stt_up.pos=0;
        if(!stt_up.md || EVP_DigestInit_ex(stt_up.md,EVP_sha256(),NULL)!=1)return 0;
    }
    if(!stt_up.md || stt_up.which!=which || stt_up.pos!=offset || EVP_DigestUpdate(stt_up.md,data,size)!=1)return 0;
    stt_up.pos+=size;
    return 1;
}
static int stt_up_final(unsigned char digest[32]){
    unsigned len=0;
    int ok=stt_up.md && EVP_DigestFinal_ex(stt_up.md,digest,&len)==1 && len==32;
    EVP_MD_CTX_free(stt_up.md);stt_up.md=NULL;
    return ok;
}
// Signed USB chunk: kind ('E' engine, 'M' model, 'B' and 'N' for
// Parakeet, 'C' and 'O' for tinyasr), offset (4 bytes, big
// endian), data. Offset 0 starts a fresh staging file. Each further chunk
// must continue at the current staging length. The final chunk is checked
// against the pinned SHA-256; only then the staging file replaces the
// stored one. Replies: LAB STT PART <n>, LAB STT STORED <kind> <state>,
// LAB STT ERROR <reason> [<n>].
static void stt_upload_job(const unsigned char *data,size_t size){
    char result[96];
    const char *error=NULL;
    long have=0;
    if(size<5){reply("LAB ERROR\n");return;}
    if(worker || transcribing){reply("LAB BUSY\n");return;}
    int which=data[0]=='E'?0:data[0]=='M'?1:data[0]=='B'?2:data[0]=='N'?3:data[0]=='C'?4:data[0]=='O'?5:-1;
    long offset=(long)data[1]<<24|data[2]<<16|data[3]<<8|data[4];
    size-=5;data+=5;
    if(which<0 || size>STT_CHUNK || offset+(long)size>stt_files[which].size){reply("LAB STT ERROR RANGE 0\n");return;}
    const struct stt_file *f=&stt_files[which];
    char tmp[16];
    snprintf(tmp,sizeof tmp,".%s-new",f->name);
#ifndef LAB_TEST
    if(mounted || storage_mount(1)){reply("LAB STT ERROR STORAGE 0\n");return;}
    mounted=1;
#endif
    int root=open(STORAGE_MOUNT,O_DIRECTORY|O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
    int dir=root<0?-1:stt_dir(root,1),fd=-1,stored=0;
    if(dir<0){error="STORAGE";goto done;}
    if(!offset){
        unlinkat(dir,tmp,0);
        struct statvfs space;
        if(which>=2 && (fstatvfs(dir,&space) || (unsigned long long)space.f_bavail*space.f_frsize<(unsigned long long)f->size)){
            error="SPACE";goto done;
        }
        fd=openat(dir,tmp,O_RDWR|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);
    }else fd=openat(dir,tmp,O_RDWR|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
    struct stat st;
    if(fd<0 || fstat(fd,&st) || !S_ISREG(st.st_mode) || st.st_uid!=geteuid() || st.st_nlink!=1 ||
       (st.st_mode&07777)!=0600){error=offset?"OFFSET":"STORAGE";goto done;}
    have=st.st_size;
    if(have!=offset || (which>=2 && !stt_up_add(which,offset,data,size))){error="OFFSET";goto done;}
    for(size_t w=0;w<size;){
        ssize_t n=pwrite(fd,data+w,size-w,offset+w);
        if(n<0 && errno==EINTR)continue;
        if(n<=0){
            // A full partition must not keep hundreds of MB of an unusable rest.
            if(which>=2){unlinkat(dir,tmp,0);have=0;}
            error="WRITE";goto done;
        }
        w+=n;
    }
    have=offset+size;
    if(have<f->size){
        if(fsync(fd))error="WRITE";
        goto done;
    }
    unsigned char digest[32];
    if(fsync(fd) || lseek(fd,0,SEEK_SET)){error="WRITE";goto done;}
    if((which<2?stt_copy(fd,-1,digest)!=f->size:!stt_up_final(digest)) || !stt_hash_ok(digest,f->sha)){
        unlinkat(dir,tmp,0);have=0;error="HASH";goto done;
    }
    if(renameat(dir,tmp,dir,f->name) || fsync(dir)){error="WRITE";goto done;}
    stored=1;
done:
    if(fd>=0)close(fd);
    if(dir>=0)close(dir);
    if(root>=0)close(root);
#ifndef LAB_TEST
    if(umount(STORAGE_MOUNT))error="UNMOUNT";
    else mounted=0;
#endif
    if(stored && !error){
        if(which<2)stt_load(&stt_a);
        else if(which>=4)stt_load(&stt_c);
        else{
            // Nothing is loaded unless Parakeet is selected and was unusable.
            if(stt_b_state!=STT_READY && stt_b_state!=STT_LOADING)stt_b_state=STT_MISSING;
            stt_b_scan();
            if(stt_engine==ENGINE_PARAKEET && stt_b_state==STT_INSTALLED)stt_b_begin();
        }
        snprintf(result,sizeof result,"LAB STT STORED %c %s\n",f->kind,stt_name(which<2?stt_state:which<4?stt_b_state:stt_c_state));
    }else if(error)snprintf(result,sizeof result,"LAB STT ERROR %s %ld\n",error,have);
    else snprintf(result,sizeof result,"LAB STT PART %ld\n",have);
    reply(result);
}
// Status and the last measurements, or "L" to load missing RAM copies.
// M12: "T2", "T4" or "T6" sets the threads of the next Parakeet runs, only
// between turns with the microphone closed. New fields are appended; the
// whole line stays below the 512 bytes a client accepts.
static void stt_status_job(const unsigned char *data,size_t size){
    if(size==2 && data[0]=='T' && stt_threads_ok(data[1]-'0')){
        if(worker || transcribing || voice_asking || speaking || lab_voice_listening() || lab_wake_on() ||
           lab_wake_busy() || lab_speak_busy()){reply("LAB BUSY\n");return;}
        stt_b_threads=data[1]-'0';
        size=0;
    }
    if(size>1 || (size==1 && data[0]!='L')){reply("LAB ERROR\n");return;}
    if(size==1){
        if(worker || transcribing){reply("LAB BUSY\n");return;}
        stt_load(&stt_a);
        stt_load(&stt_c);
    }
    int bat,temp;
    stt_sensors(&bat,&temp);
    char result[512];
    int n=snprintf(result,sizeof result,"LAB STT %s runs=%d fails=%d code=%d latency_ms=%ld load_ms=%ld "
        "infer_ms=%ld worker_ms=%ld rss_kb=%ld bat=%d/%d/%d temp=%d/%d/%d "
        "engine=%s last=%s parakeet=%s copy=%d%% copy_ms=%ld avail_mib=%ld run_avail_mib=%ld "
        "threads=%d threads_set=%d clip_ms=%ld trim_ms=%ld pause_ms=%ld start_ms=%ld text_ms=%ld show_ms=%ld "
        "lead=%d/%d/%d/%d/%d tinyasr=%s\n",
        stt_state_name(),stt_runs,stt_fails,stt_stat.code,stt_stat.latency,stt_stat.load,
        stt_stat.infer,stt_stat.worker_ms,stt_stat.rss_kb,stt_stat.bat0,stt_stat.bat1,bat,
        stt_stat.temp0,stt_stat.temp1,temp,engine_names[stt_engine],
        !stt_runs?"NONE":engine_names[stt_stat.engine],stt_name(stt_b_state),stt_b_percent(),
        stt_b_copy_ms,stt_mem_available(),stt_stat.mem_mib,
        stt_runs?stt_stat.threads:-1,stt_b_threads,stt_stat.clip_ms,stt_stat.trim_ms,stt_stat.pause_ms,
        stt_stat.start_ms,stt_stat.text_ms,stt_stat.show_ms,
        stt_stat.lead[0],stt_stat.lead[1],stt_stat.lead[2],stt_stat.lead[3],stt_stat.lead[4],stt_name(stt_c_state));
    reply(n>0 && n<(int)sizeof result?result:"LAB ERROR\n");
}
