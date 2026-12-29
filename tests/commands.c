// Local view commands versus free questions. Host build, synthetic text only.
#include <stdio.h>
#include <string.h>
#include "../boot/glyphs.h"
#include "../boot/lab_command.h"
static int failures;
static void check(const char *utf8,int current,int reply,int command,int metrics,int color){
    char text[301];
    snprintf(text,sizeof text,"%s",utf8);
    if(display_cells(text)<0){printf("BAD INPUT %s\n",utf8);failures++;return;}
    struct view_command cmd={-9,-9};
    int got=reply?view_reply_parse(text,&cmd):view_command_parse(text,current,&cmd);
    if(got!=command || (got && (cmd.metrics!=metrics || cmd.color!=color))){
        printf("FAIL %s -> %d %d %d\n",utf8,got,cmd.metrics,cmd.color);
        failures++;
    }
}
static void expect(const char *utf8,int command,int metrics,int color){check(utf8,0,0,command,metrics,color);}
static void on(int current,const char *utf8,int command,int metrics,int color){check(utf8,current,0,command,metrics,color);}
static void reply(const char *utf8,int command,int metrics,int color){check(utf8,0,1,command,metrics,color);}
int main(void){
    // Transcripts arrive in the display form: uppercase, umlauts kept.
    expect("ZEIG MIR NUR DEN RAM",1,VIEW_RAM,COLOR_KEEP);
    expect("ZEIG MIR NUR DEN RAM.",1,VIEW_RAM,COLOR_KEEP);
    expect("JETZT IN ORANGE",1,0,COLOR_ORANGE);
    expect("JETZT IN ORANGE!",1,0,COLOR_ORANGE);
    expect("ZEIG MIR DEN RAM IN ORANGE",1,VIEW_RAM,COLOR_ORANGE);
    expect("SHOW ME ONLY THE RAM",1,VIEW_RAM,COLOR_KEEP);
    expect("MAKE IT BLUE",1,0,COLOR_BLUE);
    expect("ZEIG MIR CPU UND AKKU",1,VIEW_CPU|VIEW_BAT,COLOR_KEEP);
    expect("ZEIG MIR DIE ÜBERSICHT",1,VIEW_ALL,COLOR_KEEP);
    expect("ZEIG DIE AUSLASTUNG DES PROZESSORS",0,0,0);
    expect("ZEIG DEN PROZESSOR",1,VIEW_CPU,COLOR_KEEP);
    expect("IN GRÜN BITTE",1,0,COLOR_GREEN);
    expect("WEIß",1,0,COLOR_WHITE);
    expect("DIE ROTE ANZEIGE",1,0,COLOR_RED);
    expect("BLAUEN RAM",1,VIEW_RAM,COLOR_BLUE);
    expect("ROT, NEIN BLAU",0,0,0);
    expect("RAM",1,VIEW_RAM,COLOR_KEEP);
    expect("COMPUTER, ZEIG MIR DEN AKKUSTAND",1,VIEW_BAT,COLOR_KEEP);
    // Free questions stay with the model.
    expect("WARUM IST DER HIMMEL BLAU?",0,0,0);
    expect("WIE VIEL RAM BRAUCHT EIN COMPUTER?",0,0,0);
    expect("WAS IST RAM",0,0,0);
    expect("REDE",0,0,0);
    expect("REDS",0,0,0);
    expect("GRÜßE AUS KÖLN",0,0,0);
    expect("ZEIG MIR 3 RAM",0,0,0);
    expect("ZEIG MIR",0,0,0);
    expect("",0,0,0);
    expect("...",0,0,0);
    expect("ZEIG ZEIG ZEIG ZEIG ZEIG ZEIG ZEIG ZEIG ZEIG ZEIG ZEIG ZEIG RAM",0,0,0);
    // Follow-ups relative to the view on screen.
    on(VIEW_RAM,"UND JETZT AUCH CPU MIT ANZEIGEN",1,VIEW_RAM|VIEW_CPU,COLOR_KEEP);
    on(VIEW_RAM,"ZEIG MIR AUCH DEN AKKU",1,VIEW_RAM|VIEW_BAT,COLOR_KEEP);
    on(VIEW_RAM,"DAZU NOCH DIE CPU IN ROT",1,VIEW_RAM|VIEW_CPU,COLOR_RED);
    on(VIEW_RAM,"SHOW THE CPU TOO",1,VIEW_RAM|VIEW_CPU,COLOR_KEEP);
    on(VIEW_RAM,"AUCH IN ORANGE",1,0,COLOR_ORANGE);
    on(0,"ZEIG AUCH DIE CPU",1,VIEW_CPU,COLOR_KEEP);
    on(VIEW_RAM,"ZEIG NUR DIE CPU",1,VIEW_CPU,COLOR_KEEP);
    on(VIEW_ALL,"OHNE AKKU",1,VIEW_CPU|VIEW_RAM,COLOR_KEEP);
    on(VIEW_CPU|VIEW_RAM,"DIE CPU BITTE WEG",1,VIEW_RAM,COLOR_KEEP);
    on(VIEW_CPU|VIEW_RAM,"ZEIG KEINE CPU MEHR",1,VIEW_RAM,COLOR_KEEP);
    on(VIEW_ALL,"REMOVE THE BATTERY",1,VIEW_CPU|VIEW_RAM,COLOR_KEEP);
    on(VIEW_RAM,"OHNE RAM",0,0,0);
    on(0,"OHNE CPU",0,0,0);
    on(VIEW_ALL,"OHNE ROT",0,0,0);
    on(VIEW_RAM,"AUCH OHNE CPU",0,0,0);
    on(VIEW_RAM,"UND WIE VIEL DAVON IST FREI?",0,0,0);
    on(VIEW_RAM,"ZEIG MIR MEHR",0,0,0);
    // Model replies: strict VIEW form only.
    reply("VIEW CPU RAM ORANGE",1,VIEW_CPU|VIEW_RAM,COLOR_ORANGE);
    reply("VIEW CPU, RAM.",1,VIEW_CPU|VIEW_RAM,COLOR_KEEP);
    reply("VIEW CPU AND RAM IN ORANGE",1,VIEW_CPU|VIEW_RAM,COLOR_ORANGE);
    reply("VIEW BATTERY",1,VIEW_BAT,COLOR_KEEP);
    reply("VIEW ALL",1,VIEW_ALL,COLOR_KEEP);
    reply("VIEW ORANGE",1,0,COLOR_ORANGE);
    reply("VIEW",0,0,0);
    reply("VIEW RED BLUE",0,0,0);
    reply("VIEW CPU RM -RF",0,0,0);
    reply("VIEW CPU; REBOOT",0,0,0);
    reply("VIEW DISK",0,0,0);
    reply("VIEWS CPU",0,0,0);
    reply("ICH ZEIGE: VIEW CPU",0,0,0);
    reply("DER RAM IST ZU 54 PROZENT BELEGT.",0,0,0);
    reply("VIEW CPU RAM BATTERY ALL SYSTEM CPU RAM BATTERY",0,0,0);
    reply("VIEW ROT",0,0,0);
    if(failures)return 1;
    puts("Local view commands, follow-ups, model view replies and free questions PASS");
    return 0;
}
