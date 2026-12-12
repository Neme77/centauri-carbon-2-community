ct_no_users(){
 for ct_proc in "$ROOT"/proc/[0-9]*; do
  [ -d "$ct_proc" ] || continue
  for ct_link in "$ct_proc/exe" "$ct_proc/cwd" "$ct_proc"/fd/*; do
   [ -L "$ct_link" ] || continue
   ct_value=$(readlink "$ct_link") || { [ ! -e "$ct_link" ] && continue; return 1; }
   for ct_member in $ct_paths; do
    case "$ct_value" in "$ct_member"|"$ct_member/"*|"$ROOT$ct_member"|"$ROOT$ct_member/"*) echo "CLOSED_PATH_IN_USE=$ct_link" >&2; return 1;; esac
   done
  done
  for ct_leaf in cmdline maps; do
   [ -r "$ct_proc/$ct_leaf" ] || { [ ! -d "$ct_proc" ] && continue; return 1; }
   # maps/cmdline are bounded proc metadata, not firmware or log trees.
   [ "$(head -c 131073 "$ct_proc/$ct_leaf" | wc -c)" -le 131072 ] || return 1
   for ct_member in $ct_paths; do
    ct_rc=0; grep -F -q "$ct_member" "$ct_proc/$ct_leaf" || ct_rc=$?
    [ "$ct_rc" = 1 ] || { [ ! -d "$ct_proc" ] && continue; return 1; }
   done
  done
 done
}
