#!/bin/sh
# Read-only qualification. Module loading and native restarts are separate steps.
set -eu
umask 077
PATH=/usr/sbin:/usr/bin:/sbin:/bin:/opt/bin
export PATH
ROOT=/opt/usr/cc2-network-manager
fail(){ echo "profile:$*";exit 1; }
sha(){ sha256sum "$1" | awk '{print $1}'; }
[ "$(id -u)" = 0 ] || fail root_required
[ -d "$ROOT" ] && [ ! -L "$ROOT" ] || fail component_missing
(cd "$ROOT" && sha256sum -c SHA256SUMS >/dev/null) || fail component_checksum
[ ! -f "$ROOT/startup.sha256" ] || sha256sum -c "$ROOT/startup.sha256" >/dev/null || fail changed_startup
[ "$(sha /bin/wifi_daemon)" = 8e19a620921c6f4f21bde910cc3d960af5400d223493041eb96f1e921dcbe3c1 ] || fail native_wifi_profile
case "${1:-wifi}" in
 wifi) exit 0;;
 ethernet|boot) ;;
 *) fail unknown_profile;;
esac
[ "$(sha /opt/bin/ai_camera)" = 9df4b771d3796183634210599ef78a32aaa6705e63118376e3ab6d41f29ffb0e ] || fail camera_profile
[ "$(sha /opt/lib/libcolib.so)" = 14288a4a73c339b039dd89597618ebb05702f90d668b76f74019d5d15ce67403 ] || fail native_library_profile
[ "$(sha /opt/usr/cc2-reactor-runtime-v2/elegoo_printer)" = 2109aa394eabd07727e45c6217936b480fd116989a86ecc9319fa1faa9074711 ] || fail reactor_program_profile
[ "$(sha /opt/usr/cc2-reactor-runtime-v2/launcher.sh)" = 0876c7cc017862abc400271b955bcfab4cfc07033d2da247f03a60172c3833a2 ] || fail reactor_launcher_profile
[ "$(sha /etc/init.d/printer)" = 0828fc91be79524e7f5dbf729015080d1cb39de31268dd8a71794fd258b92d17 ] || fail native_startup_profile
[ "$(sha /opt/inst/cc2-camera-recovery13/libcc2-camera-recovery-r2.so)" = 8b874846694665259024fc773482b322a1b5cfa9e19786bf78cd392b6e9a12ee ] || fail camera_component_profile
[ "$(sha /opt/usr/cc2-reactor-runtime-v2/libcc2-reactor-v2.so)" = 05f6be9de1a6bf0f216fc4b0c27f6bcd3662f1a265edf7b0a00ab0b50ac5ba17 ] || fail reactor_library_profile
[ "$(uname -r)" = 5.4.61 ] && [ "$(uname -m)" = armv7l ] || fail kernel_profile
config=$(zcat /proc/config.gz | sha256sum)
[ "${config%% *}" = 8fa0a87f203d69cb9c4e027e8db11a9a0d92c5d2ea8ae83f87b34714aae7ec4a ] || fail kernel_configuration
[ "$(sha /lib/modules/5.4.61/aic8800_fdrv.ko)" = 2973d7d7856b612ed5880fefa5b8f339d5bd882ff93f44ca47806c83a8a8d8c7 ] || fail original_wifi_driver
exit 0
