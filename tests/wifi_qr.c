#include "../boot/wifi_qr.h"
static long call(long n,long a,long b,long c,long d,long e,long f){
    register long x0 asm("x0")=a,x1 asm("x1")=b,x2 asm("x2")=c;
    register long x3 asm("x3")=d,x4 asm("x4")=e,x5 asm("x5")=f,x8 asm("x8")=n;
    asm volatile("svc 0":"+r"(x0):"r"(x1),"r"(x2),"r"(x3),"r"(x4),"r"(x5),"r"(x8):"memory","cc");
    return x0;
}
static int step;
static void check(int ok){
    char b[8];
    int i=8,v;
    if(ok){step++;return;}
    v=step;
    b[--i]='\n';
    do b[--i]='0'+v%10;while(v/=10);
    call(64,1,(long)"fail ",5,0,0,0);
    call(64,1,(long)(b+i),8-i,0,0,0);
    call(93,1,0,0,0,0,0);
}
static int eq(const char *a,const char *b){
    int i=0;
    while(a[i] && a[i]==b[i])i++;
    return a[i]==b[i];
}
static int zeroed(const char *s,int n){for(int i=0;i<n;i++)if(s[i])return 0;return 1;}
static void stain(char *s,int n){for(int i=0;i<n;i++)s[i]='Z';}
static int add(char *d,int i,const char *s){while(*s)d[i++]=*s++;d[i]=0;return i;}
static int addn(char *d,int i,char c,int n){while(n--)d[i++]=c;d[i]=0;return i;}
static void ok_pair(const char *text,const char *want_s,const char *want_p){
    char ssid[33],pass[64];
    stain(ssid,33);stain(pass,64);
    check(!wifi_qr_parse(text,ssid,33,pass,64));
    check(eq(ssid,want_s) && eq(pass,want_p));
}
static void bad(const char *text,const char *why){
    char ssid[33],pass[64];
    stain(ssid,33);stain(pass,64);
    check(eq(wifi_qr_parse(text,ssid,33,pass,64),why));
    check(zeroed(ssid,33) && zeroed(pass,64));
}
void _start(void){
    char q[256],big[600];
    int i;
    ok_pair("WIFI:T:WPA;S:netzname;P:geheimes-passwort;;","netzname","geheimes-passwort");
    ok_pair("WIFI:T:WPA2;S:netzname;P:geheimes-passwort;;","netzname","geheimes-passwort");
    ok_pair("WIFI:P:geheimes-passwort;H:false;S:netzname;T:WPA;;","netzname","geheimes-passwort");
    ok_pair("WIFI:T:WPA;S:a\\;b\\:c\\\\d\\,e\\\"f;P:12345678;;","a;b:c\\d,e\"f","12345678");
    ok_pair("WIFI:T:WPA;S:net;P:pass\\;word;;","net","pass;word");
    ok_pair("WIFI:T:WPA;S:\\;;P:1234567\\;;;",";","1234567;");
    ok_pair("WIFI:T:WPA;S:my net;P:12345678;;","my net","12345678");
    ok_pair("WIFI:T:WPA;S:net;P:NOT A WI-FI CODE!!;;","net","NOT A WI-FI CODE!!");
    ok_pair("WIFI:T:WPA;S:net;P:\xc3\xa4\xc3\xa4\xc3\xa4\xc3\xa4\xc3\xa4\xc3\xa4\xc3\xa4\xc3\xa4;;","net","\xc3\xa4\xc3\xa4\xc3\xa4\xc3\xa4\xc3\xa4\xc3\xa4\xc3\xa4\xc3\xa4");
    i=add(q,0,"WIFI:T:WPA;S:");i=addn(q,i,'a',32);i=add(q,i,";P:12345678;;");
    ok_pair(q,"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa","12345678");
    i=add(q,0,"WIFI:T:WPA;S:net;P:");i=addn(q,i,'b',8);add(q,i,";;");
    ok_pair(q,"net","bbbbbbbb");
    i=add(q,0,"WIFI:T:WPA;S:net;P:");i=addn(q,i,'c',63);add(q,i,";;");
    ok_pair(q,"net","ccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc");
    bad("https://example.test","NOT A WI-FI CODE");
    bad("wifi:T:WPA;S:net;P:12345678;;","NOT A WI-FI CODE");
    bad(0,"BAD WI-FI CODE");
    bad("WIFI:","BAD WI-FI CODE");
    bad("WIFI:T:WPA;S:net;P:12345678;","BAD WI-FI CODE");
    bad("WIFI:T:WPA;S:net;P:12345678","BAD WI-FI CODE");
    bad("WIFI:T:WPA;S:net;P:12345678;;;","BAD WI-FI CODE");
    bad("WIFI:T:WPA;S:net;P:12345678;;x","BAD WI-FI CODE");
    bad("WIFI:T:WPA;S:a\\x;P:12345678;;","BAD WI-FI CODE");
    bad("WIFI:T:WPA;S:abc\\;P:12345678;;","BAD WI-FI CODE");
    bad("WIFI:T:WPA;S:a,b;P:12345678;;","BAD WI-FI CODE");
    bad("WIFI:T:WPA;S:a\"b;P:12345678;;","BAD WI-FI CODE");
    bad("WIFI:T:WPA;S:a:b;P:12345678;;","BAD WI-FI CODE");
    bad("WIFI:T:WPA;S:net;S:other;P:12345678;;","BAD WI-FI CODE");
    bad("WIFI:T:WPA;R:1;S:net;P:12345678;;","BAD WI-FI CODE");
    bad("WIFI:T:WPA;S:net;P:12345678;H:TRUE;;","BAD WI-FI CODE");
    bad("WIFI:T:WPA;S:net;;","BAD WI-FI CODE");
    bad("WIFI:T:WPA;P:12345678;;","BAD WI-FI CODE");
    bad("WIFI:S:net;P:12345678;;","BAD WI-FI CODE");
    bad("WIFI:T:;S:net;P:12345678;;","SECURITY NOT SUPPORTED");
    bad("WIFI:T:SAE;S:net;P:12345678;;","WPA3 NOT SUPPORTED");
    bad("WIFI:T:WPA3;S:net;P:short;;","WPA3 NOT SUPPORTED");
    bad("WIFI:T:WEP;S:net;P:12345678;;","WEP NOT SUPPORTED");
    bad("WIFI:T:nopass;S:net;;","OPEN NOT SUPPORTED");
    bad("WIFI:T:WPA2-EAP;S:net;P:12345678;;","SECURITY NOT SUPPORTED");
    bad("WIFI:T:wpa;S:net;P:12345678;;","SECURITY NOT SUPPORTED");
    bad("WIFI:T:WPA;S:net;P:12345678;H:true;;","HIDDEN NOT SUPPORTED");
    bad("WIFI:T:WPA;H:true;S:net;P:short;;","HIDDEN NOT SUPPORTED");
    bad("WIFI:T:WPA;S:;P:12345678;;","SSID NOT USABLE");
    i=add(q,0,"WIFI:T:WPA;S:");i=addn(q,i,'a',33);add(q,i,";P:12345678;;");
    bad(q,"SSID NOT USABLE");
    bad("WIFI:T:WPA;S:net;P:1234567;;","PASSWORD NOT USABLE");
    i=add(q,0,"WIFI:T:WPA;S:net;P:");i=addn(q,i,'d',64);add(q,i,";;");
    bad(q,"PASSWORD NOT USABLE");
    i=add(big,0,"WIFI:");addn(big,i,'A',513);
    bad(big,"BAD WI-FI CODE");
    call(93,0,0,0,0,0,0);
}
