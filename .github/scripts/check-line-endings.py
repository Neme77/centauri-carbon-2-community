"""Fail when a change flips the line endings of an existing file (CRLF to LF or back).

Most files under cc2-control/, builder/current/ and experimental/ are stored with
`-text` in .gitattributes, so Git keeps exactly the bytes an editor writes. An editor
that saves LF over a CRLF file (or the reverse) turns every line into a change, and
for a hash-pinned input it breaks the fail-closed build. This check compares the
committed blobs, not the working tree, so core.autocrlf does not affect it.

Usage:
  python3 .github/scripts/check-line-endings.py [BASE] [HEAD]
  python3 .github/scripts/check-line-endings.py --fix [BASE]

BASE defaults to origin/develop and HEAD to HEAD; the comparison starts at their
merge base, like `git diff BASE...HEAD`. Modified and renamed files are checked;
new, deleted, binary, symlinked and submodule entries are skipped. A whole-file
flip between CRLF and LF is an error. A change into or out of mixed line endings
is reported as a warning. --fix rewrites the flagged files in the working tree
with the line endings they have at BASE; review and commit the result.
"""

import argparse
import os
import subprocess
import sys

SKIP_MODES = {"120000", "160000"}
ANNOTATE = os.environ.get("GITHUB_ACTIONS") == "true"


def git(*args, data=None):
    return subprocess.run(["git", *args], input=data, check=True, capture_output=True).stdout


def endings(blob):
    """Return 'binary', 'crlf', 'lf', 'mixed' or 'none' for a blob's bytes."""
    if b"\0" in blob[:8000]:
        return "binary"
    crlf = blob.count(b"\r\n")
    lf = blob.count(b"\n") - crlf
    if crlf and lf:
        return "mixed"
    if crlf:
        return "crlf"
    if lf:
        return "lf"
    return "none"


def read_blobs(shas):
    """Read several blobs with one `git cat-file --batch` call."""
    if not shas:
        return {}
    out = git("cat-file", "--batch", data="".join(sha + "\n" for sha in shas).encode())
    blobs, pos = {}, 0
    for sha in shas:
        eol = out.index(b"\n", pos)
        size = int(out[pos:eol].split()[2])
        blobs[sha] = out[eol + 1 : eol + 1 + size]
        pos = eol + 1 + size + 1
    return blobs


def changed_files(base, head):
    """Yield (old path, new path, old sha, new sha) for modified and renamed files."""
    raw = git("diff", "--raw", "-z", "-M", "--no-abbrev", "--diff-filter=MR", base, head).split(b"\0")
    i = 0
    while i < len(raw) - 1:
        meta = raw[i].decode()
        old_mode, new_mode, old_sha, new_sha, status = meta[1:].split(" ")
        old_path = raw[i + 1].decode("utf-8", "surrogateescape")
        if status.startswith("R"):
            new_path = raw[i + 2].decode("utf-8", "surrogateescape")
            i += 3
        else:
            new_path = old_path
            i += 2
        if old_mode in SKIP_MODES or new_mode in SKIP_MODES:
            continue
        yield old_path, new_path, old_sha, new_sha


def report(level, path, message):
    if ANNOTATE:
        print(f"::{level} file={path},title=Line endings::{message}")
    else:
        print(f"{level.upper()}: {path}: {message}")


def convert(data, target):
    data = data.replace(b"\r\n", b"\n")
    return data.replace(b"\n", b"\r\n") if target == "crlf" else data


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("base", nargs="?", default="origin/develop")
    parser.add_argument("head", nargs="?", default="HEAD")
    parser.add_argument("--fix", action="store_true", help="restore the BASE line endings of flipped files in the working tree")
    args = parser.parse_args()
    if args.fix and args.head != "HEAD":
        parser.error("--fix compares against HEAD only")

    try:
        base = git("merge-base", args.base, args.head).decode().strip()
    except subprocess.CalledProcessError:
        base = args.base  # shallow clone or unrelated history: compare the two commits directly
    files = list(changed_files(base, args.head))
    blobs = read_blobs(sorted({sha for f in files for sha in f[2:]}))

    flips = []
    for old_path, new_path, old_sha, new_sha in files:
        before, after = endings(blobs[old_sha]), endings(blobs[new_sha])
        if before == after or "binary" in (before, after) or "none" in (before, after):
            continue
        if {before, after} == {"crlf", "lf"}:
            flips.append((new_path, before))
            report("error", new_path, f"whole file converted from {before.upper()} to {after.upper()}; keep {before.upper()} (see CONTRIBUTING.md, Line endings)")
        else:
            report("warning", new_path, f"line endings changed from {before} to {after}; check that this is intended")

    print(f"Checked {len(files)} modified or renamed file(s) between {base[:12]} and {args.head}: {len(flips)} line-ending flip(s).")
    if flips and args.fix:
        for path, target in flips:
            with open(path, "rb") as f:
                data = f.read()
            with open(path, "wb") as f:
                f.write(convert(data, target))
            print(f"Restored {target.upper()} in {path}")
        return 0
    return 1 if flips else 0


if __name__ == "__main__":
    sys.exit(main())
