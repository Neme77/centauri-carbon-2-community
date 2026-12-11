"""Install the reviewed native presentation into the firmware's own resources.

The vendor init remains responsible for synchronizing /opt/inst/images before
starting the GUI. This component never installs a GUI launcher or touches UDISK.
"""
from pathlib import Path, PurePosixPath
import hashlib
import io
import importlib.util
import json
import re
import subprocess
import struct
import sys
import tarfile
import tempfile
import zlib

SOURCE = Path(__file__).resolve().parents[3] / 'experimental/native-display'
DISPLAY_GUI_SHA256 = 'db09fa37d378df259427aaac392a341282e08ceb26cd87603542c0dcbcbb91d1'
GUI_SHA256 = '543eb90a19083009ab0704dc70321e66c243aa662976ffdb33be34556080982f'
# Verified against the exact official RootFS. These illustrations are NOT
# replaced by the presentation package; installation and final audits require
# their continued presence and exact identity.
PRESERVED = {
    'images/home_menu_illustration_printer_light_off.png':
        '20964211688a113d7c539ad1c3fd240d7e32c7393aae59bbb0ed15fd10d7af57',
    'images/home_menu_illustration_printer_light_on.png':
        '32d03b7b46acc68f5e0e0dedfb5930a8f091d44cc185c4036477d89f9e076ffb',
}
# A pinned 'before' of 64 zeros: the stock image set lacks the file and the
# presentation adds it (a resource the native GUI names but the image omits).
ABSENT = '0' * 64


def output_matches(name, data, expected):
    # The public source uses a lossless standard-library encoder for selected
    # vendor glyphs. The old private preview used different PNG compression;
    # its byte hashes are NOT the output identity for these fifty files.
    # Require the reviewed dimensions and every RGBA byte instead.
    recolored = { 'images/' + item['name']: item for item in json.loads(
        (SOURCE / 'recolor-plan.json').read_text(encoding='utf-8'))['assets'] }
    if name not in recolored:
        return sha(data) == expected
    spec = importlib.util.spec_from_file_location('firmware_png_palette', SOURCE / 'png_palette.py')
    palette = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(palette)
    try:
        width, height, rgba = palette.decode(data)
    except (AssertionError, ValueError, IndexError, struct.error, zlib.error):
        return False
    plan = recolored[name]
    return ((width, height) == (plan['width'], plan['height'])
            and sha(rgba) == plan['expected_rgba_sha256'])


def sha(data):
    return hashlib.sha256(data).hexdigest()


def pins():
    result = {}
    for line in (SOURCE / 'baseline-pins.txt').read_text(encoding='utf-8').splitlines():
        before, after, name = line.split()
        path = PurePosixPath(name)
        if (not re.fullmatch('[a-f0-9]{64}', before)
                or not re.fullmatch('[a-f0-9]{64}', after)
                or name in result or len(path.parts) != 2
                or str(path) != name or path.name in ('.', '..')
                or not (name == 'gui/ec-eeb001-gui'
                        or (path.parts[0] == 'images' and path.suffix == '.png'))):
            raise RuntimeError('Invalid native display resource pin')
        result[name] = (before, after)
    if result.get('gui/ec-eeb001-gui', ('', ''))[1] != DISPLAY_GUI_SHA256:
        raise RuntimeError('Native display output identity changed')
    for name, digest in PRESERVED.items():
        if name in result:
            raise RuntimeError('Original printer artwork must not be replaced')
        result[name] = (digest, digest)
    return result


def target(root, name, missing_ok=False):
    relative = ('opt/bin/ec-eeb001-gui' if name == 'gui/ec-eeb001-gui'
                else 'opt/inst/images/theme_default/' + PurePosixPath(name).name)
    path = root / relative
    for parent in (path, *path.parents):
        if parent == root:
            break
        if parent.is_symlink():
            raise RuntimeError('Symlink in native display firmware target')
    if missing_ok and not path.exists() and not path.is_symlink():
        return path
    if not path.is_file():
        raise RuntimeError('Missing native display firmware resource: ' + name)
    return path


def current(root, name):
    path = target(root, name, missing_ok=True)
    return ABSENT if not path.exists() else sha(path.read_bytes())


def audit(root):
    root = Path(root)
    for name, (_before, after) in pins().items():
        if name == 'gui/ec-eeb001-gui':
            after = GUI_SHA256
        if not output_matches(name, target(root, name).read_bytes(), after):
            raise RuntimeError('Native display firmware audit failed: ' + name)


