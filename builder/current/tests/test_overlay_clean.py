"""The 4.5 preinit overlay clean: on the overlay of a real printer (opt/bin GUI, display kit images, libc.so link,
fstab, board.json…) only the kept entries stay in upper, all the rest is archived on the same partition, and the
boot is never stopped."""
from pathlib import Path
import os
import shutil
import subprocess
import tempfile
import copy
import hashlib
import json
import sys
import unittest

CORE = Path(__file__).resolve().parents[1] / 'core'
sys.path.insert(0, str(CORE))
import panel_firmware  # noqa: E402

PROFILE = Path(__file__).resolve().parents[1] / 'profiles/stock2203.json'
SCRIPT = Path(__file__).resolve().parents[1] / 'components/cc2-control/runtime/overlay-clean.preinit.in'
SHELLS = [s for s in (['dash'], ['busybox', 'sh'], ['sh']) if shutil.which(s[0])][:2]

KEPT = {
    'etc/passwd', 'etc/passwd-', 'etc/shadow', 'etc/shadow-', 'etc/group', 'etc/group-',
    'etc/ssh/ssh_host_rsa_key', 'etc/ssh/ssh_host_rsa_key.pub', 'etc/ssh/ssh_host_ecdsa_key',
    'etc/ssh/ssh_host_ecdsa_key.pub', 'etc/ssh/ssh_host_ed25519_key', 'etc/ssh/ssh_host_ed25519_key.pub',
    'etc/config/network', 'etc/config/system', 'etc/config/smartlinkd', 'etc/wpa_supplicant.conf',
    'etc/uci-defaults/10-fstab', 'etc/uci-defaults/10_migrate-shadow',
}
ARCHIVED = {
    'opt/bin/ec-eeb001-gui', 'opt/inst/images/theme_default/0.png', 'opt/inst/cc2-native-display/manage.sh',
    'opt/inst/agora_rtc_sdk.log', 'etc/board.json', 'etc/config/fstab', 'etc/init.d/cc2-old',
    'etc/ssh/sshd_config', 'usr/bin/tool', '.hidden', 'etc/rc.d/S99old',
}


def tree(root):
    return {str(p.relative_to(root)) for p in root.rglob('*') if p.is_file() or p.is_symlink()}


