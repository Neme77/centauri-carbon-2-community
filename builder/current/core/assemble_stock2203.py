"""Offline assembly of the qualified Community image from explicit, pinned inputs."""
import argparse
import gzip
import hashlib
import io
import json
import os
from pathlib import Path, PurePosixPath
import re
import shutil
import stat
import struct
import subprocess
import tarfile
import zipfile

import firmware_builder as fw
import package_firmware as package
import panel_firmware
from final_bindings import verify_runtime_bindings

BASE = Path(__file__).resolve().parents[1]
PROFILE = BASE / 'profiles/stock2203.json'
CC2L_PROFILE = BASE / 'profiles/stock2203_cc2l.json'
CC2L_PROFILE_SHA256 = '862ca3098832ae9c240537a01a41673e9560056ec924912f4c7b262d69cb536a'


def load_profile(variant):
    if variant == 'cc2':
        profile = json.loads(PROFILE.read_bytes())
    elif variant == 'cc2l':
        raw = CC2L_PROFILE.read_bytes()
        if hashlib.sha256(raw).hexdigest() != CC2L_PROFILE_SHA256:
            raise ValueError('CC2L profile differs from the signed assembly record')
        profile = json.loads(raw)
    else:
        raise ValueError('Unknown assembly variant')
    if profile.get('variant', 'cc2') != variant:
        raise ValueError('Wrong assembly profile for selected model')
    return profile


def check_cc2l(profile):
    if (profile['inputs'][profile['stock_swu']]['sha256'] != package.CC2L_SWU
            or profile['inputs'][profile['stock_rootfs']]['sha256'] !=
            '8f34b96fcf8fd15b0451b38e8124afe82f7b64ece4a10a166994d164afc61e17'
            or profile['daemon_sha256'] != '3463d2920c01d094a4d9985b6c887802d43acf1b158da8f5cea34c35f6918e8d'):
        raise ValueError('Unexpected CC2L base or daemon')
    protected = ('opt/inst/images/', 'opt/inst/fonts/', 'opt/inst/cc2-native-display',
                 'opt/bin/ec-eeb001-gui', 'lib/modules/5.4.61/disp.ko',
                 'opt/inst/daemon-000/', 'opt/inst/firmware_version/', 'sbin/swupdate')
    if any(path.startswith(protected) for path in set(profile['expected_delta']) | set(profile['removed'])):
        raise ValueError('CC2L requires the original display and updater')


def digest(path):
    with Path(path).open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def relative(name):
    path = PurePosixPath(name)
    if (not name or name == '.' or path.is_absolute() or '..' in path.parts or str(path) != name
            or '\\' in name or ':' in name or '\x00' in name):
        raise ValueError('Non-relative assembly path: ' + repr(name))
    return path


def no_links(path):
    path = Path(path).absolute()
    for member in (path, *path.parents):
        if member.is_symlink() or (hasattr(member, 'is_junction') and member.is_junction()):
            raise ValueError('Linked assembly path: ' + str(member))
    return Path(os.path.abspath(path))


class Inputs:
    def __init__(self, directory, profile):
        self.root, self.profile = no_links(directory), profile
        if not self.root.is_dir():
            raise ValueError('Input directory is missing')

    def path(self, key):
        relative(key)
        if key not in self.profile['inputs']:
            raise ValueError('Unbound assembly input: ' + key)
        path = no_links(self.root.joinpath(*PurePosixPath(key).parts))
        if not path.is_file() or digest(path) != self.profile['inputs'][key]['sha256']:
            raise ValueError('Missing or changed assembly input: ' + key)
        return path

    def read(self, key):
        path = self.path(key)
        data = path.read_bytes()
        if hashlib.sha256(data).hexdigest() != self.profile['inputs'][key]['sha256']:
            raise ValueError('Assembly input changed during read: ' + key)
        return data


# The frozen Combo contains the original panel. Later standalone Panel Updates
# must never change the signed Combo inputs or its source of record.
COMBO_SOURCE = BASE / 'components/cc2-control/source/combo.zip'
COMBO_SOURCE_SHA256 = '5eb15d3ff7c61b3304655ca1b4b1ad2520cdfd707d2209f5642321ad6a1406ba'


