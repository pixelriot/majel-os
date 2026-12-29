#include "../boot/lab_display.c"
static u32 screen[1440*2560];
static void check(int ok){if(!ok)sys(93,1,0,0);}
void _start(void){
    mem=(unsigned char*)screen;stride=5760;
    char bad[]="\xc3";
    check(display_cells(bad)==-1);
    char phrase[]="GRÜßE AUS KÖLN";
    check(display_cells(phrase)==14);
    char test[]="ÄÖÜäöüÄöüßẞ";
    check(display_cells(test)==11);
    for(int i=0;i<9;i++)check((unsigned char)test[i]==(i%3==0?GL_AE:i%3==1?GL_OE:GL_UE));
    check((unsigned char)test[9]==GL_SHARP_S && test[10]==test[9]);
    lab_idle();
    for(int i=0;i<12;i++)check(pad_hit(310+i%3*400,920+i/3*340)==10+i);
    check(pad_hit(550,2280)==22 && !pad_hit(510,900));
    lab_pad(4,0,0);lab_render();lab_pad(-1,0,0);
    char answer[]="FÜNF GRÜNE BÄUME IN KÖLN ÜBER DER STRAßE. Ä Ö Ü";
    check(display_cells(answer)>0);
    lab_answer(answer);
    // F is the first glyph. Inspect both dots of the following Ü and the gap.
    int x=104+6*8,y=600-16;
    check(screen[y*1440+x+8]==ink && screen[y*1440+x+24]==ink);
    check(screen[y*1440+x+16]==black && screen[(y+8)*1440+x+8]==black);
    check(screen[600*1440+x]==ink);
    check(screen[(600+136-16)*1440+112]==ink);
    check(sys(64,1,mem,sizeof screen)==sizeof screen);
    sys(93,0,0,0);
}
