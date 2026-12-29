// WI-FI page on the stage of tests/m11_flow.c. tests/wifi_page.py compiles this
// in. Real service and renderer, simulated clock, touch and network worker.
extern int wifi_pad(void),wifi_unlock_y(void),wifi_sees(int,const char *),wifi_unlock_on(void);
extern const char *wifi_shown(void);
extern int wifi_log_asks(void);
enum { SEE_STATE, SEE_NOTE, SEE_NAME, SEE_TITLE, SEE_UNLOCK };
#define icon() tap(160,130)
#define wifi_row() tap(700,m11_row(ROW_WIFI))
static const char WIFI_KEY[]="aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
static void net_mode(const char *mode){put("net-mode",mode);}
static int auto_line(char *dst,const unsigned char *ssid,int n){
    if(n<1 || n>32)return 0;
    memcpy(dst,"AUTO ",5);
    int p=5;
    static const char h[]="0123456789abcdef";
    for(int i=0;i<n;i++){dst[p++]=h[ssid[i]>>4];dst[p++]=h[ssid[i]&15];}
    dst[p++]=' ';
    memcpy(dst+p,WIFI_KEY,64);
    p+=64;dst[p]=0;
    return p;
}
static void connect_ssid(const unsigned char *ssid,int n){
    char body[160];
    int len=auto_line(body,ssid,n);
    check(len>0 && !worker && !resident);
    net_mode("online");
    network_job((unsigned char *)body,(size_t)len,1);
    OPENSSL_cleanse(body,sizeof body);
    until(resident && !connecting,8000);
}
static void drop_wifi(void){
    if(!resident)return;
    kill(resident,SIGKILL);
    until(!resident,3000);
}
static void pin_digit(int index){tap(120+400*(index%3)+190,760+340*(index/3)+160);}
static void pin_0123(void){pin_digit(10);pin_digit(0);pin_digit(1);pin_digit(2);pin_digit(11);}
static void pin_9999(void){pin_digit(8);pin_digit(8);pin_digit(8);pin_digit(8);pin_digit(11);}
static void offline_key(void){tap(700,2300);}
static void ready_home(void){
    run_ms(200);splash();
    if(locked)offline_key();
    check(!locked && !page && !boot_on);
}
static void file_put(const char *path,const void *data,int n){
    FILE *f=fopen(path,"wb");
    if(!f || (n && fwrite(data,1,n,f)!=(size_t)n) || fclose(f))exit(2);
    if(chmod(path,0600))exit(2);
}
static int file_has(const char *path,const void *needle,int n){
    FILE *f=fopen(path,"rb");
    if(!f)return 0;
    if(fseek(f,0,SEEK_END))exit(2);
    long sz=ftell(f);
    if(sz<0 || fseek(f,0,SEEK_SET))exit(2);
    char *b=malloc((size_t)sz+1);
    if(!b || (sz && fread(b,1,(size_t)sz,f)!=(size_t)sz))exit(2);
    fclose(f);
    int hit=0;
    if(n>0 && sz>=n)for(long i=0;i<=sz-n;i++)if(!memcmp(b+i,needle,n)){hit=1;break;}
    free(b);
    return hit;
}
static void sc_states(void){
    ready_home();
    check(!profile_size && !profile_why);
    icon();
    check(page==PAGE_WIFI && wifi_sees(SEE_TITLE,0) && wifi_sees(SEE_STATE,"NOT SET UP") && wifi_sees(SEE_NOTE,"SCAN A CODE OR SET UP VIA USB"));
    check(!wifi_unlock_on() && !wifi_shown()[0] && !m11_mic());
    shot("state-empty");
    gear();
    check(page==PAGE_NONE);
    gear();
    check(page==PAGE_MAIN);
    wifi_row();
    check(page==PAGE_WIFI && wifi_sees(SEE_STATE,"NOT SET UP"));
    gear();
    check(page==PAGE_MAIN);
    icon();
    check(page==PAGE_MAIN);
    gear();
    check(page==PAGE_NONE);
    file_put("tp-phone/wifi.v1","NOPE",4);
    check(!profile_file('J',NULL) && profile_why);
    icon();
    until(wifi_sees(SEE_STATE,"PROFILE ERROR"),1000);
    check(page==PAGE_WIFI && !wifi_unlock_on() && !wifi_sees(SEE_NOTE,"SCAN A CODE OR SET UP VIA USB"));
    shot("state-error");
    gear();
    check(page==PAGE_NONE);
    FILE *in=fopen("wifi-good.v1","rb");
    char blob[1024];
    int n=in?fread(blob,1,sizeof blob,in):0;
    if(in)fclose(in);
    check(n==187);
    file_put("tp-phone/wifi.v1",blob,n);
    check(profile_file('J',NULL) && !profile_why && profile_size);
    // A later storage error does not hide a profile that is loaded.
    profile_why="MOUNT";
    icon();
    until(wifi_sees(SEE_STATE,"OFFLINE") && wifi_unlock_on(),1000);
    profile_why=NULL;
    check(!wifi_shown()[0] && !wifi_sees(SEE_NAME,"ABC"));
    shot("state-offline");
    gear();
    check(page==PAGE_NONE);
    // Intelligence is off with a Wi-Fi-only profile, so the footer keeps its
    // old result: the stopwatch note, not the PIN and not this page.
    footer();
    check(!locked && page==PAGE_NONE && wifi_pad()<0 && !strcmp(m11_note(),"INTELLIGENCE OFF / USE KEYS"));
    gear();
    wifi_row();
    check(page==PAGE_WIFI && wifi_sees(SEE_STATE,"OFFLINE"));
    gear();
    check(page==PAGE_MAIN);
    gear();
    connect_ssid((const unsigned char *)"Cafe",4);
    check(!strcmp(wifi_shown(),"CAFE"));
    icon();
    until(wifi_sees(SEE_STATE,"CONNECTED") && wifi_sees(SEE_NAME,"CAFE"),1000);
    check(!wifi_unlock_on() && page==PAGE_WIFI);
    shot("state-connected");
    gear();
    check(page==PAGE_NONE && !strcmp(wifi_shown(),"CAFE"));
    gear();
    wifi_row();
    check(page==PAGE_WIFI && wifi_sees(SEE_NAME,"CAFE") && !wifi_unlock_on());
    gear();
    check(page==PAGE_MAIN);
    gear();
    puts("WI-FI page: four states, both entries, both returns PASS");
}
static void sc_unlock(void){
    ready_home();
    icon();
    check(page==PAGE_WIFI && wifi_unlock_on());
    touch(700,wifi_unlock_y());run_ms(300);
    check(locked && wifi_pad()==0 && !page && !digits[0]);
    pin_9999();
    check(locked && wifi_pad()==0 && !resident && !digits[0] && page!=PAGE_WIFI);
    offline_key();
    check(!locked && wifi_pad()<0 && !digits[0]);
    // A wrong PIN waits 2 s before the next digits are accepted.
    run_ms(2500);
    icon();
    touch(700,wifi_unlock_y());run_ms(300);
    check(locked && wifi_pad()==0);
    pin_0123();
    until(resident && !locked && !connecting,20000);
    check(!page && !strcmp(wifi_shown(),"ABC"));
    icon();
    until(wifi_sees(SEE_STATE,"CONNECTED") && wifi_sees(SEE_NAME,"ABC"),1000);
    check(!wifi_unlock_on());
    gear();
    // From now on the same button joins without a question.
    drop_wifi();icon();until(wifi_unlock_on(),2000);
    touch(700,wifi_unlock_y());run_ms(300);check(!locked && wifi_pad()<0 && !page);
    until(resident && !connecting,8000);
    puts("CONNECT: one PIN, wrong PIN, CONTINUE OFFLINE, then the real PIN shows the name PASS");
}
// 2.32: no PIN. The first attempt after the start fails, the next one joins by
// itself and a stored AUTO listens without a single touch.
static void sc_open(void){
    until(worker && connecting,3000);check(!locked && wifi_pad()<0);
    until(!worker && !connecting,5000);check(!resident && !locked && join_tries==2);
    net_mode("online");
    until(resident && !connecting,8000);check(!locked && device_key[0] && log_state==LOG_READY);
    until(m11_wake()==LISTEN && m11_mic() && !strcmp(m11_state(),"SAY COMPUTER"),20000);
    check(!join_tries && !strcmp(wifi_shown(),"ABC"));
    // Lost later: MAJEL waits for the tap and opens no keypad.
    drop_wifi();run_ms(8000);check(!resident && !connecting && !m11_mic());
    icon();check(wifi_unlock_on());touch(700,wifi_unlock_y());run_ms(200);
    check(!locked && !page && wifi_pad()<0);
    until(resident && !connecting,8000);
    puts("Start without a PIN: joins by itself, second attempt, AUTO listens, CONNECT after a loss PASS");
}
static void sc_wifi_auto(void){
    ready_home();
    check(auto_on && auto_stored && intelligence && lab_wake_trained() && !m11_mic());
    // Offline, with intelligence on: the footer still opens the existing PIN.
    footer();
    check(locked && wifi_pad()==0 && !page && auto_stored);
    offline_key();
    check(!locked && !page && auto_stored && !auto_pending && !m11_mic());
    icon();
    check(page==PAGE_WIFI && auto_stored && !m11_mic() && !auto_pending);
    gear();
    check(page==PAGE_NONE && auto_stored && !auto_pending && !m11_mic());
    run_ms(1500);
    check(auto_stored && !m11_mic() && m11_wake()==OFF);
    icon();
    touch(700,wifi_unlock_y());run_ms(300);
    check(locked && auto_stored && !page);
    pin_0123();
    until(resident && !locked,20000);
    until(m11_wake()==LISTEN && m11_mic() && !strcmp(m11_state(),"SAY COMPUTER"),20000);
    check(!page && !auto_stored);
    int opens=m11_opens;
    icon();
    check(page==PAGE_WIFI && !m11_mic() && m11_opens==opens);
    gear();
    until(m11_wake()==LISTEN && m11_mic() && !strcmp(m11_state(),"SAY COMPUTER"),5000);
    check(page==PAGE_NONE && m11_opens==opens+1);
    puts("Stored AUTO reaches SAY COMPUTER through the page and the PIN; listening AUTO stops and starts again PASS");
}
static void sc_locked(void){
    run_ms(200);splash();
    check(locked);
    touch(160,130);run_ms(300);
    check(locked && !page && !digits[0] && wifi_pad()==0);
    offline_key();
    check(!locked);
    net_mode("hang");
    network_job((const unsigned char *)"SCAN",4,0);
    check(worker && !connecting);
    icon();
    page_event(TAP_WIFI_OPEN);
    check(page!=PAGE_WIFI);
    kill(worker,SIGKILL);
    until(!worker,3000);
    char body[160];
    int len=auto_line(body,(const unsigned char *)"ab",2);
    network_job((unsigned char *)body,(size_t)len,1);
    OPENSSL_cleanse(body,sizeof body);
    check(worker && connecting);
    icon();
    page_event(TAP_WIFI_OPEN);
    page_event(TAP_PAGE_WIFI);
    check(page!=PAGE_WIFI);
    kill(worker,SIGKILL);
    until(!worker && !connecting,3000);
    check(!wifi_shown()[0]);
    lab_speak_wait(1);
    check(lab_speak_busy());
    page_event(TAP_WIFI_OPEN);
    check(page!=PAGE_WIFI && lab_speak_busy());
    icon();
    check(!page && !lab_speak_busy());
    stage_until=m11_now+60000;
    run_ms(80);
    check(home_state()==HOME_SETUP);
    icon();
    page_event(TAP_WIFI_OPEN);
    check(page!=PAGE_WIFI);
    stage_until=0;
    run_ms(80);
    check(home_state()!=HOME_SETUP);
    pid_t ram=fork();
    if(ram<0)exit(2);
    if(!ram){prctl(PR_SET_PDEATHSIG,SIGKILL,0,0,0);for(;;)pause();}
    child=ram;
    run_ms(80);
    icon();
    page_event(TAP_WIFI_OPEN);
    check(page!=PAGE_WIFI);
    kill(child,SIGKILL);
    while(waitpid(child,NULL,0)<0 && errno==EINTR){}
    child=0;
    run_ms(80);
    page_event(TAP_ASK_VOICE);
    page_event(TAP_ASK_FACT);
    check(page!=PAGE_WIFI);
    puts("WI-FI page stays closed during a job, speech, connect, the PIN, setup and a RAM program PASS");
}
static void sc_loss(void){
    ready_home();
    connect_ssid((const unsigned char *)"alpha",5);
    icon();
    until(wifi_sees(SEE_NAME,"ALPHA") && wifi_sees(SEE_STATE,"CONNECTED"),1000);
    drop_wifi();
    until(wifi_sees(SEE_STATE,"OFFLINE") && wifi_unlock_on() && !wifi_shown()[0],2000);
    check(!wifi_sees(SEE_NAME,"ALPHA") && page==PAGE_WIFI);
    connect_ssid((const unsigned char *)"beta",4);
    until(wifi_sees(SEE_NAME,"BETA") && wifi_sees(SEE_STATE,"CONNECTED"),2000);
    check(!wifi_sees(SEE_NAME,"ALPHA"));
    drop_wifi();
    until(!wifi_shown()[0] && wifi_sees(SEE_STATE,"OFFLINE"),2000);
    net_mode("fail");
    char body[160];
    int len=auto_line(body,(const unsigned char *)"gamma",5);
    network_job((unsigned char *)body,(size_t)len,1);
    OPENSSL_cleanse(body,sizeof body);
    until(!worker && !connecting && !resident,8000);
    check(!wifi_shown()[0] && !wifi_sees(SEE_NAME,"GAMMA") && !wifi_sees(SEE_NAME,"BETA") && !wifi_sees(SEE_NAME,"ALPHA"));
    until(wifi_sees(SEE_STATE,"OFFLINE"),1000);
    connect_ssid((const unsigned char *)"delta",5);
    until(wifi_sees(SEE_NAME,"DELTA"),2000);
    check(profile_file('F',NULL));
    until(!wifi_shown()[0] && !profile_size,2000);
    check(!wifi_sees(SEE_NAME,"DELTA"));
    disconnect_wifi();
    until(wifi_sees(SEE_STATE,"NOT SET UP"),2000);
    puts("Connection loss clears the name; a later network does not bring the old one back PASS");
}
static void expect_name(const unsigned char *ssid,int n,const char *shown){
    connect_ssid(ssid,n);
    if(page!=PAGE_WIFI)icon();
    until(wifi_sees(SEE_STATE,"CONNECTED") && wifi_sees(SEE_NAME,shown),2000);
    check(!strcmp(wifi_shown(),shown));
    check(!strstr(wifi_shown(),WIFI_KEY));
    drop_wifi();
    until(!wifi_shown()[0] && wifi_sees(SEE_STATE,"OFFLINE"),2000);
    check(!wifi_sees(SEE_NAME,shown));
}
static void sc_names(void){
    ready_home();
    expect_name((const unsigned char *)"Cafe",4,"CAFE");
    expect_name((const unsigned char *)"A_B",3,"A?B");
    expect_name((const unsigned char *)"A B",3,"A B");
    static const unsigned char umlaut[]={0xc3,0xa4,0xc3,0xb6,0xc3,0xbc};
    expect_name(umlaut,6,"\xc4\xd6\xdc");
    static const unsigned char sharp[]={0x4d,0x61,0xc3,0x9f};
    expect_name(sharp,4,"MA\xdf");
    static const unsigned char diaeresis[]={'A',0xcc,0x88};
    expect_name(diaeresis,3,"\xc4");
    static const unsigned char emoji[]={0xf0,0x9f,0x98,0x80};
    expect_name(emoji,4,"????");
    static const unsigned char badutf[]={0xff,0xc3,0x00,0x01};
    expect_name(badutf,4,"????");
    expect_name((const unsigned char *)"Z",1,"Z");
    unsigned char wide[32];
    char shown[33];
    for(int i=0;i<32;i++){wide[i]='a';shown[i]='A';}
    shown[32]=0;
    connect_ssid(wide,32);
    if(page!=PAGE_WIFI)icon();
    until(wifi_sees(SEE_NAME,shown),2000);
    check(!strcmp(wifi_shown(),shown));
    shot("state-name32");
    drop_wifi();
    char bad[80];
    memcpy(bad,"AUTO 61626G ",11);
    memset(bad+11,'a',64);
    bad[75]=0;
    net_mode("online");
    network_job((unsigned char *)bad,75,1);
    until(resident && !connecting,8000);
    if(page!=PAGE_WIFI)icon();
    until(wifi_sees(SEE_STATE,"CONNECTED"),1000);
    check(!wifi_shown()[0] && !wifi_sees(SEE_NAME,"????"));
    puts("Names: case, gap, underscore, umlaut, emoji, broken UTF-8, 1 and 32 bytes, bad record PASS");
}
static void sc_quiet(void){
    ready_home();
    int usb_fd=open("usb-out",O_CREAT|O_RDWR|O_TRUNC|O_CLOEXEC,0600);
    int chan=open("chan-out",O_CREAT|O_RDWR|O_TRUNC|O_CLOEXEC,0600);
    if(usb_fd<0 || chan<0)exit(2);
    if(usb>=0)close(usb);
    usb=usb_fd;
    if(channel>=0)close(channel);
    channel=chan;
    static const unsigned char ssid[]="SecretNet";
    char body[160];
    int len=auto_line(body,ssid,9);
    char hex[19];
    memcpy(hex,body+5,18);hex[18]=0;
    net_mode("online");
    network_job((unsigned char *)body,(size_t)len,1);
    until(resident && !connecting,8000);
    OPENSSL_cleanse(body,sizeof body);
    icon();
    until(wifi_sees(SEE_NAME,"SECRETNET"),1000);
    gear();
    check(!file_has("usb-out",ssid,9));
    check(!file_has("usb-out",hex,18));
    check(!file_has("usb-out","SECRETNET",9));
    check(!file_has("usb-out",WIFI_KEY,64));
    check(!file_has("chan-out",ssid,9) && !file_has("chan-out",WIFI_KEY,64) && !file_has("chan-out","SECRETNET",9));
    strcpy(device_key,"sk-fixtureonly");
    clock_source='S';clock_base=clock_utc=time(NULL);
    unsigned char req[ASK2_MAX+1];
    int n=ask_request(req,"HALLO");
    check(n>0);
    check(!file_has("usb-out",ssid,9));
    {
        int leak=0;
        for(int i=0;i+9<=n;i++)if(!memcmp(req+i,ssid,9) || !memcmp(req+i,"SECRETNET",9))leak=1;
        for(int i=0;i+64<=n;i++)if(!memcmp(req+i,WIFI_KEY,64))leak=1;
        for(int i=0;i+18<=n;i++)if(!memcmp(req+i,hex,18))leak=1;
        check(!leak);
    }
    OPENSSL_cleanse(req,sizeof req);
    check(!heard_text[0] && !asked_now[0] && !said_text[0] && !answer_text[0]);
    check(!m11_answer()[0] && !m11_note()[0] && !m11_page_text()[0]);
    check(!context_count);
    check(!strcmp(wifi_shown(),"SECRETNET"));
    puts("The network name and the key stay out of USB, the channel and the model request PASS");
}
static void sc_double(void){
    ready_home();
    // The question before deleting a logbook entry stays below the page.
    log_offer=1;lab_log_ask("ENTRY");run_ms(500);
    icon();check(page==PAGE_WIFI && log_offer==1);
    tap(400,1975);check(log_offer==1 && page==PAGE_WIFI);
    gear();check(!page && log_offer==1 && wifi_log_asks());
    tap(400,1975);check(!log_offer);
    home();
    touch(160,130);run_ms(120);touch(160,130);run_ms(400);
    check(page==PAGE_WIFI && !locked && wifi_pad()<0 && !digits[0]);
    gear();
    check(page==PAGE_NONE);
    gear();
    int y=m11_row(ROW_WIFI);
    touch(700,y);run_ms(120);touch(700,y);run_ms(400);
    check(page==PAGE_WIFI && !locked && wifi_pad()<0);
    gear();
    check(page==PAGE_MAIN);
    gear();
    icon();
    int uy=wifi_unlock_y();
    touch(700,uy);run_ms(120);touch(700,uy);run_ms(500);
    check(locked && wifi_pad()==0 && !digits[0] && page!=PAGE_WIFI);
    offline_key();
    check(!locked && !digits[0] && wifi_pad()<0);
    puts("A second tap on the symbol, the row or UNLOCK does not open another page or a PIN digit PASS");
}
// Scanning: tests/wifi_page.py puts a stand-in for /sbin/lab-camera next to the
// service. It follows the file 'camera-mode' and notes in 'camera-log' how it ended.
extern int scan_dot(int,int),scan_hint_seen(const char *),scan_starting(void),scan_closed(void);
static void scan_open(const char *mode){
    put("camera-mode",mode);remove("camera-log");
    run_ms(300);
    if(page!=PAGE_WIFI)icon();
    check(page==PAGE_WIFI && !camera);
    run_ms(300);                            // a new page ignores the first 250 ms
    touch(700,995);until(page==PAGE_SCAN,300);
    check(camera && !m11_mic());run_ms(100);
}
static int camera_said(const char *text){return file_has("camera-log",text,strlen(text));}
static int saved_net(char *name){               // what a restart would find
    unsigned char plain[135]={0};
    int ok=profile_file('J',NULL) && envelope(0,OPEN_PIN,profile,plain,135);
    if(ok)strcpy(name,(char*)plain);
    return ok;
}
static void sc_scan(void){
    char was[140],is[140];
    ready_home();check(!profile_size);net_mode("online");
    // Viewfinder, a hint, CANCEL and the gear. Nothing is joined.
    scan_open("view");check(scan_starting());shot("scan-start");
    until(scan_dot(0,0)==0 && scan_dot(119,0)==238 && scan_dot(0,159)==0 && scan_dot(119,159)==238,5000);
    shot("scan-view");
    tap(700,1990);check(page==PAGE_WIFI);
    until(!camera,5000);check(camera_said("TERM") && !worker && !profile_size && !m11_page_text()[0]);
    scan_open("hint");until(scan_hint_seen("WPA3 NOT SUPPORTED"),5000);
    gear();check(page==PAGE_WIFI);gear();check(!page);until(!camera,5000);check(camera_said("TERM"));
    // Failures name their reason, the page stays usable.
    scan_open("error");until(page==PAGE_WIFI && !camera,5000);
    check(!strcmp(m11_page_text(),"THE CAMERA DID NOT START. TRY AGAIN."));shot("scan-error");
    scan_open("crash");until(page==PAGE_WIFI && !camera,5000);check(!strcmp(m11_page_text(),"THE CAMERA DID NOT START. TRY AGAIN."));
    check(camera_said("rear") && camera_said("front"));
    // The rear camera fails before a picture: the front one takes over once, and says so.
    scan_open("rearbad");until(scan_dot(119,0)==238,5000);
    check(page==PAGE_SCAN && camera_front && camera_said("rear") && camera_said("front") && scan_hint_seen("USING FRONT CAMERA / HOLD IT UP"));shot("scan-front");
    tap(700,1990);until(!camera,5000);check(page==PAGE_WIFI && !m11_page_text()[0]);
    scan_open("view");until(scan_dot(119,0)==238,5000);check(!camera_front && !camera_said("front"));
    tap(700,1990);until(!camera,5000);
    // Fails once: the rear camera is started again, not the front one.
    scan_open("rearonce");until(scan_dot(119,0)==238,8000);check(!camera_front && !camera_said("front"));
    tap(700,1990);until(!camera,5000);
    scan_open("garbage");until(!camera,5000);check(page==PAGE_WIFI && !worker);
    // Slow to end: no second camera, a restart waits for it.
    scan_open("slow");until(scan_dot(119,0)==238,5000);tap(700,1990);
    pid_t first=camera;tap(700,995);check(page==PAGE_WIFI && (!camera || camera==first) && m11_page_text()[0]==0x43);
    until(!camera,8000);
    // A code: joined, saved with the key of the network, name on the page.
    // Left in the moment the closed frame is shown: nothing is joined.
    scan_open("code");until(scan_found,5000);check(page==PAGE_SCAN && scan_plain[0] && scan_closed());shot("scan-found");
    touch(700,1990);until(page==PAGE_WIFI,300);until(!camera && !scan_found,5000);
    check(!scan_plain[0] && !worker && !profile_size);
    scan_open("code");until(!page && scan_plain[0],5000);
    until(resident && !connecting && !scan_plain[0],20000);
    check(!camera && profile_size==BLOB_SIZE && !profile_why && !strcmp(wifi_shown(),"PROBENETZ"));
    check(saved_net(was));
    check(!strcmp(was,"AUTO 50726f62654e65747a 08aa0a4c2217728a8e3b775dd9b41b5dcdd4dc2082493703e73bc80e4534b09f"));
    // The next one does not work: the stored one is joined again.
    net_mode("missing");scan_open("other");until(!page && scan_plain[0],5000);
    until(!scan_plain[0],20000);net_mode("online");
    check(!strcmp(m11_answer(),"NOT CONNECTED. NETWORK NOT FOUND. THE STORED WI-FI IS KEPT.") && !resident);
    until(resident && !connecting,20000);check(!strcmp(wifi_shown(),"PROBENETZ"));
    check(saved_net(is) && !strcmp(was,is));
    home();
    // It works later and replaces it.
    scan_open("other");until(!page && scan_plain[0],5000);until(resident && !scan_plain[0],20000);
    check(saved_net(is) && strcmp(was,is) && !strncmp(is,"AUTO 6162 ",10));
    // A damaged file is replaced as well.
    disconnect_wifi();file_put("tp-phone/wifi.v1","NOPE",4);profile_size=0;
    check(!profile_file('J',NULL) && profile_why);
    scan_open("code");until(!page && scan_plain[0],5000);until(resident && !scan_plain[0],20000);
    check(saved_net(is) && !strcmp(was,is) && !profile_why);
    puts("Scan: rear camera, viewfinder, hint, cancel, failures, front camera as a fallback, join before saving, old network kept, damaged file PASS");
}
static void sc_scan_key(void){
    // A profile with an API key: another network keeps the key.
    unsigned char key[AI_SIZE];
    net_mode("online");ready_home();until(resident && !connecting && device_key[0],20000);
    check(profile_size==FULL_SIZE);memcpy(key,profile+BLOB_SIZE,AI_SIZE);
    scan_open("view");until(scan_dot(119,0)==238,5000);check(resident);
    tap(700,1990);until(!camera,5000);check(resident);
    scan_open("other");until(!page && scan_plain[0],5000);until(resident && !scan_plain[0],20000);
    check(profile_file('J',NULL) && profile_size==FULL_SIZE && !memcmp(key,profile+BLOB_SIZE,AI_SIZE));
    check(device_key[0] && log_state==LOG_READY && home_state()==HOME_READY);
    // The end of the service asks the camera and waits for it.
    home();scan_open("slow");until(scan_dot(119,0)==238,5000);
    camera_end();check(!camera && camera_said("TERM"));
    puts("Scan with a stored API key: the key stays, cancel keeps the connection, the service waits for the camera PASS");
}
#define WIFI_SCENARIOS \
    {"scan",sc_scan},{"scankey",sc_scan_key}, \
    {"states",sc_states},{"unlock",sc_unlock},{"auto",sc_wifi_auto},{"locked",sc_locked},{"open",sc_open}, \
    {"loss",sc_loss},{"names",sc_names},{"quiet",sc_quiet},{"double",sc_double},
