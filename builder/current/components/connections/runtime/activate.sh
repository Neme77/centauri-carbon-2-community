#!/bin/sh
# Reuse a qualified mapped network shim; verify the boot-loaded native services.
set -eu
umask 077
PATH=/usr/sbin:/usr/bin:/sbin:/bin:/opt/bin
export PATH
ROOT=/opt/usr/cc2-network-manager
LIB=$ROOT/libcc2-network-compat-r1.so
RECOVERY=/opt/inst/cc2-camera-recovery13/libcc2-camera-recovery-r2.so
REACTOR=/opt/usr/cc2-reactor-runtime-v2/libcc2-reactor-v2.so
fail(){ echo "activation:$*";exit 1; }
one_pid(){ value=$(pidof "$1" 2>/dev/null || true);case "$value" in ''|*' '*|*[!0-9]*) return 1;;esac;printf '%s\n' "$value"; }
env_field(){ tr '\0' '\n' < "/proc/$1/environ" | awk -v key="$2" 'index($0,key "=")==1 {count++;value=substr($0,length(key)+2)} END {if(count>1)exit 1;print value}'; }
mapped(){
    pid=$1;role=$2
    grep -F "$LIB" "/proc/$pid/maps" >/dev/null 2>&1 || return 1
    grep -F "pid=$pid role=$role patched=1" "/tmp/cc2-network-compat-r1.$role.status" >/dev/null 2>&1 || return 1
}
ready(){
    camera=$(one_pid ai_camera) && printer=$(one_pid elegoo_printer) || return 1
    mapped "$camera" camera && mapped "$printer" printer
}
qualify(){
    camera=$(one_pid ai_camera) || fail camera_process_count
    printer=$(one_pid elegoo_printer) || fail printer_process_count
    [ "$(readlink "/proc/$camera/exe")" = /opt/bin/ai_camera ] || fail camera_path
    [ "$(readlink "/proc/$printer/exe")" = /opt/usr/cc2-reactor-runtime-v2/elegoo_printer ] || fail printer_path
    [ "$(sha256sum "/proc/$camera/exe" | awk '{print $1}')" = 9df4b771d3796183634210599ef78a32aaa6705e63118376e3ab6d41f29ffb0e ] || fail running_camera_profile
    [ "$(sha256sum "/proc/$printer/exe" | awk '{print $1}')" = 2109aa394eabd07727e45c6217936b480fd116989a86ecc9319fa1faa9074711 ] || fail running_printer_profile
    for p in "$camera" "$printer";do [ "$(readlink "/proc/$p/cwd")" = / ] || fail working_directory;done
    expected=$(printf '%s\n' /opt/usr/cc2-reactor-runtime-v2/elegoo_printer /opt/inst/printer_dsp.cfg -s /opt/usr/cfg/autosave.cfg -a /tmp/elegoo_uds)
    [ "$(tr '\0' '\n' < "/proc/$printer/cmdline")" = "$expected" ] || fail printer_arguments
    c=$(env_field "$camera" LD_PRELOAD);p=$(env_field "$printer" LD_PRELOAD)
    case "$c" in "$RECOVERY") network_preload=;; "$LIB:$RECOVERY") network_preload=$LIB:;; *) fail camera_preload;;esac
    CAVITY=/opt/inst/cc2-printer-extensions13/libcc2-cavity-floor-r1.so
    RFID=/opt/usr/cc2-rfid/libcc2-rfid.so
    PASSIVE=/rom/opt/inst/cc2-rfid-base-migration/isolate.so
    MARKER=/opt/usr/cc2-rfid/enabled
    expected_preloads=${network_preload}$REACTOR:$CAVITY
    [ -f "$CAVITY" ] && [ ! -L "$CAVITY" ] || fail exhaust_library
    [ "$(sha256sum "$CAVITY" | awk '{print $1}')" = 44fbb955abc75f45d9680970ad24e013974daa33526db478f01cabe4e6a763a2 ] || fail exhaust_library
    # The launcher can quarantine a broken RFID installation even when
    # its files still exist. Trust only the exact, verified ROM filter.
    decoder=
    if [ "$p" = "$expected_preloads:$PASSIVE" ]; then
        [ -f "$PASSIVE" ] && [ ! -L "$PASSIVE" ] || fail rfid_filter
        printf '%s  %s\n' 840feee0f5854c8c59d7dd53cfbbb49ee3cd67dba72f2fc8754311489662e95b "$PASSIVE" | sha256sum -c >/dev/null 2>&1 || fail rfid_filter_hash
        decoder=$PASSIVE
    elif [ -e "$MARKER" ] || [ -L "$MARKER" ]; then
        [ -f "$MARKER" ] && [ ! -L "$MARKER" ] || fail rfid_marker
        [ "$(cat "$MARKER")" = CC2-RFID-NATIVE-R2 ] || fail rfid_marker
        [ -f "$RFID" ] && [ ! -L "$RFID" ] || fail rfid_library
        [ "$(sha256sum "$RFID" | awk '{print $1}')" = f8f731bd44550739c8773089df3b15b7e155c298df2737b4b2a12132fa6f6f96 ] || fail rfid_library
        RFID=/rom/opt/inst/cc2-rfid-base-migration/libcc2-rfid-418.so
        [ -f "$RFID" ] && [ ! -L "$RFID" ] || fail rfid_rom_library
        printf '%s  %s\n' 03abdd1f5757fe85d258a778a45d5683e70a50dbef90ccb7b6c302958589381e "$RFID" | sha256sum -c >/dev/null 2>&1 || fail rfid_rom_hash
        decoder=$RFID
    fi
    [ -z "$decoder" ] || expected_preloads=$expected_preloads:$decoder
    [ "$p" = "$expected_preloads" ] || fail printer_preload
    # One maps pass for the cavity library and the selected decoder.
    # Shared objects have several segments. Reject mixed or deleted files.
    awk -v cavity="$CAVITY" -v decoder="$decoder" '
        $6 == cavity && NF == 6 { exhaust=1 }
        $6 ~ /\/(isolate|libcc2-rfid[^\/]*)\.so$/ {
            if ($6 != decoder || NF != 6 || !$5) bad=1
            if (seen && identity != ($4 ":" $5)) bad=1
            identity=$4 ":" $5
            seen=1
            if ($2 == "r-xp") mapped=1
        }
        END { exit !(exhaust && !bad && (decoder == "" || mapped)) }
    ' "/proc/$printer/maps" || fail printer_mappings
    [ "$(env_field "$camera" CC2_CAMERA_RECOVERY_TRIAL)" = 1 ] || fail camera_flags
    [ "$(env_field "$printer" CC2_REACTOR_RUNTIME_V2)" = 1 ] || fail reactor_flag
    grep -F "$RECOVERY" "/proc/$camera/maps" >/dev/null || fail camera_mapping
    grep -F "$REACTOR" "/proc/$printer/maps" >/dev/null || fail reactor_mapping
    for lib in "$LIB";do
        if grep -F "$lib" "/proc/$camera/maps" "/proc/$printer/maps" >/dev/null 2>&1;then
            [ "$(sha256sum "$lib" | awk '{print $1}')" = af45e8aabf2a3ab1375e8941f7d0fe1888acf2dbc6eb664c296a52c5bf6e4e66 ] || fail mapped_network_library
        fi
    done
}
case "${1:-}" in
 ready|start)
    sh "$ROOT/profile.sh" ethernet || fail platform_profile
    if [ "$1" = start ]; then
        /opt/inst/cc2-control/cc2-control --installer-native-idle || fail printer_not_ready
    fi
    qualify
    if [ "$1" = start ] && [ -z "$network_preload" ]; then
        fail connections_requires_full_idle_reboot
    fi
    ready || fail runtime_not_confirmed
    [ "$1" = ready ] || echo 'activation:already_ready'
    ;;
 repair) exit 0;; # This activation path never stops a native process.
 *) fail unknown_action;;
esac
