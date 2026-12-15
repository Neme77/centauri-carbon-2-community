#!/bin/sh
# One firmware-owned panel refresh. User data and RFID components are excluded.
set -eu
umask 077
unset LD_LIBRARY_PATH LD_PRELOAD LD_AUDIT
PATH=/usr/sbin:/usr/bin:/sbin:/bin
LC_ALL=C
export PATH LC_ALL
ROOT=${1-}
SOURCE_SHA=${2-}
SOURCE_ID=${3-}
B(){ /bin/busybox "$@"; }
readlink(){ B readlink "$@"; }
head(){ B head "$@"; }
wc(){ B wc "$@"; }
grep(){ B grep "$@"; }
fail(){ echo "STOP_CC2_PANEL_REFRESH: $*; retain software stage and reports" >&2;exit 125; }
exists(){ [ -e "$1" ] || [ -L "$1" ]; }
safe(){ p=$1;while [ "$p" != / ];do [ ! -L "$p" ] || return 1;p=${p%/*};[ -n "$p" ] || p=/;done; }
hash(){ B sha256sum "$1" | B awk '{print $1}'; }
private(){
 safe "$1" && [ -f "$1" ] || return 1
 set -- $(B ls -ldn "$1")
 [ "$1" = -rw------- ] && [ "$2" = 1 ] && [ "$3" = 0 ] && [ "$4" = 0 ]
}
check_slot(){ "$SOURCE/slot-admission" --check-slot "$1"; }
case "$SOURCE_SHA" in ''|*[!0-9a-f]*) fail source_digest;;esac
[ "${#SOURCE_SHA}" = 64 ] || fail source_digest
case "$SOURCE_ID" in ''|*[!0-9a-f]*) fail source_identity;;esac
[ "${#SOURCE_ID}" = 16 ] || fail source_identity
SOURCE="$ROOT/rom/opt/inst/cc2-panel-bootstrap"
DATA="$ROOT/opt/usr"
STAGE="$DATA/.cc2-fw45-panel-$SOURCE_ID"
RECEIPT="$DATA/.cc2-fw45-panel-source"
GROUPS='cc2-managed-bell-v1 cc2-panel-releases cc2-base-api1'
[ "$(B id -u)" = 0 ] || fail root
safe "$SOURCE" && [ -d "$SOURCE" ] && safe "$DATA" && [ -d "$DATA" ] || fail directory
if exists "$RECEIPT";then
 private "$RECEIPT" || fail receipt
 [ "$(B cat "$RECEIPT")" != "$SOURCE_SHA" ] || { echo CC2_PANEL_FIRMWARE_SOURCE_ALREADY_APPLIED;exit 0; }
fi
[ "$(hash "$SOURCE/source.sha256")" = "$SOURCE_SHA" ] || fail source_manifest
(cd "$SOURCE" && B sha256sum -c source.sha256 >/dev/null) || fail source_bytes
# A -> B -> A: a completed A stage no longer contains software to publish.
# Archive it intact. Never consume a link, a foreign stage or a partial group.
rotate_spent(){
 local entry archive
 exists "$STAGE" || return 0
 safe "$STAGE" && [ -d "$STAGE" ] && private "$STAGE/owner" &&
  [ "$(B cat "$STAGE/owner")" = "$SOURCE_SHA" ] || fail foreign_stage
 exists "$STAGE/started" || return 0
 private "$STAGE/started" && [ "$(B cat "$STAGE/started")" = STARTED ] &&
 private "$STAGE/extracted" && [ "$(B cat "$STAGE/extracted")" = EXTRACTED ] &&
 private "$STAGE/bundled-verified" && [ "$(B cat "$STAGE/bundled-verified")" = "$SOURCE_SHA" ] &&
 safe "$STAGE/code" && [ -d "$STAGE/code" ] &&
 safe "$STAGE/previous" && [ -d "$STAGE/previous" ] || fail invalid_spent_stage
 for entry in "$STAGE/code/"* "$STAGE/code/".[!.]* "$STAGE/code/"..?*;do
  exists "$entry" && return 0
 done
 if exists "$STAGE/source.next";then
  private "$STAGE/source.next" && [ "$(B cat "$STAGE/source.next")" = "$SOURCE_SHA" ] || fail pending_receipt
 fi
 archive=$(B mktemp -d "$DATA/.cc2-fw45-archive-$SOURCE_ID.XXXXXX") || fail archive_directory
 B mv "$STAGE" "$archive/session" || fail archive_spent
 B sync
 echo CC2_CONSUMED_PANEL_STAGE_ARCHIVED
}
rotate_spent
if ! exists "$STAGE";then
 B mkdir -m 700 "$STAGE"
 printf '%s\n' "$SOURCE_SHA" > "$STAGE/owner"
else
 safe "$STAGE" && [ -d "$STAGE" ] && private "$STAGE/owner" &&
 [ "$(B cat "$STAGE/owner")" = "$SOURCE_SHA" ] || fail foreign_stage
fi
commit_receipt(){
 ! exists "$RECEIPT" || private "$RECEIPT" || fail receipt_changed
 ! exists "$STAGE/source.next" || fail receipt_stage
 printf '%s\n' "$SOURCE_SHA" > "$STAGE/source.next"
 B chmod 600 "$STAGE/source.next"
 B sync
 B mv "$STAGE/source.next" "$RECEIPT"
 B sync
}
verify_group(){
 parent=$1;group=$2
 safe "$parent/$group" && [ -d "$parent/$group" ] || return 1
 (cd "$parent" && B sha256sum -c "$SOURCE/manifests/$group.sha256" >/dev/null) || return 1
 [ ! -L "$STAGE/paths.current" ] || return 1
 (cd "$parent" && B find "$group" -print | B sort) > "$STAGE/paths.current"
 [ "$(hash "$STAGE/paths.current")" = "$(hash "$SOURCE/manifests/$group.paths")" ] || return 1
 while read -r mode path;do
  safe "$parent/$path" || return 1
  set -- $(B ls -ldn "$parent/$path")
  [ "$1" = "$mode" ] && [ "$3" = 0 ] && [ "$4" = 0 ] || return 1
  case "$mode" in -*) [ "$2" = 1 ] || return 1;;esac
 done < "$SOURCE/manifests/$group.modes"
}
# The installed firmware owns this panel version. Previous software is only
# archived, never executed or admitted against the new native base. Its old
# version, signature scope and fingerprints are not installation conditions.
ct_paths='/opt/usr/cc2-managed-bell-v1 /opt/usr/cc2-panel-releases /opt/usr/cc2-base-api1'
. "$SOURCE/refs.sh"
ct_no_users || fail panel_software_in_use
if ! exists "$STAGE/extracted";then
 ! exists "$STAGE/code" && ! exists "$STAGE/previous" || fail partial_extraction_retained
 B mkdir -m 700 "$STAGE/code" "$STAGE/previous"
 B tar -xf "$SOURCE/seed.tar" -C "$STAGE/code" cc2-managed-bell-v1 cc2-panel-releases cc2-base-api1 || fail extraction
 for group in $GROUPS;do verify_group "$STAGE/code" "$group" || fail extracted_group;done
 printf 'EXTRACTED\n' > "$STAGE/extracted"
 B sync
else
 private "$STAGE/extracted" && [ "$(B cat "$STAGE/extracted")" = EXTRACTED ] || fail extraction_receipt
fi
if ! exists "$STAGE/started";then
 active=$(B cat "$STAGE/code/cc2-panel-releases/active") || fail bundled_active_pointer
 case "$active" in ''|*[!0-9a-f]*) fail bundled_active_identity;;esac
 [ "${#active}" = 64 ] || fail bundled_active_identity
 bundled=$(B cat "$SOURCE/panel-version") || fail bundled_version
 report=$(check_slot "$STAGE/code/cc2-panel-releases/$active") || fail bundled_signed_panel
 [ "$report" = "SIGNED_SLOT_VERIFIED version=$bundled" ] || fail bundled_version_report
 if exists "$STAGE/bundled-verified";then
  private "$STAGE/bundled-verified" && [ "$(B cat "$STAGE/bundled-verified")" = "$SOURCE_SHA" ] || fail bundled_receipt
 else
  printf '%s\n' "$SOURCE_SHA" > "$STAGE/bundled-verified"
  B sync
 fi
else
 private "$STAGE/bundled-verified" && [ "$(B cat "$STAGE/bundled-verified")" = "$SOURCE_SHA" ] || fail bundled_receipt
fi
if ! exists "$STAGE/started";then
 printf 'STARTED\n' > "$STAGE/started"
 B sync
else
 private "$STAGE/started" && [ "$(B cat "$STAGE/started")" = STARTED ] || fail publication_receipt
fi
for group in $GROUPS;do
 if exists "$STAGE/code/$group";then
  verify_group "$STAGE/code" "$group" || fail staged_group
  if exists "$DATA/$group";then
   ! exists "$STAGE/previous/$group" || fail ambiguous_previous_group
   safe "$DATA/$group" && [ -d "$DATA/$group" ] || fail component_directory
   ct_no_users || fail panel_became_active
   B mv "$DATA/$group" "$STAGE/previous/$group" || fail retain_previous_group
   B sync
  fi
  ! exists "$DATA/$group" || fail destination_present
  B mv "$STAGE/code/$group" "$DATA/$group" || fail publish_group
  B sync
 fi
 verify_group "$DATA" "$group" || fail published_group
done
commit_receipt
echo CC2_PANEL_FIRMWARE_REFRESH_COMPLETE_USERDATA_AND_RFID_UNCHANGED
