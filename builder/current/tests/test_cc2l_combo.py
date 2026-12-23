"""New variant boundaries and streamed Combo assembly with small synthetic files."""

import hashlib
from pathlib import Path
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch

BASE = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(BASE))
import assemble_combo as combo
import assemble_stock2203 as assembly
import firmware_builder as fw
import package_firmware as package


def digest(data):
    return hashlib.sha256(data).hexdigest()


class CC2L(unittest.TestCase):
    def test_selected_profiles_and_source_mirrors(self):
        for member in combo.MEMBERS:
            p = assembly.load_profile(member.variant)
            self.assertEqual(p['package_stem'] + '.zip', member.embedded_name)
            self.assertEqual(p['panel_version'], '1.2.37')
            self.assertEqual(p['vendor_version'], '02.02.00.03')
        p = assembly.load_profile('cc2l')
        assembly.validate_profile(p)
        self.assertEqual((len(p['inputs']), len(p['generated']), len(p['expected_delta'])), (235, 28, 267))
        for path in ('opt/bin/ec-eeb001-gui', 'lib/modules/5.4.61/disp.ko', 'opt/inst/daemon-000/daemon-000'):
            self.assertIn(path, p['required_files'])
            self.assertNotIn(path, p['expected_delta'])
        mirrors = BASE / 'components/printer/cc2l'
        for name, installed in [('ota-handoff.sh', 'opt/inst/cc2-ota-handoff/launch.sh'),
                                ('migrating-printer.init', 'etc/init.d/cc2-migrating-printer')]:
            key = p['rootfs_files'][installed]['input']
            self.assertEqual(assembly.digest(mirrors / name), p['inputs'][key]['sha256'])
        binding = (mirrors / 'trusted-base.h').read_text('ascii').splitlines()
        self.assertEqual(binding, [f'#define CC2_UPDATE_{n.upper()}_SHA256 "{p[n + "_sha256"]}"'
                                   for n in ('printer', 'daemon')])

    def test_refuse_substitution_and_display_edits(self):
        classic = assembly.load_profile('cc2')
        for field in ('stock_swu', 'stock_rootfs'):
            p = assembly.load_profile('cc2l')
            p['inputs'][p[field]] = classic['inputs'][classic[field]]
            with self.assertRaisesRegex(ValueError, 'base'):
                assembly.check_cc2l(p)
        p = assembly.load_profile('cc2l')
        p['expected_delta']['opt/inst/images/boot.png'] = [0, None]
        with self.assertRaisesRegex(ValueError, 'display'):
            assembly.check_cc2l(p)
        with patch.object(assembly, 'CC2L_PROFILE', assembly.PROFILE), self.assertRaises(ValueError):
            assembly.load_profile('cc2l')
        with self.assertRaises(ValueError):
            package.check_variant(package.PackageProfile(package.CC2L_SWU, '02.02.00.03', 'CC2'))

    def test_cc2l_keeps_description_and_limits_image_size(self):
        with tempfile.TemporaryDirectory() as tmp:
            desc = Path(tmp) / 'sw-description'
            desc.write_bytes(b'fixture')
            with patch.object(package, 'STOCK_SHA256', digest(b'fixture')), \
                    patch.object(package, 'patch_resources') as patch_resources:
                package.prepare_description(desc, 'cc2l')
                patch_resources.assert_not_called()
            self.assertEqual(desc.read_bytes(), b'fixture')
            with self.assertRaises(RuntimeError):
                package.prepare_description(desc, 'cc2l')
            with patch.object(package, 'CC2L_ROOTFS_LIMIT', 7):
                package.check_capacity(desc, 'cc2l')
                desc.write_bytes(b'fixture+')
                with self.assertRaisesRegex(ValueError, 'capacity'):
                    package.check_capacity(desc, 'cc2l')

    def test_eleg_mapping_for_all_three_envelopes(self):
        for kind in (4, 0x80, 0x83):
            original = b'ELEG' + bytes([kind, 1, 2, 0]) + bytes(range(252)) * 2
            stored = original[:8] + b'\0\0' + original[8:]
            self.assertEqual(fw.encode_eleg_header(original, 'cc2l'), stored)
            self.assertEqual(fw.decode_eleg_header(stored, 'cc2l'), original)
            self.assertEqual(fw.encode_eleg_header(original, 'cc2'), original)
            with self.assertRaises(RuntimeError):
                fw.decode_eleg_header(stored[:8] + b'\1' + stored[9:], 'cc2l')
            with self.assertRaises(RuntimeError):
                fw.decode_eleg_header(stored[:-1], 'cc2l')

    def test_published_geometry(self):
        self.assertEqual(len(combo.header()), 64)
        self.assertEqual(digest(combo.header()), '6802e2b6f046f47015c0fe52d3fc8c8c6f89d410838c29561f5543e9d9002165')
        self.assertEqual(64 + sum(m.size for m in combo.MEMBERS), 238845050)


class Container(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.target = self.root / combo.OUTPUT_NAME
        self.paths = []
        pair, files = [], []
        for variant, width in [('cc2', 512), ('cc2l', 514)]:
            name = variant + '.zip'
            data = bytearray(width)
            data[:8] = b'ELEG\x04\x01\x02\x00'
            data[width-496:width-496+len(name)] = name.encode()
            for off in (width-504, width-336):
                struct.pack_into('<Q', data, off, 520-width)
            data.extend(b'x' * (520-width))  # equal lengths exercise swapped identities
            pair.append(combo.Member(variant, name, len(data), digest(data)))
            path = self.root / variant
            path.write_bytes(data)
            self.paths.append(path)
            files.append(data)
        head = struct.pack('<4sBB32s12sBII5x', b'ELEL', 1, 0, b'Centauri Carbon 2', b'02.02.00.03', 2, 520, 520)
        self.expected = head + files[0] + files[1]
        self.enterContext(patch.object(combo, 'MEMBERS', tuple(pair)))
        self.enterContext(patch.object(combo, 'COMBO_SHA256', digest(self.expected)))

    def test_roundtrip_and_existing_output(self):
        result = combo.assemble(*self.paths, self.root)
        self.assertEqual(self.target.read_bytes(), self.expected)
        self.assertEqual(combo.verify(self.target)['sha256'], result['sha256'])
        self.target.write_bytes(b'keep')
        with self.assertRaises(ValueError):
            combo.assemble(*self.paths, self.root)
        self.assertEqual(self.target.read_bytes(), b'keep')

    def test_swapped_mixed_and_wrong_length_leave_no_output(self):
        with self.assertRaises(ValueError):
            combo.assemble(*reversed(self.paths), self.root)
        data = self.paths[1].read_bytes()
        for bad in (data[:-1] + b'y', data[:-1], data + b'y'):
            self.paths[1].write_bytes(bad)
            with self.assertRaises(ValueError):
                combo.assemble(*self.paths, self.root)
            self.assertEqual(set(self.root.iterdir()), set(self.paths))

    def test_bad_header_mixed_payload_or_trailing_bytes(self):
        good = self.expected
        for bad in (good[:50] + b'\1' + good[51:], good[:-1] + b'z', good + b'x', good[:-1]):
            self.target.write_bytes(bad)
            with self.assertRaises(ValueError):
                combo.verify(self.target)

    def test_failed_readback_never_publishes(self):
        with patch.object(combo, 'COMBO_SHA256', '0' * 64), self.assertRaises(ValueError):
            combo.assemble(*self.paths, self.root)
        self.assertEqual(set(self.root.iterdir()), set(self.paths))


if __name__ == '__main__':
    unittest.main()