def apply_palette13(gui):
    plan_bytes = (SOURCE / 'palette13-plan.json').read_bytes()
    if sha(plan_bytes) != 'c638bfa0d576a0ae61ffd8b7f8e0947054ee1072061254a105719b2d985b8e88':
        raise RuntimeError('Unexpected .13 palette plan')
    plan = json.loads(plan_bytes)
    if sha(gui) != plan['base_sha256']:
        raise RuntimeError('Unexpected .13 Z-offset GUI for palette')
    output = bytearray(gui)
    previous_end = 0
    for entry in plan['changes']:
        start, length = entry['offset'], entry['length']
        end = start + length
        data = bytes.fromhex(entry['data'])
        if (start < previous_end or end > len(output) or len(data) != length
                or sha(output[start:end]) != entry['before_sha256']):
            raise RuntimeError('Unexpected .13 palette instruction span')
        output[start:end] = data
        previous_end = end
    if sha(output) != plan['output_sha256']:
        raise RuntimeError('Unexpected .13 palette output')
    return bytes(output)


def audit_images(root):
    root = Path(root)
    for name, (_, after) in pins().items():
        if name.startswith('images/') and not output_matches(
                name, target(root, name).read_bytes(), after):
            raise RuntimeError('Native display firmware audit failed: ' + name)


def install_images(root):
    """Install the reviewed PNG set independently of the GUI ELF port."""
    root = Path(root)
    expected = {name: digests for name, digests in pins().items()
                if name.startswith('images/')}
    for name, (before, _) in expected.items():
        if current(root, name) != before:
            raise RuntimeError('Unsupported native display firmware baseline: ' + name)
    sys.path.insert(0, str(SOURCE))
    try:
        from package import build_images
        changes = build_images(root / 'opt/inst/images/theme_default')
    finally:
        sys.path.pop(0)
    if set(changes) != set(expected) - set(PRESERVED):
        raise RuntimeError('Incomplete generated native display component')
    for name, data in changes.items():
        if not output_matches(name, data, expected[name][1]):
            raise RuntimeError('Generated native display identity differs: ' + name)
    for name, data in changes.items():
        path = target(root, name, missing_ok=expected[name][0] == ABSENT)
        path.write_bytes(data)
        path.chmod(0o644)
    audit_images(root)


def install(root):
    root = Path(root)
    expected = pins()
    # Validate the complete source set before changing any extracted file.
    for name, (before, _after) in expected.items():
        if current(root, name) != before:
            raise RuntimeError('Unsupported native display firmware baseline: ' + name)
    with tempfile.TemporaryDirectory(prefix='cc2-native-display-') as temporary:
        output = Path(temporary) / 'component.tar.gz'
        subprocess.run([sys.executable, str(SOURCE / 'package.py'), '--native',
                        str(root / 'opt/bin/ec-eeb001-gui'), '--stock-images',
                        str(root / 'opt/inst/images/theme_default'), '--baseline',
                        'clean', '--output', str(output)], check=True, timeout=120)
        changes = {}
        with tarfile.open(fileobj=io.BytesIO(output.read_bytes()), mode='r:gz') as archive:
            seen = set()
            for entry in archive:
                if not entry.isfile() or entry.name in seen:
                    raise RuntimeError('Invalid generated native display archive')
                seen.add(entry.name)
                if entry.name not in expected:
                    continue
                if entry.size > 4 * 1024 * 1024:
                    raise RuntimeError('Oversized native display firmware resource')
                data = archive.extractfile(entry).read()
                if not output_matches(entry.name, data, expected[entry.name][1]):
                    raise RuntimeError('Generated native display identity differs: ' + entry.name)
                changes[entry.name] = data
        if set(changes) != set(expected) - set(PRESERVED):
            raise RuntimeError('Incomplete generated native display component')
        gui = 'gui/ec-eeb001-gui'
        spec = importlib.util.spec_from_file_location('patch_thumbnail', SOURCE / 'patch_thumbnail.py')
        thumbnail = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(thumbnail)
        changes[gui] = thumbnail.apply(changes[gui])
        if sha(changes[gui]) != GUI_SHA256:
            raise RuntimeError('Unexpected native display with thumbnail patch')
        for name, data in changes.items():
            path = target(root, name, missing_ok=expected[name][0] == ABSENT)
            path.write_bytes(data)
            path.chmod(0o755 if name.startswith('gui/') else 0o644)
    audit(root)
