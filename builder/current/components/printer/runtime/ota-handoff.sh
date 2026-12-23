#!/bin/sh
# Approved OTA runtime for the pinned, unchanged vendor ABI baseline.
set -eu
unset LD_LIBRARY_PATH LD_PRELOAD LD_AUDIT
PATH=/usr/sbin:/usr/bin:/sbin:/bin
export PATH
B(){ /bin/busybox "$@"; }
ROOT=''
baseline="$ROOT/opt/inst/daemon-000/daemon-000"
runtime="$ROOT/opt/inst/cc2-ota-handoff/daemon-000"
safe(){ ( p=$1;case "$p" in /*) ;;*) return 1;;esac;while [ "$p" != / ];do [ ! -L "$p" ] || return 1;p=${p%/*};[ -n "$p" ] || p=/;done ); }
safe "$baseline" && safe "$runtime" || exit 125
set -- $(B ls -ldn "$ROOT/opt/inst/cc2-ota-handoff")
[ "$1" = drwxr-xr-x ] && [ "$3" = 0 ] && [ "$4" = 0 ] || exit 125
set -- $(B ls -ldn "$runtime")
[ "$1" = -rwxr-xr-x ] && [ "$2" = 1 ] && [ "$3" = 0 ] && [ "$4" = 0 ] || exit 125
set -- $(B ls -ldn "$baseline")
[ "$1" = -rwxrwxr-x ] && [ "$2" = 1 ] && [ "$3" = 0 ] && [ "$4" = 0 ] || exit 125
printf '%s  %s\n' \
 83433b14e49d1e8aa9523282ead03618378573f4b66de1ad8f7f3c444b11aada "$baseline" \
 e06a2337016cd7a469ed67960be6863a783a47248e62ca15a1b72b1a4172f82b "$runtime" | B sha256sum -c - || exit 125
export LD_LIBRARY_PATH="$ROOT/opt/lib:$ROOT/lib:$ROOT/usr/lib"
exec "$runtime"
