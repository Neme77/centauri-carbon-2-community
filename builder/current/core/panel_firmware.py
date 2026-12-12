"""Render the qualified managed-panel seed without machine-local build state."""
import hashlib
import io
import json
from pathlib import Path, PurePosixPath
import stat
import tarfile

GROUPS = ('cc2-managed-bell-v1', 'cc2-panel-releases', 'cc2-base-api1', 'cc2-rfid')
RUNTIME = Path(__file__).resolve().parents[1] / 'components/cc2-control/runtime'
OVERLAY_CLEAN = 'lib/preinit/79_zz_cc2_overlay_clean'


def sha(data):
    return hashlib.sha256(data).hexdigest()


def compose(read, profile):
    """Return relative filename -> (bytes, mode); inputs have already been pinned."""
    config = profile['panel']
    files = {}
    directories = {group: 0o700 for group in GROUPS}

    def add(name, data, mode):
        path = PurePosixPath(name)
        if path.is_absolute() or '..' in path.parts or str(path) != name or name in files:
            raise ValueError('Invalid or duplicate panel member: ' + name)
        files[name] = (data, mode)
        for parent in path.parents:
            if str(parent) != '.':
                directories.setdefault(str(parent), 0o700)

    manager = read(config['manager'])
    launch = (RUNTIME / 'managed-start.sh.in').read_text().replace(
        '@MANAGER@', '/opt/usr/cc2-managed-bell-v1/cc2-control').replace('@SHA256@', sha(manager))
    worker = read(config['worker'])
    runner = (RUNTIME / 'managed-update-runner.sh.in').read_text()
    for token, value in {'VERIFIER': '/opt/inst/cc2-control/cc2-update-worker',
                         'UPDATE_ROOT': '/opt/usr/cc2-control-updates',
                         'VERIFIER_SHA': sha(worker)}.items():
        runner = runner.replace('@' + token + '@', value)
    add(GROUPS[0] + '/cc2-control', manager, 0o755)
    add(GROUPS[0] + '/start.sh', launch.encode(), 0o700)
    add(GROUPS[0] + '/update-runner.sh', runner.encode(), 0o700)
    checksums = ''.join(sha(files[GROUPS[0] + '/' + name][0]) + '  ' + name + '\n'
                        for name in ('cc2-control', 'start.sh', 'update-runner.sh'))
    add(GROUPS[0] + '/controls.sha256', checksums.encode(), 0o600)
    identity = sha(read(config['slot']['cc2-control']))
    add(GROUPS[1] + '/active', (identity + '\n').encode(), 0o600)
    slot = GROUPS[1] + '/' + identity
    directories[slot] = 0o700
    for name, key in sorted(config['slot'].items()):
        for parent in PurePosixPath(name).parents:
            if str(parent) != '.':
                directories[slot + '/' + str(parent)] = 0o755
        mode = 0o755 if name == 'cc2-control' else 0o600 if name in (
            'panel.contract', '.release.cc2abi') else 0o644
        add(slot + '/' + name, read(key), mode)
    for name, key in config['api'].items():
        add(GROUPS[2] + '/' + name, read(key), 0o600 if name.endswith('.json') else 0o700)
    for name, key in config['rfid'].items():
        add(GROUPS[3] + '/' + name, read(key), 0o700 if name == 'transfer-worker' else 0o600)
    directories[GROUPS[3] + '/payload'] = 0o700
    out = {}
    source = 'opt/inst/cc2-panel-bootstrap/'

    def put(name, data, mode=0o600):
        if name in out:
            raise ValueError('Duplicate generated file: ' + name)
        out[name] = (data.encode() if isinstance(data, str) else data, mode)

    buffer = io.BytesIO()
    with tarfile.open(fileobj=buffer, mode='w', format=tarfile.USTAR_FORMAT) as tar:
        for name in sorted(set(directories) | set(files)):
            item = tarfile.TarInfo(name)
            item.uid = item.gid = item.mtime = 0
            if name in directories:
                item.type, item.mode = tarfile.DIRTYPE, directories[name]
                tar.addfile(item)
            else:
                data, item.mode = files[name]
                item.size = len(data)
                tar.addfile(item, io.BytesIO(data))
    put(source + 'seed.tar', buffer.getvalue())
    for group in GROUPS:
        names = sorted(n for n in set(directories) | set(files)
                       if n == group or n.startswith(group + '/'))
        put(source + 'manifests/' + group + '.paths', ''.join(n + '\n' for n in names))
        put(source + 'manifests/' + group + '.sha256', ''.join(
            sha(files[n][0]) + '  ' + n + '\n' for n in names if n in files))
        put(source + 'manifests/' + group + '.modes', ''.join(
            stat.filemode((stat.S_IFDIR | directories[n]) if n in directories
                          else (stat.S_IFREG | files[n][1])) + ' ' + n + '\n' for n in names))
    put(source + 'refs.sh', (RUNTIME / 'software-refs.sh').read_bytes())
    put(source + 'rfid-base-admission', read(config['admission']), 0o700)
    template = (RUNTIME / 'bootstrap.sh.in').read_bytes()
    put(source + 'template.sha256', sha(template) + '\n')
    put(source + 'refresh-panel.sh', (RUNTIME / 'refresh-panel.sh').read_bytes(), 0o700)
    put(source + 'slot-admission', read(config['slot_admission']), 0o700)
    put(source + 'panel-version', profile['panel_version'] + '\n')
    names = sorted(name for name in out if name.startswith(source))
    manifest = ''.join(sha(out[name][0]) + '  ' + name.removeprefix(source) + '\n' for name in names)
    put(source + 'source.sha256', manifest)
    source_sha = sha(manifest.encode())
    script = template.decode().replace('@SOURCE_ID@', source_sha[:16]).replace(
        '@SOURCE_SHA@', source_sha).replace('@RFID_PROFILE_SHA@',
                                          sha(read(config['rfid']['recovery-profile'])))
    put(source + 'bootstrap.sh', script, 0o700)
    init = (RUNTIME / 'firmware-bootstrap.init.in').read_text().replace(
        '@SCRIPT@', sha(out[source + 'bootstrap.sh'][0]))
    put('etc/init.d/cc2-fw45-bootstrap', init, 0o755)
    entry = (RUNTIME / 'firmware-launch.sh.in').read_text()
    if entry.count('@MANAGED_BODY@') != 1:
        raise ValueError('Invalid firmware launch template')
    put('opt/inst/cc2-control/start.sh', entry.replace(
        '@MANAGED_BODY@', launch.removeprefix('#!/bin/sh\n')), 0o755)
    put('opt/inst/cc2-control/update-runner.sh', runner, 0o700)
    put('opt/inst/cc2-control/defaults/material-presets.json', read(config['defaults']), 0o644)
    put('etc/init.d/cc2-control', (RUNTIME / 'managed-service.init').read_bytes(), 0o755)
    exhaust = (RUNTIME / 'prepare-exhaust.sh').read_bytes()
    put('opt/inst/cc2-printer-extensions13/prepare-exhaust.sh', exhaust, 0o700)
    early = (RUNTIME / 'exhaust-boot.init.in').read_text().replace('@SCRIPT_SHA@', sha(exhaust))
    put('etc/init.d/cc2-exhaust-prepare', early, 0o755)
    put(OVERLAY_CLEAN, overlay_clean(profile), 0o644)
    return out


def overlay_clean(profile):
    """The preinit overlay clean (lib/preinit, between 79_format_partition and 80_mount_root). It runs once per
    firmware: its id covers every other changed file of the image, so any different image cleans again."""
    rest = {name: row for name, row in profile['expected_delta'].items() if name != OVERLAY_CLEAN}
    firmware_id = sha(json.dumps([profile['firmware'], profile['vendor_version'], profile['panel_version'], rest],
                                 sort_keys=True, separators=(',', ':')).encode())[:16]
    clean = (RUNTIME / 'overlay-clean.preinit.in').read_text()
    if clean.count('@FIRMWARE_ID@') != 1:
        raise ValueError('Invalid overlay clean template')
    return clean.replace('@FIRMWARE_ID@', firmware_id).encode()
