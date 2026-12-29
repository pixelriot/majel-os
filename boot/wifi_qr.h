// Android Wi-Fi QR text. Success writes a visible SSID and a WPA2 passphrase.
// Failure returns a fixed literal and clears both buffers. The secret is never
// part of a returned string, a log line, or a display message.
static void qr_wipe(char *p,int n){
    volatile unsigned char *d=(unsigned char*)p;
    while(n-->0)*d++=0;
}
static int qr_is(const char *s,int n,const char *lit){
    int i=0;
    while(lit[i]){if(i==n || s[i]!=lit[i])return 0;i++;}
    return i==n;
}
static int qr_special(char c){return c==';'||c==':'||c=='\\'||c==','||c=='"';}
static const char *wifi_qr_parse(const char *text,char *ssid,int ssid_n,char *pass,int pass_n){
    char sec[16],name[32],secret[63],buf[63];
    int sec_n=0,name_n=0,secret_n=0,name_over=0,secret_over=0,sec_over=0;
    int have_t=0,have_s=0,have_p=0,have_h=0,hidden=0,bad=0,ended=0,n=0;
    const char *p=text,*why=0;
    if(ssid && ssid_n>0)qr_wipe(ssid,ssid_n);
    if(pass && pass_n>0)qr_wipe(pass,pass_n);
    if(!text || !ssid || !pass || ssid_n<33 || pass_n<64){why="BAD WI-FI CODE";goto done;}
    if(text[0]!='W'||text[1]!='I'||text[2]!='F'||text[3]!='I'||text[4]!=':'){why="NOT A WI-FI CODE";goto done;}
    while(text[n])if(++n>512){why="BAD WI-FI CODE";goto done;}
    p=text+5;
    while(!bad && !ended){
        int i=0,over=0,field_bad=0;
        char key;
        if(!*p){bad=1;break;}
        if(*p==';'){if(p[1])bad=1;else ended=1;break;}
        key=*p++;
        if((key!='T'&&key!='S'&&key!='P'&&key!='H') || *p!=':'){bad=1;break;}
        p++;
        while(*p && *p!=';'){
            char c=*p++;
            if(c=='\\'){
                if(!qr_special(*p)){field_bad=1;break;}
                c=*p++;
            }else if(c==':'||c==','||c=='"'||c=='\\'){field_bad=1;break;}
            if(i<(int)sizeof buf)buf[i++]=c;else over=1;
        }
        if(field_bad || *p!=';'){bad=1;break;}
        p++;
        if(key=='T'){
            if(have_t){bad=1;break;}
            have_t=1;sec_over=over || i>(int)sizeof sec;sec_n=sec_over?0:i;
            for(int j=0;j<sec_n;j++)sec[j]=buf[j];
        }else if(key=='S'){
            if(have_s){bad=1;break;}
            have_s=1;name_over=over || i>(int)sizeof name;name_n=name_over?0:i;
            for(int j=0;j<name_n;j++)name[j]=buf[j];
        }else if(key=='P'){
            if(have_p){bad=1;break;}
            have_p=1;secret_over=over || i>(int)sizeof secret;secret_n=secret_over?0:i;
            for(int j=0;j<secret_n;j++)secret[j]=buf[j];
        }else{
            if(have_h || over || (i!=4 && i!=5)){bad=1;break;}
            have_h=1;
            if(qr_is(buf,i,"true"))hidden=1;
            else if(!qr_is(buf,i,"false")){bad=1;break;}
        }
        qr_wipe(buf,sizeof buf);
    }
    if(bad || !ended || !have_t)why="BAD WI-FI CODE";
    else if(sec_over || !sec_n)why="SECURITY NOT SUPPORTED";
    else if(qr_is(sec,sec_n,"SAE") || qr_is(sec,sec_n,"WPA3"))why="WPA3 NOT SUPPORTED";
    else if(qr_is(sec,sec_n,"WEP"))why="WEP NOT SUPPORTED";
    else if(qr_is(sec,sec_n,"nopass"))why="OPEN NOT SUPPORTED";
    else if(!qr_is(sec,sec_n,"WPA") && !qr_is(sec,sec_n,"WPA2"))why="SECURITY NOT SUPPORTED";
    else if(!have_s || !have_p)why="BAD WI-FI CODE";
    else if(hidden)why="HIDDEN NOT SUPPORTED";
    else if(name_over || name_n<1)why="SSID NOT USABLE";
    else if(secret_over || secret_n<8)why="PASSWORD NOT USABLE";
    else{
        for(int j=0;j<name_n;j++)ssid[j]=name[j];
        ssid[name_n]=0;
        for(int j=0;j<secret_n;j++)pass[j]=secret[j];
        pass[secret_n]=0;
    }
done:
    qr_wipe(sec,sizeof sec);qr_wipe(name,sizeof name);qr_wipe(secret,sizeof secret);qr_wipe(buf,sizeof buf);
    if(why && ssid && ssid_n>0)qr_wipe(ssid,ssid_n);
    if(why && pass && pass_n>0)qr_wipe(pass,pass_n);
    return why;
}
