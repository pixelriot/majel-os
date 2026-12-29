#!/bin/busybox sh
# One-shot IP test. No gateway, DNS, shell fragments or files from DHCP.
case "$1" in
    bound|renew)
        [ "$interface" = wlan0 ] || exit 1
        case "$ip" in ''|*[!0-9.]*) exit 1;; esac
        case "$subnet" in ''|*[!0-9.]*) exit 1;; esac
        exec /bin/busybox ifconfig wlan0 "$ip" netmask "$subnet" up
        ;;
esac
exit 0
