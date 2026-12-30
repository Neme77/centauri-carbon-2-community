#!/usr/bin/env python3
"""The Spoolman slot field against a real, throwaway Spoolman (never one in use: this test creates fields and spools).

Skipped unless CC2_SPOOLMAN_LIVE_URL is set, for example to a Spoolman started only for the test:

    docker run --rm -p 127.0.0.1:7913:8000 ghcr.io/donkie/spoolman:latest
    CC2_SPOOLMAN_LIVE_URL=http://127.0.0.1:7913 python3 tests/test_spoolman_slot_live.py

It creates fields and spools, then runs real CC2 Control code (spoolman_slot_live.c) and reads back what Spoolman
stores: Create field in Spoolman (new field, and the missing labels added to an existing one), labels set, moved and
removed, a rename and a new key cleaning up after themselves, another printer's labels, other extra fields and choices
untouched, no write when nothing differs, and the status for a missing field or choice."""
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
FLAGS = ["-O2", "-std=c11", "-Wall", "-Wextra", "-Wpedantic", "-Werror", "-D_POSIX_C_SOURCE=200809L", "-pthread", f"-I{ROOT / 'third-party/yyjson'}"]
BACKEND = [*[ROOT / f"src/{name}" for name in ("mqtt.c", "console.c", "control.c", "panda.c", "uds.c", "network_status.c")], ROOT / "third-party/yyjson/yyjson.c"]
PLACES = ["Canvas 1", "Canvas 2", "Canvas 3", "Canvas 4", "External"]


def labels(name):
    return [f"{name} {place}" for place in PLACES]


def api(method, path, body=None):
    data = json.dumps(body).encode() if body is not None else None
    request = urllib.request.Request(URL + "/api/v1" + path, data=data, method=method, headers={"Content-Type": "application/json"})
    with urllib.request.urlopen(request, timeout=15) as response:
        return json.loads(response.read() or b"null")


def stored(spool_id, key):
    """The value Spoolman stores for the key (the JSON text inside the string), or None."""
    return api("GET", f"/spool/{spool_id}").get("extra", {}).get(key)


def field(key):
    return next((f for f in api("GET", "/field/spool") if f["key"] == key), None)


