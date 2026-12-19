#!/bin/sh
# Sourced before either native process receives LD_PRELOAD.
network_control=/opt/usr/cc2-network-manager/control
network_library=/opt/usr/cc2-network-manager/libcc2-network-compat-r1.so
network_enabled=0
if [ -f "$network_control" ] && [ ! -L "$network_control" ] &&
    [ -f "$network_library" ] && [ ! -L "$network_library" ] &&
    printf '%s  %s\n' 'ce8bb4842a03bf4c4b945f88e1b3a3328ebc631bee2fc705d089975186d3386f' "$network_control" 'af45e8aabf2a3ab1375e8941f7d0fe1888acf2dbc6eb664c296a52c5bf6e4e66' "$network_library" |
        sha256sum -c >/dev/null 2>&1 &&
    "$network_control" --enabled; then
    "$network_control" --ensure || true
    network_enabled=1
fi
