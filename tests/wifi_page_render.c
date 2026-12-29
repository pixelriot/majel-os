// Glyph probes for the WI-FI page. The font and the framebuffer are static in
// the renderer, so this file includes tests/m11_render.c the way m13_render.c does.
#include "m11_render.c"
enum { SEE_STATE, SEE_NOTE, SEE_NAME, SEE_TITLE, SEE_UNLOCK };
int wifi_log_asks(void){return log_asks;}
int wifi_pad(void){return pad_count;}
int wifi_unlock_y(void){return WIFI_UNLOCK_Y+WIFI_UNLOCK_H/2;}
const char *wifi_shown(void){return wifi_label;}
static int cell_ink(int x,int y,int s,u32 c,unsigned letter){
    unsigned base=letter;
    if(letter==GL_AE || letter==GL_OE || letter==GL_UE){
        if(y<2*s)return 0;
        if(frame_buffer[(y-2*s+s/2)*1440+(x+s+s/2)]!=c)return 0;
        if(frame_buffer[(y-2*s+s/2)*1440+(x+3*s+s/2)]!=c)return 0;
        base=letter==GL_AE?'A':letter==GL_OE?'O':'U';
    }
    if(x<0 || y<0 || x+5*s>1440 || y+7*s>2560)return 0;
    const unsigned char *g=font[base];
    int any=letter==' ';
    for(int j=0;j<7;j++)for(int i=0;i<5;i++){
        int on=g[j]&(16>>i);
        u32 got=frame_buffer[(y+j*s+s/2)*1440+(x+i*s+s/2)];
        if(on){if(got!=c)return 0;any=1;}
        else if(got==c)return 0;
    }
    return any;
}
static int text_at(int x,int y,int s,u32 c,const char *str){
    if(!str || !str[0])return 0;
    for(const unsigned char *p=(const unsigned char *)str;*p;p++){
        if(!cell_ink(x,y,s,c,*p))return 0;
        x+=6*s;
    }
    return 1;
}
static int centred(const char *str,int y,int s,u32 c){
    int n=0;
    while(str[n])n++;
    return text_at(720-(n*6-1)*s/2,y,s,c,str);
}
int wifi_sees(int kind,const char *text){
    if(kind==SEE_TITLE)return text_at(104,360,12,amber(),"<") && text_at(248,360,12,ink,"WI-FI");
    if(kind==SEE_STATE)return text_at(1336-(length(text)*6-1)*8,WIFI_STATE_Y,8,amber(),text);
    if(kind==SEE_NOTE)return centred(text,WIFI_NOTE_Y,7,muted());
    if(kind==SEE_NAME)return centred(text,WIFI_NAME_Y,length(text)<=25?8:6,ink);
    if(kind==SEE_UNLOCK)return centred("CONNECT",WIFI_UNLOCK_Y+60,10,black);
    return 0;
}
int scan_dot(int x,int y){return frame_buffer[(SCAN_Y+y*SCAN_DOT+4)*1440+SCAN_X+x*SCAN_DOT+4]&255;}
int scan_hint_seen(const char *text){return centred(text,SCAN_HINT_Y,6,amber());}
int scan_starting(void){return centred("STARTING CAMERA",SCAN_Y+CAM_H*SCAN_DOT/2,8,ink) && text_at(1336-(9*6-1)*6,390,6,amber(),"CAMERA ON");}
int scan_closed(void){return centred("CODE FOUND",SCAN_HINT_Y,6,pixel(0x76ff76)) && frame_buffer[(SCAN_Y+80*SCAN_DOT+4)*1440+SCAN_X+MARK_X*SCAN_DOT+4]==pixel(0x76ff76);}
int wifi_unlock_on(void){
    return frame_buffer[685*1440+200]==amber() && wifi_sees(SEE_UNLOCK,0);
}