def combo_source():
    data = COMBO_SOURCE.read_bytes()
    if hashlib.sha256(data).hexdigest() != COMBO_SOURCE_SHA256:
        raise ValueError('Combo source snapshot digest mismatch')
    return zipfile.ZipFile(io.BytesIO(data))


def snapshot_versions():
    # Read both canonical versions from the same verified bytes. Keep stdout
    # reserved for the JSON result of --verify-inputs.
    data = (BASE / 'components/cc2-control/source/source.zip').read_bytes()
    if hashlib.sha256(data).hexdigest() != fw.CC2_CONTROL_SOURCE_SHA256:
        raise ValueError('CC2 Control source snapshot digest mismatch')
    with zipfile.ZipFile(io.BytesIO(data)) as current, combo_source() as archive:
        if current.read('FIRMWARE_VERSION').strip() != archive.read('FIRMWARE_VERSION').strip():
            raise ValueError('Panel and Combo firmware families differ')
        return (archive.read('FIRMWARE_VERSION').decode('ascii').strip(),
                archive.read('VERSION').decode('ascii').strip())


def validate_profile(profile):
    if profile.get('variant') == 'cc2l':
        check_cc2l(profile)
    elif profile.get('variant', 'cc2') != 'cc2':
        raise ValueError('Unknown assembly variant')
    firmware, panel = snapshot_versions()
    if (profile.get('schema') != 1 or profile.get('firmware') != firmware
            or profile.get('vendor_version') != '02.02.00.03'
            or profile.get('panel_version') != panel):
        raise ValueError('Unsupported assembly profile')
    for name, row in profile['inputs'].items():
        relative(name)
        if not re.fullmatch('[0-9a-f]{64}', row['sha256']):
            raise ValueError('Invalid input digest')
    groups = [set(profile['rootfs_files']), set(profile['generated']), set(profile['links'])]
    if any(groups[a] & groups[b] for a, b in ((0, 1), (0, 2), (1, 2))):
        raise ValueError('Duplicate assembly destination')
    for name in set().union(*groups, profile['expected_delta'], profile.get('unchanged_copies', {})):
        relative(name)
        if name.startswith(('proc/', 'sys/', 'mnt/', 'opt/usr/')):
            raise ValueError('Destination is outside the immutable firmware boundary')
    for name, row in profile['rootfs_files'].items():
        if row['input'] not in profile['inputs'] or row['mode'] not in (0o600, 0o644, 0o700, 0o755, 0o775):
            raise ValueError('Unbound file or invalid mode: ' + name)
    for name, target in profile['links'].items():
        # All qualified links are boot-service links within the image.
        if not name.startswith('etc/rc.d/') or not re.fullmatch(r'\.\./init\.d/[A-Za-z0-9_-]+', target):
            raise ValueError('Unexpected boot link')


def validate_slot(inputs, profile):
    """Check the sealed slot's scope, digest and complete payload closure."""
    slot = profile['panel']['slot']
    sealed = inputs.read(slot['.release.cc2abi'])
    if len(sealed) < 84 or sealed[:8] != b'CC2ABI1\n':
        raise ValueError('Invalid signed panel header')
    length, size = struct.unpack_from('>IQ', sealed, 8)
    if length > 4096 or size > 32 * 1024**2 or len(sealed) != 84 + length + size:
        raise ValueError('Invalid signed panel lengths')
    manifest = sealed[84:84 + length]
    pairs = [line.split('=', 1) for line in manifest.decode('ascii').splitlines()]
    if any(len(pair) != 2 for pair in pairs) or len(dict(pairs)) != len(pairs):
        raise ValueError('Invalid signed panel manifest')
    fields = dict(pairs)
    expected = dict(scope='panel-only', panel_api='1', version=profile['panel_version'],
                    firmware=profile['firmware'], printer=profile['printer_sha256'],
                    daemon=profile['daemon_sha256'], size=str(size))
    raw = sealed[84 + length:]
    if fields != {**expected, 'sha512': hashlib.sha512(raw).hexdigest()}:
        raise ValueError('Panel scope or native binding differs from the profile')
    with tarfile.open(fileobj=io.BytesIO(raw), mode='r:') as archive:
        members = archive.getmembers()
        names = [item.name for item in members]
        if len(set(names)) != len(names) or set(names) != set(slot) - {'.release.cc2abi'}:
            raise ValueError('Signed panel member closure differs')
        for item in members:
            relative(item.name)
            if not item.isfile() or archive.extractfile(item).read() != inputs.read(slot[item.name]):
                raise ValueError('Signed panel member differs: ' + item.name)
    return sealed[:20] + manifest, sealed[20:84]


