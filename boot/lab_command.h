// Local view commands from a spoken transcript. Input is the display form
// (uppercase, single-byte umlaut cells). Closed vocabulary: every word must
// be known and at least one names a metric or a colour, otherwise the text
// is a free question for the model. "AUCH"/"MIT" add to the current view,
// "OHNE"/"WEG" remove from it. A model reply can only select a view through
// view_reply_parse(): VIEW followed by known element and colour names.
#ifndef LAB_COMMAND_H
#define LAB_COMMAND_H
#include "lab_home_states.h"
struct view_command { int metrics,color; };

static const char *const command_fillers[]={
    "ZEIG","ZEIGE","ZEIGT","ZEIGEN","SHOW","DISPLAY","MIR","ME","NUR","ONLY","JUST",
    "DEN","DIE","DAS","DER","DEM","THE","MY","MEIN","MEINE","MEINEN","BITTE","PLEASE",
    "JETZT","NOW","IN","AUF","TO","AND","UND","MACH","MACHE","MAKE","IT","ES","AN",
    "ON","LIVE","FARBE","COLOR","COLOUR","ANZEIGE","ANZEIGEN","STAND","LEVEL","USAGE",
    "AUSLASTUNG","WERT","WERTE","COMPUTER","MAJEL","OK","OKAY","MAL","DOCH","HALT",
    "WIEDER","AGAIN","STATT","INSTEAD","WECHSEL","WECHSLE","SWITCH","CHANGE","ÄNDERE","MEHR",0
};
// Relative to the view on screen: add or remove the named metrics.
static const char *const command_add[]={
    "AUCH","MIT","DAZU","ZUSÄTZLICH","NOCH","PLUS","EBENFALLS","ALSO","TOO","ADD",
    "ADDITIONALLY","WITH",0
};
static const char *const command_remove[]={
    "OHNE","WEG","KEIN","KEINE","KEINEN","NICHT","AUSBLENDEN","ENTFERNE",
    "ENTFERNEN","WITHOUT","REMOVE","HIDE","NO",0
};
static const struct { const char *word; int metrics; } command_metrics[]={
    {"RAM",VIEW_RAM},{"ARBEITSSPEICHER",VIEW_RAM},{"MEMORY",VIEW_RAM},
    {"CPU",VIEW_CPU},{"PROZESSOR",VIEW_CPU},{"PROCESSOR",VIEW_CPU},
    {"AKKU",VIEW_BAT},{"AKKUSTAND",VIEW_BAT},{"BATTERIE",VIEW_BAT},{"BATTERY",VIEW_BAT},
    {"SYSTEM",VIEW_ALL},{"ÜBERSICHT",VIEW_ALL},{"OVERVIEW",VIEW_ALL},{"ALLES",VIEW_ALL},
    {0,0}
};
// German colour words also accept adjective endings, English ones do not.
static const struct { const char *word; int color,german; } command_colors[]={
    {"GRÜN",COLOR_GREEN,1},{"GREEN",COLOR_GREEN,0},{"ORANGE",COLOR_ORANGE,1},
    {"ROT",COLOR_RED,1},{"RED",COLOR_RED,0},{"BLAU",COLOR_BLUE,1},{"BLUE",COLOR_BLUE,0},
    {"GELB",COLOR_YELLOW,1},{"YELLOW",COLOR_YELLOW,0},{"CYAN",COLOR_CYAN,0},
    {"TÜRKIS",COLOR_CYAN,1},{"LILA",COLOR_PURPLE,0},{"VIOLETT",COLOR_PURPLE,1},
    {"PURPLE",COLOR_PURPLE,0},{"PINK",COLOR_PINK,0},{"ROSA",COLOR_PINK,0},
    {"WEIß",COLOR_WHITE,1},{"WEISS",COLOR_WHITE,1},{"WHITE",COLOR_WHITE,0},{0,0,0}
};
// Compare a word given in UTF-8 vocabulary spelling with a cell-encoded token.
static int command_word(const char *word,const unsigned char *token,int n,int suffix){
    int i=0;
    for(const unsigned char *w=(const unsigned char*)word;*w;i++){
        unsigned c=*w++;
        if(c==0xc3){c=0xc0+(*w++&0x3f);if(c!=0xdf)c&=~32u;}
        if(i>=n || token[i]!=c)return 0;
    }
    if(i==n)return 1;
    if(!suffix)return 0;
    // German colour adjectives: ROTE, BLAUEN, GRÜNER, ...
    const unsigned char *s=token+i;
    int rest=n-i;
    return (rest==1 && s[0]=='E') ||
           (rest==2 && s[0]=='E' && (s[1]=='N' || s[1]=='R' || s[1]=='S' || s[1]=='M'));
}
static int command_listed(const char *const *list,const unsigned char *token,int n){
    for(int i=0;list[i];i++)if(command_word(list[i],token,n,0))return 1;
    return 0;
}
// current: metrics on screen, 0 when no view is open. Sets out->metrics to
// the complete selection, or 0 to keep the current one.
static int view_command_parse(const char *text,int current,struct view_command *out){
    const unsigned char *p=(const unsigned char*)text;
    struct view_command cmd={0,COLOR_KEEP};
    int words=0,add=0,remove=0;
    while(*p){
        while(*p && !((*p>='A' && *p<='Z') || (*p>='0' && *p<='9') || *p>=0xc0))p++;
        if(!*p)break;
        const unsigned char *start=p;
        while((*p>='A' && *p<='Z') || (*p>='0' && *p<='9') || *p>=0xc0)p++;
        int n=p-start,known=0;
        if(++words>12)return 0;
        for(int i=0;command_metrics[i].word && !known;i++)
            if(command_word(command_metrics[i].word,start,n,0)){cmd.metrics|=command_metrics[i].metrics;known=1;}
        for(int i=0;command_colors[i].word && !known;i++)
            if(command_word(command_colors[i].word,start,n,command_colors[i].german)){cmd.color=command_colors[i].color;known=1;}
        if(!known && command_listed(command_add,start,n))add=known=1;
        if(!known && command_listed(command_remove,start,n))remove=known=1;
        if(!known && command_listed(command_fillers,start,n))known=1;
        if(!known)return 0;
    }
    if(add && remove)return 0;
    if(remove){
        // Only a named metric can be removed, and something must remain.
        if(!current || !cmd.metrics || !(current&~cmd.metrics))return 0;
        cmd.metrics=current&~cmd.metrics;
    }else if(add && cmd.metrics)cmd.metrics|=current;
    if(!cmd.metrics && cmd.color==COLOR_KEEP)return 0;
    *out=cmd;
    return 1;
}
// Model reply in display form: exactly "VIEW" and then only element and
// colour names, for example "VIEW CPU RAM ORANGE". Anything else is text.
static int view_reply_parse(const char *text,struct view_command *out){
    static const struct { const char *word; int metrics,color; } names[]={
        {"CPU",VIEW_CPU,COLOR_KEEP},{"RAM",VIEW_RAM,COLOR_KEEP},{"BATTERY",VIEW_BAT,COLOR_KEEP},
        {"ALL",VIEW_ALL,COLOR_KEEP},{"SYSTEM",VIEW_ALL,COLOR_KEEP},
        {"GREEN",0,COLOR_GREEN},{"ORANGE",0,COLOR_ORANGE},{"RED",0,COLOR_RED},
        {"BLUE",0,COLOR_BLUE},{"YELLOW",0,COLOR_YELLOW},{"CYAN",0,COLOR_CYAN},
        {"PURPLE",0,COLOR_PURPLE},{"PINK",0,COLOR_PINK},{"WHITE",0,COLOR_WHITE},
        {"AND",0,COLOR_KEEP},{"IN",0,COLOR_KEEP},{0,0,0}
    };
    const unsigned char *p=(const unsigned char*)text;
    struct view_command cmd={0,COLOR_KEEP};
    int words=0,colors=0;
    while(*p){
        while(*p==' ' || *p==',' || *p=='.' || *p==':')p++;
        if(!*p)break;
        const unsigned char *start=p;
        while(*p>='A' && *p<='Z')p++;
        int n=p-start,known=0;
        if(!n || ++words>8)return 0;
        if(words==1){
            if(n!=4 || memcmp(start,"VIEW",4))return 0;
            continue;
        }
        for(int i=0;names[i].word && !known;i++)
            if(command_word(names[i].word,start,n,0)){
                cmd.metrics|=names[i].metrics;
                if(names[i].color!=COLOR_KEEP){cmd.color=names[i].color;colors++;}
                known=1;
            }
        if(!known)return 0;
    }
    if(words<2 || colors>1)return 0;
    *out=cmd;
    return 1;
}
#endif
