# SPDX-License-Identifier: GPL-3.0-or-later
"""patch.py on an entirely synthetic ARM executable; the vendor program is never used.

The fixture has the same shape as the supported screen program: an executable
segment followed by zero padding, a writable segment with BSS (and a .bss
section), and a small writable segment mapped far above it. Its _start calls the
"Home show" function (returns 7) through a view-table word and exits with the
result. The payload calls the original, adds the word at the start of its own
state (must read 0 and be writable), adds 35, stores the result there and
returns it, so a patched run exits with 42. Runs under qemu-arm when available.
"""
import hashlib
import os
import shutil
import struct
import subprocess
import tempfile
import unittest

import patch

START, HOME, VIEW = 0x10200, 0x10240, 0x10300
RX_FILESZ = 0x1003                    # odd end: the payload must be 8-byte aligned after it
RW_OFF, RW_VA, RW_FILESZ, RW_MEMSZ = 0x3010, 0x23010, 0x10, 0x234
HIGH_OFF, HIGH_VA = 0x4000, 0x01400000
SHOFF = 0x4010


def elf_header(entry, phnum, shoff=0, shnum=0):
    ident = b'\x7fELF\x01\x01\x01' + bytes(9)
    return struct.pack('<16sHHIIIIIHHHHHH', ident, 2, 40, 1, entry, 52, shoff, 0x5000400, 52, 32, phnum, 40, shnum, 0)


def fixture(tail=b''):
    raw = bytearray(SHOFF + 3 * 40)
    headers = [(1, 0, 0x10000, 0x10000, RX_FILESZ, RX_FILESZ, 5, 0x10000),
               (1, RW_OFF, RW_VA, RW_VA, RW_FILESZ, RW_MEMSZ, 6, 0x10000),
               (1, HIGH_OFF, HIGH_VA, HIGH_VA, 0x10, 0x10, 6, 0x10000)]
    raw[0:52] = elf_header(START, len(headers), SHOFF, 3)
    for i, h in enumerate(headers):
        struct.pack_into('<8I', raw, 52 + i * 32, *h)
    # _start: r3 = *view; blx r3; exit(r0)
    struct.pack_into('<5I', raw, START - 0x10000, 0xe59f3010, 0xe5933000, 0xe12fff33, 0xe3a07001, 0xef000000)
    struct.pack_into('<I', raw, START - 0x10000 + 0x18, VIEW)
    struct.pack_into('<2I', raw, HOME - 0x10000, 0xe3a00007, 0xe12fff1e)   # mov r0, #7; bx lr
    struct.pack_into('<I', raw, VIEW - 0x10000, HOME)
    raw[RX_FILESZ:RX_FILESZ + len(tail)] = tail
    # sections: null, .data (PROGBITS), .bss (NOBITS) ending where the writable segment ends
    struct.pack_into('<10I', raw, SHOFF + 40, 0, 1, 3, RW_VA, RW_OFF, RW_FILESZ, 0, 0, 4, 0)
    struct.pack_into('<10I', raw, SHOFF + 80, 0, 8, 3, RW_VA + RW_FILESZ, RW_OFF + RW_FILESZ,
                     RW_MEMSZ - RW_FILESZ, 0, 0, 8, 0)
    return bytes(raw)


def payload(text, bss, bss_size=0x40, data_filesz=0, flags=5):
    bl = 0xeb000000 | (((HOME - (text + 4 + 8)) >> 2) & 0xffffff)
    code = struct.pack('<10I',
                       0xe52de004,                                   # push {lr}
                       bl,                                           # bl home
                       0xe59f1014,                                   # ldr r1, [pc, #20] (state)
                       0xe5912000,                                   # ldr r2, [r1]
                       0xe0800002,                                   # add r0, r0, r2
                       0xe2800023,                                   # add r0, r0, #35
                       0xe5810000,                                   # str r0, [r1]
                       0xe49df004,                                   # pop {pc}
                       0, bss)                                       # pad, literal
    phnum = 2 if bss_size else 1
    raw = bytearray(elf_header(text, phnum)) + struct.pack('<8I', 1, 0x80, text, text, len(code), len(code), flags, 4)
    if bss_size:
        raw += struct.pack('<8I', 1, 0x80 + len(code), bss, bss, data_filesz, bss_size, 6, 4)
    raw += bytes(0x80 - len(raw)) + code + bytes(data_filesz)
    return bytes(raw)


