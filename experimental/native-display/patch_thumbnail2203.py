"""Bind beanbo's thumbnail implementation to the exact 02.02.00.03 GUI.

Original implementation: beanbo, commit
883f96bd978d74dcb3a11a89ecc20262de57d5a2 (PR #411).
The parser and geometry implementation stay in thumbnail.c.
"""
import hashlib
import importlib.util
import json
from pathlib import Path
import struct

HERE = Path(__file__).resolve().parent
INPUTS_SHA256 = 'c47bf434642c8cd8ec276c11b36239853df881f4ab22ff061b62d5647ae16ad7'


def sha(raw):
    return hashlib.sha256(raw).hexdigest()


def load_patch():
    contents = (HERE / 'thumbnail2203-inputs.json').read_bytes()
    if sha(contents) != INPUTS_SHA256:
        raise ValueError('Changed new-base thumbnail binding data')
    inputs = json.loads(contents)
    if sha((HERE / 'thumbnail.c').read_bytes()) != inputs['source_sha256']:
        raise ValueError('Changed retained thumbnail implementation')
    spec = importlib.util.spec_from_file_location('thumbnail2203_engine', HERE / 'patch_thumbnail.py')
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    module.INPUT_SHA256 = inputs['input_sha256']
    module.RX, module.RW = tuple(inputs['RX']), tuple(inputs['RW'])
    module.PAYLOAD_ADDR = module.RX[2] + module.RX[4]
    module.IMPORTS = inputs['imports']
    module.HOOKS = {row['va']: (row['before'], row['opcode'], row['replacement']) for row in inputs['hooks']}
    return module


def insert(raw, payload, entries):
    module = load_patch()
    result = module.insert(raw, payload, entries)
    allowed = [(module.RX_HEADER + 16, 8), (module.RX[4], len(payload))]
    allowed += [(address - module.RX[2], 4) for address in module.HOOKS]
    if len(result) != len(raw):
        raise ValueError('Unexpected new-base ELF file size change')
    for offset, (before, after) in enumerate(zip(raw, result)):
        if before != after and not any(start <= offset < start + count for start, count in allowed):
            raise ValueError('Unexpected change outside thumbnail hooks and RX payload')
    return result


def build_plan(raw, cross):
    module = load_patch()
    plan = module.build_plan(raw, cross)
    result = insert(raw, bytes.fromhex(plan['payload']), plan['entries'])
    if sha(result) != plan['output_sha256']:
        raise ValueError('Thumbnail build and checked insertion disagree')
    plan.update(input_sha256=module.INPUT_SHA256, native_version='02.02.00.03',
                upstream_author='beanbo', upstream_commit='883f96bd978d74dcb3a11a89ecc20262de57d5a2',
                binding_sha256=INPUTS_SHA256)
    return plan


def apply(raw, plan):
    module = load_patch()
    if (plan['input_sha256'] != module.INPUT_SHA256
            or plan['binding_sha256'] != INPUTS_SHA256
            or plan['source_sha256'] != sha((HERE / 'thumbnail.c').read_bytes())):
        raise ValueError('Unexpected new-base thumbnail plan inputs')
    result = insert(raw, bytes.fromhex(plan['payload']), plan['entries'])
    if sha(result) != plan['output_sha256']:
        raise ValueError('Unexpected new-base thumbnail output')
    return result


if __name__ == '__main__':
    import argparse
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('gui', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--cross', default='arm-linux-gnueabihf-')
    parser.add_argument('--build-plan', action='store_true')
    parser.add_argument('--plan', type=Path)
    args = parser.parse_args()
    raw = args.gui.read_bytes()
    if args.build_plan:
        output = (json.dumps(build_plan(raw, args.cross), indent=2) + '\n').encode('ascii')
    else:
        if args.plan is None:
            parser.error('--plan is required when applying a compiled plan')
        output = apply(raw, json.loads(args.plan.read_bytes()))
    with args.output.open('xb') as handle:
        handle.write(output)
    print('VERIFIED NEW-BASE THUMBNAIL', sha(output))
