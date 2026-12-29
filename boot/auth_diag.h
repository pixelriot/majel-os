// The control socket can carry SSIDs and device addresses. Only emit literals.
static const char *auth_event(const char *s){
    if(s[0]!='<' || s[1]<'0' || s[1]>'9' || s[2]!='>')return 0;
    s+=3;
    if(prefix(s,"CTRL-EVENT-SSID-TEMP-DISABLED ")){
        const char *reason=" reason=WRONG_KEY";
        int n=length(s),r=length(reason);
        while(n && (s[n-1]=='\n' || s[n-1]=='\r'))n--;
        if(n>=r && prefix(s+n-r,reason))return "WIFI AUTH WRONG_KEY\n";
        return "WIFI AUTH TEMP_DISABLED\n";
    }
    if(prefix(s,"CTRL-EVENT-NETWORK-NOT-FOUND"))return "WIFI AUTH NOT_FOUND\n";
    if(prefix(s,"CTRL-EVENT-SCAN-FAILED "))return "WIFI AUTH SCAN_FAILED\n";
    if(prefix(s,"CTRL-EVENT-AUTH-REJECT "))return "WIFI AUTH REJECTED\n";
    if(prefix(s,"CTRL-EVENT-ASSOC-REJECT "))return "WIFI AUTH ASSOC_REJECTED\n";
    if(prefix(s,"CTRL-EVENT-DISCONNECTED "))return "WIFI AUTH DISCONNECTED\n";
    return 0;
}
// A scanned code: the person is waiting and can aim again. A wrong password or a
// network missing in two scans is final, no need for the whole time limit.
static int auth_final(const char *notice,int *missing){
    if(!notice)return 0;
    if(equal(notice,"WIFI AUTH WRONG_KEY\n"))return 1;
    return equal(notice,"WIFI AUTH NOT_FOUND\n") && ++*missing>=2;
}
static const char *auth_state(const char *s){
    for(int i=0;s[i];i++){
        if((i && s[i-1]!='\n') || !prefix(s+i,"wpa_state="))continue;
        const char *state=s+i+10;
        if(prefix(state,"SCANNING\n"))return "WIFI STATE SCANNING\n";
        if(prefix(state,"AUTHENTICATING\n"))return "WIFI STATE AUTHENTICATING\n";
        if(prefix(state,"ASSOCIATING\n"))return "WIFI STATE ASSOCIATING\n";
        if(prefix(state,"ASSOCIATED\n"))return "WIFI STATE ASSOCIATED\n";
        if(prefix(state,"4WAY_HANDSHAKE\n"))return "WIFI STATE 4WAY_HANDSHAKE\n";
        if(prefix(state,"GROUP_HANDSHAKE\n"))return "WIFI STATE GROUP_HANDSHAKE\n";
        if(prefix(state,"DISCONNECTED\n"))return "WIFI STATE DISCONNECTED\n";
        if(prefix(state,"INACTIVE\n"))return "WIFI STATE INACTIVE\n";
    }
    return 0;
}
