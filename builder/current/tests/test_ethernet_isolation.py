"""Run the firmware Ethernet qualifier with a private procfs and inert services."""
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile
import unittest

BASE = Path(__file__).resolve().parents[1]
SCRIPT = BASE / 'components/connections/runtime/activate.sh'
NET = 'opt/inst/cc2-connections/'
ROM = 'opt/inst/cc2-rfid-base-migration/'
FILTER = './rom/' + ROM + 'isolate.so'
ACTIVE = './rom/' + ROM + 'libcc2-rfid-418.so'
LEGACY = './opt/usr/cc2-rfid/libcc2-rfid.so'
CAVITY = './opt/inst/cc2-printer-extensions13/libcc2-cavity-floor-r1.so'
REACTOR = './opt/usr/cc2-reactor-runtime-v2/libcc2-reactor-v2.so'
RECOVERY = './opt/inst/cc2-camera-recovery13/libcc2-camera-recovery-r2.so'
SHIM = './opt/usr/cc2-network-manager/libcc2-network-compat-r1.so'
SHELL = [os.environ['CC2_TEST_BUSYBOX'], 'sh'] if 'CC2_TEST_BUSYBOX' in os.environ else ['/bin/sh']


def sha(data):
    return hashlib.sha256(data).hexdigest()


