// Live microphone level, shared by the USB voice experiment and the lab service.
// Scroll the last 2.4 s of measured peaks inside one 1200 x 220 button.
enum { BARS=30 };
static void draw_mic_meter(int y,const struct endpoint *e,int *levels,int shift){
    int x=BUTTON_X+48;
    u32 red=pixel(0xff4242);
    rect(BUTTON_X,y,BUTTON_W,BUTTON_H,red);
    if(e->wait_seconds && !e->speaking)text(x,y+43,5,black,"COMPUTER");
    else text(x,y+43,7,black,"MIC ON");
    int tenths=(e->frames+e->skipped)/(RATE/10);
    int end=num(x,y+126,5,black,tenths/10);
    text(end,y+126,5,black,".");
    num(end+30,y+126,5,black,tenths%10);
    text(end+90,y+126,5,black,"S");
    int height=4;
    for(int v=e->peak-e->noise;v>2 && height<132;v=v*3/4)height+=8;
    for(int i=0;i<BARS;i++){
        if(shift)levels[i]=i+1<BARS?levels[i+1]:height;
        rect(x+300+i*27,y+104-levels[i]/2,18,levels[i],black);
    }
    // A shrinking line marks the remaining pause before automatic stop.
    if(e->speaking)rect(x+300,y+186,801*(quiet_limit(e)-e->quiet)/quiet_limit(e),8,black);
}
