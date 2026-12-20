"""Package a complete audited vendor RootFS using an explicit signed base profile."""

import hashlib
import io
import json
import os
from pathlib import Path
import shutil
import stat
import subprocess
import tempfile
import zipfile
from typing import NamedTuple

import firmware_builder as fw
from resource_update import STOCK_SHA256, patch as patch_resources

class PackageProfile(NamedTuple):
    stock_swu_sha256: str
    vendor_version: str
    package_stem: str
    variant: str = 'cc2'


CC2L_SWU = '29418a31d037461e01385a6311cb180109f5df20c08bd67565ab4d1e43e1da34'
CC2L_ROOTFS_LIMIT = 128 * 1024 * 1024


def check_variant(profile):
    if profile.variant not in ('cc2', 'cc2l') or (profile.variant == 'cc2l') != (profile.stock_swu_sha256 == CC2L_SWU):
        raise ValueError('Variant and SWU do not match')
    if profile.variant == 'cc2l' and not profile.package_stem.startswith('cc2l_'):
        raise ValueError('CC2L requires its model-specific package stem')


def prepare_description(desc, variant):
    if variant == 'cc2l':
        fw.reqhash(desc, STOCK_SHA256, 'unchanged CC2L description')
    elif variant == 'cc2':
        desc.write_bytes(patch_resources(desc.read_bytes()))
    else:
        raise ValueError('Unknown SWU variant')


def check_capacity(image, variant):
    if variant == 'cc2l' and not 0 < image.stat().st_size <= CC2L_ROOTFS_LIMIT:
        raise ValueError('CC2L RootFS outside the reported A/B slot capacity')


def inventory(root):
    result = {}
    for path in root.rglob('*'):
        meta = path.lstat()
        value = None
        if stat.S_ISLNK(meta.st_mode):
            value = os.readlink(path)
        elif stat.S_ISREG(meta.st_mode):
            value = fw.sha256(path)
        elif stat.S_ISCHR(meta.st_mode) or stat.S_ISBLK(meta.st_mode):
            value = meta.st_rdev
        result[path.relative_to(root).as_posix()] = (meta.st_mode, value)
    return result


def verify_envelope(package, work, swu, inner_name, aes, public, *, vendor_version, variant='cc2'):
    outer = fw.validate_eleg(package, 0x04, encrypted=False, variant=variant)
    fw.verify_signature(package, public, variant=variant)
    if outer['filename'] != package.name[:-4]:
        raise RuntimeError('Unexpected signed firmware name')
    if outer['data_size'] != len(outer['payload']):
        raise RuntimeError('Unexpected outer payload length')
    with zipfile.ZipFile(io.BytesIO(outer['payload'])) as archive:
        names = ['ota-package-list.json.sig', inner_name]
        if archive.namelist() != names or any(i.compress_type != zipfile.ZIP_STORED for i in archive.infolist()):
            raise RuntimeError('Unexpected signed ZIP members')
        decoded = []
        for name, kind in zip(names, (0x83, 0x80)):
            path = work / ('verify-' + name)
            path.write_bytes(archive.read(name))
            info = fw.validate_eleg(path, kind, encrypted=True, variant=variant)
            fw.verify_signature(path, public, variant=variant)
            if info['filename'] != name[:-4]:
                raise RuntimeError('Unexpected inner firmware name')
            plain = fw.pkcs7_unpad(fw.aes_cbc(info['payload'], aes, info['iv'], decrypt=True))
            if len(plain) != info['data_size']:
                raise RuntimeError('Unexpected decrypted length: ' + name)
            decoded.append(plain)
        expected = {'packages': [{'file': inner_name, 'hash': fw.sha256(work / ('verify-' + inner_name))}],
                    'version': vendor_version, 'update_class': '00.00.00.00'}
        if json.loads(decoded[0]) != expected or hashlib.sha256(decoded[1]).hexdigest() != fw.sha256(swu):
            raise RuntimeError('Signed manifest or SWU differs from the audited inputs')


