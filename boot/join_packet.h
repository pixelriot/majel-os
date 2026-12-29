// Fixed grammar: SSID bytes and the derived WPA2 key as lowercase hex.
// The values are never interpreted as shell commands or quoted config text.
static char join_config[304];
static void join_clear(void *ptr,int size){
    volatile unsigned char *p=ptr;
    while(size-->0)*p++=0;
}
static int join_hex(char c){
    return (c>='0' && c<='9') || (c>='a' && c<='f');
}
static int join_parse(const char *args){
    int n=0;
    while(join_hex(args[n]))n++;
    if(n<2 || n>64 || n%2 || args[n]!=' ')return 0;
    const char *key=args+n+1;
    for(int i=0;i<64;i++)if(!join_hex(key[i]))return 0;
    if(key[64])return 0;
    const char *parts[]={"ctrl_interface=/run/ctrl\np2p_disabled=1\nnetwork={\nssid=",args,
        "\nproto=RSN\nkey_mgmt=WPA-PSK\npairwise=CCMP\npsk=",key,"\n}\n",0};
    int used=0;
    for(int i=0;parts[i];i++){
        for(int j=0;parts[i][j] && (i!=1 || j<n);j++){
            if(used>=(int)sizeof(join_config)-1)return 0;
            join_config[used++]=parts[i][j];
        }
    }
    join_config[used]=0;
    return 1;
}

#ifndef GALAXY_INTERNET
static char link_token[33];
static int link_parse(const char *args){
    for(int i=0;i<32;i++)if(!join_hex(args[i]))return 0;
    if(args[32]!=' ' || !join_parse(args+33))return 0;
    for(int i=0;i<32;i++)link_token[i]=args[i];
    return 1;
}
#endif
