#!/usr/bin/env python3
"""The Spoolman slot field against a real, throwaway Spoolman (never one in use: this test creates fields and spools).

Skipped unless CC2_SPOOLMAN_LIVE_URL is set, for example to a Spoolman started only for the test:

    docker run --rm -p 127.0.0.1:7913:8000 ghcr.io/donkie/spoolman:latest
    CC2_SPOOLMAN_LIVE_URL=http://127.0.0.1:7913 python3 tests/test_spoolman_slot_live.py

It creates two extra fields and five spools, then runs real CC2 Control sync cycles (spoolman_slot_live.c) and reads
back what Spoolman stores: labels set and moved, labels removed, other extra fields and other choices untouched, no
write when nothing differs, and the status for a missing field or a missing choice."""
import json
import os
import pathlib
import subprocess
import sys
import tempfile
import urllib.request
import uuid

ROOT = pathlib.Path(__file__).resolve().parents[1]
URL = os.environ.get("CC2_SPOOLMAN_LIVE_URL", "").rstrip("/")
FLAGS = ["-O2", "-std=c11", "-Wall", "-Wextra", "-Wpedantic", "-Werror", "-D_POSIX_C_SOURCE=200809L", "-pthread"]
BACKEND = [ROOT / f"src/{name}" for name in ("mqtt.c", "console.c", "control.c", "panda.c", "uds.c", "network_status.c")]
LABELS = ["Canvas 1", "Canvas 2", "Canvas 3", "Canvas 4", "External"]


def api(method, path, body=None):
    data = json.dumps(body).encode() if body is not None else None
    request = urllib.request.Request(URL + "/api/v1" + path, data=data, method=method, headers={"Content-Type": "application/json"})
    with urllib.request.urlopen(request, timeout=15) as response:
        return json.loads(response.read() or b"null")


def stored(spool_id, key):
    """The value Spoolman stores for the key (the JSON text inside the string), or None."""
    return api("GET", f"/spool/{spool_id}").get("extra", {}).get(key)


def run():
    if not URL:
        print("SKIP: set CC2_SPOOLMAN_LIVE_URL to a throwaway Spoolman to run the live slot field test")
        return
    tag = uuid.uuid4().hex[:8]
    key, partial, shelf = f"cc2_slot_{tag}", f"cc2_part_{tag}", f"shelf_{tag}"
    api("POST", f"/field/spool/{key}", {"name": f"CC2 slot {tag}", "field_type": "choice", "choices": LABELS + ["Dryer"], "multi_choice": False})
    api("POST", f"/field/spool/{partial}", {"name": f"CC2 part {tag}", "field_type": "choice", "choices": LABELS[:4], "multi_choice": False})
    api("POST", f"/field/spool/{shelf}", {"name": f"Shelf {tag}", "field_type": "text"})
    filament = api("POST", "/filament", {"name": f"Live {tag}", "material": "PLA", "density": 1.24, "diameter": 1.75, "weight": 1000})
    spools = [api("POST", "/spool", {"filament_id": filament["id"], "extra": {shelf: json.dumps(f"S{i}")}})["id"] for i in range(5)]
    a, b, c, d, e = spools
    api("PATCH", f"/spool/{c}", {"extra": {key: json.dumps("Canvas 3")}})   # stale: c is in no slot
    api("PATCH", f"/spool/{d}", {"extra": {key: json.dumps("Dryer")}})      # the user's own choice
    api("PATCH", f"/spool/{e}", {"extra": {key: json.dumps("Canvas 2")}})   # stale, and e is not linked by hand

    with tempfile.TemporaryDirectory(prefix="cc2-slot-live-") as temporary:
        binary = pathlib.Path(temporary) / "spoolman_slot_live"
        subprocess.run(["cc", *FLAGS, str(ROOT / "tests/spoolman_slot_live.c"), *map(str, BACKEND), "-o", str(binary), "-lm"], check=True)

        def cycles(field, count, *pairs):
            out = subprocess.run([str(binary), URL, field, str(count), *[f"{i}:{s}" for i, s in pairs]],
                                 cwd=temporary, capture_output=True, text=True, timeout=600, check=True).stdout.split("\n")
            return [line.split() for line in out if line]

        # 1. a in Canvas 1, b external, c and d linked but in no slot; e is imported by the sync itself.
        lines = cycles(key, 2, (a, 0), (b, 4), (c, -1), (d, -1))
        assert lines[0][:2] == ["ok", "ok"], lines
        assert stored(a, key) == '"Canvas 1"' and stored(b, key) == '"External"', (stored(a, key), stored(b, key))
        assert stored(c, key) is None and stored(e, key) is None, (stored(c, key), stored(e, key))
        assert stored(d, key) == '"Dryer"'
        assert [stored(s, shelf) for s in spools] == [json.dumps(f"S{i}") for i in range(5)]
        assert lines[1] == ["ok", "ok", "0", "0", "0", "-"], lines   # the second cycle writes nothing

        # 2. a moves to Canvas 3, c takes Canvas 1, b is unloaded.
        lines = cycles(key, 2, (a, 2), (b, -1), (c, 0), (d, -1))
        assert stored(a, key) == '"Canvas 3"' and stored(c, key) == '"Canvas 1"' and stored(b, key) is None
        assert lines[0][2:5] == ["2", "1", "0"] and lines[1][2:5] == ["0", "0", "0"], lines
        assert [stored(s, shelf) for s in spools] == [json.dumps(f"S{i}") for i in range(5)]

        # 3. A key Spoolman has no field for, and a field without "External": told, nothing written.
        lines = cycles(f"nope_{tag}", 1, (a, 0))
        assert lines[0][0] == "field_missing" and lines[0][1] == "ok" and lines[0][2:4] == ["0", "0"], lines
        lines = cycles(partial, 1, (a, 4))
        assert lines[0][0] == "choice_missing" and lines[0][5] == "External", lines
        assert stored(a, partial) is None and stored(a, key) == '"Canvas 3"'
    print(f"PASS: live Spoolman {api('GET', '/info')['version']}: slots set, moved and removed; other extra fields and choices kept; "
          "nothing written when equal; missing field and choice told")


if __name__ == "__main__":
    try:
        run()
    except AssertionError:
        raise
    except Exception as error:  # noqa: BLE001 - a clear line instead of a stack for an unreachable server
        print(f"FAIL: {error}", file=sys.stderr)
        raise
