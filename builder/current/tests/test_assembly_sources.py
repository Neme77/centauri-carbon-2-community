"""Cross-check the source counterparts of prepared inputs without a key or toolchain."""
import hashlib
import json
from pathlib import Path
import re
import sys
import unittest

BASE = Path(__file__).resolve().parents[1]
ROOT = BASE.parents[1]
sys.path.insert(0, str(BASE))
import qualified_sources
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
        self.assertIn((gui, library), pairs)
        self.assertEqual(len(set(pairs)), 2)
        launcher = (BASE / 'components/printer/runtime/migrating-printer.init').read_text('utf-8')
        self.assertIn(gui, launcher)
        self.assertIn(library, launcher)
        for other_gui, other_library in pairs:
            if other_gui != gui:
                self.assertNotIn(other_gui, launcher)
                self.assertNotIn(other_library, launcher)

    def test_frozen_sources_keep_exact_component_bytes(self):
        self.assertEqual(len(qualified_sources.SHA256), 13)
        for name in qualified_sources.SHA256:
            with self.subTest(source=name):
                self.assertEqual(qualified_sources.source_bytes(name).replace(b'\n', b'\r\n'),
                                 (ROOT / name).read_bytes())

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
