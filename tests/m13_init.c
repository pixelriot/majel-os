// M13: the real PID 1 of the lab image (boot/init.c) with simulated system
// calls. Host build, no device: kill, mount, umount and reboot never reach the
// kernel, see tests/m13_init_calls.c.
#define _start init_main
#define INIT_CALL m13_call
#define GALAXY_MIC
#define GALAXY_LAB
#include "../boot/init.c"