def package_firmware(root, stock_swu, work, output, private, aes, public, mk, un, *, profile, signing_mode='community'):
    check_variant(profile)
    if public != fw.signing_public(signing_mode):
        raise RuntimeError('Verification key does not match the selected signing mode')
    fw.reqhash(stock_swu, profile.stock_swu_sha256, 'verified decrypted vendor SWU')
    cpio = work / 'cpio'
    cpio.mkdir()
    with stock_swu.open('rb') as data:
        names = subprocess.check_output(['cpio', '--quiet', '-it'], stdin=data, text=True).splitlines()
    if names != list(fw.CPIO_FILES):
        raise RuntimeError('Unexpected .13 stock CPIO member list')
    with stock_swu.open('rb') as data:
        subprocess.run(['cpio', '--quiet', '-idmu', '--no-absolute-filenames'],
                       stdin=data, cwd=cpio, check=True, timeout=120)
    unchanged = {name: fw.sha256(cpio / name) for name in ('resource', 'uboot', 'boot0', 'kernel')}
    prepare_description(cpio / 'sw-description', profile.variant)
    console = root / 'dev/console'
    if not stat.S_ISCHR(console.lstat().st_mode):
        raise RuntimeError('Full image requires the original console device node')
    before = inventory(root)
    image = work / 'rootfs.new'
    subprocess.run([mk, root, image, '-comp', 'xz', '-b', '262144', '-noappend',
                    '-no-tailends', '-exports', '-all-root', '-processors', '2'],
                   check=True, timeout=900)
    check_capacity(image, profile.variant)
    extracted = work / 'verified-rootfs'
    subprocess.run([un, '-processors', '2', '-d', extracted, image], check=True, timeout=240)
    after = inventory(extracted)
    if before != after:
        differences = sorted(name for name in before.keys() | after.keys() if before.get(name) != after.get(name))
        raise RuntimeError('RootFS round-trip differs: ' + ', '.join(differences[:8]))
    print('PASS: full RootFS round-trip, file contents, modes, symlinks and device nodes')
    shutil.copyfile(image, cpio / 'rootfs')
    checksums = ''.join(f'{fw.md5(cpio / name)}  {name}\n' for name in fw.MD5_FILES)
    (cpio / 'cpio_item_md5').write_text(checksums, encoding='ascii', newline='\n')
    swu = work / 'trial.swu'
    members = ('\n'.join(fw.CPIO_FILES) + '\n').encode()
    with swu.open('wb') as out:
        subprocess.run(['cpio', '--quiet', '-o', '-H', 'crc', '--owner=1004:1002'],
                       input=members, stdout=out, cwd=cpio, check=True, timeout=180)
    verified = work / 'verified-cpio'
    verified.mkdir()
    with swu.open('rb') as data:
        subprocess.run(['cpio', '--quiet', '-idmu', '--no-absolute-filenames'],
                       stdin=data, cwd=verified, check=True, timeout=180)
    for name in fw.CPIO_FILES:
        fw.reqhash(verified / name, fw.sha256(cpio / name), 're-extracted SWU ' + name)
    for name, digest in unchanged.items():
        fw.reqhash(verified / name, digest, 'unchanged stock SWU ' + name)
    stem = profile.package_stem
    if not stem or any(c not in 'abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-' for c in stem):
        raise RuntimeError('Invalid package stem')
    inner_name = stem + '.swu.sig'
    inner = work / inner_name
    fw.eleg_encrypted(swu.read_bytes(), inner, aes, private, inner_name[:-4], 0x80, variant=profile.variant)
    manifest = work / 'ota-package-list.json.sig'
    data = {'packages': [{'file': inner_name, 'hash': fw.sha256(inner)}],
            'version': profile.vendor_version, 'update_class': '00.00.00.00'}
    fw.eleg_encrypted(json.dumps(data, separators=(',', ':')).encode(), manifest, aes,
                      private, 'ota-package-list.json', 0x83, variant=profile.variant)
    bundle = work / (stem + '.zip')
    with zipfile.ZipFile(bundle, 'w', compression=zipfile.ZIP_STORED) as archive:
        archive.write(manifest, manifest.name)
        archive.write(inner, inner.name)
    signed = work / (bundle.name + '.sig')
    fw.eleg_plain(bundle.read_bytes(), signed, private, bundle.name, variant=profile.variant)
    verify_envelope(signed, work, swu, inner_name, aes, public, vendor_version=profile.vendor_version,
                    variant=profile.variant)
    with tempfile.NamedTemporaryFile(prefix='.cc2-trial-', dir=output.parent, delete=False) as temp:
        path = Path(temp.name)
        try:
            with signed.open('rb') as data:
                shutil.copyfileobj(data, temp)
            temp.flush()
            os.fsync(temp.fileno())
            os.link(path, output)
        finally:
            path.unlink()
    print('PASS: verified complete signed firmware package', output, fw.sha256(output))
