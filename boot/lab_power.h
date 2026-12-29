// M13: restart, power off and recovery. Shared by the service, which asks and
// cleans up, and PID 1, which alone carries it out.
//
// The service names a confirmed wish by its exit code and only after its
// workers ended and USERDATA was unmounted. Everything else, a crash, a signal
// or any other exit code, means recovery as before.
#ifndef LAB_POWER_H
#define LAB_POWER_H
enum { POWER_NONE, POWER_RESTART, POWER_OFF, POWER_RECOVERY };
enum { POWER_EXIT=80 };                 // 81 restart, 82 power off
static inline int power_exit(int wish){return wish==POWER_RESTART || wish==POWER_OFF?POWER_EXIT+wish:0;}
// status as wait4() reports it. Signals and unknown codes are not a wish.
static inline int power_wanted(int status){
    int code=status>>8&255;
    if(status&0x7f)return POWER_RECOVERY;
    return code==POWER_EXIT+POWER_RESTART?POWER_RESTART:code==POWER_EXIT+POWER_OFF?POWER_OFF:POWER_RECOVERY;
}
#endif