def generated_files(inputs, profile):
    files = panel_firmware.compose(inputs.read, profile)
    facts = {name: {'sha256': hashlib.sha256(data).hexdigest(), 'mode': mode}
             for name, (data, mode) in files.items()}
    if facts != profile['generated']:
        changed = sorted(name for name in facts.keys() | profile['generated'].keys()
                         if facts.get(name) != profile['generated'].get(name))
        raise ValueError('Generated bootstrap differs from the qualified image: ' + ', '.join(changed[:8]))
    return files


def verify_web_payload(inputs, profile):
    """Match the pinned compressed slot against the plain reviewed web tree."""
    slot = profile['panel']['slot']
    with combo_source() as source:
        names = [name for name in source.namelist()
                 if name.startswith('web/') and not name.endswith('/')]
        selected = {name for name in slot if name.startswith('web/')}
        if not selected or len(names) != len(selected) or set(names) != selected:
            raise ValueError('Combo web file set differs')
        for name in names:
            data = inputs.read(slot[name])
            if data[:8] != b'\x1f\x8b\x08\x00' + bytes(4):
                raise ValueError('Expected reproducible gzip header for ' + name)
            raw = source.read(name)
            with gzip.GzipFile(fileobj=io.BytesIO(data), mode='rb') as packed:
                if packed.read(len(raw) + 1) != raw:
                    raise ValueError('Combo web content differs for ' + name)


def verify_inputs(directory, profile):
    validate_profile(profile)
    inputs = Inputs(directory, profile)
    for key in profile['inputs']:
        inputs.path(key)
    actual = set()
    for path in inputs.root.rglob('*'):
        if path.is_symlink() or (hasattr(path, 'is_junction') and path.is_junction()):
            raise ValueError('Linked member in the input bundle')
        if path.is_file():
            actual.add(path.relative_to(inputs.root).as_posix())
    if actual != set(profile['inputs']):
        raise ValueError('Input bundle member closure differs from the profile')
    for name, expected in profile['runtime_sources'].items():
        relative(name)
        if digest(no_links(BASE / name)) != expected:
            raise ValueError('Qualified runtime template changed: ' + name)
    validate_slot(inputs, profile)
    verify_web_payload(inputs, profile)
    verify_recipe(profile, generated_files(inputs, profile))
    verify_runtime_bindings(inputs, profile)
    return inputs


def verify_recipe(profile, generated):
    """Account for every qualified output byte, permission and boot link."""
    planned = {name: row for name, row in profile['expected_delta'].items()
               if stat.S_ISDIR(row[0])}
    for name, row in profile['rootfs_files'].items():
        planned[name] = [stat.S_IFREG | row['mode'], profile['inputs'][row['input']]['sha256']]
    for name, (data, mode) in generated.items():
        planned[name] = [stat.S_IFREG | mode, hashlib.sha256(data).hexdigest()]
    for name, target in profile['links'].items():
        planned[name] = [stat.S_IFLNK | 0o777, target]
    expected = {**profile['expected_delta'], **profile.get('unchanged_copies', {})}
    if planned != expected:
        raise ValueError('Assembly recipe does not reproduce the qualified output inventory')
    return planned


def assert_new_outputs(directory, work, output):
    inputs = no_links(directory)
    work, output = no_links(work), no_links(output)
    if work.exists() or output.exists():
        raise ValueError('Work or output already exists; retain it and choose a new path')
    if (work == output or work in output.parents or output in work.parents
            or inputs == work or inputs in work.parents
            or inputs == output or inputs in output.parents):
        raise ValueError('Input, work and output paths must be separate')
    return work, output


