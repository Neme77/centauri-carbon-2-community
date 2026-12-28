"""Only new public assembly wiring; no retained native/Canvas matrix or image build."""
import gzip
import hashlib
import io
import json
from pathlib import Path
import stat
import struct
import sys
import tarfile
import tempfile
import unittest
from unittest.mock import patch

BASE = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(BASE / 'core'))
import assemble_stock2203 as assembly

PANEL_VERSION = '1.2.46'


def sha(data):
    return hashlib.sha256(data).hexdigest()


def profile():
    return dict(schema=1, firmware='4.5', vendor_version='02.02.00.03', panel_version=PANEL_VERSION,
                package_stem='CC2_4_5_FIXTURE', inputs={'native/control': {'sha256': sha(b'control')}},
                rootfs_files={'opt/bin/control': {'input': 'native/control', 'mode': 0o755}},
                generated={}, links={'etc/rc.d/S98cc2-control': '../init.d/cc2-control'},
                expected_delta={'opt/bin/control': [stat.S_IFREG | 0o755, sha(b'control')],
                                'etc/rc.d/S98cc2-control': [stat.S_IFLNK | 0o777, '../init.d/cc2-control'],
                                'opt/usr': [stat.S_IFDIR | 0o755, None]}, removed=[])


class Assembly45Tests(unittest.TestCase):
    def test_compressed_web_matches_each_frozen_source_and_rejects_substitutions(self):
        class Fixture:
            def read(self, key):
                return items[key]

        for variant in ('cc2', 'cc2l'):
            release = assembly.load_profile(variant)
            slot = release['panel']['slot']
            with assembly.combo_source() as source:
                items = {slot[name]: gzip.compress(source.read(name), mtime=0)
                         for name in slot if name.startswith('web/')}
            assembly.verify_web_payload(Fixture(), release)
            for bad in (b'plain text', gzip.compress(b'other contents', mtime=0)):
                with self.subTest(model=variant, data=bad[:4]):
                    items[slot['web/index.html']] = bad
                    with self.assertRaisesRegex(ValueError, 'gzip header|web content'):
                        assembly.verify_web_payload(Fixture(), release)
            del slot['web/index.html']
            with self.assertRaisesRegex(ValueError, 'web file set'):
                assembly.verify_web_payload(Fixture(), release)

    def test_release_lock_and_runtime_templates_are_self_contained(self):
        release = json.loads(assembly.PROFILE.read_bytes())
        assembly.validate_profile(release)
        self.assertEqual(len(release['inputs']), 809)
        self.assertEqual(len(release['expected_delta']), 832)
        for name, expected in release['runtime_sources'].items():
            self.assertEqual(assembly.digest(BASE / name), expected, name)
        self.assertEqual(release['links']['etc/rc.d/S24cc2-exhaust-prepare'], '../init.d/cc2-exhaust-prepare')
        self.assertIn('etc/init.d/cc2-fw45-bootstrap', release['generated'])

    def test_profile_requires_the_pinned_snapshot_and_both_versions(self):
        release = profile()
        self.assertEqual(assembly.snapshot_versions(), (release['firmware'], release['panel_version']))
        with patch.object(assembly, 'COMBO_SOURCE_SHA256', '0' * 64):
            with self.assertRaisesRegex(ValueError, 'Combo source snapshot digest'):
                assembly.validate_profile(release)
        with patch.object(assembly.fw, 'CC2_CONTROL_SOURCE_SHA256', '0' * 64):
            with self.assertRaisesRegex(ValueError, 'snapshot digest'):
                assembly.validate_profile(release)
        with patch.object(assembly, 'snapshot_versions', return_value=('4.5', '1.2.34')):
            with self.assertRaisesRegex(ValueError, 'Unsupported'):
                assembly.validate_profile(release)
        with patch.object(assembly, 'snapshot_versions', return_value=('4.6', PANEL_VERSION)):
            with self.assertRaisesRegex(ValueError, 'Unsupported'):
                assembly.validate_profile(release)

    def test_recipe_covers_every_output_and_rejects_drift(self):
        release = profile()
        self.assertEqual(assembly.verify_recipe(release, {}), release['expected_delta'])
        release['expected_delta']['opt/bin/forgotten'] = [stat.S_IFREG | 0o755, sha(b'missing')]
        with self.assertRaisesRegex(ValueError, 'recipe'):
            assembly.verify_recipe(release, {})

    def test_profile_rejects_other_base_and_destination_collisions(self):
        release = profile()
        release['firmware'] = '4.4'
        with self.assertRaisesRegex(ValueError, 'Unsupported'):
            assembly.validate_profile(release)
        release = profile()
        release['generated']['opt/bin/control'] = {}
        with self.assertRaisesRegex(ValueError, 'Duplicate'):
            assembly.validate_profile(release)

    def test_relative_paths_cannot_escape_or_enter_shared_data(self):
        for name in ('', '.', '..', '../file', '/absolute', 'x/../../file', 'C:/file', r'x\file'):
            with self.subTest(name=name), self.assertRaises(ValueError):
                assembly.relative(name)
        release = profile()
        release['rootfs_files']['opt/usr/settings.json'] = {'input': 'native/control', 'mode': 0o600}
        with self.assertRaisesRegex(ValueError, 'immutable'):
            assembly.validate_profile(release)

    def test_relocated_inputs_use_only_relative_members_and_refuse_corruption(self):
        with tempfile.TemporaryDirectory() as temporary:
            directory = Path(temporary) / 'unrelated-location'
            (directory / 'native').mkdir(parents=True)
            asset = directory / 'native/control'
            asset.write_bytes(b'control')
            inputs = assembly.Inputs(directory, profile())
            self.assertEqual(inputs.read('native/control'), b'control')
            asset.write_bytes(b'changed')
            with self.assertRaisesRegex(ValueError, 'changed'):
                inputs.read('native/control')

    def test_existing_outputs_and_input_overlap_are_refused(self):
        with tempfile.TemporaryDirectory() as temporary:
            directory = Path(temporary)
            inputs = directory / 'inputs'
            inputs.mkdir()
            work, output = directory / 'work', directory / 'firmware.sig'
            assembly.assert_new_outputs(inputs, work, output)
            with self.assertRaisesRegex(ValueError, 'separate'):
                assembly.assert_new_outputs(inputs, inputs / 'work', output)
            with self.assertRaisesRegex(ValueError, 'separate'):
                assembly.assert_new_outputs(inputs, directory / 'other/../inputs/work', output)
            output.write_bytes(b'keep')
            with self.assertRaisesRegex(ValueError, 'exists'):
                assembly.assert_new_outputs(inputs, work, output)
            self.assertEqual(output.read_bytes(), b'keep')

    def test_file_placement_keeps_shared_data_and_uses_bound_component_bytes(self):
        with tempfile.TemporaryDirectory() as temporary:
            directory = Path(temporary)
            source, root = directory / 'inputs', directory / 'image'
            (source / 'native').mkdir(parents=True)
            (source / 'native/control').write_bytes(b'control')
            (root / 'opt/usr').mkdir(parents=True)
            retained = root / 'opt/usr/preferences.json'
            retained.write_bytes(b'keep existing data')
            release = profile()
            release['links'] = {}
            with patch.object(assembly, 'generated_files', return_value={}), \
                    patch.object(assembly, 'isolate_canvas_payload'):
                assembly.apply_components(root, assembly.Inputs(source, release), release)
            self.assertEqual((root / 'opt/bin/control').read_bytes(), b'control')
            self.assertEqual(retained.read_bytes(), b'keep existing data')

    def test_canvas_payload_relocation_requires_two_copies_and_one_source(self):
        release = json.loads(assembly.PROFILE.read_bytes())
        manual = 'opt/inst/cc2-rfid-base-migration/stock44.bin'
        expected = release['required_files'][manual]
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            old, new = root / release['removed'][0], root / manual
            for path in (old, new):
                path.parent.mkdir(parents=True)
                path.write_bytes(bytes(51472))
            with self.assertRaisesRegex(ValueError, 'Both local copies'):
                assembly.isolate_canvas_payload(root, release)
            self.assertTrue(old.exists())
            extra = old.with_name('canvas_gd32_other.bin')
            extra.write_bytes(b'unknown')
            with patch.object(assembly, 'digest', return_value=expected):
                with self.assertRaisesRegex(ValueError, 'additional Canvas'):
                    assembly.isolate_canvas_payload(root, release)
                self.assertTrue(old.exists())
                extra.unlink()
                assembly.isolate_canvas_payload(root, release)
            self.assertFalse(old.exists())
            self.assertEqual(new.read_bytes(), bytes(51472))

    def test_signed_slot_closure_refuses_payload_or_binding_changes(self):
        raw = io.BytesIO()
        with tarfile.open(fileobj=raw, mode='w', format=tarfile.USTAR_FORMAT) as tar:
            entry = tarfile.TarInfo('cc2-control')
            entry.size = 3
            tar.addfile(entry, io.BytesIO(b'app'))
        data = raw.getvalue()
        fields = dict(scope='panel-only', panel_api='1', version=PANEL_VERSION, firmware='4.5',
                      printer='a' * 64, daemon='b' * 64, size=str(len(data)),
                      sha512=hashlib.sha512(data).hexdigest())
        manifest = ''.join(key + '=' + value + '\n' for key, value in fields.items()).encode()
        sealed = b'CC2ABI1\n' + struct.pack('>IQ', len(manifest), len(data)) + b'0' * 64 + manifest + data
        release = dict(panel={'slot': {'.release.cc2abi': 'sealed', 'cc2-control': 'app'}},
                       panel_version=PANEL_VERSION, firmware='4.5', printer_sha256='a' * 64, daemon_sha256='b' * 64)
        class FixtureInputs:
            blobs = {'sealed': sealed, 'app': b'app'}
            def read(self, key):
                return self.blobs[key]
        fixture = FixtureInputs()
        self.assertEqual(assembly.validate_slot(fixture, release)[0], sealed[:20] + manifest)
        fixture.blobs = {**fixture.blobs, 'app': b'changed'}
        with self.assertRaisesRegex(ValueError, 'member differs'):
            assembly.validate_slot(fixture, release)
        release['printer_sha256'] = 'c' * 64
        with self.assertRaisesRegex(ValueError, 'native binding'):
            assembly.validate_slot(FixtureInputs(), release)

    def test_public_cli_selects_explicit_assembly_and_read_only_verification(self):
        with patch.object(assembly, 'verify_inputs') as verify, patch.object(assembly, 'assemble') as build:
            build.return_value = {'status': 'fixture'}
            assembly.main(['--inputs', '/external-inputs', '--verify-inputs'])
            verify.assert_called_once()
            build.assert_not_called()
            assembly.main(['--inputs', '/external-inputs', '--work', '/new-work', '--output', '/new.sig',
                           '--private-key', '/outside/key.pem', '--aes-key', '/outside/aes.bin',
                           '--signing-mode', 'stock'])
            self.assertEqual(build.call_args.args[5], 'stock')
            self.assertEqual(build.call_args.args[6]['vendor_version'], '02.02.00.03')

    def test_packer_is_called_only_after_the_complete_tree_audit(self):
        with tempfile.TemporaryDirectory() as temporary:
            directory = Path(temporary)
            source = directory / 'inputs'
            source.mkdir()
            aes, private = directory / 'aes', directory / 'key'
            aes.write_bytes(b'0' * 32)
            private.write_bytes(b'fixture')
            release = profile()
            release.update(stock_rootfs='rootfs', stock_swu='swu', tools={'unsquashfs': 'un', 'mksquashfs': 'mk'})
            events = []
            class FixtureInputs:
                def path(self, key):
                    return source / key
                def read(self, key):
                    return b'qualified tool fixture'
            def pack(*args, **kwargs):
                events.append('pack')
                self.assertEqual(events, ['audit', 'pack'])
                self.assertEqual(kwargs['profile'].vendor_version, '02.02.00.03')
                self.assertEqual(kwargs['signing_mode'], 'community')
                self.assertEqual(args[7].parent, directory / 'work')
                self.assertEqual(args[8].parent, directory / 'work')
                args[3].write_bytes(b'verified fixture package')
            with patch.object(assembly, 'require_linux_root'), patch.object(assembly, 'verify_inputs', return_value=FixtureInputs()), \
                 patch.object(assembly, 'verify_panel_signature'), patch.object(assembly.shutil, 'which', return_value='host'), \
                 patch.dict(assembly.fw.EXPECTED, {'aes_key': sha(b'0' * 32)}), \
                 patch.object(assembly.fw, 'signing_public', return_value=private), \
                 patch.object(assembly.fw, 'public_der', return_value=b'public'), \
                 patch.object(assembly.subprocess, 'run'), patch.object(assembly.package, 'inventory', return_value={}), \
                 patch.object(assembly, 'apply_components'), \
                 patch.object(assembly, 'audit_tree', side_effect=lambda *args: events.append('audit') or {}), \
                 patch.object(assembly.package, 'package_firmware', side_effect=pack):
                release['inputs']['swu'] = {'sha256': 'c' * 64}
                result = assembly.assemble(source, directory / 'work', directory / 'new.sig', private, aes,
                                           'community', release)
                self.assertFalse(result['printer_accessed'])
                self.assertFalse(result['old_test_matrices_repeated'])


if __name__ == '__main__':
    unittest.main()
