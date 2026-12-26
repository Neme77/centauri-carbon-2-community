"""Build the distribution's gzip target twice and check its bytes and size."""
import gzip
import subprocess
import tempfile
from pathlib import Path

root = Path(__file__).resolve().parents[1]
plain = (root / "web/index.html").read_bytes()
outputs = []
with tempfile.TemporaryDirectory() as temporary:
    for name in ("first", "second"):
        build = Path(temporary) / name
        target = build / "index.html.gz"
        subprocess.run(["make", f"BUILD={build}", str(target)], cwd=root, check=True)
        outputs.append(target.read_bytes())

packed, rebuilt = outputs
assert packed == rebuilt, "gzip output depends on build location or time"
assert packed[:8] == b"\x1f\x8b\x08\x00\x00\x00\x00\x00", "gzip must omit filename and mtime"
assert gzip.decompress(packed) == plain
assert 0 < len(packed) < len(plain) <= 1024 * 1024
print(f"PASS: reproducible start page gzip, {len(packed)} bytes")
