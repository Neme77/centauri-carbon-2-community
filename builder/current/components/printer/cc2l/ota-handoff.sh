#!/bin/sh
# Approved OTA runtime for the pinned, unchanged vendor ABI baseline.
set -eu
unset LD_LIBRARY_PATH LD_PRELOAD LD_AUDIT
PATH=/usr/sbin:/usr/bin:/sbin:/bin
export PATH
B(){ /bin/busybox "$@"; }
ROOT=''
baseline="$ROOT/opt/inst/daemon-000/daemon-000"
safe(){ ( p=$1;case "$p" in /*) ;;*) return 1;;esac;while [ "$p" != / ];do [ ! -L "$p" ] || return 1;p=${p%/*};[ -n "$p" ] || p=/;done ); }
safe "$baseline" || exit 125
set -- $(B ls -ldn "$ROOT/opt/inst/daemon-000")
[ "$1" = drwxrwxr-x ] && [ "$3" = 0 ] && [ "$4" = 0 ] || exit 125
set -- $(B ls -ldn "$baseline")
[ "$1" = -rwxrwxr-x ] && [ "$2" = 1 ] && [ "$3" = 0 ] && [ "$4" = 0 ] || exit 125
printf '%s  %s\n' 3463d2920c01d094a4d9985b6c887802d43acf1b158da8f5cea34c35f6918e8d "$baseline" | B sha256sum -c - || exit 125
export LD_LIBRARY_PATH="$ROOT/opt/lib:$ROOT/lib:$ROOT/usr/lib"
exec "$baseline"