class EthernetIsolation(unittest.TestCase):
    def test_pins(self):
        launcher = (BASE / 'components/printer/runtime/extensions413.sh').read_bytes()
        for model in ('stock2203', 'stock2203_cc2l'):
            profile = json.loads((BASE / 'profiles' / (model + '.json')).read_bytes())

            def pin(name):
                key = profile['rootfs_files'][name]['input']
                value = profile['inputs'][key]['sha256']
                self.assertEqual(value, profile['expected_delta'][name][1])
                return value

            self.assertEqual(sha(SCRIPT.read_bytes()), pin(NET + 'activate.sh'))
            self.assertEqual(sha(launcher), pin(ROM + 'extensions413.sh'))
            for module in ('isolate.so', 'libcc2-rfid-418.so'):
                for source in (launcher, SCRIPT.read_bytes()):
                    self.assertIn(pin(ROM + module).encode(), source)
                    self.assertIn(('/rom/' + ROM + module).encode(), source)

    def exercise(self, case, route='passive', action='ready'):
        with tempfile.TemporaryDirectory() as name:
            root = Path(name)

            def write(path, data):
                f = root / path
                f.parent.mkdir(parents=True, exist_ok=True)
                f.write_bytes(data if isinstance(data, bytes) else data.encode())

            script = SCRIPT.read_text(encoding='ascii')
            self.assertNotRegex(script, r'\b(sleep|killall|insmod|rmmod|timeout|udhcpc|wget|curl)\b')
            script = re.sub(r'/(?:opt|rom|proc|tmp)/', lambda m: '.' + m[0], script)
            # Fake PIDs, link targets and status only. Keep qualifier and hashing intact.
            script = script.replace('export PATH', '''export PATH
pidof(){ case "$1" in ai_camera) echo 10;; elegoo_printer) echo 20;; *) return 1;; esac; }
readlink(){ case "$1" in
  ./proc/10/exe) echo ./opt/bin/ai_camera;;
  ./proc/20/exe) echo ./opt/usr/cc2-reactor-runtime-v2/elegoo_printer;;
  ./proc/10/cwd|./proc/20/cwd) echo /;;
  *) return 1;;
esac; }''')
            script = script.replace('./opt/inst/cc2-control/cc2-control --installer-native-idle',
                                    'sh ./idle --installer-native-idle')
            write('idle', 'test "$1" = --installer-native-idle\n')
            write('opt/usr/cc2-network-manager/profile.sh',
                  'exit 1\n' if case == 'profile' else 'test "$1" = ethernet\n')
            # Pin the complete digests of the installed files for both models.
            # Use synthetic bytes only in this private copy of the script.
            binaries = {
                './proc/10/exe': 'opt/bin/ai_camera',
                './proc/20/exe': 'opt/bin/elegoo_printer',
                CAVITY: 'opt/inst/cc2-printer-extensions13/libcc2-cavity-floor-r1.so',
                SHIM: NET + 'libcc2-network-compat-r1.so',
                FILTER: ROM + 'isolate.so',
                LEGACY: ROM + 'payload/libcc2-rfid.so',
                ACTIVE: ROM + 'libcc2-rfid-418.so',
            }
            profiles = [json.loads((BASE / 'profiles' / name).read_bytes())
                        for name in ('stock2203.json', 'stock2203_cc2l.json')]
            for path, target in binaries.items():
                data = ('fixture:' + path).encode()
                digests = []
                for profile in profiles:
                    key = profile['rootfs_files'][target]['input']
                    bound = profile['inputs'][key]['sha256']
                    self.assertRegex(bound, r'^[0-9a-f]{64}$')
                    self.assertEqual(bound, profile['expected_delta'][target][1], target)
                    digests.append(bound)
                self.assertEqual(digests[0], digests[1], target)
                self.assertEqual(script.count(digests[0]), 1, target)
                script = script.replace(digests[0], sha(data))
                if case == 'missing' and path == FILTER:
                    continue
                broken = {'hash': FILTER, 'broken-shim': SHIM, 'broken-printer': './proc/20/exe',
                          'bad-active': ACTIVE, 'bad-legacy': LEGACY, 'broken-legacy': LEGACY}
                write(path, b'changed' if broken.get(case) == path else data)
            write('check.sh', script)
            if case not in ('no-marker', 'missing-active-marker') and route != 'stock':
                write('opt/usr/cc2-rfid/enabled', 'invalid\n' if case in ('damaged', 'bad-marker')
                      else 'CC2-RFID-NATIVE-R2\n')
            if case == 'stale-hold':
                (root / 'tmp/cc2-r413-isolated').mkdir(parents=True)
            if case == 'pending':
                write('opt/usr/cc2-rfid/lifecycle.next', 'retain')
            if case == 'foreign-folder':
                (root / LEGACY).unlink()
                (root / 'opt/usr/cc2-rfid/enabled').unlink()
                (root / 'opt/usr/cc2-rfid').rmdir()
                write('opt/usr/cc2-rfid', 'retain')
            decoder = {'stock': [], 'active': [ACTIVE], 'passive': [FILTER]}[route]
            env = [SHIM, REACTOR, CAVITY] + decoder
            preloads = ':'.join(env)
            if case == 'extra':
                preloads += ':./unknown.so'
            if case == 'swapped':
                preloads = ':'.join([SHIM, CAVITY, REACTOR] + decoder)
            write('proc/20/environ', 'LD_PRELOAD=' + preloads + '\0CC2_REACTOR_RUNTIME_V2=1\0')
            write('proc/10/environ', 'LD_PRELOAD=' + SHIM + ':' + RECOVERY + '\0CC2_CAMERA_RECOVERY_TRIAL=1\0')
            write('proc/20/cmdline', './opt/usr/cc2-reactor-runtime-v2/elegoo_printer\0'
                  './opt/inst/printer_dsp.cfg\0-s\0./opt/usr/cfg/autosave.cfg\0-a\0./tmp/elegoo_uds\0')

            def mapping(file, perms='r-xp', inode=20):
                return f'40000000-40002000 {perms} 00000000 00:01 {inode}    {file}\n'

            maps = ''.join(mapping(f) for f in env)
            if case in ('unmapped', 'stale-hold'):
                maps = maps.replace(mapping(FILTER), '')
            if case == 'no-cavity':
                maps = maps.replace(mapping(CAVITY), '')
            if case == 'alias':
                maps = maps.replace(FILTER, FILTER + '.old')
            if case == 'deleted':
                maps = maps.replace(FILTER, FILTER + ' (deleted)')
            if case == 'no-code':
                maps = maps.replace(mapping(FILTER), mapping(FILTER, 'r--p'))
            if case in ('mixed', 'mixed-legacy'):
                maps += mapping(ACTIVE if case == 'mixed' else LEGACY)
            if case in ('split', 'different-file'):
                maps += mapping(FILTER, 'rw-p', 21 if case == 'different-file' else 20)
            write('proc/20/maps', maps)
            write('proc/10/maps', mapping(SHIM) + mapping(RECOVERY))
            for pid, role in [(10, 'camera'), (20, 'printer')]:
                if role != 'printer' or case != 'not-patched':
                    write(f'tmp/cc2-network-compat-r1.{role}.status', f'pid={pid} role={role} patched=1\n')

            def snapshot():
                return {f.relative_to(root): sha(f.read_bytes()) for f in root.rglob('*') if f.is_file()}

            before = snapshot()
            run = subprocess.run([*SHELL, 'check.sh', action], cwd=root,
                                 capture_output=True, timeout=8, text=True)
            self.assertEqual(before, snapshot())
            return run.returncode, run.stdout.strip(), run.stderr.strip()

    @unittest.skipIf(os.name == 'nt' and len(SHELL) == 1, 'set CC2_TEST_BUSYBOX for Windows')
    def test_isolation_and_route_integrity(self):
        for case in ('damaged', 'broken-legacy', 'no-marker', 'pending', 'foreign-folder', 'split'):
            with self.subTest(case=case):
                self.assertEqual(self.exercise(case), (0, '', ''))
        self.assertEqual(self.exercise('damaged', action='start'), (0, 'activation:already_ready', ''))
        for route in ('active', 'stock'):
            self.assertEqual(self.exercise('ordinary', route), (0, '', ''))
        for case, reason in {
            'missing': 'rfid_filter', 'hash': 'rfid_filter_hash', 'profile': 'platform_profile',
            'broken-printer': 'running_printer_profile', 'broken-shim': 'mapped_network_library',
            'not-patched': 'runtime_not_confirmed', 'swapped': 'printer_preload', 'extra': 'printer_preload',
            'bad-active': 'rfid_rom_hash', 'bad-legacy': 'rfid_library', 'bad-marker': 'rfid_marker',
            'missing-active-marker': 'printer_preload',
            **dict.fromkeys(('unmapped', 'stale-hold', 'no-cavity', 'alias', 'deleted', 'no-code',
                             'mixed', 'mixed-legacy', 'different-file'), 'printer_mappings')
        }.items():
            with self.subTest(case=case):
                route = 'active' if case.startswith('bad-') or case == 'missing-active-marker' else 'passive'
                code, msg, _ = self.exercise(case, route)
                self.assertEqual((code, msg), (1, 'activation:' + reason))


if __name__ == '__main__':
    unittest.main()
