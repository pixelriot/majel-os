#!/bin/busybox sh
# DHCP for both the one-shot test and the resident MAJEL connection.
set -ef
case "$1" in
    deconfig) /bin/busybox rm -f /run/lease-ready; exit 0 ;;
    bound|renew) ;;
    *) exit 0 ;;
esac
/bin/busybox rm -f /run/lease-ready
[ "$interface" = wlan0 ] || exit 1
ipv4() {
    case "$1" in ''|*[!0-9.]*|.*|*.|*..*) return 1 ;; esac
    local IFS=.
    set -- $1
    [ "$#" = 4 ] || return 1
    for part do
        case "$part" in 0?*|????*) return 1 ;; esac
        [ "$part" -le 255 ] || return 1
    done
}
ipv4 "$ip" && ipv4 "$subnet" || exit 1
/bin/busybox ifconfig wlan0 "$ip" netmask "$subnet" up
case "$router" in *[!0-9.\ ]*) exit 1 ;; esac
gateway=${router%% *}
ipv4 "$gateway" || exit 1
if [ "$1" = renew ]; then
    /bin/busybox ip route replace default via "$gateway" dev wlan0
else
    /bin/busybox route add default gw "$gateway" dev wlan0
fi
: > /run/gateway
case "$dns" in *[!0-9.\ ]*) exit 1 ;; esac
: > /etc/resolv.conf
count=0
for server in $dns; do
    ipv4 "$server" || continue
    case "$server" in 0.*|127.*) continue ;; esac
    printf 'nameserver %s\n' "$server" >> /etc/resolv.conf
    count=$((count+1))
    [ "$count" -lt 3 ] || break
done
[ "$count" -gt 0 ] || exit 1
printf "1\n" > /run/lease-ready