def profile(program):
    return {'input_sha256': hashlib.sha256(program).hexdigest(), 'home_show': HOME, 'view_entry': VIEW}


class PatchTests(unittest.TestCase):
    def setUp(self):
        self.program = fixture()
        self.where = patch.layout(self.program)

    def good_payload(self):
        return payload(self.where['text'], self.where['bss'])

    def test_layout_finds_the_gaps(self):
        self.assertEqual(self.where['text'], 0x11008)                          # aligned after 0x11003
        self.assertEqual(self.where['text_limit'], 0x10000 + RW_OFF)           # before the RW segment's file data
        self.assertEqual(self.where['bss'], RW_VA + RW_MEMSZ + 12)             # 16-byte aligned after the BSS
        self.assertEqual(self.where['bss_limit'], self.where['bss'] + patch.BSS_MAX)

    def test_patch_changes_only_what_it_should(self):
        out = patch.apply(self.program, self.good_payload(), profile(self.program))
        self.assertEqual(len(out), len(self.program))
        headers = [h for _, h in patch.program_headers(out)]
        self.assertEqual(headers[0][4:6], (0x1008 + 40, 0x1008 + 40))
        self.assertEqual(headers[1][4:6], (RW_FILESZ, self.where['bss'] + 0x40 - RW_VA))
        self.assertEqual(headers[2], patch.program_headers(self.program)[2][1])
        bss = patch.section_headers(out)[2][1]
        self.assertEqual(bss[3] + bss[5], self.where['bss'] + 0x40)
        self.assertEqual(out[0x1008:0x1008 + 40], self.good_payload()[0x80:0x80 + 40])
        self.assertEqual(struct.unpack_from('<I', out, VIEW - 0x10000)[0], self.where['text'])
        self.assertEqual(out, patch.apply(self.program, self.good_payload(), profile(self.program)))  # deterministic

    def test_refusals(self):
        w, p = self.where, self.program
        cases = {
            'sha256': (p + b'x', self.good_payload(), profile(p)),
            'linked at': (p, payload(w['text'] + 8, w['bss']), profile(p)),
            'state must be linked': (p, payload(w['text'], w['bss'] + 16), profile(p)),
            'zero-initialised': (p, payload(w['text'], w['bss'], data_filesz=4), profile(p)),
            'one code segment': (p, payload(w['text'], w['bss'], flags=7), profile(p)),
            'Home show': (p, self.good_payload(), dict(profile(p), home_show=HOME + 4)),
            'not zero-filled': (fixture(b'\x01'), self.good_payload(), profile(fixture(b'\x01'))),
        }
        for words, (prog, pay, prof) in cases.items():
            with self.subTest(words), self.assertRaisesRegex(ValueError, words):
                patch.apply(prog, pay, prof)

    def test_linker_script_names_the_layout(self):
        script = patch.linker_script(self.where)
        self.assertIn(f'ORIGIN = {self.where["text"]:#x}', script)
        self.assertIn(f'ORIGIN = {self.where["bss"]:#x}', script)
        self.assertIn('SIZEOF(.data) == 0', script)

    @unittest.skipUnless(shutil.which('qemu-arm'), 'qemu-arm not installed')
    def test_runs_calls_original_and_state_is_zeroed(self):
        out = patch.apply(self.program, self.good_payload(), profile(self.program))
        with tempfile.TemporaryDirectory() as d:
            for name, data, code in (('stock', self.program, 7), ('patched', out, 42)):
                path = os.path.join(d, name)
                with open(path, 'wb') as f:
                    f.write(data)
                os.chmod(path, 0o755)
                self.assertEqual(subprocess.run(['qemu-arm', path]).returncode, code, name)


if __name__ == '__main__':
    unittest.main()
