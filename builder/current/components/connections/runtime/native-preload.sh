#!/bin/sh
# Sourced before either native process receives LD_PRELOAD.
network_control=/opt/usr/cc2-network-manager/control
network_library=/opt/usr/cc2-network-manager/libcc2-network-compat-r1.so
network_enabled=0
if [ -f "$network_control" ] && [ ! -L "$network_control" ] &&
    [ -f "$network_library" ] && [ ! -L "$network_library" ] &&
    printf '%s  %s\n' '58d8b2aa16bc31175bd0e86d5bed70a29ecbb705800b37c00e7351f4975742b2' "$network_control" '062df5f236ac16f90fed1f19c2860ab187b1d26feab8ca719cb16b3714853af0' "$network_library" |
        sha256sum -c >/dev/null 2>&1 &&
    "$network_control" --enabled; then
    "$network_control" --ensure || true
    network_enabled=1
fi
