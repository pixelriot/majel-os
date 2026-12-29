// Scanning a Wi-Fi code with the rear camera, so the display can be seen while aiming.
// If it fails before its first picture, it is started once more, then the front camera takes over. Include from lab.c after the page
// functions. The camera runs in a process of its own (/sbin/lab-camera), only while
// the scan page is shown: display, touch and the way to recovery do not wait for it.
//
// It is only ever asked to end (SIGTERM). Killed with a running sensor, the driver
// would close its nodes in the wrong order. It ends by itself after 2 minutes.
// Pictures are shown and overwritten, nothing is stored or sent. A network from a
// code is joined first and replaces the stored one only after that worked.
#ifndef LAB_TEST
extern int unshare(int);               // musl shows it only with _GNU_SOURCE
enum { NEW_MOUNTS=0x20000 };
#endif
enum { CAMERA_VIEW=CAM_W*CAM_H, CAMERA_CODE=33+64, CAMERA_WAIT=5000, SCAN_FLASH=450 };
static pid_t camera;
static int camera_fd=-1,camera_used,camera_quit,camera_front,camera_seen,camera_again;
static long camera_asked;
static unsigned char camera_record[1+CAMERA_VIEW];
static char camera_error[33];
static unsigned char scan_plain[135];   // AUTO record of the code, until it is stored
static int scan_joining;
static long scan_since,scan_found;        // scan_found: the closed frame is shown since then
static void camera_stop(void){
    if(!camera || (camera_quit && now()-camera_asked<500))return;
    camera_quit=1;camera_asked=now();
    kill(camera,SIGTERM);
}
static int camera_start(void){
    int out[2],gate[2];
    char c;
    if(camera)return 0;
    // Its own view of the mounts must not hold USERDATA.
    stt_b_pause();
#ifndef LAB_TEST
    if(mounted)return 0;
#endif
    if(pipe(out))return 0;
    if(pipe(gate)){close(out[0]);close(out[1]);return 0;}
    fcntl(out[0],F_SETFD,FD_CLOEXEC);
    fcntl(gate[1],F_SETFD,FD_CLOEXEC);      // closed by exec: the gate opens
    pid_t pid=fork();
    if(!pid){
        if(prctl(PR_SET_PDEATHSIG,SIGTERM,0,0,0) || getppid()==1)_exit(126);
#ifndef LAB_TEST
        if(unshare(NEW_MOUNTS))_exit(126);
#endif
        if(dup2(out[1],1)<0)_exit(125);
        for(int i=3;i<256;i++)if(i!=gate[1])close(i);
#ifdef LAB_TEST
        execl("./camera-test","camera-test",camera_front?"front":"rear",(char*)0);
#else
        execl("/sbin/lab-camera","lab-camera",camera_front?"front":"rear",(char*)0);
#endif
        _exit(127);
    }
    close(out[1]);close(gate[1]);
    // Until exec, a few milliseconds: then the copy of the mounts is made.
    if(pid>0)while(read(gate[0],&c,1)<0 && errno==EINTR){}
    close(gate[0]);
    if(pid<0){close(out[0]);return 0;}
    fcntl(out[0],F_SETFL,O_NONBLOCK);
    camera=pid;camera_fd=out[0];
    camera_used=camera_quit=camera_seen=0;
    camera_error[0]=0;
    return 1;
}
static int scan_hex(char *to,const unsigned char *from,int n){
    for(int i=0;i<n;i++)snprintf(to+2*i,3,"%02x",from[i]);
    return 2*n;
}
// Name and password as the parser in the camera process left them, checked again.
static int scan_accept(const char *ssid,const char *pass){
    unsigned char key[32];
    int n=strnlen(ssid,33),m=strnlen(pass,64),ok=n>0 && n<33 && m>=8 && m<64;
    if(ok)ok=PKCS5_PBKDF2_HMAC_SHA1(pass,m,(const unsigned char*)ssid,n,4096,sizeof key,key)==1;
    OPENSSL_cleanse(scan_plain,sizeof scan_plain);
    if(ok){
        char *p=(char*)scan_plain;
        memcpy(p,"AUTO ",5);p+=5;
        p+=scan_hex(p,(const unsigned char*)ssid,n);
        *p++=' ';
        scan_hex(p,key,sizeof key);
        scan_joining=0;scan_since=now();
    }
    OPENSSL_cleanse(key,sizeof key);
    return ok;
}
// Back to the WI-FI page with the reason.
static void scan_failed(const char *why){
    page_show(PAGE_WIFI);
    // The camera's own words are for the log (lab.py camera-log), not for the person.
    lab_answer(!strcmp(why,"NO WI-FI CODE FOUND")?"NO WI-FI CODE FOUND. TRY AGAIN.":
        !strcmp(why,"CODE NOT USABLE")?"THIS CODE CANNOT BE USED. TRY ANOTHER ONE.":
        camera_seen?"THE CAMERA STOPPED. TRY AGAIN.":"THE CAMERA DID NOT START. TRY AGAIN.");
}
static int camera_length(int type){return type=='V'?CAMERA_VIEW:type=='Q'?CAMERA_CODE:type=='N' || type=='E'?32:-1;}
// Texts come from the camera process: only what the font has, nothing else.
static void camera_text(char *to){
    int i=0;
    for(;i<32 && camera_record[1+i];i++){
        unsigned char c=camera_record[1+i];
        to[i]=(c>='A' && c<='Z') || (c>='0' && c<='9') || c=='-' || c=='/'?c:' ';
    }
    to[i]=0;
}
static void camera_take(void){
    char line[33];
    if(camera_quit || page!=PAGE_SCAN)return;
    switch(camera_record[0]){
    case 'V':camera_seen=1;lab_camera_view(camera_record+1);break;
    case 'N':camera_text(line);lab_scan_hint(line);break;
    case 'E':camera_text(camera_error);break;
    case 'Q':
        if(!scan_accept((char*)camera_record+1,(char*)camera_record+34)){strcpy(camera_error,"CODE NOT USABLE");break;}
        camera_stop();
        lab_scan_found();
        scan_found=now();
        break;
    }
}
// Each pass of the main loop, also while a power action waits.
static void camera_step(void){
    int status;
    if(!camera)return;
    if(page!=PAGE_SCAN)camera_stop();
    int ended=waitpid(camera,&status,WNOHANG)==camera;
    for(int left=16;left;left--){           // a picture is at most 5 reads
        int want=camera_used?1+camera_length(camera_record[0]):1;
        ssize_t n=read(camera_fd,camera_record+camera_used,want-camera_used);
        if(n<=0)break;
        camera_used+=n;
        if(camera_length(camera_record[0])<0){camera_stop();camera_used=0;break;}
        if(camera_used==1+camera_length(camera_record[0])){
            camera_take();
            OPENSSL_cleanse(camera_record,camera_used);
            camera_used=0;
        }
    }
    if(!ended)return;
    close(camera_fd);
    camera=0;camera_fd=-1;camera_used=0;
    OPENSSL_cleanse(camera_record,sizeof camera_record);
    if(page!=PAGE_SCAN || scan_found)return;
    if(!camera_front && !camera_seen && !camera_quit){
        if(!camera_again){
            camera_again=1;
            if(camera_start())return;
        }
        camera_front=1;
        if(camera_start()){lab_scan_hint("USING FRONT CAMERA / HOLD IT UP");return;}
    }
    scan_failed(camera_error[0]?camera_error:"CAMERA STOPPED");
}
// The service ends: the sensor first, but not at any price.
static void camera_end(void){
    long limit=now()+3000;
    page=PAGE_NONE;scan_found=0;
    OPENSSL_cleanse(scan_plain,sizeof scan_plain);
    while(camera && now()<limit){camera_step();usleep(10000);}
}
static void scan_start(void){
    if(page!=PAGE_WIFI || worker || connecting || child || locked || stage_until || scan_plain[0])return;
    if(camera){lab_answer("CAMERA IS STILL CLOSING. TRY AGAIN.");return;}
    join_tries=0;camera_front=camera_again=0;
    if(!camera_start()){lab_answer("CAMERA DID NOT START. TRY AGAIN.");return;}
    page_show(PAGE_SCAN);
}
// The stored key belongs to the old record: it is kept as it is.
static int scan_save(void){
    unsigned char blob[FULL_SIZE]="MAJEL02";
    int ok=envelope(1,OPEN_PIN,blob,scan_plain,sizeof scan_plain);
    if(ok && profile_size==FULL_SIZE)memcpy(blob+BLOB_SIZE,profile+BLOB_SIZE,AI_SIZE);
    stt_b_pause();
    return ok && profile_file('Q',blob);
}
static void scan_done(const char *say){
    OPENSSL_cleanse(scan_plain,sizeof scan_plain);
    scan_joining=0;
    auto_stored=auto_on;                    // listens again as after a start
    if(say)lab_answer(say);
}
static void scan_step(void){
    if(!scan_plain[0])return;
    if(scan_found){
        if(page==PAGE_SCAN && now()-scan_found<SCAN_FLASH)return;
        scan_found=0;
        // Left with CANCEL, the gear or the title in that moment: nothing is joined.
        if(page!=PAGE_SCAN){OPENSSL_cleanse(scan_plain,sizeof scan_plain);return;}
        page_show(PAGE_NONE);
        lab_note("CODE FOUND");
    }
    if(child || locked || stage_until || power_closing){OPENSSL_cleanse(scan_plain,sizeof scan_plain);scan_joining=0;return;}
    if(worker)return;
    if(!scan_joining){
        if(camera && now()-scan_since<CAMERA_WAIT)return;
        disconnect_wifi();
        network_job(scan_plain,strlen((char*)scan_plain),2);
        scan_joining=1;
        if(worker)return;
    }
    if(!resident){
        if(profile_size){join_tries=3;join_at=now()+1000;}
        char line[128];
        snprintf(line,sizeof line,"NOT CONNECTED. %s. %s",join_why?join_why:"WRONG PASSWORD IN THE CODE OR NO SIGNAL",
            profile_size?"THE STORED WI-FI IS KEPT.":"TRY AGAIN.");
        scan_done(line);
        return;
    }
    if(!scan_save()){scan_done("CONNECTED, BUT NOT SAVED. AFTER A RESTART THE CODE IS NEEDED AGAIN.");return;}
    if(profile_size==FULL_SIZE && !device_key[0])unlock_assistant(profile+BLOB_SIZE,OPEN_PIN);
    if(log_state!=LOG_READY)log_unlock(OPEN_PIN);
    scan_done(NULL);
    lab_note("WI-FI SAVED");
}
// Signed USB request: S opens the scan page as a tap would, E leaves it, L<number>
// lists the camera's own lines of the kernel log from that number on, 40 at a time.
// Neither a picture nor a code goes over USB, and nothing else of the log.
static void camera_log(unsigned long long from){
    static char row[8192];
    char line[260];
    int fd=open("/dev/kmsg",O_RDONLY|O_NONBLOCK|O_CLOEXEC),sent=0;
    for(int i=0;fd>=0 && i<20000 && sent<40;i++){
        ssize_t n=read(fd,row,sizeof row-1);
        if(n<0 && (errno==EPIPE || errno==EINTR))continue;
        if(n<=0)break;
        row[n]=0;
        unsigned long long seq,us;
        char *text=strchr(row,';');
        if(!text || sscanf(row,"%*u,%llu,%llu",&seq,&us)!=2 || seq<from)continue;
        if(strncmp(++text,"majel-camera: ",14))continue;
        text[strcspn(text,"\n")]=0;
        for(char *c=text;*c;c++)if(*c<32 || *c>126)*c='?';
        snprintf(line,sizeof line,"LAB CAMLOG %llu %llu %.200s\n",seq,us/1000,text+14);
        reply(line);sent++;
    }
    if(fd>=0)close(fd);
    reply(sent==40?"LAB CAMLOG MORE\n":"LAB CAMLOG END\n");
}
static void wifi_open(int from);
static void page_event(int event);
static void camera_job(const unsigned char *data,size_t size){
    char text[24]={0};
    if(size && size<sizeof text)memcpy(text,data,size);
    if(text[0]=='L'){camera_log(strtoull(text+1,NULL,10));return;}
    if(text[0]=='S'){
        if(screen_off){reply("LAB BUSY\n");return;}
        if(page==PAGE_NONE)wifi_open(PAGE_NONE);
        scan_start();
        reply(page==PAGE_SCAN?"LAB CAMERA ON\n":"LAB BUSY\n");
    }else if(text[0]=='E'){
        if(page==PAGE_SCAN)page_event(TAP_PAGE_BACK);
        if(page==PAGE_WIFI)page_event(TAP_PAGE_BACK);
        reply("LAB CAMERA OFF\n");
    }else reply("LAB ERROR\n");
}
