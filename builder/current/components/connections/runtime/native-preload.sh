#!/bin/sh
# Sourced before either native process receives LD_PRELOAD.
network_control=/opt/usr/cc2-network-manager/control
network_library=/opt/usr/cc2-network-manager/libcc2-network-compat-r1.so
network_enabled=0
if [ -f "$network_control" ] && [ ! -L "$network_control" ] &&
    [ -f "$network_library" ] && [ ! -L "$network_library" ] &&
    printf '%s  %s\n' 'bc40e062d768d9b77fe9e0b32ea83a8e4771c3b25dac183bc70159cc3e38cce9' "$network_control" 'af45e8aabf2a3ab1375e8941f7d0fe1888acf2dbc6eb664c296a52c5bf6e4e66' "$network_library" |
        sha256sum -c >/dev/null 2>&1 &&
    "$network_control" --enabled; then
    "$network_control" --ensure || true
    network_enabled=1
fi
