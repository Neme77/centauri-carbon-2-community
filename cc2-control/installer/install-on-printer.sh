#!/bin/sh
set -eu
STAGE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
TARGET=/opt/usr/cc2-control
INIT=/etc/init.d/cc2-control
LOCK=/tmp/cc2-control-install.lock
wait_stopped() {
    stop_wait=0
    while pidof cc2-control >/dev/null 2>&1; do
        [ "$stop_wait" -lt 20 ] || return 1
        sleep 1
        stop_wait=$((stop_wait + 1))
    done
    return 0
}
# Refuse before parsing the large embedded native components on low-memory hosts.
installer_available=$(awk '/^MemAvailable:/ {print $2}' /proc/meminfo)
case "$installer_available" in ''|*[!0-9]*) echo 'STOP: available memory unknown' >&2;exit 1;;esac
[ "$installer_available" -ge 24576 ] || { echo 'STOP: less than 24 MiB available RAM; close viewers and retry from a fresh idle boot' >&2;exit 1; }
EXPECTED=@BINARY_SHA256@
INSTALL_PHASE=initial
install_phase() { INSTALL_PHASE=$1; printf 'INSTALL_PHASE=%s\n' "$INSTALL_PHASE"; }
# Bounded local health read for BusyBox without timeout or working wget -T.
# Called only while the private installer lock directory exists.
installer_http_get() (
    umask 077
    http_file="$LOCK/http-read.$$"
    http_reader=
    http_error="$LOCK/http-error.$$"
    [ ! -e "$http_error" ] && [ ! -L "$http_error" ] || exit 1
    [ ! -e "$http_file" ] && [ ! -L "$http_file" ] || exit 1
    http_cleanup() {
        trap - 0 1 2 15
        if [ -n "$http_reader" ]; then kill -KILL "$http_reader" 2>/dev/null || true; fi
        rm -f "$http_file" "$http_error"
    }
    trap http_cleanup 0
    trap 'exit 130' 1 2 15
    wget -qO- "$1" > "$http_file" 2>"$http_error" &
    http_reader=$!
    http_seconds=0
    while kill -0 "$http_reader" 2>/dev/null; do
        if [ "$http_seconds" -ge 5 ]; then
            echo 'Local status request exceeded five seconds.' >&2
            cat "$http_error" >&2
            exit 124
        fi
        sleep 1
        http_seconds=$((http_seconds + 1))
    done
    if wait "$http_reader"; then
        http_reader=
        cat "$http_file"
    else
        http_result=$?
        http_reader=
        printf 'WGET_EXIT=%s URL=%s\n' "$http_result" "$1" >&2
        cat "$http_error" >&2
        exit "$http_result"
    fi
)

(umask 077; mkdir "$LOCK") || { echo 'Another installation is active.' >&2; exit 1; }
CHANGED=0
STOPPED=0
PASSED=0
BACKUP=''
CAMERA_SOURCE=''
@CAMERA_COMPONENT_FUNCTIONS@
@CONNECTIONS_COMPONENT_FUNCTIONS@
@RFID_COMPONENT_FUNCTIONS@
@APP_BINDING_FUNCTIONS@

finish() {
    code=$?
    printf 'INSTALLER_EXIT=%s LAST_PHASE=%s\n' "$code" "$INSTALL_PHASE" >&2
    trap - 0 1 2 15
    set +e
    if [ "$PASSED" -eq 0 ] && [ -n "$CAMERA_SOURCE" ] && [ -n "$BACKUP" ] && [ -f "$BACKUP/printer-camera.before" ]; then
        if ! camera_restore_startup "$BACKUP"; then
            echo "Camera startup restoration refused; inspect $BACKUP before reboot." >&2
            @CAMERA_FAILURE_RELEASE@
            exit 1
        fi
    fi
    if [ "$PASSED" -eq 0 ] && [ "$STOPPED" -eq 1 ]; then
        install_phase rollback
        "$INIT" stop >/dev/null 2>&1
        if ! wait_stopped; then
            echo "Cannot restore while service is running. Backup: $BACKUP" >&2
        else
            @APP_BINDING_ROLLBACK@
            if [ "$CHANGED" -eq 1 ]; then
                rm -rf "$TARGET"
                cp -a "$BACKUP/installation" "$TARGET"
                cp -p "$BACKUP/init.before" "$INIT"
            fi
            "$INIT" start
            echo "Previous installation restored/restarted. Backup: $BACKUP" >&2
        fi
    fi
    @NATIVE_UNCHANGED_ROLLBACK@
    rmdir "$LOCK"
    exit "$code"
}
trap finish 0
trap 'exit 130' 1 2 15
install_phase payload-checks
(cd "$STAGE" && sha256sum -c SHA256SUMS)
[ "$(sha256sum "$STAGE/cc2-control" | awk '{print $1}')" = "$EXPECTED" ] || { echo "Candidate differs from installer pin; no installation changed." >&2; exit 1; }
# Fingerprint the installed and running vendor components before any backup or service stop.
# The application-reported firmware number alone cannot identify the installed base.
install_phase firmware-checks
required_firmware='@FIRMWARE_VERSION@'
expected_printer='@PRINTER_SHA256@'
expected_daemon='@DAEMON_SHA256@'
require_hash() {
    actual=$(sha256sum "$1" 2>/dev/null | awk '{print $1}')
    [ "$actual" = "$2" ] || { echo "Incompatible firmware: Community Firmware V$required_firmware is required ($1)." >&2; exit 1; }
}
require_hash /opt/bin/elegoo_printer "$expected_printer"
require_hash /opt/inst/daemon-000/daemon-000 "$expected_daemon"
printer_pid=$(pidof elegoo_printer 2>/dev/null || true)
case "$printer_pid" in ''|*' '*) echo 'Cannot identify the running printer process.' >&2; exit 1;; esac
require_hash "/proc/$printer_pid/exe" "$expected_printer"

