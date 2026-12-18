#!/bin/sh
# Firmware entry: keep the qualified runtime ABI and executable path unchanged.
set -eu
SOURCE=/opt/inst/cc2-reactor
BASE=/opt/usr/cc2-reactor-runtime-v2
PREPARE_ONLY=0
if [ "${1:-}" = --prepare-only ]; then
    PREPARE_ONLY=1
    shift
fi
EXPECTED=2109aa394eabd07727e45c6217936b480fd116989a86ecc9319fa1faa9074711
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
fallback() {
    cc2_boot_note reactor "FALLBACK=native_printer reactor_preflight_refused"
    for evidence in enabled lifecycle lifecycle.next; do
        path=/opt/usr/cc2-rfid/$evidence
        if [ -e "$path" ] || [ -L "$path" ]; then
            echo "STOP: Canvas lifecycle requires the qualified Reactor route" >&2
            exit 125
        fi
    done
    logger -t cc2-reactor 'Experimental callback disabled or unavailable; starting vendor binary'
    [ "$PREPARE_ONLY" -eq 0 ] || exit 0
    [ "$(sha256sum /opt/bin/elegoo_printer | awk '{print $1}')" = "$EXPECTED" ] || exit 125
    exec /opt/bin/elegoo_printer "$@"
}
WAITED=0
while ! grep -q ' /opt/usr ' /proc/mounts; do
    sleep 2
    WAITED=$((WAITED+2))
    [ "$WAITED" -lt 120 ] || exit 125
done
if [ -e /opt/usr/cc2-reactor-disabled ] || [ -L /opt/usr/cc2-reactor-disabled ]; then
    cc2_boot_note reactor "STOP=legacy_reactor_disable_marker prepare_upgrade_required"
    echo "STOP: legacy Reactor disable marker; complete firmware upgrade preparation" >&2
    exit 125
fi
[ -z "${LD_PRELOAD:-}" ] || fallback "$@"
# This phase executes no runtime code. Retained software is fully checked
# by the normal launch path, including the final native image hash.
PAYLOAD=$(sha256sum "$SOURCE/SHA256SUMS" | awk '{print $1}')
CURRENT=$(cat "$BASE/firmware-payload.sha256" 2>/dev/null || true)
if [ "$PREPARE_ONLY" -eq 1 ] &&
    [ -d "$BASE" ] && [ ! -L "$BASE" ] &&
    [ -f "$BASE/firmware-payload.sha256" ] && [ ! -L "$BASE/firmware-payload.sha256" ] &&
    [ -f "$BASE/elegoo_printer" ] && [ ! -L "$BASE/elegoo_printer" ] &&
    [ -n "$PAYLOAD" ] && [ "$CURRENT" = "$PAYLOAD" ]; then
    cc2_boot_note reactor 'PREPARE=retained_runtime verification_deferred_to_launch'
    exit 0
fi
[ "$(sha256sum /opt/lib/libcolib.so | awk '{print $1}')" = 14288a4a73c339b039dd89597618ebb05702f90d668b76f74019d5d15ce67403 ] || fallback "$@"
(cd "$SOURCE" && sha256sum -c SHA256SUMS >/dev/null 2>&1) || fallback "$@"
if [ "$CURRENT" != "$PAYLOAD" ]; then
    [ "$(sha256sum /opt/bin/elegoo_printer | awk '{print $1}')" = "$EXPECTED" ] || fallback "$@"
    STAGE=/opt/usr/.cc2-reactor-firmware-$$
    mkdir "$STAGE" || fallback "$@"
    chmod 700 "$STAGE"
    if ! cp "$SOURCE/"* "$STAGE/" || ! cp /opt/bin/elegoo_printer "$STAGE/elegoo_printer"; then
        rm -rf "$STAGE"
        fallback "$@"
    fi
    chmod 700 "$STAGE/launcher.sh" "$STAGE/cc2-reactor-bridge-test" "$STAGE/elegoo_printer"
    if ! sh "$STAGE/preflight.sh" > "$STAGE/preflight.log" 2>&1; then
        logger -t cc2-reactor 'Native bridge preflight failed; callback not activated'
        rm -rf "$STAGE"
        fallback "$@"
    fi
    printf '%s\n' "$PAYLOAD" > "$STAGE/firmware-payload.sha256"
    if [ -e "$BASE" ]; then
        mv "$BASE" "/opt/usr/cc2-reactor-before-firmware-$$" || fallback "$@"
    fi
    mv "$STAGE" "$BASE" || fallback "$@"
fi
(cd "$BASE" && sha256sum -c SHA256SUMS >/dev/null 2>&1) || fallback "$@"
[ "$PREPARE_ONLY" -eq 0 ] || exit 0
rm -f "$BASE/activation.marker"
exec /rom/opt/inst/cc2-rfid-base-migration/extensions413.sh "$@"