def run():
    if not URL:
        print("SKIP: set CC2_SPOOLMAN_LIVE_URL to a throwaway Spoolman to run the live slot field test")
        return
    tag = uuid.uuid4().hex[:8]
    key, key2, partial, shelf = f"cc2_slot_{tag}", f"cc2_new_{tag}", f"cc2_part_{tag}", f"shelf_{tag}"
    api("POST", f"/field/spool/{partial}", {"name": f"CC2 part {tag}", "field_type": "choice", "choices": labels("CC2")[:4], "multi_choice": False})
    api("POST", f"/field/spool/{shelf}", {"name": f"Shelf {tag}", "field_type": "text"})
    filament = api("POST", "/filament", {"name": f"Live {tag}", "material": "PLA", "density": 1.24, "diameter": 1.75, "weight": 1000})
    spools = [api("POST", "/spool", {"filament_id": filament["id"], "extra": {shelf: json.dumps(f"S{i}")}})["id"] for i in range(6)]
    a, b, c, d, e, other = spools

    with tempfile.TemporaryDirectory(prefix="cc2-slot-live-") as temporary:
        binary = pathlib.Path(temporary) / "spoolman_slot_live"
        subprocess.run(["cc", *FLAGS, str(ROOT / "tests/spoolman_slot_live.c"), *map(str, BACKEND), "-o", str(binary), "-lm"], check=True)

        def driver(field_key, name, count, *args):
            out = subprocess.run([str(binary), URL, field_key, name, str(count), *args],
                                 cwd=temporary, capture_output=True, text=True, timeout=600, check=True).stdout.split("\n")
            return [line.split() for line in out if line]

        def pairs(*p):
            return [f"{i}:{s}" for i, s in p]

        # 1. No field yet: the card says so; Create field in Spoolman makes it (a single choice field with the five labels).
        lines = driver(key, "CC2", 1, *pairs((a, 0)))
        assert lines[0][0] == "field_missing" and lines[0][1] == "ok" and lines[0][2:4] == ["0", "0"], lines
        lines = driver(key, "CC2", 0, "--create")
        assert lines[0][:2] == ["create", "created"], lines
        f = field(key)
        assert f["field_type"] == "choice" and f["multi_choice"] is False and f["choices"] == labels("CC2"), f
        # The user adds a choice of their own, another printer ("Right") adds its labels; Create keeps both.
        api("POST", f"/field/spool/{key}", {"name": f["name"], "field_type": "choice", "multi_choice": False,
                                            "choices": f["choices"] + ["Dryer"] + labels("Right")})
        assert driver(key, "CC2", 0, "--create")[0][:2] == ["create", "already"]
        api("PATCH", f"/spool/{c}", {"extra": {key: json.dumps("CC2 Canvas 3")}})    # stale: c is in no slot
        api("PATCH", f"/spool/{d}", {"extra": {key: json.dumps("Dryer")}})           # the user's own choice
        api("PATCH", f"/spool/{e}", {"extra": {key: json.dumps("CC2 Canvas 2")}})    # stale, and e is not linked by hand
        api("PATCH", f"/spool/{other}", {"extra": {key: json.dumps("Right Canvas 1")}})  # another printer's spool

        # 2. a in Canvas 1, b external, c and d linked but in no slot; e and other are imported by the sync itself.
        lines = driver(key, "CC2", 2, *pairs((a, 0), (b, 4), (c, -1), (d, -1)))
        assert lines[0][:2] == ["ok", "ok"], lines
        assert stored(a, key) == '"CC2 Canvas 1"' and stored(b, key) == '"CC2 External"', (stored(a, key), stored(b, key))
        assert stored(c, key) is None and stored(e, key) is None, (stored(c, key), stored(e, key))
        assert stored(d, key) == '"Dryer"' and stored(other, key) == '"Right Canvas 1"'
        assert [stored(s, shelf) for s in spools] == [json.dumps(f"S{i}") for i in range(6)]
        assert lines[1][:5] == ["ok", "ok", "0", "0", "0"], lines   # the second cycle writes nothing

        # 3. Renamed to "Left": the field has no Left labels, so nothing is written; Create adds them (the old ones stay,
        #    Spoolman cannot remove choices); then a moves to "Left Canvas 3" and b's CC2 value goes. Right's value stays.
        lines = driver(key, "Left", 1, "--retire", f"{key}:CC2", *pairs((a, 2), (b, -1)))
        assert lines[0][0] == "choice_missing" and lines[0][2:4] == ["0", "0"], lines
        lines = driver(key, "Left", 2, "--create", "--retire", f"{key}:CC2", *pairs((a, 2), (b, -1)))
        assert lines[0] == ["create", "updated", "200", "5"], lines
        assert field(key)["choices"] == labels("CC2") + ["Dryer"] + labels("Right") + labels("Left")
        assert stored(a, key) == '"Left Canvas 3"' and stored(b, key) is None and stored(other, key) == '"Right Canvas 1"'
        assert lines[1][:2] == ["ok", "ok"] and lines[1][6] == "0", lines   # nothing of CC2 left: the pair is dropped
        assert lines[2][2:5] == ["0", "0", "0"], lines

        # 4. A new key: Create makes it, the value moves to it and is removed under the old key; Right's stays.
        lines = driver(key2, "Left", 2, "--create", "--retire", f"{key}:Left", *pairs((a, 2), (b, -1)))
        assert lines[0][:2] == ["create", "created"], lines
        assert stored(a, key2) == '"Left Canvas 3"' and stored(a, key) is None and stored(other, key) == '"Right Canvas 1"'
        assert lines[1][6] == "0" and lines[2][2:5] == ["0", "0", "0"], lines
        assert [stored(s, shelf) for s in spools] == [json.dumps(f"S{i}") for i in range(6)]

        # 5. A field without "External": told, nothing written.
        lines = driver(partial, "CC2", 1, *pairs((a, 4)))
        assert lines[0][0] == "choice_missing" and lines[0][5] == "choice", lines
        assert stored(a, partial) is None
    print(f"PASS: live Spoolman {api('GET', '/info')['version']}: Create field makes and completes the field; slots set, moved and removed; "
          "a rename and a new key clean up after themselves; another printer's labels, other fields and choices kept; nothing written when equal")


if __name__ == "__main__":
    try:
        run()
    except AssertionError:
        raise
    except Exception as error:  # noqa: BLE001 - a clear line instead of a stack for an unreachable server
        print(f"FAIL: {error}", file=sys.stderr)
        raise