test -d "$TARGET"
test -x "$INIT"
install_phase printer-status-before-backup
"$STAGE/cc2-control" --installer-native-idle
install_phase camera-preflight
@CAMERA_COMPONENT_PREFLIGHT@
install_phase rfid-preflight
@RFID_COMPONENT_PREFLIGHT@
BACKUP="/opt/usr/cc2-control-backup-$(date +%Y%m%d-%H%M%S)-$$"
mkdir "$BACKUP"
install_phase backup-copy
cp -a "$TARGET" "$BACKUP/installation"
cp -p "$INIT" "$BACKUP/init.before"
cp "$STAGE/restore-on-printer.sh" "$BACKUP/restore.sh"
if [ -n "$CAMERA_SOURCE" ]; then cp -p /etc/init.d/printer "$BACKUP/printer-camera.before"; fi
install_phase printer-status-after-backup
"$STAGE/cc2-control" --installer-native-idle
install_phase rfid-component-prepare
@RFID_COMPONENT_PUBLISH@
@APP_BINDING_PREPARE@
install_phase stop-service
STOPPED=1
"$INIT" stop
if ! wait_stopped; then echo 'Service did not stop; update cancelled.' >&2; exit 1; fi
install_phase install-files
CHANGED=1
cp "$STAGE/cc2-control" "$TARGET/cc2-control.new"
chmod 755 "$TARGET/cc2-control.new"
mv "$TARGET/cc2-control.new" "$TARGET/cc2-control"
cp "$STAGE/cc2-update-worker" "$TARGET/cc2-update-worker.new"
chmod 755 "$TARGET/cc2-update-worker.new"
mv "$TARGET/cc2-update-worker.new" "$TARGET/cc2-update-worker"
cp "$STAGE/cc2-https-download" "$TARGET/cc2-https-download"
chmod 755 "$TARGET/cc2-https-download"
cp "$STAGE/ca-bundle.pem" "$TARGET/ca-bundle.pem"
cp "$STAGE/update-runner.sh" "$TARGET/update-runner.sh.new"
chmod 755 "$TARGET/update-runner.sh.new"
mv "$TARGET/update-runner.sh.new" "$TARGET/update-runner.sh"
cp "$STAGE/updater-trusted-key.json" "$TARGET/updater-trusted-key.json"
cp "$STAGE/THIRD_PARTY_NOTICES.txt" "$TARGET/THIRD_PARTY_NOTICES.txt"
cp "$STAGE/start.sh" "$TARGET/start.sh"
cp "$STAGE/launch.sh" "$TARGET/launch.sh"
cp "$STAGE/cc2-control.init" "$INIT"
mkdir -p "$TARGET/web/locales"
INDEX_FILE=index.html
if [ '@INDEX_FORMAT@' = gzip ]; then INDEX_FILE=index.html.gz; fi
cp "$STAGE/web/index.html" "$TARGET/web/$INDEX_FILE.new"
chmod 644 "$TARGET/web/$INDEX_FILE.new"
mv "$TARGET/web/$INDEX_FILE.new" "$TARGET/web/$INDEX_FILE"
[ "$(sha256sum "$STAGE/web/index.html" | awk '{print $1}')" = "$(sha256sum "$TARGET/web/$INDEX_FILE" | awk '{print $1}')" ] ||
    { echo 'Installed checksum mismatch: start page' >&2; exit 1; }
