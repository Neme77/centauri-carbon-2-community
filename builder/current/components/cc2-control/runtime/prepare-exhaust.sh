#!/bin/sh
# Prepare only the exact 4.5 exhaust minimum marker. No process or fan command.
set -eu
umask 077
unset LD_LIBRARY_PATH LD_PRELOAD LD_AUDIT
B(){ /bin/busybox "$@"; }
ROOT=''
base=$ROOT/opt/usr/cc2-cavity-floor
library=$ROOT/opt/inst/cc2-printer-extensions13/libcc2-cavity-floor-r1.so
lock=$ROOT/tmp/cc2-control-install.lock
owned=0
firmware_boot=0
fail(){ echo "STOP_CC2_EXHAUST_PREPARE: $*; retain files; no automatic retry or reboot" >&2;exit 125; }
safe(){ ( p=$1;while [ "$p" != / ];do [ ! -L "$p" ] || exit 1;p=${p%/*};[ -n "$p" ] || p=/;done ); }
private(){
 set -- $(B ls -ldn "$1")
 [ "$1" = drwx------ ] && [ "$3" = 0 ] && [ "$4" = 0 ]
}
check(){
 [ "$(B id -u)" = 0 ] || fail root
 safe "$ROOT/opt/usr" && safe "$library" && safe "$ROOT/tmp" || fail linked_boundary
 B awk -v p="$ROOT/opt/usr" '$2==p {n++;if($3!="ext4" || $4!~/^rw(,|$)/)bad=1} index($2,p"/")==1 {bad=1} END{exit !(n==1&&!bad)}' "$ROOT/proc/mounts" || fail userdata_mount
 ready=$ROOT/opt/usr/.cc2-fw45-ready
 if [ "$firmware_boot" = 0 ];then
  [ -f "$ready" ] && [ ! -L "$ready" ] && [ "$(B cat "$ready")" = CC2_FIRMWARE_45_INITIALIZED ] || fail firmware_ready
 fi
 printf '%s  %s\n' 44fbb955abc75f45d9680970ad24e013974daa33526db478f01cabe4e6a763a2 "$library" | B sha256sum -c - >/dev/null || fail native_module
 if [ "$owned" = 0 ];then [ ! -e "$lock" ] && [ ! -L "$lock" ] || fail maintenance_busy;fi
 if [ -e "$base" ] || [ -L "$base" ];then
  safe "$base" && [ -d "$base" ] && private "$base" || fail foreign_component
  # Never take over an earlier standalone trial or an incomplete preparation.
  set -- "$base"/* "$base"/.[!.]* "$base"/..?*
  for f do
   [ -e "$f" ] || [ -L "$f" ] || continue
   [ "$f" = "$base/enabled" ] || fail foreign_component_content
  done
  [ -f "$base/enabled" ] && [ ! -L "$base/enabled" ] || fail incomplete_marker
  set -- $(B ls -ln "$base/enabled")
  [ "$1" = -rw------- ] && [ "$2" = 1 ] && [ "$3" = 0 ] && [ "$4" = 0 ] || fail marker_metadata
  value=$(B sha256sum "$base/enabled")
  expected=$(printf 'CC2-CAVITY-FLOOR-R1\n' | B sha256sum)
  [ "${value%% *}" = "${expected%% *}" ] || fail marker_bytes
  echo EXHAUST_ACTIVATION_ALREADY_PREPARED_NO_COMMAND_SENT
  exit 0
 fi
 echo EXHAUST_ACTIVATION_SOURCE_CHECK_PASSED_NO_WRITES
}
action=${1:-check}
case "$action" in check) check;exit 0;;prepare) ;;prepare-firmware-boot) firmware_boot=1;;*) fail action;;esac
check
B mkdir -m 700 "$lock" || fail maintenance_race
owned=1
finish(){ rc=$?;trap - 0 1 2 15;B rmdir "$lock" || :;exit "$rc"; }
trap finish 0
trap 'exit 125' 1 2 15
check
B mkdir -m 700 "$base" || fail component_race
(set -C;printf 'CC2-CAVITY-FLOOR-R1\n' > "$base/enabled") || fail marker_write
B chmod 600 "$base/enabled"
B sync
value=$(B sha256sum "$base/enabled")
expected=$(printf 'CC2-CAVITY-FLOOR-R1\n' | B sha256sum)
[ "${value%% *}" = "${expected%% *}" ] || fail marker_readback
if [ "$firmware_boot" = 1 ];then
 echo EXHAUST_ACTIVATION_PREPARED_BEFORE_NATIVE_NO_FAN_OR_FLAP_COMMAND_NO_REBOOT
else
 echo EXHAUST_ACTIVATION_PREPARED_MANUAL_BOOT_REQUIRED_NO_FAN_OR_FLAP_COMMAND_NO_REBOOT
fi
