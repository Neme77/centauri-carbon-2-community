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
hold=/tmp/cc2-r413-isolated
held(){ [ -e "$hold" ] || [ -L "$hold" ]; }
hold_rfid(){
    held || /bin/busybox mkdir -m 700 "$hold" || held || {
        printf '%s\n' CC2_RFID_HOLD_STORAGE_UNAVAILABLE >&2 || :
    }
}
# R4.15. A previously completed restore may leave the exact stage template.
# Its presence is evidence of staging only. Do not remove it or edit history.
private_rfid_file() {
    local meta size
    [ -f "$1" ] && [ ! -L "$1" ] || return 1
    size=$2
    meta=$(/bin/busybox ls -ldn "$1") || return 1
    set -- $meta
    [ "$#" -ge 5 ] && [ "$1:$2:$3:$4:$5" = "-rw-------:1:0:0:$size" ]
}
unchanged_disabled_template() {
    local prefix
    [ "$1" = BOOT_POLICY=stock ] && [ "${#2}" = 64 ] || return 1
    held && return 1
    [ ! -e "$pending" ] && [ ! -L "$pending" ] &&
    [ ! -e /opt/usr/cc2-rfid/activation-request ] && [ ! -L /opt/usr/cc2-rfid/activation-request ] &&
    [ ! -e /opt/usr/cc2-rfid/activate-on-ready ] && [ ! -L /opt/usr/cc2-rfid/activate-on-ready ] || return 1
    private_rfid_file "$marker" 19 && private_rfid_file "$journal" 192 || return 1
    matches "$marker" 994bd35c57c8ed9f10ca1e2f847c47315846e9b644562e1ad36d2336076556c8 || return 1
    # LC1 magic and padding, CL_DISABLED (10) at byte 16, then seven zeros.
    # The authenticated policy reader validates the complete record, migration
    # proof, recovery profile and original .44. This check only narrows STOCK.
    prefix=$(/bin/busybox dd if="$journal" bs=1 count=24 2>/dev/null | /bin/busybox sha256sum) || return 1
    [ "${prefix%% *}" = e424a6f5da192ae69065a014444e51e148dfef4c95832845ebf788b04a6e2ed9 ] &&
        matches "$journal" "$2"
}
rfid_route(){
    if held;then return 1;fi
    local dir
    dir=/opt/usr/cc2-rfid
    [ ! -L "$dir" ] && { [ ! -e "$dir" ] || [ -d "$dir" ]; } || return 1
    if [ -e "$pending" ] || [ -L "$pending" ] ||
       [ -e /opt/usr/cc2-rfid/activation-request ] || [ -L /opt/usr/cc2-rfid/activation-request ];then
        return 1
    fi
    if [ ! -e "$journal" ] && [ ! -L "$journal" ];then
        [ ! -e "$marker" ] && [ ! -L "$marker" ] || return 1
        [ ! -e "$dir/base45-migration" ] && [ ! -L "$dir/base45-migration" ] || return 1
        return 0
    fi
    # Bound every mutable input before hashing or asking the policy worker.
    private_rfid_file "$journal" 192 || return 1
    private_rfid_file "$dir/recovery-profile" 697 || return 1
    matches "$dir/recovery-profile" dcbfa9261d69bd25ec0367bdf15ab6adf57670709ea0b5f7d7d8d9b34b930534 || return 1
    private_rfid_file "$dir/original-stock-44.bin" 51472 || return 1
    if [ -e "$marker" ] || [ -L "$marker" ];then
        private_rfid_file "$marker" 19 || return 1
    fi
    recovery_worker=$source/recover-worker
    matches "$recovery_worker" b05dadfc65409e6329b2ee281501fea51335248f5dbe298946f8be6c4180d420 || return 1
    local previous verdict
    previous=$(/bin/busybox sha256sum "$journal") || return 1
    previous=${previous%% *}
    status=0
    verdict=$("$recovery_worker" --boot-policy) || status=$?
    if [ -n "$verdict" ]; then printf '%s\n' "$verdict" || :; fi
    [ ! -e "$pending" ] && [ ! -L "$pending" ] || return 1
    [ ! -e "$dir/activation-request" ] && [ ! -L "$dir/activation-request" ] || return 1
    private_rfid_file "$journal" 192 && matches "$journal" "$previous" || return 1
    case "$status" in
      0)
        [ "$verdict" = BOOT_POLICY=stock ] || return 1
        if [ -e "$marker" ] || [ -L "$marker" ]; then
            unchanged_disabled_template "$verdict" "$previous" || return 1
            echo CC2_RFID_STOCK_DISABLED_TEMPLATE_RETAINED || :
        fi;;
      10)
        [ "$verdict" = BOOT_POLICY=guarded ] && ! held || return 1
        private_rfid_file "$marker" 19 || return 1
        # Do not let an external file, symlink or stale channel become
        # a fatal error in the interactive module's constructor.
        [ ! -e /tmp/cc2-rfid-native-r2 ] && [ ! -L /tmp/cc2-rfid-native-r2 ] || return 1
        matches "$marker" 994bd35c57c8ed9f10ca1e2f847c47315846e9b644562e1ad36d2336076556c8 || return 1
        guard=/opt/usr/cc2-rfid/libcc2-rfid.so
        private_rfid_file "$guard" 20124 || return 1
        matches "$guard" f8f731bd44550739c8773089df3b15b7e155c298df2737b4b2a12132fa6f6f96 || return 1
        route=active;;
      *) return 1;;
    esac
    return 0
}
# Enter the verified controller once. Consult the mutable reader in a
# subshell so an error in the optional check cannot exit the launcher.
select_route(){
    local route
    route=stock
    rfid_route >&2 || return 1
    printf '%s\n' "$route"
}
route=$(select_route) || route=review
case "$route" in stock|active) ;; *) route=review;; esac
. /opt/inst/cc2-connections/native-preload.sh
[ "$network_enabled" = 0 ] || preloads=$network_library:$preloads
library_path=/opt/lib:/lib:/usr/lib
baseline=$preloads
modules_ok(){
    local loaded module
    loaded=$(LD_LIBRARY_PATH="$library_path" LD_PRELOAD="$preloads" /lib/ld-linux-armhf.so.3 --list "$native") || return 1
    for module in $(printf '%s' "$preloads" | tr ':' ' '); do
        printf '%s\n' "$loaded" | awk -v module="$module" '$1 == module || $3 == module { found=1 } END { exit !found }' || return 1
    done
}
if [ "$route" = active ];then
    if matches /rom/opt/inst/cc2-rfid-base-migration/libcc2-rfid-418.so 03abdd1f5757fe85d258a778a45d5683e70a50dbef90ccb7b6c302958589381e;then
        preloads=$baseline:/rom/opt/inst/cc2-rfid-base-migration/libcc2-rfid-418.so
        modules_ok || route=review
    else route=review;fi
fi
if held;then route=review;fi
case "$route" in
    active) ;;
    stock) modules_ok || stop;;
    *)
        hold_rfid
        # The ROM filter does not consult the user's RFID folder, IPC,
        # enabled, the backup, or the journal. Never expose foreign frames
        # to the vendor-only decoder, even on an interrupted migration.
        passive=/rom/opt/inst/cc2-rfid-base-migration/isolate.so
        matches "$passive" 840feee0f5854c8c59d7dd53cfbbb49ee3cd67dba72f2fc8754311489662e95b || stop
        preloads=$baseline:$passive
        modules_ok || stop
        echo CC2_CANVAS_REVIEW_NATIVE_PROTECTED || :
        ;;
esac
printf 'CC2_RFID_ROUTE=%s\n' "$route" || :
cc2_boot_note extensions 'LAUNCH=verified_native_extensions'
CC2_NETWORK_COMPAT_TRIAL="$network_enabled" CC2_REACTOR_RUNTIME_V2=1 LD_LIBRARY_PATH="$library_path" LD_PRELOAD="$preloads" exec "$native" "$@"
