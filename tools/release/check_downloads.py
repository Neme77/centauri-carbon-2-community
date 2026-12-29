"""Compare staged Combo and Assist downloads with the bilingual guide. Read only."""

import argparse
import hashlib
import json
from pathlib import Path
import re
import sys
import zipfile


GUIDE = Path(__file__).resolve().parents[2] / "docs" / "INSTALL_COMBO.md"
ROLES = {
    "combo": ("cc2_", ".combo.zip.sig"),
    "display": ("CC2-SemiOriginal-Display-", ".zip"),
    "source": ("CC2-Control-", "-source.zip"),
    "assist": ("CC2-Assist-", "-Windows-x64.zip"),
}


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def checksum(stream):
    digest = hashlib.sha256()
    for block in iter(lambda: stream.read(1024 * 1024), b""):
        digest.update(block)
    return digest.hexdigest()


def read_guide(text):
    rows = re.findall(r"^\| `([a-zA-Z0-9._-]+)` \| [^|\n]+ \| ([0-9]+) \|$", text, re.M)
    hashes = re.findall(r"^([0-9a-f]{64})  ([a-zA-Z0-9._-]+)$", text, re.M)
    sizes = {name: int(size) for name, size in rows}
    sums = {name: digest for digest, name in hashes}
    require(len(rows) == len(sizes) == len(hashes) == len(sums) == len(ROLES),
            "missing or duplicate guide entries")
    require(sizes.keys() == sums.keys(), "file list differs from checksum list")
    result = {}
    for role, (start, end) in ROLES.items():
        names = [name for name in sizes if name.startswith(start) and name.endswith(end)]
        require(len(names) == 1, "expected one " + role + " package")
        name = names[0]
        result[role] = (name, sizes[name], sums[name])
    return result


def unique_zip(archive):
    names = archive.namelist()
    require(len(names) == len(set(names)), "duplicate ZIP entries")
    return names


def check(firmware, assist):
    require(firmware.resolve() != assist.resolve(), "use separate staging directories")
    targets = read_guide(GUIDE.read_text(encoding="utf-8"))
    paths = {}
    for role, (name, size, expected) in targets.items():
        path = (assist if role == "assist" else firmware) / name
        side = path.with_name(name + ".sha256.txt")
        for item in (path, side):
            require(not item.is_symlink() and item.is_file(), "missing or linked " + item.name)
        require(path.stat().st_size == size, "wrong size for " + name)
        require(side.read_text(encoding="ascii").splitlines() == [expected + "  " + name],
                "wrong checksum file for " + name)
        with path.open("rb") as stream:
            require(checksum(stream) == expected, "wrong digest for " + name)
        paths[role] = path

    with zipfile.ZipFile(paths["source"]) as src:
        unique_zip(src)
        version = src.read("VERSION").decode("ascii").strip()
        require(bool(version) and "-" + version + "-" in paths["source"].name,
                "wrong Control source version")
    with zipfile.ZipFile(paths["display"]) as kit:
        unique_zip(kit)
        meta = json.loads(kit.read("release-manifest.json"))
        require(meta["combo_sha256"] == targets["combo"][2], "display targets another Combo")
        require(meta["model"] == "CC2 Classic" and meta["target_panel"] == version
                and meta["active_display_requires_community"] is True,
                "display prerequisites do not match")
    with zipfile.ZipFile(paths["assist"]) as tool:
        # The ZIP also identifies the firmware revision. The application version stays 7.5.0.
        stem = paths["assist"].name.removesuffix("-Windows-x64.zip")
        exe = re.sub(r"-Rev[0-9]+-[0-9]+\.[0-9]+\.[0-9]+$", "", stem) + ".exe"
        names = unique_zip(tool)
        require([item for item in names if item.lower().endswith(".exe")] == [exe],
                "unexpected Windows executable list")
        with tool.open(exe) as stream:
            line = checksum(stream) + "  " + exe
        require(('`' + exe + '` · SHA-256 · `' + line.split()[0] + '`') in GUIDE.read_text(encoding="utf-8"),
                "executable differs from installation guide")
        require(tool.read(exe + ".sha256.txt").decode("ascii").splitlines() == [line],
                "wrong executable checksum")
    print("Staged downloads match the guide. Control", version)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("firmware", type=Path)
    parser.add_argument("assist", type=Path)
    args = parser.parse_args()
    try:
        check(args.firmware, args.assist)
    except (OSError, ValueError, KeyError, TypeError, zipfile.BadZipFile) as exc:
        sys.exit("STOP - " + str(exc))