if [ "$INDEX_FILE" = index.html.gz ]; then
    rm -f "$TARGET/web/index.html" "$TARGET/web/index.html.new"
fi
cp "$STAGE/web/locales/"*.json "$TARGET/web/locales/"
cp "$STAGE/build-info.json" "$TARGET/build-info.json"
chmod 755 "$TARGET/update-runner.sh" "$TARGET/start.sh" "$TARGET/launch.sh" "$INIT"
chmod 644 "$TARGET/web/locales/"*.json "$TARGET/build-info.json"
# Configuration, material presets, UI preferences, the plate library and the spool library are never replaced.
for file in cc2-control cc2-update-worker cc2-https-download ca-bundle.pem update-runner.sh updater-trusted-key.json THIRD_PARTY_NOTICES.txt start.sh launch.sh build-info.json; do
    BEFORE=$(sha256sum "$STAGE/$file" | awk '{print $1}')
    AFTER=$(sha256sum "$TARGET/$file" | awk '{print $1}')
    [ "$BEFORE" = "$AFTER" ] || { echo "Installed checksum mismatch: $file" >&2; exit 1; }
done
for locale in "$STAGE/web/locales/"*.json; do
    name=${locale##*/}
    before=$(sha256sum "$locale" | awk '{print $1}')
    after=$(sha256sum "$TARGET/web/locales/$name" | awk '{print $1}')
    [ "$before" = "$after" ] || { echo "Installed locale checksum mismatch: $name" >&2; exit 1; }
done
# Optional gzip copies of locales and legacy plain start pages. The service sends a copy
# only while its gzip trailer names the CRC-32 and length of the installed file, so a copy left by another
# version is never used. Best effort: without gzip, on an error or on a full disk no copy is left and the
# plain files are sent; the installation never fails here.
web_gzip_copies() {
    if [ "$INDEX_FILE" = index.html ]; then
        rm -f "$TARGET/web/index.html.gz" "$TARGET/web/index.html.gz.new"
    fi
    rm -f "$TARGET/web/locales/"*.json.gz "$TARGET/web/locales/"*.json.gz.new
    command -v gzip >/dev/null 2>&1 || return 0
    for web_file in "$TARGET/web/index.html" "$TARGET/web/locales/"*.json; do
        [ -f "$web_file" ] || continue
        if gzip -c "$web_file" > "$web_file.gz.new" && chmod 644 "$web_file.gz.new" && mv "$web_file.gz.new" "$web_file.gz"; then
            :
        else
            rm -f "$web_file.gz.new" "$web_file.gz"
        fi
    done
    return 0
}
web_gzip_copies 2>/dev/null || true
install_phase start-service
"$INIT" start
tries=0
# The launcher waits up to 120 seconds for the vendor process, then 30
# seconds for hardware initialization. Leave time for MQTT registration too.
install_phase startup-verification
VERIFY_DEADLINE=$(awk '{print int($1)+240}' /proc/uptime)
while [ "$tries" -lt 120 ] && [ "$(awk '{print int($1)}' /proc/uptime)" -lt "$VERIFY_DEADLINE" ]; do
    RESULT=$(installer_http_get http://127.0.0.1:8081/api/health 2>/dev/null || true)
    case "$RESULT" in *'"service":"cc2-control"'*'"version":"@VERSION@"'*)
        RUN_PID=$(pidof cc2-control 2>/dev/null || true)
        case "$RUN_PID" in ''|*' '*) ;; *)
            RUN_HASH=$(sha256sum "/proc/$RUN_PID/exe" 2>/dev/null | awk '{print $1}')
            if [ "$RUN_HASH" = "$EXPECTED" ]; then
                if [ -n "$CAMERA_SOURCE" ]; then
                    CC2_CAMERA_INSTALLER_PROBE="$STAGE/cc2-control" sh "$CAMERA_SOURCE/manage.sh" install || exit 1
                    echo 'REBOOT REQUIRED: reboot the complete idle printer to activate the camera fixes.'
                fi
                @CONNECTIONS_COMPONENT_INSTALL@
                @APP_BINDING_COMMIT@
                PASSED=1
                @RFID_COMPONENT_COMPLETION@
                echo "$RESULT"
                echo "INSTALLATION PASSED. Backup: $BACKUP"
                echo "Restore while Idle: sh $BACKUP/restore.sh"
                exit 0
            fi;; esac;; esac
    tries=$((tries+1));sleep 2
done
echo 'Updater health/binary verification failed.' >&2
exit 1