def write_file(root, name, data, mode):
    path = root.joinpath(*relative(name).parts)
    no_links(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    if path.exists() and not path.is_file():
        raise ValueError('Non-file assembly destination: ' + name)
    path.write_bytes(data)
    path.chmod(mode)


def isolate_canvas_payload(root, profile):
    """The extracted, private root only. No fallback to a different firmware."""
    previous = 'opt/inst/ota/canvas_gd32-20251029_184624-00.00.00.44-app.bin'
    manual = 'opt/inst/cc2-rfid-base-migration/stock44.bin'
    expected = 'f1267ee3219dcad73efffa8dc38e30ff0f17c02c0a1674cbead48a99bdff3228'
    if (root.resolve() == Path(root.resolve().anchor) or profile['removed'] != [previous]
            or profile['required_files'].get(manual) != expected):
        raise ValueError('Unexpected Canvas layout')
    before, after = no_links(root / previous), no_links(root / manual)
    for f in (before, after):
        if not f.is_file() or f.stat().st_nlink != 1 or f.stat().st_size != 51472 or digest(f) != expected:
            raise ValueError('Both local copies of the original .44 must match')
    if list(before.parent.glob('canvas_gd32*')) != [before]:
        raise ValueError('Unexpected additional Canvas payload')
    before.unlink()


def apply_components(root, inputs, profile):
    for name, (mode, _) in sorted(profile['expected_delta'].items(),
                                 key=lambda pair: (len(PurePosixPath(pair[0]).parts), pair[0])):
        if stat.S_ISDIR(mode):
            path = no_links(root / name)
            path.mkdir(parents=True, exist_ok=True)
            path.chmod(stat.S_IMODE(mode))
    for name, row in profile['rootfs_files'].items():
        write_file(root, name, inputs.read(row['input']), row['mode'])
    isolate_canvas_payload(root, profile)
    for name, (data, mode) in generated_files(inputs, profile).items():
        write_file(root, name, data, mode)
    for name, target in profile['links'].items():
        path = root / name
        no_links(path.parent)
        if path.is_symlink() or path.is_file():
            path.unlink()
        elif path.exists():
            raise ValueError('Non-link boot destination: ' + name)
        path.symlink_to(target)
    for kind in ('rsa', 'ecdsa', 'ed25519'):
        for suffix in ('', '.pub'):
            path = root / 'etc/ssh' / ('ssh_host_' + kind + '_key' + suffix)
            no_links(path)
            path.unlink(missing_ok=True)


def audit_tree(root, before, profile):
    after = package.inventory(root)
    for name, row in profile.get('unchanged_copies', {}).items():
        if list(before.get(name, ())) != row or list(after.get(name, ())) != row:
            raise ValueError('Retained vendor resource differs: ' + name)
    changed = {name: list(row) for name, row in after.items() if before.get(name) != row}
    removed = sorted(before.keys() - after.keys())
    if changed != profile['expected_delta'] or removed != profile['removed']:
        names = sorted(name for name in changed.keys() | profile['expected_delta'].keys()
                       if changed.get(name) != profile['expected_delta'].get(name))
        raise ValueError('Final image differs from the qualified inventory: ' + ', '.join((names + removed)[:8]))
    if not stat.S_ISCHR((root / 'dev/console').lstat().st_mode):
        raise ValueError('Missing original console device')
    for name, expected in profile['required_files'].items():
        if digest(root / name) != expected:
            raise ValueError('Missing or changed runtime dependency: ' + name)
    for name in ('S50sshd', 'S95printer'):
        if not (root / 'etc/rc.d' / name).is_symlink():
            raise ValueError('Missing original service link: ' + name)
    return changed


def verify_panel_signature(inputs, profile, work):
    message, signature = validate_slot(inputs, profile)
    public = bytes.fromhex('302a300506032b6570032100' + profile['panel_public_key'])
    for name, data in (('panel-public.der', public), ('panel-message', message), ('panel-signature', signature)):
        (work / name).write_bytes(data)
    subprocess.run(['openssl', 'pkeyutl', '-verify', '-rawin', '-pubin', '-keyform', 'DER',
                    '-inkey', str(work / 'panel-public.der'), '-in', str(work / 'panel-message'),
                    '-sigfile', str(work / 'panel-signature')], check=True, timeout=30)


def require_linux_root():
    if os.name != 'posix' or os.geteuid() != 0:
        raise ValueError('Image assembly requires Linux as root to preserve vendor device nodes and ownership')


def assemble(directory, work, output, private_key, aes_path, signing_mode, profile):
    work, output = assert_new_outputs(directory, work, output)
    inputs = verify_inputs(directory, profile)
    require_linux_root()
    for command in ('cpio', 'openssl'):
        if not shutil.which(command):
            raise ValueError('Missing host build command: ' + command)
    aes_path, private_key = no_links(aes_path), no_links(private_key)
    if digest(aes_path) != fw.EXPECTED['aes_key'] or len(aes_path.read_bytes()) != 32:
        raise ValueError('Wrong vendor AES key')
    public = fw.signing_public(signing_mode)
    if fw.public_der(private_key, True) != fw.public_der(public):
        raise ValueError('Signing key does not match the selected public trust key')
    if not work.parent.is_dir():
        raise ValueError('The build scratch parent must already exist')
    if shutil.disk_usage(work.parent).free < 1800 * 1024**2:
        raise ValueError('At least 1.8 GiB of build scratch space is required')
    work.mkdir(mode=0o700)
    verify_panel_signature(inputs, profile, work)
    tools = {}
    for name, key in profile['tools'].items():
        tool = work / name
        tool.write_bytes(inputs.read(key))
        tool.chmod(0o755)
        tools[name] = tool
    root = work / 'rootfs'
    subprocess.run([tools['unsquashfs'], '-processors', '2',
                    '-d', root, inputs.path(profile['stock_rootfs'])], check=True, timeout=240)
    before = package.inventory(root)
    apply_components(root, inputs, profile)
    delta = audit_tree(root, before, profile)
    (work / 'inventory-delta.json').write_text(json.dumps(delta, indent=2) + '\n')
    output.parent.mkdir(parents=True, exist_ok=True)
    package.package_firmware(root, inputs.path(profile['stock_swu']), work, output,
                             private_key, aes_path.read_bytes(), public,
                             tools['mksquashfs'], tools['unsquashfs'],
                             profile=package.PackageProfile(
                                 profile['inputs'][profile['stock_swu']]['sha256'],
                                 profile['vendor_version'], profile['package_stem'],
                                 profile.get('variant', 'cc2')),
                             signing_mode=signing_mode)
    result = dict(status='SIGNED_45_ASSEMBLY_AND_FULL_IMAGE_READBACK_VERIFIED',
                  variant=profile.get('variant', 'cc2'), firmware=profile['firmware'], panel=profile['panel_version'],
                  package_sha256=digest(output), package_bytes=output.stat().st_size,
                  inventory_delta_files=len(delta), printer_accessed=False,
                  old_test_matrices_repeated=False, Canvas_flashed=False, automatic_reboot=False)
    (work / 'assembly-result.json').write_text(json.dumps(result, indent=2) + '\n')
    return result


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--variant', choices=('cc2', 'cc2l'), default='cc2',
                        help='Select the hardware profile explicitly. The default is classic CC2.')
    parser.add_argument('--inputs', required=True, type=Path, help='External qualified inputs directory; see docs/FIRMWARE_ASSEMBLY.md')
    parser.add_argument('--verify-inputs', action='store_true', help='Read-only pins, signed slot closure and bootstrap equivalence; no image build')
    parser.add_argument('--work', type=Path, help='New Linux scratch directory; retained on failure')
    parser.add_argument('--output', type=Path, help='New signed output file')
    parser.add_argument('--private-key', type=Path, help='Explicit RSA signing key, never included in the input bundle')
    parser.add_argument('--aes-key', type=Path, help='Explicit vendor AES key, never included in the input bundle')
    parser.add_argument('--signing-mode', choices=('stock', 'community'), default='community')
    args = parser.parse_args(argv)
    profile = load_profile(args.variant)
    if args.verify_inputs:
        verify_inputs(args.inputs, profile)
        print(json.dumps(dict(status='PINNED_45_INPUTS_SLOT_AND_BOOTSTRAP_VERIFIED',
                              variant=args.variant, inputs=len(profile['inputs']), generated=len(profile['generated']),
                              inventory_entries=len(profile['expected_delta']),
                              printer_accessed=False, image_built=False, automatic_reboot=False)))
        return 0
    if not all((args.work, args.output, args.private_key, args.aes_key)):
        parser.error('Assembly requires --work, --output, --private-key and --aes-key')
    print(json.dumps(assemble(args.inputs, args.work, args.output, args.private_key,
                              args.aes_key, args.signing_mode, profile), indent=2))
    return 0
