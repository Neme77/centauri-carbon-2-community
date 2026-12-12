"""Apply the bounded, separately qualified Control presentation delta."""
from pathlib import Path
import hashlib
import json

HERE = Path(__file__).resolve().parent


def sha(data):
    return hashlib.sha256(data).hexdigest()


def apply(data, profile=None):
    if profile is None:
        profile = json.loads((HERE / 'control-details2203.json').read_bytes())
    if sha(data) != profile['input_sha256']:
        raise ValueError('Unsupported Control details GUI input')
    output = bytearray(data)
    end = 0
    for row in profile['changes']:
        start = row['offset']
        before, after = bytes.fromhex(row['before']), bytes.fromhex(row['after'])
        if start < end or len(before) != len(after) or data[start:start + len(before)] != before:
            raise ValueError('Unexpected Control details instruction span')
        output[start:start + len(before)] = after
        end = start + len(before)
    if len(output) != len(data) or sha(output) != profile['output_sha256']:
        raise ValueError('Unexpected Control details GUI output')
    return bytes(output)
