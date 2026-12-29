// Read-only camera probe for the hero2lte kernel. Not part of the boot image.
// Prints node names, V4L2 formats and at most one captured frame's size.
// Never prints pixel bytes, passwords or the contents of a frame.
typedef unsigned int u32;
typedef unsigned char u8;
typedef unsigned short u16;
static long call(long n,long a,long b,long c,long d,long e,long f){
    register long x0 asm("x0")=a,x1 asm("x1")=b,x2 asm("x2")=c;
    register long x3 asm("x3")=d,x4 asm("x4")=e,x5 asm("x5")=f,x8 asm("x8")=n;
    asm volatile("svc 0":"+r"(x0):"r"(x1),"r"(x2),"r"(x3),"r"(x4),"r"(x5),"r"(x8):"memory","cc");
    return x0;
}
#define sys(n,a,b,c) call(n,(long)(a),(long)(b),(long)(c),0,0,0)
static void memzero(void *p,int n){volatile u8 *d=p;while(n-->0)*d++=0;}
static void wr(const char *s){int n=0;while(s[n])n++;sys(64,1,s,n);}
static void nl(void){wr("\n");}
static void wru(unsigned v){char b[10];int i=10;do b[--i]='0'+v%10;while(v/=10);sys(64,1,b+i,10-i);}
static void wrx(u32 v){char b[8];for(int i=7;i>=0;i--){unsigned d=(v>>(i*4))&15;b[7-i]=d<10?'0'+d:'a'+d-10;}sys(64,1,b,8);}
static void errno_line(const char *what,long rc){wr(what);wr(" errno ");wru((unsigned)(-rc));nl();}
static int printable(unsigned c){return c>=32 && c<127;}
static void wr_fourcc(u32 f){char b[4];for(int i=0;i<4;i++){unsigned c=(f>>(8*i))&255;b[i]=printable(c)?c:'.';}sys(64,1,b,4);}
static int starts(const char *s,const char *p){while(*p)if(*p++!=*s++)return 0;return 1;}
static int contains(const char *s,int n,const char *lit){
    int m=0;while(lit[m])m++;
    for(int i=0;i+m<=n;i++){
        int j=0;while(j<m && s[i+j]==lit[j])j++;
        if(j==m)return 1;
    }
    return 0;
}
static char lower(char c){return c>='A' && c<='Z'?c+32:c;}

