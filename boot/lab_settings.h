// Settings that survive a restart: everything a person changes on the settings
// page (TRANSCRIPTION, ENGINE, INTELLIGENCE, INPUT, REPLIES, the taught word
// "Computer") and the threads. One file next to the profile in USERDATA.
//
// Since 2.26: all of them, also OPENAI and AUTO.
// Only a person's own choice is stored, never a default or a fallback, so
// MAJEL still never turns to OPENAI by itself. A stored AUTO opens the
// microphone only after the PIN, see auto_restore() in lab.c.
//
// The word is stored as spectral features, never as audio. The file is not
// encrypted: only root can read it, like the models. A missing, damaged or
// older file means defaults and never stops the start.
#define SETTINGS_FILE "settings.v1"
enum { SETTINGS_WORD=17304, SETTINGS_CHECK=500 };
struct settings {
    char magic[8];
    // engine: 0 no choice, else 1+ENGINE_*. 2.25 wrote flags 0 or 1, REPLIES
    // only: such a file stays valid and means no choice for the others.
    unsigned char engine,threads,flags,word;
    unsigned char features[SETTINGS_WORD];
    unsigned char sha[32];
};
_Static_assert(sizeof(struct settings)==8+4+SETTINGS_WORD+32,"no padding in the file");
enum { FLAG_REPLIES=1, FLAG_AUTO=2, FLAG_ROUTE=2, FLAG_AI=4 };     // the last two: shifts
static struct settings set_saved,set_seen;
// Chosen by a person, as in the file. set_route and set_ai (lab.c): 0 no choice.
static int set_engine;
static long set_next;
// What the file would say now. Without a complete word the stored one stays.
static void settings_now(struct settings *s){
    memset(s,0,sizeof *s);
    memcpy(s->magic,"MAJELS1",8);
    s->engine=set_engine;s->threads=stt_b_threads;
    s->flags=(lab_wake_replies()?FLAG_REPLIES:0)|(auto_on?FLAG_AUTO:0)|set_route<<FLAG_ROUTE|set_ai<<FLAG_AI;
    s->word=lab_wake_word(s->features,sizeof s->features);
    if(!s->word && set_saved.word){
        s->word=1;memcpy(s->features,set_saved.features,sizeof s->features);
    }
    SHA256((unsigned char*)s,offsetof(struct settings,sha),s->sha);
}
static int settings_dir(int root){
    char id[33];
    if(root<0 || storage_marker(root,0,id))return -1;
    return openat(root,"tp-phone",O_DIRECTORY|O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
}
// Before the engine is chosen. 0: there is a file that cannot be used.
static int settings_load(void){
    static struct settings s;
    int ok=1;
    settings_now(&set_saved);
#ifndef LAB_TEST
    if(mounted || storage_mount(0))return 1;        // named by profile_why
    mounted=1;
#endif
    int root=open(STORAGE_MOUNT,O_DIRECTORY|O_RDONLY|O_NOFOLLOW|O_CLOEXEC),dir=settings_dir(root);
    int fd=dir<0?-1:openat(dir,SETTINGS_FILE,O_RDONLY|O_NONBLOCK|O_NOFOLLOW|O_CLOEXEC);
    if(dir>=0 && fd<0)ok=errno==ENOENT;
    if(fd>=0){
        struct stat st;
        unsigned char sha[32];
        ok=!fstat(fd,&st) && S_ISREG(st.st_mode) && st.st_uid==geteuid() && st.st_nlink==1 &&
            (st.st_mode&07777)==0600 && st.st_size==sizeof s && read(fd,&s,sizeof s)==sizeof s &&
            SHA256((unsigned char*)&s,offsetof(struct settings,sha),sha) && !memcmp(sha,s.sha,32) &&
            !memcmp(s.magic,"MAJELS1",8) && s.engine<=1+ENGINE_PARAKEET && stt_threads_ok(s.threads) &&
            s.flags<64 && (s.flags>>FLAG_ROUTE&3)<3 && (s.flags>>FLAG_AI&3)<3 && s.word<=1 && (!s.word || lab_wake_word_set(s.features,sizeof s.features));
        close(fd);
    }
    if(dir>=0)close(dir);
    if(root>=0)close(root);
#ifndef LAB_TEST
    if(!umount(STORAGE_MOUNT))mounted=0;
#endif
    if(fd>=0 && ok){
        set_engine=s.engine;stt_b_threads=s.threads;
        set_route=s.flags>>FLAG_ROUTE&3;set_ai=s.flags>>FLAG_AI&3;
        auto_on=!!(s.flags&FLAG_AUTO);
        lab_wake_set_replies(s.flags&FLAG_REPLIES);
        settings_now(&set_saved);
    }
    return ok;
}
// The old file stays until the new one is complete on the disk.
static int settings_write(const struct settings *s){
    int ok=0;
#ifndef LAB_TEST
    if(storage_mount(1))return 0;
    mounted=1;
#endif
    int root=open(STORAGE_MOUNT,O_DIRECTORY|O_RDONLY|O_NOFOLLOW|O_CLOEXEC),dir=settings_dir(root);
    if(dir>=0){
        unlinkat(dir,".settings-new",0);            // left by a power cut
        int fd=openat(dir,".settings-new",O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);
        ok=fd>=0 && write(fd,s,sizeof *s)==sizeof *s && !fsync(fd);
        if(fd>=0 && close(fd))ok=0;
        if(ok)ok=!renameat(dir,".settings-new",dir,SETTINGS_FILE) && !fsync(dir);
        if(!ok)unlinkat(dir,".settings-new",0);
        close(dir);
    }
    if(root>=0)close(root);
#ifndef LAB_TEST
    if(umount(STORAGE_MOUNT))ok=0;
    else mounted=0;
#endif
    return ok;
}
// Write a change once. A failed write is named and not repeated until the next
// change. 0 only if this call failed.
static int settings_save(void){
    settings_now(&set_seen);
    if(!memcmp(&set_seen,&set_saved,sizeof set_seen))return 1;
    stt_b_pause();                                  // a running copy goes on by itself
#ifndef LAB_TEST
    if(mounted)return 1;                            // busy, the next pass asks again
#endif
    set_saved=set_seen;
    return settings_write(&set_seen);
}
// Main loop, twice a second and never next to an open microphone, playback
// or a program: writing may take longer than a sound buffer lasts.
static void settings_step(void){
    long t=now();
    if(t<set_next || child || lab_voice_listening() || lab_wake_busy() || lab_speak_busy())return;
    set_next=t+SETTINGS_CHECK;
    if(!settings_save())lab_note("SETTINGS NOT SAVED");
}
