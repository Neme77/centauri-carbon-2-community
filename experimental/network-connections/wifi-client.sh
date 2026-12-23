#!/bin/sh
# R4.21. A saved static profile can precede S23. Wait off the boot path.
ROOT=/opt/usr/cc2-network-manager
native(){
    exec /bin/sh /etc/rc.common "$ROOT/native-udhcpc_wlan0" "$@"
}
managed(){
    case "${1:-}" in
        start|boot) exec "$ROOT/control" --client start wifi;;
        restart|reload) exec "$ROOT/control" --client restart wifi;;
        stop) exec "$ROOT/control" --client stop wifi;;
        enabled|enable|disable) exit 0;;
        *) exit 1;;
    esac
}
if [ -x "$ROOT/control" ];then
    request=$$
    "$ROOT/control" --wifi-entry "${1:-}" "$request"
    case "$?" in
        0) managed "$@";;
        10)
            (
                trap '' HUP
                "$ROOT/control" --wifi-wait "$request" && exit 0
                "$ROOT/control" --wifi-fallback "$request" || exit 0
                native "$@"
            ) </dev/null >/dev/null 2>&1 &
            exit "$?"
            ;;
        *) "$ROOT/control" --managed && managed "$@";;
    esac
fi
native "$@"