// Linux 3.18 uapi, aarch64. The ioctl number carries the struct size, so a
// mismatch fails with ENOTTY instead of writing past the buffer.
struct v4l2_capability{u8 driver[16],card[32],bus_info[32];u32 version,capabilities,device_caps,reserved[3];};
struct v4l2_pix_format{u32 width,height,pixelformat,field,bytesperline,sizeimage,colorspace,priv,flags;};
struct v4l2_plane_pix_format{u32 sizeimage;u16 bytesperline,reserved[7];} __attribute__((packed));
struct v4l2_pix_format_mplane{
    u32 width,height,pixelformat,field,colorspace;
    struct v4l2_plane_pix_format plane_fmt[8];
    u8 num_planes,flags,reserved[10];
} __attribute__((packed));
struct v4l2_rect{int left,top;u32 width,height;};
struct v4l2_clip{struct v4l2_rect c;struct v4l2_clip *next;};
struct v4l2_window{struct v4l2_rect w;u32 field,chromakey;struct v4l2_clip *clips;u32 clipcount;void *bitmap;u8 global_alpha;};
struct v4l2_format{
    u32 type;
    union{
        struct v4l2_pix_format pix;
        struct v4l2_pix_format_mplane pix_mp;
        struct v4l2_window win;
        u8 raw_data[200];
    } fmt;
};
struct v4l2_fmtdesc{u32 index,type,flags;u8 description[32];u32 pixelformat,reserved[4];};
struct v4l2_frmsize_stepwise{u32 min_width,max_width,step_width,min_height,max_height,step_height;};
struct v4l2_frmsizeenum{
    u32 index,pixel_format,type;
    union{struct{u32 width,height;} discrete;struct v4l2_frmsize_stepwise stepwise;} u;
    u32 reserved[2];
};
struct v4l2_requestbuffers{u32 count,type,memory,reserved[2];};
struct v4l2_timeval{long sec,usec;};
struct v4l2_timecode{u32 type,flags;u8 frames,seconds,minutes,hours,userbits[4];};
struct v4l2_plane{u32 bytesused,length;union{u32 mem_offset;unsigned long userptr;int fd;} m;u32 data_offset,reserved[11];};
struct v4l2_buffer{
    u32 index,type,bytesused,flags,field;
    struct v4l2_timeval timestamp;
    struct v4l2_timecode timecode;
    u32 sequence,memory;
    union{u32 offset;unsigned long userptr;struct v4l2_plane *planes;int fd;} m;
    u32 length,reserved2,reserved;
};
_Static_assert(sizeof(struct v4l2_capability)==104,"capability");
_Static_assert(sizeof(struct v4l2_pix_format)==36,"pix");
_Static_assert(sizeof(struct v4l2_fmtdesc)==64,"fmtdesc");
_Static_assert(sizeof(struct v4l2_frmsizeenum)==44,"frmsize");
_Static_assert(sizeof(struct v4l2_requestbuffers)==20,"reqbufs");
_Static_assert(sizeof(struct v4l2_plane)==64,"plane");
_Static_assert(sizeof(struct v4l2_buffer)==88,"buffer");
_Static_assert(sizeof(struct v4l2_format)==208,"format");
_Static_assert(__builtin_offsetof(struct v4l2_format,fmt.pix.width)==8,"pix offset");
_Static_assert(__builtin_offsetof(struct v4l2_format,fmt.pix_mp.num_planes)==188,"mplane offset");
#define IOC(dir,nr,size) ((u32)(((dir)<<30)|((size)<<16)|((u32)'V'<<8)|(nr)))
#define VIDIOC_QUERYCAP IOC(2,0,104)
#define VIDIOC_ENUM_FMT IOC(3,2,64)
#define VIDIOC_G_FMT IOC(3,4,208)
#define VIDIOC_S_FMT IOC(3,5,208)
#define VIDIOC_REQBUFS IOC(3,8,20)
#define VIDIOC_QUERYBUF IOC(3,9,88)
#define VIDIOC_QBUF IOC(3,15,88)
#define VIDIOC_DQBUF IOC(3,17,88)
#define VIDIOC_STREAMON IOC(1,18,4)
#define VIDIOC_STREAMOFF IOC(1,19,4)
#define VIDIOC_ENUM_FRAMESIZES IOC(3,74,44)
enum{CAP=1,MPLANE=9,MAX_FMT=8,MAX_SIZE=8,FRAME_CAP=2*1024*1024};

