// Fixed USERDATA partition on this hero2lte. Never format or change its layout.
#include <sys/stat.h>
#include <sys/statvfs.h>
#ifndef LAB_TEST
#include <sys/mount.h>
#include <sys/sysmacros.h>
#define STORAGE_PARENT "/run/storage"
#define STORAGE_MOUNT STORAGE_PARENT "/data"
static int storage_meta(const char *path,const char *expected){
    char buf[1024];
    int fd=open(path,O_RDONLY|O_CLOEXEC);
    if(fd<0)return 0;
    ssize_t n=read(fd,buf,sizeof buf-1);
    close(fd);
    if(n<=0)return 0;
    buf[n]=0;
    return strstr(buf,expected)!=NULL;
}
static const char *storage_mount(int create){
    if(!storage_meta("/sys/class/block/sda18/uevent","\nPARTNAME=USERDATA\n") ||
       !storage_meta("/sys/class/block/sda18/start","10020864\n") ||
       !storage_meta("/sys/class/block/sda18/size","52428800\n"))return "DEVICE";
    const char *dev="/dev/block/sda18";
    struct stat st;
    if(lstat(dev,&st))dev="/dev/sda18";
    if(lstat(dev,&st) || !S_ISBLK(st.st_mode) || major(st.st_rdev)!=259 || minor(st.st_rdev)!=2)return "NODE";
    unsigned char buf[4096];
    int fd=open(dev,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
    if(fd<0)return "OPEN";
    ssize_t n=pread(fd,buf,sizeof buf,0);
    close(fd);
    const unsigned char *sb=buf+1024;
    if(n!=sizeof buf || sb[56]!=0x53 || sb[57]!=0xef)return "EXT4";
    // Require EXT4_VALID_FS, no errors and no pending journal replay.
    if(sb[58]!=1 || sb[59] || (sb[96]&4))return "UNCLEAN";
    if(mkdir(STORAGE_PARENT,0700) && errno!=EEXIST)return "PARENT";
    if(mkdir(STORAGE_MOUNT,0700) && errno!=EEXIST)return "MOUNTPOINT";
    unsigned long flags=MS_NOSUID|MS_NODEV|MS_NOEXEC|MS_NOATIME;
    if(mount(dev,STORAGE_MOUNT,"ext4",flags|(create?0:MS_RDONLY),
             create?"errors=remount-ro":"noload"))return "MOUNT";
    return NULL;
}
#else
#define STORAGE_MOUNT "."
#endif

static const char *storage_marker(int root,int create,char *id){
    int fresh=create && !mkdirat(root,"tp-phone",0700);
    if(create && !fresh && errno!=EEXIST)return "MKDIR";
    int dir=openat(root,"tp-phone",O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
    if(dir<0)return errno==ENOENT?"EMPTY":"DIRECTORY";
    struct stat st;
    const char *error="DIRECTORY";
    int file=-1;
    if(fstat(dir,&st) || st.st_uid!=geteuid() || (st.st_mode&07777)!=0700)goto done;
    // Existing directories are never adopted or modified.
    char marker[41]="TPLAB01 ";
    error="MARKER";
    if(fresh){
        unsigned char random[16];
        if(RAND_bytes(random,sizeof random)!=1)goto done;
        for(int i=0;i<16;i++)snprintf(marker+8+2*i,3,"%02x",random[i]);
        file=openat(dir,"lab-id",O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);
        if(file<0 || write(file,marker,40)!=40 || fsync(file) || fsync(dir) || fsync(root))goto done;
        close(file);file=-1;
    }
    file=openat(dir,"lab-id",O_RDONLY|O_NONBLOCK|O_NOFOLLOW|O_CLOEXEC);
    if(file<0 || fstat(file,&st) || !S_ISREG(st.st_mode) || st.st_uid!=geteuid() ||
       st.st_nlink!=1 || (st.st_mode&07777)!=0600 || st.st_size!=40 ||
       read(file,marker,40)!=40 || memcmp(marker,"TPLAB01 ",8) ||
       strspn(marker+8,"0123456789abcdef")!=32)goto done;
    memcpy(id,marker+8,33);
    error=NULL;
done:
    if(file>=0)close(file);
    close(dir);
    return error;
}

#ifndef LAB_TEST
static int mounted;
#endif
// M13: before a restart or power off. 1 when USERDATA is not mounted any more.
// Never waits: the caller asks again.
static void stt_b_pause(void);
static int storage_release(void){
    stt_b_pause();
#ifdef LAB_TEST
    return access("storage-busy",F_OK)!=0;
#else
    if(mounted && (!umount(STORAGE_MOUNT) || errno==EINVAL))mounted=0;
    return !mounted;
#endif
}
static void storage_job(int create){
    char result[112],id[33]={0};
    struct statvfs space;
    const char *error=NULL;
#ifndef LAB_TEST
    if(mounted){reply("LAB STORAGE ERROR UNMOUNT\n");return;}
    error=storage_mount(create);
    if(error)goto report;
    mounted=1;
#endif
    int root=open(STORAGE_MOUNT,O_DIRECTORY|O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
    if(root<0 || fstatvfs(root,&space))error="SPACE";
    else error=storage_marker(root,create,id);
    if(root>=0)close(root);
#ifndef LAB_TEST
    if(umount(STORAGE_MOUNT))error="UNMOUNT";
    else mounted=0;
report:
#endif
    if(error)snprintf(result,sizeof result,"LAB STORAGE ERROR %s\n",error);
    else snprintf(result,sizeof result,"LAB STORAGE OK %s %llu\n",id,
        (unsigned long long)space.f_bavail*space.f_frsize/1048576);
    reply(result);
}
