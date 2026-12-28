"""Build the web distribution twice and check its files, bytes and size."""
import gzip
import subprocess
import tempfile
from pathlib import Path

root = Path(__file__).resolve().parents[1]
web = root / "web"
sources = [web / "index.html", *sorted((web / "locales").glob("*.json"))]
assert web / "locales/en.json" in sources
outputs = []
with tempfile.TemporaryDirectory() as temporary:
    for name in ("first", "second"):
        build = Path(temporary) / name
        dist = build / "dist"
        output = dist / "web"
        (output / "locales").mkdir(parents=True)
        for stale in ("index.html", "locales/en.json", "locales/xx.json.gz"):
            (output / stale).write_bytes(b"old")
        subprocess.run(["make", f"BUILD={build}", f"DIST={dist}", "dist-web"], cwd=root, check=True)
        targets = [output / (p.relative_to(web).as_posix() + ".gz") for p in sources]
        assert set(targets) == {p for p in output.rglob("*") if p.is_file()}
        outputs.append([target.read_bytes() for target in targets])

for source, packed, rebuilt in zip(sources, *outputs):
    plain = source.read_bytes()
    assert packed == rebuilt, f"{source}: gzip output depends on build location or time"
    assert packed[:8] == b"\x1f\x8b\x08\x00\x00\x00\x00\x00", "gzip must omit filename and mtime"
    assert gzip.decompress(packed) == plain, source
    limit = 1024 * 1024 if source.name == "index.html" else 256 * 1024
    assert 0 < len(packed) < len(plain) <= limit, source
print(f"PASS: reproducible gzip for the start page and {len(sources) - 1} translations")