static void text_field(const char *label,const u8 *s,int n){
    char out[64];
    int i=0;
    wr(label);
    while(i<n && s[i] && i<63){out[i]=printable(s[i])?s[i]:'.';i++;}
    out[i]=0;wr(out);nl();
}
static void remember_video(const char *label);
static void list_dir(const char *path,const char *prefix){
    static u8 buf[8192] __attribute__((aligned(8)));
    /* O_DIRECTORY came back as EINVAL on this kernel. A plain read open is enough. */
    int fd=sys(56,-100,path,0);
    if(fd<0){wr("open ");errno_line(path,fd);return;}
    for(;;){
        long n=sys(61,fd,buf,sizeof buf);
        if(!n)break;
        if(n<0){wr("getdents ");errno_line(path,n);break;}
        for(long off=0;off<n;){
            unsigned short reclen=buf[off+16]|((unsigned short)buf[off+17]<<8);
            char *name=(char*)buf+off+19;
            int max,nlen=0;
            char label[65];
            if(reclen<20 || off+reclen>n)break;
            max=reclen-19;
            while(nlen<max && nlen<64 && name[nlen]){label[nlen]=name[nlen];nlen++;}
            label[nlen]=0;
            if(label[0] && label[0]!='.' && (!prefix || starts(label,prefix))){
                wr(path);wr("/");wr(label);nl();
                remember_video(label);
            }
            off+=reclen;
        }
    }
    sys(57,fd,0,0);
}
static int videos[96];
static int video_n;
static void remember_video(const char *label){
    int n=0;
    const char *s=label;
    if(!starts(label,"video"))return;
    s+=5;
    if(!*s)return;
    while(*s){
        if(*s<'0' || *s>'9')return;
        n=n*10+(*s-'0');
        if(n>999)return;
        s++;
    }
    for(int i=0;i<video_n;i++)if(videos[i]==n)return;
    if(video_n<(int)(sizeof videos/sizeof videos[0]))videos[video_n++]=n;
}
static void sort_videos(void){
    for(int i=1;i<video_n;i++){
        int v=videos[i],j=i;
        while(j>0 && videos[j-1]>v){videos[j]=videos[j-1];j--;}
        videos[j]=v;
    }
}
static void dev_path(char *d,const char *prefix,int n,const char *tail){
    int i=0;
    while(prefix[i]){d[i]=prefix[i];i++;}
    if(n>=100)d[i++]='0'+n/100;
    if(n>=10)d[i++]='0'+(n/10)%10;
    d[i++]='0'+n%10;
    if(tail)while(*tail)d[i++]=*tail++;
    d[i]=0;
}
static int read_text(const char *path,char *out,int cap){
    int fd=sys(56,-100,path,0);
    long n;
    if(fd<0)return fd;
    n=sys(63,fd,out,cap-1);
    sys(57,fd,0,0);
    if(n<0)return (int)n;
    if(n>cap-1)n=cap-1;
    while(n && (out[n-1]=='\n' || out[n-1]=='\r'))n--;
    out[n]=0;
    for(int i=0;i<(int)n;i++)if(!printable((unsigned char)out[i]))out[i]='.';
    return (int)n;
}
static int interesting(const char *s,int n){
    static const char *const key[]={"camera","fimc","csis","imx","s5k","companion","ois","v4l2","mipi",0};
    char low[180];
    int m=n<179?n:179;
    for(int i=0;i<m;i++)low[i]=lower(s[i]);
    if(contains(low,m,"password") || contains(low,m,"psk=") || contains(low,m,"ssid="))return 0;
    for(int k=0;key[k];k++)if(contains(low,m,key[k]))return 1;
    return 0;
}
static char kept[80][181];
static int kept_n,kept_i;
static void keep_line(const char *s,int n){
    int m=n<180?n:180;
    if(kept_n<80)kept_n++;
    for(int i=0;i<m;i++)kept[kept_i][i]=printable((unsigned char)s[i])?s[i]:'.';
    kept[kept_i][m]=0;
    kept_i=(kept_i+1)%80;
}
static void scan_lines(const char *s,int n){
    int start=0;
    for(int i=0;i<=n;i++)if(i==n || s[i]=='\n'){
        int len=i-start;
        while(len && (s[start+len-1]=='\r' || s[start+len-1]=='\n'))len--;
        if(len>0 && interesting(s+start,len))keep_line(s+start,len);
        start=i+1;
    }
}
static void print_kept(void){
    for(int i=0;i<kept_n;i++){
        int slot=(kept_i-kept_n+i+80)%80;
        wr("kmsg ");wr(kept[slot]);nl();
    }
}
static int kmsg_read(void){
    /* A short read returns EINVAL and stays on that record. 16 KiB clears a normal line. */
    static char buf[65536];
    int fd=sys(56,-100,"/dev/kmsg",04000);
    if(fd<0){wr("open ");errno_line("/dev/kmsg",fd);return 0;}
    for(int i=0;i<8000;i++){
        long n=sys(63,fd,buf,(long)(sizeof buf-1));
        if(!n || n==-11)break;
        if(n==-32)continue;
        if(n<0){errno_line("kmsg",n);break;}
        scan_lines(buf,(int)n);
        if(i==7999)wr("kmsg truncated\n");
    }
    sys(57,fd,0,0);
    return 1;
}
static void syslog_read(void){
    static char klog[256*1024];
    long n=call(116,3,(long)klog,(long)(sizeof klog-1),0,0,0);
    if(n<0){errno_line("syslog",n);return;}
    if(n>(long)(sizeof klog-1))n=(long)(sizeof klog-1);
    scan_lines(klog,(int)n);
}
static void kernel_log(void){
    if(!kmsg_read())syslog_read();
    print_kept();
}
static u32 fourcc(char a,char b,char c,char d){return (u32)a|((u32)b<<8)|((u32)c<<16)|((u32)d<<24);}
static unsigned snap(unsigned min,unsigned max,unsigned step,unsigned want){
    if(!step)step=1;
    if(want<min)want=min;
    if(want>max)want=max;
    return min+(want-min)/step*step;
}
static int try_frame(int fd,int mplane,u32 fmt,u32 width,u32 height){
    struct v4l2_format format;
    struct v4l2_requestbuffers req;
    struct v4l2_buffer buffer;
    struct v4l2_plane planes[2];
    u8 *map=0;
    u32 map_len=0,bytes=0,nonzero=0,got=0;
    int on=0,asked=0;
    long rc;
    u32 type=mplane?MPLANE:CAP;
    memzero(&format,sizeof format);
    format.type=type;
    format.fmt.pix.width=width;
    format.fmt.pix.height=height;
    format.fmt.pix.pixelformat=fmt;
    if(mplane)format.fmt.pix_mp.num_planes=1;
    wr("s_fmt\n");
    rc=sys(29,fd,VIDIOC_S_FMT,&format);
    if(rc<0){errno_line("s_fmt",rc);return 0;}
    width=format.fmt.pix.width;height=format.fmt.pix.height;fmt=format.fmt.pix.pixelformat;
    wr("s_fmt ");wru(width);wr(" ");wru(height);wr(" ");wr_fourcc(fmt);
    if(mplane){
        u32 images=0;u8 n=format.fmt.pix_mp.num_planes;
        wr(" planes ");wru(n);
        if(!n || n>2){wr(" skip\n");return 0;}
        for(u8 i=0;i<n;i++)images+=format.fmt.pix_mp.plane_fmt[i].sizeimage;
        bytes=images;
    }else bytes=format.fmt.pix.sizeimage;
    wr(" bytes ");wru(bytes);nl();
    if(!width || !height || width>640 || height>480 || !bytes || bytes>FRAME_CAP){
        wr("frame skip size\n");return 0;
    }
    memzero(&req,sizeof req);
    req.count=1;req.type=type;req.memory=1;
    wr("reqbufs\n");
    rc=sys(29,fd,VIDIOC_REQBUFS,&req);
    if(rc<0 || !req.count){errno_line("reqbufs",rc<0?rc:-1);return 0;}
    asked=1;
    memzero(&buffer,sizeof buffer);memzero(planes,sizeof planes);
    buffer.type=type;buffer.memory=1;
    if(mplane){buffer.m.planes=planes;buffer.length=format.fmt.pix_mp.num_planes;}
    wr("querybuf\n");
    rc=sys(29,fd,VIDIOC_QUERYBUF,&buffer);
    if(rc<0){errno_line("querybuf",rc);goto out;}
    map_len=mplane?planes[0].length:buffer.length;
    if(!map_len || map_len>FRAME_CAP){wr("frame skip map\n");goto out;}
    wr("mmap\n");
    rc=call(222,0,map_len,1,1,fd,mplane?planes[0].m.mem_offset:buffer.m.offset);
    if(rc<0){errno_line("mmap",rc);goto out;}
    map=(u8*)rc;
    memzero(&buffer,sizeof buffer);
    buffer.type=type;buffer.memory=1;buffer.index=0;
    if(mplane){buffer.m.planes=planes;buffer.length=format.fmt.pix_mp.num_planes;}
    wr("qbuf\n");
    rc=sys(29,fd,VIDIOC_QBUF,&buffer);
    if(rc<0){errno_line("qbuf",rc);goto out;}
    wr("streamon\n");
    rc=sys(29,fd,VIDIOC_STREAMON,&type);
    if(rc<0){errno_line("streamon",rc);goto out;}
    on=1;
    {
        struct{int fd;short events,revents;} pfd={fd,1,0};
        struct{long sec,nsec;} ts={2,0};
        rc=call(73,(long)&pfd,1,(long)&ts,0,0,0);
        if(rc<=0 || !(pfd.revents&1)){
            wr(rc<0?"poll errno ":"frame none");
            if(rc<0)wru((unsigned)(-rc));
            else if(pfd.revents){wr(" revents ");wru((unsigned short)pfd.revents);}
            nl();goto out;
        }
    }
    memzero(&buffer,sizeof buffer);
    buffer.type=type;buffer.memory=1;
    if(mplane){buffer.m.planes=planes;buffer.length=format.fmt.pix_mp.num_planes;}
    rc=sys(29,fd,VIDIOC_DQBUF,&buffer);
    if(rc<0){errno_line("dqbuf",rc);goto out;}
    bytes=mplane?planes[0].bytesused:buffer.bytesused;
    {
        u32 look=bytes && bytes<4096?bytes:4096;
        if(look>map_len)look=map_len;
        for(u32 i=0;i<look;i++)if(map[i])nonzero++;
    }
    wr("frame bytes ");wru(bytes);wr(" nonzero ");wru(nonzero);nl();
    got=bytes>0;
out:
    if(on)sys(29,fd,VIDIOC_STREAMOFF,&type);
    if(map)call(215,(long)map,map_len,0,0,0,0);
    if(asked){memzero(&req,sizeof req);req.type=type;req.memory=1;sys(29,fd,VIDIOC_REQBUFS,&req);}
    return got;
}
static int rank_fmt(u32 f){
    if(f==fourcc('G','R','E','Y'))return 3;
    if(f==fourcc('N','V','1','2'))return 2;
    if(f==fourcc('Y','U','Y','V'))return 1;
    return 0;
}
static char pick_path[80];
static int pick_rank,pick_mplane;
static u32 pick_fmt,pick_w,pick_h;
static int name_rank(const char *name){
    char low[80];
    int n=0;
    while(name[n] && n<79){low[n]=lower(name[n]);n++;}
    if(contains(low,n,"mfc") || contains(low,n,"jpeg") || contains(low,n,"scaler") || contains(low,n,"rotator"))return 0;
    if(contains(low,n,"fimc") || contains(low,n,"sensor") || contains(low,n,"3aa") || contains(low,n,"isp")
        || contains(low,n,"mcsc") || contains(low,n,"preview") || contains(low,n,"capture") || contains(low,n,"camera"))return 3;
    return 1;
}
static int sysfs_video(int n,char *name){
    char path[80],text[80];
    int nr,i;
    name[0]=0;
    dev_path(path,"/sys/class/video4linux/video",n,"/name");
    nr=read_text(path,text,(int)sizeof text);
    if(nr==-2)return 0;
    wr("sysfs video");wru((unsigned)n);wr(" ");
    if(nr<0){wr("errno ");wru((unsigned)(-nr));nl();return 1;}
    wr(text);
    for(i=0;text[i] && i<79;i++)name[i]=text[i];
    name[i]=0;
    dev_path(path,"/sys/class/video4linux/video",n,"/dev");
    nr=read_text(path,text,(int)sizeof text);
    if(nr>0){wr(" dev ");wr(text);}
    nl();
    return 1;
}
static void note_dev(const char *prefix,int n){
    char path[64];
    int fd;
    dev_path(path,prefix,n,0);
    fd=sys(56,-100,path,0);
    if(fd==-2)return;
    if(fd<0){wr("open ");errno_line(path,fd);return;}
    wr("open ");wr(path);wr(" rdonly ok\n");
    sys(57,fd,0,0);
}
static void proc_devices(void){
    static char buf[4096];
    int fd=sys(56,-100,"/proc/devices",0);
    long n;
    int start=0,shown=0;
    if(fd<0){wr("open ");errno_line("/proc/devices",fd);return;}
    n=sys(63,fd,buf,(long)(sizeof buf-1));
    sys(57,fd,0,0);
    if(n<0){errno_line("/proc/devices",n);return;}
    if(n>(long)(sizeof buf-1))n=(long)(sizeof buf-1);
    for(int i=0;i<=(int)n;i++)if(i==(int)n || buf[i]=='\n'){
        int len=i-start;
        if(len>0 && (contains(buf+start,len,"video") || contains(buf+start,len,"media")
            || contains(buf+start,len,"fimc") || contains(buf+start,len,"camera"))){
            char line[100];
            int m=len<99?len:99;
            for(int j=0;j<m;j++)line[j]=printable((unsigned char)buf[start+j])?buf[start+j]:'.';
            line[m]=0;
            wr("dev ");wr(line);nl();
            if(++shown==40)break;
        }
        start=i+1;
    }
}
static int open_node(const char *path,const char *name){
    struct v4l2_capability cap;
    u32 caps,fmts[MAX_FMT],chosen=0,width=640,height=480;
    int fd,mplane=0,nfmts=0,have_fit=0,capture,output,rank;
    long rc;
    /* Announce the node before open. A hang then names the node that blocked. */
    wr("open ");wr(path);nl();
    fd=sys(56,-100,path,2);
    if(fd==-2)return 0;
    if(fd<0){
        wr("rdwr errno ");wru((unsigned)(-fd));nl();
        fd=sys(56,-100,path,0);
        if(fd==-2)return 0;
        if(fd<0){wr("rdonly errno ");wru((unsigned)(-fd));nl();return 1;}
        wr("rdonly ok\n");
    }else wr("rdwr ok\n");
    wr("node ");wr(path);nl();
    memzero(&cap,sizeof cap);
    wr("querycap\n");
    rc=sys(29,fd,VIDIOC_QUERYCAP,&cap);
    if(rc<0){errno_line("querycap",rc);sys(57,fd,0,0);return 2;}
    text_field("driver ",cap.driver,16);
    text_field("card ",cap.card,32);
    caps=cap.capabilities;
    wr("caps ");wrx(caps);wr(" dev ");wrx(cap.device_caps);nl();
    if(caps&0x80000000)caps=cap.device_caps;
    capture=(caps&1) || (caps&0x1000);
    output=(caps&2) || (caps&0x2000);
    if(!capture){wr("skip not capture\n");sys(57,fd,0,0);return 2;}
    /* Scaler and codec nodes advertise a capture plane together with an output. */
    if((caps&0x8000) || (caps&0x4000) || output){wr("skip m2m\n");sys(57,fd,0,0);return 2;}
    mplane=!(caps&1) && (caps&0x1000);
    for(u32 index=0;index<MAX_FMT;index++){
        struct v4l2_fmtdesc desc;
        memzero(&desc,sizeof desc);
        desc.index=index;desc.type=mplane?MPLANE:CAP;
        rc=sys(29,fd,VIDIOC_ENUM_FMT,&desc);
        if(rc<0)break;
        fmts[nfmts++]=desc.pixelformat;
        wr("fmt ");wru(index);wr(" ");wr_fourcc(desc.pixelformat);nl();
    }
    if(!nfmts){wr("no format\n");sys(57,fd,0,0);return 2;}
    chosen=fmts[0];
    for(int i=0;i<nfmts;i++)if(rank_fmt(fmts[i])>rank_fmt(chosen))chosen=fmts[i];
    for(u32 index=0;index<MAX_SIZE;index++){
        struct v4l2_frmsizeenum size;
        u32 w,h,area;
        memzero(&size,sizeof size);
        size.index=index;size.pixel_format=chosen;
        rc=sys(29,fd,VIDIOC_ENUM_FRAMESIZES,&size);
        if(rc<0)break;
        wr("size ");wru(index);wr(" ");
        if(size.type==1){w=size.u.discrete.width;h=size.u.discrete.height;wru(w);wr(" ");wru(h);nl();}
        else{
            w=snap(size.u.stepwise.min_width,size.u.stepwise.max_width,size.u.stepwise.step_width,640);
            h=snap(size.u.stepwise.min_height,size.u.stepwise.max_height,size.u.stepwise.step_height,480);
            wru(size.u.stepwise.min_width);wr("-");wru(size.u.stepwise.max_width);wr(" ");
            wru(size.u.stepwise.min_height);wr("-");wru(size.u.stepwise.max_height);nl();
        }
        area=w>4096 || h>4096?0xffffffff:w*h;
        if(w && h && w<=640 && h<=480 && area>=(have_fit?width*height:0)){width=w;height=h;have_fit=1;}
    }
    rank=name_rank(name);
    if(rank>pick_rank){
        int i=0;
        while(path[i] && i<79){pick_path[i]=path[i];i++;}
        pick_path[i]=0;
        pick_rank=rank;pick_mplane=mplane;pick_fmt=chosen;pick_w=width;pick_h=height;
        wr("candidate ");wr(pick_path);nl();
    }
    sys(57,fd,0,0);
    return 2;
}
void _start(void){
    struct{char sysname[65],nodename[65],release[65],version[65],machine[65],domain[65];} uts;
    int saw_node=0,saw_sysfs=0,opened=0,delivered=0,tried=0;
    memzero(&uts,sizeof uts);
    wr("=== Camera ===\n");
    if(!call(160,(long)&uts,0,0,0,0,0)){wr("kernel ");wr(uts.release);nl();}
    list_dir("/dev","video");
    list_dir("/dev","media");
    list_dir("/sys/class/video4linux",0);
    sort_videos();
    wr("nodes ");wru((unsigned)video_n);nl();
    proc_devices();
    for(int i=0;i<video_n;i++){
        char path[80],name[80];
        int rc;
        if(sysfs_video(videos[i],name))saw_sysfs=1;
        dev_path(path,"/dev/video",videos[i],0);
        /* QUERYCAP on video130 (exynos-fimc-is-i0s) reset the USB device. */
        if(videos[i]>=130){wr("skip ioctl ");wr(path);nl();saw_node=1;continue;}
        rc=open_node(path,name);
        if(rc)saw_node=1;
        if(rc==2)opened++;
    }
    kernel_log();
    if(pick_path[0]){
        int fd;
        wr("stream ");wr(pick_path);nl();
        fd=sys(56,-100,pick_path,2);
        if(fd<0)errno_line("stream open",fd);
        else{
            tried=1;
            if(try_frame(fd,pick_mplane,pick_fmt,pick_w,pick_h))delivered=1;
            sys(57,fd,0,0);
        }
    }
    for(int i=0;i<8;i++)note_dev("/dev/media",i);
    for(int i=0;i<16;i++)note_dev("/dev/v4l-subdev",i);
    if(!saw_node && !saw_sysfs)wr("result no-node\n");
    else if(delivered)wr("result frame\n");
    else if(tried)wr("result no-frame\n");
    else if(!opened)wr("result open-rejected\n");
    else wr("result no-capture\n");
    wr("=== End ===\n");
    call(93,0,0,0,0,0,0);
}
