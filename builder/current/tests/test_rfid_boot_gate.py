"""The firmware bootstrap must never stop the boot over the RFID/Canvas state.

A cc2-rfid tree of another origin used to fail the whole bootstrap (exit 125), and
through the shared .cc2-fw45-ready marker that also blocked the panel and the
exhaust prepare: a mixed install bricked the printer. The state of another origin
is now published over (the previous tree is archived by the publish loop, not
lost), the boot continues, and an advisory status is left for the panel. The
current-profile state is still kept untouched.
"""
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest

SCRIPT = Path(__file__).resolve().parents[1] / 'components/cc2-control/runtime/bootstrap.sh.in'
SHELLS = [s for s in (['dash'], ['busybox', 'sh'], ['sh']) if shutil.which(s[0])][:2]


def decision_block():
    """The exact RFID-decision region of the real script, between two stable anchors."""
    text = SCRIPT.read_text()
    start = text.index('keep_rfid=0\nrfid_status=ok')
    end = text.index('# Match the qualified service-directory boundary')
    return text[start:end]


class RfidBootGateTests(unittest.TestCase):
    def test_script_no_longer_fails_on_rfid_state(self):
        text = SCRIPT.read_text()
        # The brick path is gone and replaced by a non-fatal status.
        self.assertNotIn('fail rfid_base_update_requires_verified_stock', text)
        self.assertIn('admit_rfid || rfid_status=unknown', text)
        # The ready marker is still published unconditionally, never guarded by the RFID status.
        ready = text.index('mv "$STAGE/ready.next" "$READY"')
        self.assertNotIn('rfid_status', text[text.index('printf \'CC2_FIRMWARE_45_INITIALIZED'):ready])
        # The status write is best-effort (|| :), so it can never abort the boot.
        self.assertRegex(text, r'rfid-status\.next.*\n(?:.*\n)*?.*\|\| :')

    def run_block(self, shell, root, *, recovery_matches, admit_ok, staged=True):
        data = root / 'opt/usr'
        (data / 'cc2-rfid').mkdir(parents=True)
        if staged:
            (root / 'stage/code/cc2-rfid').mkdir(parents=True)
        if recovery_matches is not None:
            profile = data / 'cc2-rfid/recovery-profile'
            profile.write_text('x')
            profile.chmod(0o600)
        harness = f'''
set -eu
B(){{ busybox "$@" 2>/dev/null || command "$@"; }}
DATA="{data}"
STAGE="{root}/stage"
exists(){{ [ -e "$1" ] || [ -L "$1" ]; }}
safe(){{ :; }}
hash(){{ sha256sum "$1" | awk '{{print $1}}'; }}
private(){{ [ -f "$1" ]; }}
admit_rfid(){{ return {0 if admit_ok else 1}; }}
sha(){{ sha256sum "$1" | awk '{{print $1}}'; }}
RFID_PROFILE_SHA={'$(sha "$DATA/cc2-rfid/recovery-profile")' if recovery_matches else 'deadbeef'}
'''
        # The real decision block, with @RFID_PROFILE_SHA@ bound to the harness value.
        block = decision_block().replace("'@RFID_PROFILE_SHA@'", '"$RFID_PROFILE_SHA"')
        harness += block + '\necho "RESULT keep_rfid=$keep_rfid rfid_status=$rfid_status"\n'
        return subprocess.run(shell + ['-c', harness], capture_output=True, text=True, timeout=60)

    def test_current_profile_is_kept(self):
        for shell in SHELLS:
            with self.subTest(shell=shell[0]), tempfile.TemporaryDirectory() as tmp:
                r = self.run_block(shell, Path(tmp), recovery_matches=True, admit_ok=False)
                self.assertEqual(r.returncode, 0, r.stderr)
                self.assertIn('keep_rfid=1 rfid_status=ok', r.stdout)

    def test_other_origin_does_not_stop_the_boot(self):
        for shell in SHELLS:
            with self.subTest(shell=shell[0]), tempfile.TemporaryDirectory() as tmp:
                # Admission refuses a foreign tree: no exit 125, status unknown, republish (keep_rfid=0).
                r = self.run_block(shell, Path(tmp), recovery_matches=False, admit_ok=False)
                self.assertEqual(r.returncode, 0, r.stderr)
                self.assertIn('keep_rfid=0 rfid_status=unknown', r.stdout)

    def test_admitted_base_update_republishes_as_ok(self):
        for shell in SHELLS:
            with self.subTest(shell=shell[0]), tempfile.TemporaryDirectory() as tmp:
                r = self.run_block(shell, Path(tmp), recovery_matches=False, admit_ok=True)
                self.assertEqual(r.returncode, 0, r.stderr)
                self.assertIn('keep_rfid=0 rfid_status=ok', r.stdout)


if __name__ == '__main__':
    unittest.main()
