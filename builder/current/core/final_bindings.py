"""Verify consumers against the final selected image, including late RFID and OTA overrides."""
import hashlib
import json
import re

NET = 'opt/inst/cc2-connections/'
ENTRY = 'opt/inst/cc2-printer-extensions13/launch.sh'
INIT = 'etc/init.d/printer'
START = {'etc/hotplug.d/net/90-cc2-network-manager', 'etc/init.d/cc2-camera-launch',
         'etc/init.d/cc2-network-manager', 'etc/init.d/cc2-reactor-launch',
         'etc/wifi/udhcpc_wlan0', ENTRY, 'opt/usr/wifi/udhcpc_wlan0', 'usr/share/udhcpc/set_lan.sh'}

def digest(data):
    return hashlib.sha256(data).hexdigest()

def checksum_map(raw):
    rows = {}
    for line in raw.decode('ascii').splitlines():
        m = re.fullmatch(r'([a-f0-9]{64})  ([a-zA-Z0-9_./-]+)', line)
        if not m or m[2] in rows or '..' in m[2].split('/'):
            raise ValueError('Malformed or duplicate runtime digest')
        rows[m[2]] = m[1]
    return rows

def verify_runtime_bindings(inputs, profile):
    files = profile['rootfs_files']
    def get(path):
        return inputs.read(files[path]['input'])
    def installed(path):
        return profile['inputs'][files[path]['input']]['sha256']
    def net(name):
        return get(NET + name)
    def panel(group, name):
        return inputs.read(profile['panel'][group][name])
    errors = []
    def need(ok, what):
        if not ok:
            errors.append(what)

    startup = checksum_map(net('startup.sha256'))
    need(set(startup) == {'/' + p for p in START}, 'startup manifest scope')
    for path in sorted(START):
        actual = installed('etc/wifi/udhcpc_wlan0' if path == 'opt/usr/wifi/udhcpc_wlan0' else path)
        need(startup.get('/' + path) == actual, 'startup.sha256 -> /' + path)
    for mirror, path in [('printer-launch.sh', ENTRY), ('wifi-client.sh', 'etc/wifi/udhcpc_wlan0'),
                         ('camera-launch.sh', 'etc/init.d/cc2-camera-launch'),
                         ('reactor-launch.sh', 'etc/init.d/cc2-reactor-launch')]:
        need(installed(NET + mirror) == installed(path), 'Connections mirror -> ' + path)
    checks = checksum_map(net('SHA256SUMS'))
    for name in ('control','startup.sha256','native-preload.sh','printer-launch.sh','profile.sh','install.sh','wifi-client.sh'):
        need(name in checks, 'missing digest for ' + name)
    for name, value in checks.items():
        need(NET + name in files and value == installed(NET + name), 'Connections manifest -> ' + name)

    init = installed(INIT).encode('ascii')
    match = re.findall(rb'sha /etc/init.d/printer\)" = ([a-f0-9]{64})', net('profile.sh'))
    need(match == [init], 'profile.sh -> printer init')
    need(init in net('control'), 'Connections control -> printer init')
    manager = installed(NET + 'control').encode('ascii')
    need(installed(NET+'libcc2-network-compat-r1.so').encode() in net('native-preload.sh'), 'native-preload -> shim')
    need(manager in net('native-preload.sh'), 'native-preload -> control')
    backend = panel('slot', 'cc2-control')
    need(manager in backend, 'signed panel -> control')
    need(digest(backend) == installed('opt/inst/cc2-control/cc2-control'), 'factory copy -> panel')
    if 'migration' in profile:
        # This marker proves inclusion only. The reader also needs its own behavioral test.
        need(b'CC2_BASE45_PROFILE_BRIDGE_V1' in backend, 'panel lacks migrated RFID reader')
        proof = panel('rfid', 'recovery-profile')
        target = digest(proof)
        meta = json.loads(panel('api', 'app-integration.json'))
        need(meta.get('protocol') == 2 and meta.get('panel_api') == 1, 'metadata protocol')
        need(meta.get('profile_sha256') == target == profile['migration']['target_profile_sha256'],
             'RFID profile -> API metadata')
        need(get('opt/inst/cc2-rfid-base-migration/target-profile.sha256') == (target + '\n').encode(),
             'immutable target -> RFID profile')
        for component in ('capture','coordinator'):
            need(digest(panel('api', component)) == meta.get(component + '_sha256'), 'metadata -> ' + component)
        runtime = {'bootstrap':'etc/init.d/cc2-reactor-launch','entry':ENTRY,
                   'recover':'opt/inst/cc2-printer-extensions13/recover-worker',
                   'marker':'opt/inst/cc2-printer-extensions13/rfid-enabled.template',
                   'native':'opt/bin/elegoo_printer','guard':'opt/inst/cc2-printer-extensions13/libcc2-rfid.so'}
        expected_paths = {k:'/' + path for k,path in runtime.items()}
        expected_paths.update(native='/opt/usr/cc2-reactor-runtime-v2/elegoo_printer',
                              guard='/opt/usr/cc2-rfid/libcc2-rfid.so')
        rows = [line.split() for line in proof.decode('ascii').splitlines()]
        expected = [[name, installed(path), expected_paths[name]] for name,path in runtime.items()]
        need(rows == expected, 'RFID profile -> boot components')
        need(digest(panel('rfid','libcc2-rfid.so')) == installed(runtime['guard']), 'RFID guard -> boot guard')
    if errors:
        raise ValueError('Inconsistent final 4.5 runtime bindings: ' + ', '.join(errors))

