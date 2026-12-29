#!/usr/bin/env bash
# M12: threads and the unchanged limits of both boxes on this kernel (x86-64,
# root of a user namespace, as tests/m11_sandbox.sh).
#   1. The production spawn code passes exactly 2, 4 or 6 to Parakeet, turns
#      every other value into 4 and gives Whisper 4 whatever is set.
#   2. The x86 build of the pinned Parakeet sources transcribes the longest
#      M12 clip with 2, 4 and 6 threads under RLIMIT_AS 1536 MiB, NPROC 16 and
#      the seccomp filter. glibc needs more address space per thread than musl
#      on the device, so passing here is the harder case.
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build/m12
work=$(mktemp -d build/m12/sandbox.XXXXXXXX)
trap 'rm -rf -- "$work"' EXIT
sed 's/0xc00000b7u/0xc000003eu/' boot/lab_stt_spawn.h > "$work/lab_stt_spawn.h"
sed 's/^    int which=argc>1?atoi(argv\[1\]):-1,in,out,status;/    if(argc>2)stt_b_threads=atoi(argv[2]);\n&/' tests/m11_limits.c > "$work/limits.c"
grep -q 'stt_b_threads=atoi' "$work/limits.c"
cc -O2 -Wall -Werror -static -I"$work" "$work/limits.c" -o "$work/limits"
cat > "$work/real.c" <<'C'
#define _GNU_SOURCE
#define STT_RAM "/run/stt"
#define STT_UID 65533
#define STT_THREADS 4
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include "lab_stt_spawn.h"
static char wav[320044],out[4096];
int main(int argc,char **argv){
    int in,from,status;
    if(argc!=3)return 2;
    signal(SIGPIPE,SIG_IGN);
    stt_b_threads=atoi(argv[1]);
    int f=open(argv[2],O_RDONLY);long n=read(f,wav,sizeof wav);close(f);
    pid_t pid=stt_exec_box(1,&in,&from);
    if(pid<0 || n<=44)return 3;
    for(long at=0,k;at<n;at+=k)if((k=write(in,wav+at,n-at))<=0)break;
    close(in);
    long got=0,k;
    while((k=read(from,out+got,sizeof out-1-got))>0)got+=k;
    struct rusage use;
    wait4(pid,&status,0,&use);
    printf("%s\nEXIT %d RSS_MIB %ld\n",out,WIFEXITED(status)?WEXITSTATUS(status):-WTERMSIG(status),use.ru_maxrss/1024);
    return 0;
}
C
# The worker is linked against glibc: a static build is not at hand, so the
# box gets the few libraries it names, read-only like engine and model.
engine=build/stt/parakeet/majel-parakeet-x86
model=build/stt/parakeet/parakeet-tdt-0.6b-v3-Q4_K_M.gguf
cc -O2 -Wall -Werror -static -I"$work" "$work/real.c" -o "$work/real"
clip=$(ls -S build/m12/clips/*.full.wav | head -1)
libs=$(ldd "$engine" | grep -o '/[^ ]*' | sort -u || true)
podman unshare unshare -m bash -euc '
    work=$1 engine=$2 model=$3 clip=$4; shift 4
    mount -t tmpfs -o mode=755,size=700m m12 /run
    mkdir -m 0711 /run/stt /run/stt-b
    printf WHISPER > /run/stt/model; printf PARAKEET > /run/stt-b/model; chmod 0444 /run/stt*/model
    install -m 0555 "$work/limits" /run/stt/engine; install -m 0555 "$work/limits" /run/stt-b/engine
    for n in 2 4 6 0 1 3 5 8 -2 99; do for box in 0 1; do "$work/limits" $box $n > "$work/t$box.$n"; done; done
    rm -f /run/stt-b/engine /run/stt-b/model
    install -m 0555 "$engine" /run/stt-b/engine; install -m 0444 "$model" /run/stt-b/model
    for lib in "$@"; do install -D -m 0555 "$lib" "/run/stt-b$lib"; done
    for n in 2 4 6; do "$work/real" $n "$clip" > "$work/real.$n"; done' \
    x "$PWD/$work" "$PWD/$engine" "$PWD/$model" "$PWD/$clip" $libs
for n in 2 4 6 0 1 3 5 8 -2 99; do
    want=4; [[ $n == 2 || $n == 6 ]] && want=$n
    grep -q "^ARGV 3 /model 4 " "$work/t0.$n" || { echo "Whisper with $n"; cat "$work/t0.$n"; exit 1; }
    grep -q "^ARGV 3 /model $want " "$work/t1.$n" || { echo "Parakeet with $n"; cat "$work/t1.$n"; exit 1; }
    grep -q 'LIMITS AS 1536 CPU 120 FSIZE 0 CORE 0 NOFILE 8 NPROC 16' "$work/t1.$n"
done
echo 'Spawn code: Parakeet 2, 4 or 6, anything else 4, Whisper always 4, limits unchanged PASS'
for n in 2 4 6; do
    grep -q '^EXIT 0 ' "$work/real.$n" && grep -q '^AI TEXT ' "$work/real.$n" || { echo "real worker, $n threads"; cat "$work/real.$n"; exit 1; }
    echo "$n threads: $(grep '^EXIT' "$work/real.$n")"
done
cmp <(grep '^AI TEXT' "$work/real.2") <(grep '^AI TEXT' "$work/real.4")
cmp <(grep '^AI TEXT' "$work/real.6") <(grep '^AI TEXT' "$work/real.4")
echo "Real x86 worker under 1536 MiB and 16 processes, $(basename "$clip"), same text with 2, 4 and 6 threads PASS"
