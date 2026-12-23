#!/bin/sh
set -eu
cc2_boot_note() {
    case "$1" in reactor|extensions|camera) ;; *) return 0;; esac
    [ "$(id -u)" = 0 ] || return 0
    [ -d /opt/usr ] && [ ! -L /opt/usr ] || return 0
    grep -q ' /opt/usr ' /proc/mounts || return 0
    cc2_status=/opt/usr/cc2-$1-boot.status
    [ ! -L "$cc2_status" ] && { [ ! -e "$cc2_status" ] || [ -f "$cc2_status" ]; } || return 0
    cc2_tmp=$(mktemp /opt/usr/.cc2-boot-status.XXXXXX) || return 0
    printf '%s\n' "$2" >"$cc2_tmp" && chmod 600 "$cc2_tmp" &&
        mv -f "$cc2_tmp" "$cc2_status" || { rm -f "$cc2_tmp";return 0; }
}

base=/opt/usr/cc2-reactor-runtime-v2
source=/opt/inst/cc2-printer-extensions13
native=$base/elegoo_printer
marker=/opt/usr/cc2-rfid/enabled
journal=/opt/usr/cc2-rfid/lifecycle
pending=/opt/usr/cc2-rfid/lifecycle.next
stop() { cc2_boot_note extensions 'STOP=printer_extension_qualification_failed';echo 'STOP: printer extension qualification failed' >&2; exit 125; }
matches() {
    [ -f "$1" ] && [ ! -L "$1" ] &&
        printf '%s  %s\n' "$2" "$1" | sha256sum -c >/dev/null 2>&1
}
[ -z "${LD_PRELOAD:-}" ] || stop
# The final runtime hash replaces the former duplicate outer hashes.
# On corruption preserve the old, verified native-only fallback policy.
native_fallback() {
    for evidence in "$marker" "$journal" "$pending"; do
        [ ! -e "$evidence" ] && [ ! -L "$evidence" ] || stop
    done
    matches /opt/bin/elegoo_printer 2109aa394eabd07727e45c6217936b480fd116989a86ecc9319fa1faa9074711 || stop
    cc2_boot_note extensions 'FALLBACK=verified_native_source runtime_image_refused'
    exec /opt/bin/elegoo_printer "$@"
}
matches "$native" 2109aa394eabd07727e45c6217936b480fd116989a86ecc9319fa1faa9074711 || native_fallback "$@"
reactor=$base/libcc2-reactor-v2.so
matches "$reactor" 05f6be9de1a6bf0f216fc4b0c27f6bcd3662f1a265edf7b0a00ab0b50ac5ba17 || stop
cavity=$source/libcc2-cavity-floor-r1.so
matches "$cavity" 44fbb955abc75f45d9680970ad24e013974daa33526db478f01cabe4e6a763a2 || stop
preloads=$reactor:$cavity
retire=/opt/inst/cc2-rfid13/retire-inactive
if [ -e "$retire" ] || [ -L "$retire" ]; then
    [ -f "$retire" ] && [ ! -L "$retire" ] || stop
    retired=$("$retire") || stop
    if [ -n "$retired" ]; then
        logger -t cc2-rfid "Canvas migration: $retired" || printf '%s\n' "$retired"
    fi
fi
# CC2_CANVAS_GATE_BEGIN
[ ! -e "$pending" ] && [ ! -L "$pending" ] || stop
if [ -e "$journal" ] || [ -L "$journal" ]; then
    [ -f "$journal" ] && [ ! -L "$journal" ] || stop
    recovery_worker=$source/recover-worker
    matches "$recovery_worker" b05dadfc65409e6329b2ee281501fea51335248f5dbe298946f8be6c4180d420 || stop
    status=0
    "$recovery_worker" --boot-policy || status=$?
    if [ "$status" -eq 20 ]; then
        "$recovery_worker" --recover-original || stop
        status=0
        "$recovery_worker" --boot-policy || status=$?
        [ "$status" -eq 10 ] || stop
    fi
    case "$status" in
        0) ;;
        10)
            [ -f "$marker" ] && [ ! -L "$marker" ] || stop
            [ "$(cat "$marker")" = CC2-RFID-NATIVE-R2 ] || stop
            guard=/opt/usr/cc2-rfid/libcc2-rfid.so
            matches "$guard" f8f731bd44550739c8773089df3b15b7e155c298df2737b4b2a12132fa6f6f96 || stop
            preloads=$preloads:$guard
            ;;
        *) stop;;
    esac
elif [ -e "$marker" ] || [ -L "$marker" ]; then
    stop
fi
# CC2_CANVAS_GATE_END
. /opt/inst/cc2-connections/native-preload.sh
[ "$network_enabled" = 0 ] || preloads=$network_library:$preloads
library_path=/opt/lib:/lib:/usr/lib
loaded=$(LD_LIBRARY_PATH="$library_path" LD_PRELOAD="$preloads" /lib/ld-linux-armhf.so.3 --list "$native") || stop
for module in $(printf '%s' "$preloads" | tr ':' ' '); do
    printf '%s\n' "$loaded" | awk -v module="$module" '$1 == module || $3 == module { found=1 } END { exit !found }' || stop
done
cc2_boot_note extensions 'LAUNCH=verified_native_extensions'
CC2_NETWORK_COMPAT_TRIAL="$network_enabled" CC2_REACTOR_RUNTIME_V2=1 LD_LIBRARY_PATH="$library_path" LD_PRELOAD="$preloads" exec "$native" "$@"
