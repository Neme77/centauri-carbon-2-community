#!/usr/bin/env python3
"""Check or reproduce the reviewed 4.5 Stable Edition ELEL container from its two signed members."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import struct
import sys
import tempfile
from typing import NamedTuple

sys.path.insert(0, str(Path(__file__).resolve().parent / 'core'))
import firmware_builder as fw
from assemble_stock2203 import no_links


class Member(NamedTuple):
    variant: str
    embedded_name: str
    size: int
    sha256: str


# Pins cover the entire signed files, including all ELEG headers and signatures.
MEMBERS = (
    Member('cc2', 'CC2_4_5_Stable_Edition_Rev2_SSH_Control_1_2_47.zip', 111858732,
           '5376141bec23163bdd27f8cc259e5dd80f16bba41366ea121a224f3d62ed33af'),
    Member('cc2l', 'cc2l_4_5_Stable_Edition_Rev2_SSH_Control_1_2_47.zip', 129198148,
           'e778b469bd89200f241dcc40f7ab00e7e1577d5824aebcd5979a31407d9ef96f'),
)
OUTPUT_NAME = 'cc2_02.02.00.03_Community_4_5_Stable_Edition_Rev2_1_2_47.combo.zip.sig'
COMBO_SHA256 = '04296720d6a2de16816f608b3443bdfa6c3e7281d56dd7cf95752a5db41d5f10'
HEADER = struct.Struct('<4sBB32s12sBII5x')


def header():
    return HEADER.pack(b'ELEL', 1, 0, b'Centauri Carbon 2', b'02.02.00.03', 2,
                       MEMBERS[0].size, MEMBERS[1].size)


def regular(path, size):
    path = no_links(path)
    if not path.is_file() or path.stat().st_size != size:
        raise ValueError(f'Expected a regular file of {size} bytes for {path.name}')
    return path


def consume(source, member, accept):
    """Stream exactly one member and validate its variant, framing and complete digest."""
    width = fw.eleg_header_size(member.variant)
    raw = source.read(width)
    hdr = fw.decode_eleg_header(raw, member.variant)
    remaining = member.size - width
    if (hdr[:8] != b'ELEG\x04\x01\x02\x00' or remaining <= 0
            or hdr[fw.OFF_FILENAME:fw.OFF_CRYPT_START] != member.embedded_name.encode('ascii').ljust(128, b'\0')
            or any(struct.unpack_from('<Q', hdr, off)[0] != remaining
                   for off in (fw.OFF_DATA_SIZE, fw.OFF_PAYLOAD_SIZE))):
        raise ValueError('Wrong ELEG member for ' + member.variant)
    digest = hashlib.sha256(raw)
    accept(raw)
    while remaining:
        block = source.read(min(remaining, 1024 * 1024))
        if not block:
            raise ValueError('Truncated ' + member.variant)
        digest.update(block)
        accept(block)
        remaining -= len(block)
    if digest.hexdigest() != member.sha256:
        raise ValueError('Signed member differs from the reviewed ' + member.variant)


def verify(path):
    size = HEADER.size + sum(m.size for m in MEMBERS)
    with regular(path, size).open('rb') as source:
        raw = source.read(HEADER.size)
        if raw != header():
            raise ValueError('Wrong ELEL header, order or lengths')
        digest = hashlib.sha256(raw)
        for member in MEMBERS:
            consume(source, member, digest.update)
        if source.read(1) or digest.hexdigest() != COMBO_SHA256:
            raise ValueError('Combo differs from the reviewed container')
    return dict(status='REVIEWED_COMBO_MATCH', bytes=size, sha256=digest.hexdigest(),
                members=[m._asdict() for m in MEMBERS], outer_signature=False)


def assemble(classic, cc2l, output_dir):
    directory = no_links(output_dir)
    target = directory / OUTPUT_NAME
    if not directory.is_dir() or target.exists() or target.is_symlink():
        raise ValueError('Choose an existing directory without a previous Combo')
    paths = [regular(path, member.size) for path, member in zip((classic, cc2l), MEMBERS)]
    # Publish only after readback. Windows rename and POSIX link refuse a racing destination.
    with tempfile.TemporaryDirectory(dir=directory, prefix='.cc2-combo-') as scratch:
        partial = Path(scratch) / 'pending'
        with partial.open('xb') as out:
            out.write(header())
            for path, member in zip(paths, MEMBERS):
                with path.open('rb') as source:
                    consume(source, member, out.write)
                    if source.read(1):
                        raise ValueError('Unexpected trailing member data')
            out.flush()
            os.fsync(out.fileno())
        result = verify(partial)
        if os.name == 'nt':
            os.rename(partial, target)
        else:
            os.link(partial, target)
    return dict(result, output=target.name)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--verify', type=Path, help='Read an existing Combo without writing output')
    parser.add_argument('--classic', type=Path, help='Reviewed classic CC2 signed package')
    parser.add_argument('--cc2l', type=Path, help='Reviewed CC2L signed package')
    parser.add_argument('--output-dir', type=Path, help='Existing local directory (hard links required on POSIX)')
    args = parser.parse_args(argv)
    paths = (args.classic, args.cc2l, args.output_dir)
    if args.verify and not any(paths):
        result = verify(args.verify)
    elif not args.verify and all(paths):
        result = assemble(*paths)
    else:
        parser.error('Use --verify alone or supply --classic, --cc2l and --output-dir together')
    print(json.dumps(result, indent=2))
    return 0


if __name__ == '__main__':
    try:
        raise SystemExit(main())
    except (OSError, ValueError, RuntimeError) as error:
        print('STOP_COMBO: ' + str(error), file=sys.stderr)
        raise SystemExit(125)
