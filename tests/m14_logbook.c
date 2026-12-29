// M14: the logbook of the service on the host (LAB_TEST), files in the working
// directory, a stand-in worker ./net-test. Synthetic entries and PINs only.
#define main lab_service_main
#include "lab.c"
#undef main
static void check(int ok,const char *what){if(!ok){fprintf(stderr,"FAIL %s\n",what);exit(1);}}
static int slurp(const char *path,char *buf,int cap){
    int fd=open(path,O_RDONLY),n=fd<0?0:read(fd,buf,cap-1);
    if(fd>=0)close(fd);
    buf[n>0?n:0]=0;
    return n>0?n:0;
}
static void put(const char *path,const void *data,int n){
    int fd=open(path,O_WRONLY|O_CREAT|O_TRUNC,0600);
    check(fd>=0 && write(fd,data,n)==n,"test file");close(fd);
}
#define FILE_ "tp-phone/logbook.v1"
static char a[400000],b[400000],out[LOG_OUT];
static int find(const char *words,int period,long utc){return log_find(words,period,utc,out,sizeof out);}
static int zero(const void *p,int n){for(int i=0;i<n;i++)if(((const char*)p)[i])return 0;return 1;}
static void job(const char *question,const char *record){
    char line[600];
    snprintf(line,sizeof line,"AI CALL %s\nWIFI HTTP 200\n",record);
    int p[2];check(!pipe(p),"pipe");
    pid_t pid=fork();
    if(!pid){setpgid(0,0);if(write(p[1],line,strlen(line))<0)_exit(1);_exit(0);}
    close(p[1]);setpgid(pid,pid);
    worker=pid;netfd=p[0];connecting=0;reusing=asking=1;answered=netcancel=netused=0;request_error=NULL;netlimit=now()+9000;
    touch_request=voice_asking=1;snprintf(asked_now,sizeof asked_now,"%s",question);
}
static void drain(void){
    long until=now()+8000;
    while(worker){
        check(now()<until,"worker ends");
        struct pollfd p={netfd,POLLIN,0};
        if(poll(&p,1,50)>0)network_output();
    }
}
static int seen(const char *text){slurp("screen-test",a,sizeof a);return !!strstr(a,text);}
int main(void){
    char id[33];
    int root=open(".",O_DIRECTORY|O_RDONLY);
    check(!storage_marker(root,1,id),"storage");close(root);
    usb=open("/dev/null",O_WRONLY);
    // 2026-12-23 10:20 UTC is 11:20 in Germany, July is two hours ahead.
    long t=1798021200;
    char when[32];
    local_time(t,when);check(!strcmp(when,"Wed 2026-12-23 11:20"),when);
    local_time(1783072800,when);check(!strcmp(when,"Fri 2026-07-03 12:00"),when);
    check(local_midnight(t)==1797980400,"midnight");
    puts("German local time, winter and summer PASS");

    check(!!strstr(log_add("Zu",t),"LOCKED") && access(FILE_,F_OK),"locked: nothing saved");
    log_unlock("0123");check(log_state==LOG_READY && !log_used && access(FILE_,F_OK),"no file yet is fine");
    check(!log_add("Reifen am Fahrrad gewechselt. Das \xc3\x96l fehlt noch.",t-40*86400L),"first");
    check(!log_add("Mit Anna \xc3\xbc" "ber den Urlaub gesprochen.",t-86400),"second");
    check(!log_add("Kaffee bestellt.",t),"third");
    struct stat st;check(!stat(FILE_,&st) && (st.st_mode&07777)==0600,"mode");
    int n=slurp(FILE_,a,sizeof a);
    check(!memmem(a,n,"Kaffee",6) && !memmem(a,n,"Anna",4) && !memcmp(a,"MAJELLB1",8),"encrypted on the disk");
    log_lock();check(!log_state && zero(log_key,32) && zero(log_text,sizeof log_text),"lock clears key and text");
    log_unlock("0123");check(log_state==LOG_READY && strstr(log_text,"Kaffee bestellt.\n"),"after restart");
    puts("Saved, encrypted, reopened, wiped by lock PASS");

    check(find("",PERIOD_ALL,t)==3 && strstr(out,"3 matching entries, 3 shown. [Fri 2026-11-13 11:20] Reifen"),out);
    check(find("",PERIOD_TODAY,t)==1 && strstr(out,"Kaffee"),"today");
    check(find("",PERIOD_WEEK,t)==2 && find("",PERIOD_MONTH,t)==2 && find("",PERIOD_YEAR,t)==3,"periods");
    check(find("rad",PERIOD_ALL,t)==1 && find("REIFEN kaffee",PERIOD_ALL,t)==2,"parts of words, any word");
    check(find("\xc3\xb6l",PERIOD_ALL,t)==1 && find("\xc3\x9c" "BER",PERIOD_ALL,t)==1,"umlauts in either case");
    check(!find("Zahnarzt",PERIOD_ALL,t) && strstr(out,"0 matching"),"nothing found");
    puts("Search by words, parts, umlauts and period PASS");

    // Another PIN or a damaged file: named, never overwritten.
    // A book from before 2.32 has a PIN: another one is refused, the right one
    // reseals it once, afterwards it opens without.
    static char kept[4096];check(log_used<(int)sizeof kept,"small");memcpy(kept,log_text,log_used+1);
    check(RAND_bytes(log_salt,16)==1 && log_derive("0123") && log_write(log_used),"book with a PIN");
    n=slurp(FILE_,a,sizeof a);
    log_unlock(OPEN_PIN);check(log_state==LOG_FOREIGN,"PIN book needs its PIN");
    log_unlock("9999");check(log_state==LOG_FOREIGN && zero(log_text,sizeof log_text) && log_add("X",t),"other PIN");
    check(slurp(FILE_,b,sizeof b)==n && !memcmp(a,b,n),"file unchanged");
    if(geteuid()){
        chmod("tp-phone",0500);log_unlock("0123");check(log_state==LOG_STORAGE && !log_used,"reseal refused");
        check(slurp(FILE_,b,sizeof b)==n && !memcmp(a,b,n),"PIN book kept");chmod("tp-phone",0700);
    }
    log_unlock("0123");check(log_state==LOG_READY && !strcmp(log_text,kept),"resealed");
    log_unlock(OPEN_PIN);check(log_state==LOG_READY && !strcmp(log_text,kept),"opens without a PIN");
    puts("Book with an old PIN: refused, kept on a failed write, resealed once PASS");
    n=slurp(FILE_,a,sizeof a);memcpy(b,a,n);
    b[60]^=1;put(FILE_,b,n);log_unlock("0123");check(log_state==LOG_FOREIGN && log_add("X",t),"damaged");
    put(FILE_,a,20);log_unlock("0123");check(log_state==LOG_FOREIGN,"short");
    put(FILE_,a,n);chmod(FILE_,0644);log_unlock("0123");check(log_state==LOG_FOREIGN,"mode refused");chmod(FILE_,0600);
    rename(FILE_,"elsewhere");check(!symlink("../elsewhere",FILE_),"link");
    log_unlock("0123");check(log_state!=LOG_READY,"link refused");
    unlink(FILE_);rename("elsewhere",FILE_);
    put("tp-phone/.logbook-new","half",4);                       // power cut while saving
    log_unlock("0123");check(log_state==LOG_READY && !log_add("Nach dem Ausfall.",t) && access("tp-phone/.logbook-new",F_OK),"leftover");
    // Refused write: not in RAM either, the old file stays.
    n=slurp(FILE_,a,sizeof a);int used=log_used;chmod("tp-phone",0500);
    if(geteuid())check(!!log_add("Geht nicht.",t) && log_used==used && !log_text[used] && slurp(FILE_,b,sizeof b)==n && !memcmp(a,b,n),"failed write");
    chmod("tp-phone",0700);
    check(!log_add("Geht wieder.",t),"next one works");
    puts("Other PIN, damage, link, power cut and failed write lose nothing PASS");

    // One question, one search, exactly one second request, text as the answer.
    put("net-test","#!/bin/sh\ncat >> lookups\necho x >> runs\ncat reply\n",strlen("#!/bin/sh\ncat >> lookups\necho x >> runs\ncat reply\n"));chmod("net-test",0700);
    put("reply","AI SAID Gestern mit Anna.\nAI TEXT GESTERN MIT ANNA.\nWIFI HTTP 200\n",strlen("AI SAID Gestern mit Anna.\nAI TEXT GESTERN MIT ANNA.\nWIFI HTTP 200\n"));
    resident=1;intelligence=1;strcpy(device_key,"sk-fixtureonly");
    clock_source='S';clock_base=device_time('S');clock_utc=clock_base;
    check(utc_now()>0,"clock");
    context_add("Hallo","Hallo.");
    job("Wann war das mit Anna?","logbook_search all Anna Urlaub");drain();
    check(seen("LOGBOOK SENT") && seen("QA GESTERN MIT ANNA."),"answer from the second round");
    slurp("lookups",b,sizeof b);
    check(strstr(b,"\x1dHallo\x1fHallo.\x1fWann war das mit Anna?\x1clogbook_search all Anna Urlaub\x1c") && strstr(b,"Anna") && !strstr(b,"Kaffee"),"only matching entries leave the device");
    check(slurp("runs",b,sizeof b)==2 && context_count==2 && !strcmp(context_a[1],"Gestern mit Anna."),"one request, one turn");
    check(!voice_asking && !log_round && zero(asked_now,sizeof asked_now) && zero(&pending_call,sizeof pending_call),"clean");
    // A call in the second round is refused: no loop and no entry.
    put("reply","AI CALL logbook_add Boese\n",26);used=log_used;
    job("Und davor?","logbook_search all Anna");drain();
    check(seen("ANSWER INVALID ANSWER") && slurp("runs",b,sizeof b)==4 && log_used==used && !log_round,"no second call");
    // Add: confirmed with the stored wording, no further request.
    job("Schreib ins Logbuch, dass das \xc3\x96l da ist","logbook_add Das \xc3\x96l ist da: 2 \"Liter\".");drain();
    check(seen("QA SAVED IN LOGBOOK: DAS \xd6L IST DA: 2 LITER") && strstr(log_text," Das \xc3\x96l ist da: 2 \"Liter\".\n"),"added");
    check(slurp("runs",b,sizeof b)==4 && !strcmp(context_a[context_count-1],"Saved in the logbook."),"no request for adding");
    // Undo: shown first, deleted only by the tap and only this very entry.
    used=log_used;int last=log_last();
    log_delete();check(log_used==used,"no offer, no delete");
    job("Streich den letzten Eintrag","logbook_undo");drain();
    check(seen("DELETE? ") && seen(": DAS \xd6L IST DA: 2 LITER .") && log_used==used,"offered");
    check(slurp("runs",b,sizeof b)==4 && !!strstr(context_a[context_count-1],"Not deleted yet"),"no request, not done");
    check(!log_add("Kam dazwischen.",t),"another entry");log_delete();check(strstr(log_text,"dazwischen")!=NULL,"offer ended by a new entry");
    check(!log_drop() && log_used==used,"back");
    job("Streich ihn","logbook_undo");drain();home_tap();log_delete();check(log_used==used,"Home ends the offer");
    job("Streich ihn","logbook_undo");drain();
    chmod("tp-phone",0500);
    if(geteuid()){log_delete();check(log_used==used && seen("NOTHING DELETED"),"failed delete keeps it");job("Streich ihn","logbook_undo");drain();}
    chmod("tp-phone",0700);
    log_delete();check(log_used==last && seen("ANSWER ENTRY DELETED") && zero(log_text+last,used-last),"deleted");
    log_delete();check(log_used==last,"once");
    log_lock();log_unlock("0123");check(log_used==last && !strstr(log_text,"Liter"),"gone after a restart");
    while(log_used)check(!log_drop(),"drop");
    log_lock();log_unlock("0123");check(log_state==LOG_READY && !log_used,"empty book reopens");
    job("Streich ihn","logbook_undo");drain();check(seen("ANSWER LOGBOOK IS EMPTY."),"empty named");
    check(!log_add("Neu.",t),"new after empty");
    puts("Undo: offered, deleted by one tap only, failure keeps it, empty logbook PASS");
    // 2.40: what was deleted is not sent again with the next question, neither
    // from the dictation nor from an answer that quoted it.
    context_clear();
    put("reply","AI SAID Dort steht TESTMARKER.\nAI TEXT DORT STEHT TESTMARKER.\n",
        strlen("AI SAID Dort steht TESTMARKER.\nAI TEXT DORT STEHT TESTMARKER.\n"));
    job("Schreib ins Logbuch TESTMARKER","logbook_add TESTMARKER");drain();
    job("Was steht zu TESTMARKER?","logbook_search all TESTMARKER");drain();
    check(context_count==2 && strstr(context_q[0],"TESTMARKER") && strstr(context_a[1],"TESTMARKER"),"quoted twice");
    job("Streich ihn","logbook_undo");drain();
    chmod("tp-phone",0500);
    if(geteuid()){
        used=log_used;log_delete();
        check(log_used==used && strstr(log_text,"TESTMARKER") && context_count==3,"failed delete keeps entry and conversation");
        job("Streich ihn","logbook_undo");drain();
    }
    chmod("tp-phone",0700);
    log_delete();check(!strstr(log_text,"TESTMARKER"),"marker deleted");
    int silent=zero(speak_text,sizeof speak_text);
    unlink("lookups");strcpy(heard_text,"Wie ist das Wetter?");strcpy(transcript_line,"WIE IST DAS WETTER?");
    voice_question(0);check(worker>0,"next question");netlimit=now()+9000;drain();
    n=slurp("lookups",b,sizeof b);
    check(n>0 && !strncmp(b,"ASK2 ",5) && strstr(b,"Wie ist das Wetter?") && !memmem(b,n,"TESTMARKER",10),"marker in the next request");
    check(strstr(b,"The newest logbook entry is deleted.")!=NULL,"neutral confirmation");
    check(silent,"nothing left to read aloud");
    // Home (KEEP) deletes nothing.
    check(!log_add("TESTMARKER bleibt",t),"kept entry");
    job("Streich ihn","logbook_undo");drain();home_tap();log_delete();
    check(strstr(log_text,"TESTMARKER bleibt") && !log_drop(),"KEEP");
    puts("Deleted entry is gone from the next request, KEEP and a failed delete keep it PASS");
    // Dark display: found entries stay here, said once the light is back.
    check(!log_add("Mit Anna telefoniert.",t),"entry");unlink("runs");
    screen_off=1;job("Wann war das mit Anna?","logbook_search all Anna");drain();
    check(seen("ANSWER DISPLAY WAS OFF. ") && access("runs",F_OK) && !log_round && !voice_asking,"dark: nothing sent");
    screen_off=0;check(!log_drop(),"drop");put("runs","x\nx\n",4);
    puts("Dark display: no second round PASS");
    // Cancelled before the worker ended: nothing is kept.
    used=log_used;job("Schreib auf","logbook_add Doch nicht");finish_job(1);drain();check(log_used==used,"cancelled");
    // Locked: named, nothing leaves the device.
    log_lock();job("Was steht im Logbuch?","logbook_search all");drain();
    check(seen("ANSWER LOGBOOK LOCKED. CONNECT WI-FI FIRST.") && slurp("runs",b,sizeof b)==4,"locked search");
    job("Schreib auf","logbook_add Zu");drain();check(!log_used,"locked add");
    puts("Search with one second round, no loop, add, cancel, locked PASS");

    // Longest entries and history stay inside the request, full book is named.
    log_unlock("0123");
    char text[TOOL_TEXT_MAX+1];memset(text,'a',TOOL_TEXT_MAX);text[TOOL_TEXT_MAX]=0;
    for(int i=0;i<12;i++)check(!log_add(text,t+i),"long entry");
    for(int i=0;i<8;i++)context_add(text,text);
    check(context_count==CONTEXT_TURNS,"six turns");
    put("reply","AI SAID Viel.\nAI TEXT VIEL.\n",28);unlink("lookups");
    char longest[TOOL_RECORD_MAX];
    snprintf(longest,sizeof longest,"logbook_search today %s",text);
    job(text,longest);drain();
    check(slurp("lookups",b,sizeof b)<=ASK2_MAX && seen("QA VIEL."),"largest request");
    check(find("",PERIOD_ALL,t)<=LOG_FOUND && strlen(out)<LOG_OUT,"bounded result");
    used=log_used;memset(log_text+used,'x',LOG_MAX-used-20);log_used=LOG_MAX-20;
    check(strstr(log_add("Kein Platz mehr da",t),"FULL")!=NULL,"full");
    puts("Largest request, six turns, bounded result, full logbook PASS");
    return 0;
}
