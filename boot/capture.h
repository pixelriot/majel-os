// Stream the visible framebuffer page. No redraw or filesystem access.
// One SHOT DATA line contains up to 32 pairs of (24-bit run length, RGB).
static long millis(void);
static int write_all(int fd,const char *s,int n,long deadline){
    while(n>0){
        long now=millis();
        if(now<0 || now>=deadline)return 0;
        long sent=sys(64,fd,s,n);
        if(sent>0){s+=sent;n-=sent;continue;}
        if(sent!=-11 && sent!=-4)return 0;
        long ts[]={0,2000000};
        sys(101,ts,0,0);
    }
    return 1;
}
static void hex6(char *p,u32 value){
    for(int j=5;j>=0;j--){
        p[j]="0123456789ABCDEF"[value&15];
        value>>=4;
    }
}
static int capture(int fd){
    if(var[0]!=1440 || var[1]!=2560 || stride!=5760 || var[6]!=32)return 0;
    long deadline=millis()+5000;
    static const char header[]="SHOT BEGIN 1440 2560\n";
    if(!write_all(fd,header,sizeof(header)-1,deadline))return 0;
    static char data[10+32*12+1]="SHOT DATA ";
    int pos=10;
    const u32 *pixels=(const u32*)mem;
    const int size=1440*2560;
    for(int i=0;i<size;){
        u32 value=pixels[i];
        int start=i++;
        while(i<size && pixels[i]==value)i++;
        hex6(data+pos,i-start);
        // Use the physical S7 order, even when /swap changes rendering.
        hex6(data+pos+6,physical_rgb(value));
        pos+=12;
        if(pos==10+32*12 || i==size){
            data[pos++]='\n';
            if(!write_all(fd,data,pos,deadline))return 0;
            pos=10;
        }
    }
    return write_all(fd,"SHOT END\n",9,deadline);
}
