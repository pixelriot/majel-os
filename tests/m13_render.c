// M13: the renderer of tests/m11_render.c with a look at the new state.
#include "m11_render.c"
// Draw the start picture again with a cleared screen, at the same clock.
void m13_boot_full(void){boot_drawn=0;lab_render();}
void m13_word(void *to){words_copy(to,&kws_words);}
void m13_forget(void){kws_forget();wake_replies=0;}
int m13_boot(void){return boot_view;}
int m13_loading(void){return loading_percent;}
int m13_pad(void){return pad_count;}
int m13_closing(void){return power_closing;}
int m13_view(void){return power_view;}
int m13_yes(void){return POWER_YES_Y+POWER_KEY_H/2;}
int m13_no(void){return POWER_NO_Y+POWER_KEY_H/2;}
const char *m13_engine_note(void){return engine_note();}
