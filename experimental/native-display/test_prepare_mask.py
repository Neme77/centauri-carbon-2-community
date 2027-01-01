"""Verify the display mask and its reversible working-copy transaction offline."""
import hashlib
from pathlib import Path
import os
import re
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[2]
src = root / 'cc2-control/src'
native = root / 'experimental/native-display'
name = 'ctrl_prepare_ctl_disable.png'
original = (native / 'assets/png' / name).read_bytes()
header = (src / 'prepare_mask_png.h').read_text(encoding='ascii')
dimmed = bytes(int(x, 16) for x in re.findall(r'0x([0-9a-f]{2}),', header))
for data in [original, dimmed]:
    assert hashlib.sha256(data).hexdigest() in header
sys.path.insert(0, str(native))
from png_palette import decode

w, h, rgba = decode(original)
w1, h1, target = decode(dimmed)
assert (w, h) == (w1, h1) == (282, 234)
assert all(rgba[i::4] == target[i::4] for i in range(3))
assert target[3::4] == bytes((a * 178 + 127) // 255 for a in rgba[3::4])
assert target[4 * (117 * w + 141) + 3] == 178
print('Prepare mask pixel checks passed')

if __name__ == '__main__' and sys.platform == 'linux':
    with tempfile.TemporaryDirectory() as work:
        wd = Path(work)
        test = wd / 'probe'
        subprocess.run(['cc', '-std=c11', '-D_GNU_SOURCE', '-D_FILE_OFFSET_BITS=64', '-I', str(src),
                        '-x', 'c', '-', '-o', str(test)], input=b'''
    #include "prepare_mask.h"
    int main(int argc, char **argv) {
        if (argc != 2) return 7;
        int opt=prepare_dir(AT_FDCWD,".");
        if (opt<0) return 8;
        int rc=prepare_access(opt,atoi(argv[1]));
        close(opt);
        return rc==-3 ? 3 : 1+rc;
    }
    ''', check=True)
        master, live = [wd / side / 'images/theme_default' / name for side in ['inst', 'usr']]
        for path in (master, live):
            path.parent.mkdir(parents=True)
            path.write_bytes(original)
            path.chmod(0o644)
        link = wd / 'usr/images/current_theme'
        lock = wd / 'usr/.cc2-display-install.lock'
        link.symlink_to('theme_default')

        def check(mode, expected):
            before = live.read_bytes() if live.is_file() else None
            rc = subprocess.run([test, str(mode)], cwd=wd).returncode
            assert rc == (3 if expected == -3 else expected + 1), (mode, expected, rc)
            if expected < 0 or mode == -1:
                if before is not None:
                    assert live.read_bytes() == before
            else:
                assert live.read_bytes() == (dimmed if mode else original)
            assert master.read_bytes() == original

        check(-1, 0)
        check(1, 1)
        check(-1, 1)
        check(1, -1)
        check(0, 0)
        check(0, -1)
        lock.mkdir()
        check(1, -3)
        lock.rmdir()
        link.unlink()
        link.symlink_to('theme_emoji')
        check(1, -1)
        link.unlink()
        link.symlink_to('/opt/usr/images/theme_default')
        check(1, 1)
        check(0, 0)
        stale = live.with_name('.cc2-prepare-mask.next')
        stale.write_bytes(b'preserve')
        check(1, -1)
        assert stale.read_bytes() == b'preserve'
        stale.unlink()
        live.chmod(0o666)
        check(1, -1)
        live.chmod(0o644)
        os.link(live, wd / 'second')
        check(1, -1)
        live.unlink()
        live.symlink_to(master)
        check(1, -1)
        live.unlink()
        os.mkfifo(live)
        check(1, -1)
        live.unlink()
        live.write_bytes(b'custom')
        check(1, -1)
        assert not lock.exists()
        print('Prepare working copy and rollback passed')
