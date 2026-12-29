// A separate AES-GCM envelope is appended to the existing WLAN record.
// The USB host calibrates the clock once, never during a touch request.
#define AI_PLAIN 534  // clock source + two 10-digit timestamps + 513-byte key field
#define AI_SIZE (36+AI_PLAIN+16)
static unsigned char staged[AI_SIZE];
static long stage_until;
static char device_key[513],clock_source;
static long clock_base,clock_utc;
static void forget_session(void){
    OPENSSL_cleanse(device_key,sizeof device_key);
    clock_base=clock_utc=0;
    clock_source=0;
}
static long device_time(char source){
    if(source=='S')return time(NULL);
    if(source!='R')return -1;
    int fd=open("/sys/class/rtc/rtc0/since_epoch",O_RDONLY|O_CLOEXEC);
    if(fd<0)return -1;
    char buf[32]={0};
    ssize_t n=read(fd,buf,sizeof buf-1);
    close(fd);
    if(n<=0 || strspn(buf,"0123456789")<10)return -1;
    return strtol(buf,NULL,10);
}
static int sane_time(long value){
    return value>=1704067200L && value<4102444800L;
}
static long utc_now(void){
    long stamp=device_time(clock_source);
    if(!sane_time(stamp) || stamp<clock_base-3)return 0;
    long utc=clock_utc+(stamp-clock_base);
    return sane_time(utc)?utc:0;
}
static void report_clock(void){
    char source='R',line[64];
    long stamp=device_time(source);
    if(!sane_time(stamp)){source='S';stamp=device_time(source);}
    if(!sane_time(stamp)){reply("LAB CLOCK ERROR\n");return;}
    snprintf(line,sizeof line,"LAB CLOCK %c %ld\n",source,stamp);
    reply(line);
}
// No PIN since 2.32. Everything is sealed with this fixed, public code, which is
// also in lab.py: the files are NOT protected against someone who has the phone.
// The format stays the one of the PIN, so 2.31 opens them with this code and a
// real PIN can come back later.
#define OPEN_PIN "0000"
// The envelope of the WLAN and the AI record: 8 bytes magic (authenticated),
// salt, nonce, ciphertext and tag. Opens (seal=0) or makes one (seal=1).
static int envelope(int seal,const char *pin,unsigned char *blob,unsigned char *plain,int size){
    unsigned char key[32],end[16];
    unsigned char *in=seal?plain:blob+36,*out=seal?blob+36:plain,*tag=blob+36+size;
    int n=0;
    EVP_CIPHER_CTX *ctx=EVP_CIPHER_CTX_new();
    int ok=ctx && (!seal || RAND_bytes(blob+8,28)==1) &&
        EVP_PBE_scrypt(pin,strlen(pin),blob+8,16,32768,8,1,67108864,key,32)==1 &&
        EVP_CipherInit_ex(ctx,EVP_aes_256_gcm(),NULL,key,blob+24,seal)==1 &&
        EVP_CipherUpdate(ctx,NULL,&n,blob,8)==1 &&
        EVP_CipherUpdate(ctx,out,&n,in,size)==1 && n==size &&
        (seal || EVP_CIPHER_CTX_ctrl(ctx,EVP_CTRL_GCM_SET_TAG,16,tag)==1) &&
        EVP_CipherFinal_ex(ctx,end,&n)==1 && !n &&
        (!seal || EVP_CIPHER_CTX_ctrl(ctx,EVP_CTRL_GCM_GET_TAG,16,tag)==1);
    EVP_CIPHER_CTX_free(ctx);
    OPENSSL_cleanse(key,sizeof key);
    if(!ok && !seal)OPENSSL_cleanse(plain,size);
    return ok;
}
static int unlock_assistant(unsigned char *blob,const char *pin){
    unsigned char plain[AI_PLAIN]={0};
    int ok=!memcmp(blob,"MAJELAI",8) && envelope(0,pin,blob,plain,AI_PLAIN);
    char *value=(char*)plain+21;
    ok=ok && !plain[AI_PLAIN-1] && !strncmp(value,"sk-",3) &&
        strlen(value)>=12 && strspn(value,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")==strlen(value) &&
        strspn((char*)plain+1,"0123456789")==20;
    if(ok){
        clock_source=plain[0];
        clock_utc=strtol((char*)plain+11,NULL,10);
        plain[11]=0;
        clock_base=strtol((char*)plain+1,NULL,10);
        ok=sane_time(clock_base) && sane_time(clock_utc) && utc_now();
        if(ok)memcpy(device_key,value,strlen(value)+1);
    }
    OPENSSL_cleanse(plain,sizeof plain);
    if(!ok)forget_session();
    return ok;
}