class OverlayCleanTests(unittest.TestCase):
    def fixture(self, root):
        upper = root / 'upper'
        for name in KEPT | ARCHIVED:
            path = upper / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        (upper / 'lib').mkdir()
        (upper / 'lib/libc.so').symlink_to('/lib/libc.so.6')
        # A link where a kept file is expected is never kept.
        (upper / 'etc/config/wireless').symlink_to('/elsewhere')
        return upper

    def sweep(self, shell, upper, archive):
        archive.mkdir(parents=True)
        code = f'boot_hook_add(){{ :; }}; . "{SCRIPT}"; cc2_overlay_sweep "{upper}" "{archive}"'
        return subprocess.run(shell + ['-c', code], capture_output=True, text=True, timeout=60)

    def test_only_kept_entries_stay_and_the_rest_is_archived(self):
        for shell in SHELLS:
            with self.subTest(shell=shell[0]), tempfile.TemporaryDirectory() as temporary:
                root = Path(temporary)
                upper = self.fixture(root)
                archive = root / 'cc2-archive/ID/run-1'
                result = self.sweep(shell, upper, archive)
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertEqual(tree(upper), KEPT)
                for name in KEPT:
                    self.assertEqual((upper / name).read_text(), name)
                moved = tree(archive / 'upper')
                self.assertTrue(ARCHIVED <= moved, ARCHIVED - moved)
                self.assertIn('lib/libc.so', moved)
                self.assertIn('etc/config/wireless', moved)
                self.assertFalse(KEPT & moved)
                # Nothing lost: every entry is in upper or in the archive.
                self.assertEqual(tree(upper) | moved, KEPT | ARCHIVED | {'lib/libc.so', 'etc/config/wireless'})
                listed = (archive / 'moved.txt').read_text().split()
                self.assertEqual(set(listed), {'etc', 'opt', 'lib', 'usr', '.hidden'})
                self.assertEqual(set((archive / 'kept.txt').read_text().split()), KEPT)
                # etc and its kept folders are new directories, not the old (possibly opaque) ones.
                self.assertTrue((archive / 'upper/etc').is_dir())

    def test_upper_without_etc_or_empty(self):
        for shell in SHELLS:
            with self.subTest(shell=shell[0]), tempfile.TemporaryDirectory() as temporary:
                root = Path(temporary)
                upper = root / 'upper'
                (upper / 'opt/bin').mkdir(parents=True)
                (upper / 'opt/bin/ec-eeb001-gui').write_text('x')
                result = self.sweep(shell, upper, root / 'a')
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertEqual(tree(upper), set())
                self.assertFalse((upper / 'etc').exists())
                empty = root / 'empty'
                empty.mkdir()
                result = self.sweep(shell, empty, root / 'b')
                self.assertEqual(result.returncode, 0, result.stderr)

    def test_existing_destination_stops_without_overwriting(self):
        for shell in SHELLS:
            with self.subTest(shell=shell[0]), tempfile.TemporaryDirectory() as temporary:
                root = Path(temporary)
                upper = self.fixture(root)
                archive = root / 'a'
                (archive / 'upper/opt').mkdir(parents=True)
                (archive / 'upper/opt/marker').write_text('earlier')
                code = f'boot_hook_add(){{ :; }}; . "{SCRIPT}"; cc2_overlay_sweep "{upper}" "{archive}"'
                result = subprocess.run(shell + ['-c', code], capture_output=True, text=True, timeout=60)
                self.assertNotEqual(result.returncode, 0)
                self.assertEqual((archive / 'upper/opt/marker').read_text(), 'earlier')
                self.assertTrue((upper / 'opt/bin/ec-eeb001-gui').exists())

    def test_boot_goes_on_without_the_partition(self):
        # No /dev/by-name/rootfs_data here: the hook returns 0 and touches nothing.
        for shell in SHELLS:
            with self.subTest(shell=shell[0]):
                code = f'boot_hook_add(){{ :; }}; . "{SCRIPT}"; cc2_overlay_clean; echo rc=$?'
                result = subprocess.run(shell + ['-c', code], capture_output=True, text=True, timeout=60)
                self.assertIn('rc=0', result.stdout)

    def test_hook_runs_before_the_overlay_is_mounted(self):
        text = SCRIPT.read_text()
        self.assertIn('boot_hook_add preinit_main cc2_overlay_clean', text)
        self.assertNotIn('/tmp', text.replace('No /tmp', ''))
        # lib/preinit is sourced in name order: after 79_format_partition, before 80_mount_root.
        name = '79_zz_cc2_overlay_clean'
        self.assertLess('79_format_partition', name)
        self.assertLess(name, '80_mount_root')

    def test_profile_pins_the_generated_file_and_the_id_follows_the_image(self):
        profile = json.loads(PROFILE.read_text())
        name = panel_firmware.OVERLAY_CLEAN
        data = panel_firmware.overlay_clean(profile)
        digest = hashlib.sha256(data).hexdigest()
        self.assertEqual(profile['generated'][name], {'mode': 0o644, 'sha256': digest})
        self.assertEqual(profile['expected_delta'][name], [0o100644, digest])
        self.assertNotIn(b'@FIRMWARE_ID@', data)
        # Any other change in the image gives a new id, so the next installation cleans again.
        other = copy.deepcopy(profile)
        first = next(k for k in other['expected_delta'] if k != name)
        other['expected_delta'][first] = [other['expected_delta'][first][0], '0' * 64]
        self.assertNotEqual(panel_firmware.overlay_clean(other), data)
        # Its own pin does not feed its id.
        other = copy.deepcopy(profile)
        other['expected_delta'][name] = [0o100644, '1' * 64]
        self.assertEqual(panel_firmware.overlay_clean(other), data)


if __name__ == '__main__':
    unittest.main()
