# Runs in Galaxy recovery via adb shell. Only SYSTEM is eligible for a temporary mount.
set -u
echo '=== ALSA ==='
uname -r
for f in /proc/asound/cards /proc/asound/pcm /proc/asound/devices /proc/asound/card*/pcm*c/info; do
    if [ -r "$f" ]; then echo "--- $f"; cat "$f"; fi
done
ls -l /dev/snd/
echo '=== ALSA controls ==='
chmod 700 "$1" && "$1"
echo "Probe status $?"
echo '=== Audio configuration ==='
base="$1-system"
mounted=0
cleanup() {
    if [ "$mounted" = 1 ]; then umount "$base" || echo 'WARN: SYSTEM noch lesend eingebunden'; fi
    rmdir "$base" 2>/dev/null || true
}
trap cleanup EXIT
trap 'exit 1' HUP INT TERM
system=$(readlink -f /dev/block/platform/*/by-name/SYSTEM)
if [ "$system" = /dev/block/sda14 ] && [ -b "$system" ]; then
    if grep -Eq '(^/dev/block/sda14 |/by-name/SYSTEM )' /proc/mounts; then
        echo 'SYSTEM bereits eingebunden'
    elif mkdir "$base" && mount -t ext4 -o ro,noload,nosuid,nodev,noexec "$system" "$base"; then
        mounted=1
        echo 'SYSTEM temporär ro,noload'
    else
        echo 'SYSTEM nicht eingebunden'
    fi
fi
for dir in /vendor/etc /system/etc /system/vendor/etc "$base"/etc "$base"/vendor/etc "$base"/system/etc "$base"/system/vendor/etc; do
    [ -d "$dir" ] || continue
    for f in "$dir"/*mixer*.xml "$dir"/*audio*.xml "$dir"/*sound*.xml "$dir"/*audio*.conf; do
        [ -f "$f" ] || continue
        echo "--- $f"
        case "$f" in
            *mixer*.xml|*audio_platform*.xml|*audio_policy_configuration.xml|*audio_policy.conf)
                head -c 524288 "$f"; echo ;;
        esac
    done
done
echo '=== End ==='
