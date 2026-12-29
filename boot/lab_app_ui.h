// M19-A, only with LAB_APP: what service and renderer share about the program test.
#ifndef LAB_APP_UI_H
#define LAB_APP_UI_H
#include "lab_home_states.h"
enum { PAGE_APP=PAGE_SPEECH+1, TAP_APP_PAGE=TAP_SCREEN+1, TAP_APP_START };
enum { TRIAL_CALLS=2 };                 // paid requests of one confirmed test, never more
enum { TRIAL_OFF, TRIAL_READY, TRIAL_ASKING, TRIAL_CHECKING, TRIAL_RUNNING };
struct trial_view {
    int on,phase,used;                  // used: requests counted before they were sent
    int spoken,change;                  // M20: from a normal question, call[0] decided; about the running program
    struct {
        int state;                      // 0 not made, 1 on its way, 2 worked, 3 no use
        int ms,in,out;                  // -1: not known
        char why[200];                  // letters of the display only
    } call[TRIAL_CALLS];
};
#endif
