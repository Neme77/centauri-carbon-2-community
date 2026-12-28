"""Cross-check the source counterparts of prepared inputs without a key or toolchain."""
import hashlib
import zipfile
import json
from pathlib import Path
import re
import sys
import unittest

BASE = Path(__file__).resolve().parents[1]
ROOT = BASE.parents[1]
sys.path.insert(0, str(BASE))
import qualified_sources
sys.path.insert(0, str(BASE / "core"))
import assemble_stock2203 as assembly
PROFILE = json.loads((BASE / 'profiles/stock2203.json').read_bytes())


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def installed(path):
    key = PROFILE['rootfs_files'][path]['input']
    return PROFILE['inputs'][key]['sha256']


class AssemblySources(unittest.TestCase):
    def test_public_launchers_match_the_selected_image(self):
        mirrors = {
            'printer/runtime/migrating-printer.init': 'etc/init.d/cc2-migrating-printer',
            'printer/runtime/ota-handoff.sh': 'opt/inst/cc2-ota-handoff/launch.sh',
            'printer/runtime/extensions-launch.sh': 'opt/inst/cc2-printer-extensions13/launch.sh',
            'connections/runtime/network-manager.init': 'etc/init.d/cc2-network-manager',
        }
        for name in ('profile.sh', 'native-preload.sh', 'install.sh', 'activate.sh'):
            mirrors['connections/runtime/' + name] = 'opt/inst/cc2-connections/' + name
        for source, target in mirrors.items():
            with self.subTest(target=target):
                self.assertEqual(digest(BASE / 'components' / source), installed(target))
        self.assertEqual(PROFILE['links']['etc/rc.d/S95printer'], '../init.d/cc2-migrating-printer')
        self.assertEqual(PROFILE['links']['etc/rc.d/S23cc2-network-manager'], '../init.d/cc2-network-manager')
        self.assertEqual(PROFILE['rootfs_files']['etc/init.d/cc2-migrating-printer']['mode'], 0o755)

    def test_first_boot_target_matches_the_migration_payload(self):
        migration = PROFILE['migration']
        self.assertEqual(migration['automatic_scope'], 'active_444_first_boot_only')
        self.assertIs(migration['source_preparation_required_for_active_RFID'], False)
        base = 'opt/inst/cc2-rfid-base-migration/'
        for name, role in (('auto444', 'automatic_worker'), ('migrate', 'worker')):
            self.assertEqual(PROFILE['rootfs_files'][base + name]['input'], migration[role])
        target = installed(base + 'payload/recovery-profile')
        self.assertEqual(target, migration['target_profile_sha256'])
        self.assertEqual(installed(base + 'target-profile.sha256'),
                         hashlib.sha256((target + '\n').encode()).hexdigest())
        header = BASE / 'components/printer/include/base45_target.h'
        expected = {
            'BM_TARGET_PROFILE': target,
            'BM_TARGET_TRANSFER': installed(base + 'payload/transfer-worker'),
            'BM_TARGET_GUARD': installed(base + 'payload/libcc2-rfid.so'),
            'BM_TARGET_NATIVE': installed('opt/bin/elegoo_printer'),
            'BM_TARGET_PIN_SHA': installed(base + 'target-profile.sha256'),
        }
        self.assertEqual(header.read_bytes(), ''.join(
            f'#define {k} "{value}"\n' for k, value in expected.items()).encode())

    def test_classic_manual_canvas_publication(self):
        base = 'opt/inst/cc2-rfid-base-migration/'
        self.assertEqual(len(PROFILE['required_files']), 25)
        for key, expected in PROFILE['required_files'].items():
            if key in PROFILE['expected_delta']:
                self.assertEqual(PROFILE['expected_delta'][key][1], expected, key)
        for name in ('extensions413.sh', 'reactor413.sh'):
            source = BASE / 'components/printer/runtime' / name
            self.assertEqual(digest(source), installed(base + name))
        selector = (BASE / 'components/printer/runtime/extensions413.sh').read_text('utf-8')
        active = base + 'libcc2-rfid-418.so'
        path = '/rom/' + active
        module = installed(active)
        self.assertEqual(PROFILE['required_files'][active], module)
        self.assertNotEqual(module, installed(base + 'payload/libcc2-rfid.so'))
        self.assertIn('matches ' + path + ' ' + module, selector)
        self.assertIn('preloads=$baseline:' + path, selector)
        self.assertNotIn('preloads=$baseline:/opt/usr/cc2-rfid/', selector)
        self.assertIn(path.encode(), qualified_sources.manual_canvas_stage())
        ethernet = (BASE / 'components/connections/runtime/activate.sh').read_text('utf-8')
        self.assertIn('RFID=' + path, ethernet)
        self.assertIn(module, ethernet)
        self.assertIn(installed(base + 'isolate.so'), selector)
        self.assertIn(installed(base + 'enabled'), selector)
        self.assertIn('--boot-policy', selector)
        self.assertNotIn('manual-worker', selector)
        self.assertNotIn('stock44.bin', selector)
        self.assertEqual(PROFILE['removed'], [
            'opt/inst/ota/canvas_gd32-20251029_184624-00.00.00.44-app.bin'])
        self.assertEqual(installed(base + 'stock44.bin'),
                         'f1267ee3219dcad73efffa8dc38e30ff0f17c02c0a1674cbead48a99bdff3228')
        header = qualified_sources.manual_canvas_flow()
        self.assertEqual(header.count(('/rom/' + base + 'manual-worker').encode()), 3)
        self.assertNotIn(b'SC_BASE "/transfer-worker"', header)

    def test_migrated_api_selection_is_complete(self):
        # Both generations are present in inputs. Mixing them broke RFID scans.
        panel = PROFILE['panel']
        self.assertEqual(panel['manager'], 'panel/manager')
        names = ('coordinator', 'capture', 'app-integration.json')
        self.assertEqual(panel['api'], {n: 'migration45/api/' + n for n in names})
        for name in names:
            self.assertNotEqual(PROFILE['inputs'][panel['api'][name]]['sha256'],
                                PROFILE['inputs']['panel/api/' + name]['sha256'])

    def test_native_panel_and_display_identity(self):
        slot = PROFILE['panel']['slot']
        self.assertEqual(PROFILE['inputs'][slot['cc2-control']]['sha256'],
                         installed('opt/inst/cc2-control/cc2-control'))
        self.assertEqual(PROFILE['printer_sha256'], installed('opt/bin/elegoo_printer'))
        self.assertEqual(PROFILE['daemon_sha256'], installed('opt/inst/daemon-000/daemon-000'))
        gui = installed('opt/bin/ec-eeb001-gui')
        library = installed('opt/inst/cc2-native-display/libcc2-native-display.so')
        source = (ROOT / 'cc2-control/src/native_popups.h').read_text('utf-8')
        pairs = re.findall(r'\{\s*"([0-9a-f]{64})",\s*"([0-9a-f]{64})"\s*\}', source)
        candidates = (ROOT / 'cc2-control/src/popup_candidates.h').read_text('utf-8')
        extra = re.findall(r'\{\s*"([0-9a-f]{64})",\s*"([0-9a-f]{64})"\s*\}', candidates)
        self.assertEqual(len(pairs), 2)
        self.assertEqual(len(extra), 8)
        self.assertEqual(extra[1], ('5553e22b6c4d748303c22c7ee9b995c954b30de74926ba249ad13580013fda53', '90719f604d0eb0ff63d30622285d9ea275d150f87df2f9217eed2b164440ed5b'))
        self.assertEqual(extra[2], ('b1358357b9a6a5f4a076145ee660fb20bf5d63f8fbfdd9ec6cc12ed4e07e3afc', 'e0ca5e08a19a111045cb4c190ac86c03e0d75658945411c9df07b2f8293a2223'))
        self.assertEqual(extra[3], ('e5e10a54d112bf7ecd68a00dc587c5742e15b5cb801929cb509835ba464882ec',
                                    '22092f3cd1f3b84e1aa668d991be058ae79b757bbeba33032706a9fed47bc8db'))
        self.assertEqual(len({x for x, _ in pairs + extra}), 10)
        self.assertEqual(len({y for _, y in pairs + extra}), 10)
        self.assertEqual((gui, library), extra[0])
        launcher = (BASE / 'components/printer/runtime/migrating-printer.init').read_text('utf-8')
        self.assertIn('    ng=' + gui + '\n', launcher)
        self.assertIn('    nl=' + library + '\n', launcher)
        for g, lib in pairs + extra:
            for other_g, other_lib in pairs + extra:
                if g != other_g:
                    self.assertNotIn(g + '.' + other_lib, launcher)
        self.assertIn('.'.join(pairs[0]) + ') return 0 ;;', launcher)
        l_profile = json.loads((BASE / 'profiles/stock2203_cc2l.json').read_bytes())
        self.assertNotIn('opt/bin/ec-eeb001-gui', l_profile['expected_delta'])
        self.assertNotIn('opt/inst/cc2-native-display/libcc2-native-display.so', l_profile['expected_delta'])
        template = 'components/cc2-control/runtime/bootstrap-cc2l.sh.in'
        self.assertEqual(digest(BASE / template), l_profile['runtime_sources'][template])
        self.assertNotIn(template, PROFILE['runtime_sources'])

    def test_frozen_sources_keep_exact_component_bytes(self):
        self.assertEqual(len(qualified_sources.SHA256), 13)
        for name in qualified_sources.SHA256:
            with self.subTest(source=name):
                self.assertEqual(qualified_sources.source_bytes(name).replace(b'\n', b'\r\n'),
                                 qualified_sources.source_path(name).read_bytes())

    def test_connections_build_keeps_the_qualified_http_input(self):
        name = 'cc2-control/src/connections_http.h'
        expected = BASE / 'components/connections/qualified/connections_http.h'
        self.assertEqual(qualified_sources.source_path(name), expected)
        self.assertNotEqual(expected.read_bytes(), (ROOT / name).read_bytes())
        self.assertEqual(digest(expected), '2bb4a4a577dc7d640f13f0ad25f53db22e79fd93da0335e23c662f3b4bfacf28')

    def test_shared_control_and_distinct_signed_slots(self):
        large = json.loads((BASE / 'profiles/stock2203_cc2l.json').read_bytes())

        def slot(profile, name):
            key = profile['panel']['slot'][name]
            return profile['inputs'][key]['sha256']

        self.assertEqual(PROFILE['panel_version'], large['panel_version'])
        self.assertNotEqual(PROFILE['daemon_sha256'], large['daemon_sha256'])
        self.assertNotEqual(slot(PROFILE, '.release.cc2abi'), slot(large, '.release.cc2abi'))
        self.assertEqual(slot(PROFILE, 'cc2-control'), slot(large, 'cc2-control'))
        web = ROOT / 'cc2-control/web'
        names = {path.relative_to(web.parent).as_posix() for path in web.rglob('*') if path.is_file()}
        self.assertIn('web/index.html', names)
        with assembly.combo_source() as combo:
            frozen = {name: hashlib.sha256(combo.read(name)).hexdigest()
                      for name in combo.namelist() if name.startswith('web/') and not name.endswith('/')}
        self.assertEqual(set(frozen), names)
        receipts = json.loads((BASE / 'tests/fixtures/combo-web.json').read_bytes())
        self.assertEqual({name: row['plain'] for name, row in receipts.items()}, frozen)
        with zipfile.ZipFile(BASE / 'components/cc2-control/source/source.zip') as current:
            for name in names:
                self.assertEqual(hashlib.sha256(current.read(name)).hexdigest(), digest(web.parent / name), name)
        for profile in (PROFILE, large):
            self.assertEqual({name for name in profile['panel']['slot'] if name.startswith('web/')}, names)
            with self.subTest(model=profile.get('variant', 'cc2')):
                for name in names:
                    self.assertEqual(slot(profile, name), receipts[name]['gzip'], name)
                key = profile['rootfs_files']['opt/inst/cc2-control/cc2-control']['input']
                self.assertEqual(profile['inputs'][key]['sha256'], slot(profile, 'cc2-control'))

    def test_connections_sources_match_the_embedded_copy(self):
        prefix = 'opt/inst/cc2-connections/'
        for name in ('manager.c', 'boot.h', 'bootstrap.h', 'static_wifi.h', 'static_links.h',
                     'wifi_first.h', 'cli.h', 'native-lease.sh'):
            with self.subTest(name=name):
                path = 'experimental/network-connections/' + name
                data = (qualified_sources.source_bytes(path) if path in qualified_sources.SHA256
                        else (ROOT / path).read_bytes())
                self.assertEqual(hashlib.sha256(data).hexdigest(), installed(prefix + 'source/connections/' + name))
        self.assertEqual(installed(prefix + 'init.sh'), installed('etc/init.d/cc2-network-manager'))
        for name in ('init.sh', 'native-preload.sh'):
            source = 'network-manager.init' if name == 'init.sh' else name
            launcher = (BASE / 'components/connections/runtime' / source).read_text('utf-8')
            self.assertIn(installed(prefix + 'control'), launcher)
        # The installed hook delegates to the immutable vendor copy.
        template = (ROOT / 'experimental/network-connections/native-lease.sh').read_bytes()
        delegate = b'"$ROOT/native-set_lan.sh"'
        self.assertEqual(template.count(delegate), 1)
        rendered = template.replace(delegate, b'/opt/inst/cc2-connections/native-set_lan.sh')
        self.assertEqual(rendered.count(b'--native-wifi-lease'), 1)
        for path in (prefix + 'native-lease.sh', 'usr/share/udhcpc/set_lan.sh'):
            self.assertEqual(hashlib.sha256(rendered).hexdigest(), installed(path))
        pin = (ROOT / 'cc2-control/src/connections/pin.h').read_text('utf-8')
        self.assertIn('#define CC2_CONNECTIONS_HANDOFF45_HELPER_SHA "' +
                      installed(prefix + 'control') + '"', pin)


if __name__ == '__main__':
    unittest.main()
