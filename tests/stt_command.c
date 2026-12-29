// Host helper for the M09 engine test: run a display-form transcript through
// the real command parser (boot/lab_command.h). Prints "VIEW <m> <c>" or "TEXT".
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "../boot/glyphs.h"
#include "../boot/lab_command.h"
int main(int argc,char **argv){
    if(argc<2)return 2;
    char line[512];
    snprintf(line,sizeof line,"%s",argv[1]);
    if(display_cells(line)<0){puts("TEXT");return 0;}
    struct view_command cmd;
    int current=argc>2?atoi(argv[2]):0;
    if(view_command_parse(line,current,&cmd))printf("VIEW %d %d\n",cmd.metrics,cmd.color);
    else puts("TEXT");
    (void)view_reply_parse;
    return 0;
}
