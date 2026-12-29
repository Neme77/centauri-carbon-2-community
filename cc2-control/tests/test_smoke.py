#!/usr/bin/env python3
"""Smoke test: the built binary starts and serves its basic endpoints.

Run by `make test` against the host build. CI also runs it against the ARM
build under qemu user-mode emulation:

    CC2_TEST_RUNNER=qemu-arm python3 tests/test_smoke.py dist/cc2-control/cc2-control
"""
import json
import os
import shlex
import socket
import subprocess
import sys
import tempfile
import time
import urllib.error
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def free_port():
    with socket.socket() as probe:
        probe.bind(("127.0.0.1", 0))
        return probe.getsockname()[1]


def get(url):
    try:
        with urllib.request.urlopen(url, timeout=5) as response:
            return response.status, response.read()
    except urllib.error.HTTPError as error:
        return error.code, error.read()


binary = Path(sys.argv[1]).resolve()
runner = shlex.split(os.environ.get("CC2_TEST_RUNNER", ""))
dist_web = binary.parent / "web"
web_root = dist_web if any((dist_web / name).is_file() for name in ("index.html", "index.html.gz")) else ROOT / "web"

with tempfile.TemporaryDirectory(prefix="cc2-smoke-") as temporary:
    state = Path(temporary)
    (state / "cc2-control.conf").write_text("mqtt_username=elegoo\nmqtt_password=smoke\n", encoding="ascii")
    port = free_port()
    process = subprocess.Popen([
        *runner, str(binary), "--port", str(port), "--panda-port", "0",
        "--web-root", str(web_root), "--config", str(state / "cc2-control.conf"),
        "--presets", str(state / "presets.json"), "--preferences", str(state / "preferences.json"),
        "--firmware-versions", str(state / "versions.json"),
    ], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    base = f"http://127.0.0.1:{port}"
    try:
        # Emulated ARM start-up is slower than a native one.
        for _ in range(300):
            try:
                status, page = get(base + "/")
                break
            except OSError:
                assert process.poll() is None, f"cc2-control exited with {process.returncode}"
                time.sleep(0.1)
        else:
            raise AssertionError("cc2-control did not start listening")

        assert status == 200 and b"<html" in page.lower(), "index.html not served"
        status, body = get(base + "/api/health")
        assert status == 200, f"/api/health returned {status}"
        health = json.loads(body)
        assert isinstance(health, dict) and health.get("version"), f"unexpected /api/health: {health}"
        status, _ = get(base + "/api/preferences")
        assert status == 200, f"/api/preferences returned {status}"
        # The screw-tramming history lives next to the preferences and starts empty.
        status, body = get(base + "/api/screws/history")
        assert status == 200 and json.loads(body) == {"sessions": []}, f"/api/screws/history returned {status} {body!r}"
        def clear_history(marker):
            headers = {"X-CC2-Request": "1"} if marker else {}
            req = urllib.request.Request(base + "/api/screws/history/clear", data=b"", method="POST", headers=headers)
            try:
                with urllib.request.urlopen(req, timeout=5) as response:
                    return response.status, response.read()
            except urllib.error.HTTPError as error:
                return error.code, error.read()
        status, _ = clear_history(False)
        assert status == 403, f"history clear without the browser marker returned {status}"
        assert not (state / "screw-history.txt").exists(), "refused history clear wrote the file"
        status, body = clear_history(True)
        assert status == 200 and json.loads(body) == {"ok": True}, f"history clear returned {status} {body!r}"
        assert (state / "screw-history.txt").read_text(encoding="ascii") == "cc2-screw-history 1\n", "history file not written"
        # The browser clock (POST /api/clock) never moves a clock that is already right: the host's is, so the
        # answer is "valid" and nothing is set; without the browser marker the request is refused.
        def send_clock(marker):
            headers = {"X-CC2-Request": "1"} if marker else {}
            data = str(int(time.time() * 1000)).encode()
            req = urllib.request.Request(base + "/api/clock", data=data, method="POST", headers=headers)
            try:
                with urllib.request.urlopen(req, timeout=5) as response:
                    return response.status, response.read()
            except urllib.error.HTTPError as error:
                return error.code, error.read()
        # The display's firmware versions file, served unchanged when it is a JSON object, else null.
        versions = state / "versions.json"
        for content, expected in (
            (None, None),
            ('{"ota_version":"02.01.01.13","mcu":{"main":"1.2"}}', {"ota_version": "02.01.01.13", "mcu": {"main": "1.2"}}),
            ("[1,2]", None),
            ("{broken", None),
            ("{" + '"x":"' + "a" * 17000 + '"}', None),
        ):
            if content is None:
                versions.unlink(missing_ok=True)
            else:
                versions.write_text(content, encoding="utf-8")
            status, body = get(base + "/api/firmware/versions")
            reply = json.loads(body)
            assert status == 200 and reply.get("printer") == expected and reply.get("community_firmware"), body[:200]
        status, body = get(base + "/api/health")
        assert json.loads(body).get("clock_valid") is True, f"/api/health does not report the host clock as valid: {body!r}"
        status, _ = send_clock(False)
        assert status == 403, f"clock without the browser marker returned {status}"
        status, body = send_clock(True)
        assert status == 200 and json.loads(body).get("clock") == "valid", f"/api/clock returned {status} {body!r}"
        status, _ = get(base + "/definitely-not-a-route")
        assert status == 404, f"unknown route returned {status}"
        # Browser remembering checks the supplied code without returning it or
        # mutating printer configuration, preferences or MQTT registration.
        original = (state / "cc2-control.conf").read_bytes()
        request = urllib.request.Request(base + "/api/access/verify", data=b"", method="POST",
            headers={"X-CC2-LAN": "smoke"})
        status, _ = get(request)
        assert status == 403, "LAN verification must require the browser marker"
        for candidate, expected in [("wrong", 401), ("smoke", 200)]:
            req = urllib.request.Request(base + "/api/access/verify", data=b"", method="POST",
                headers={"X-CC2-Request": "1", "X-CC2-LAN": candidate})
            try:
                with urllib.request.urlopen(req, timeout=5) as response:
                    code, result = response.status, response.read()
            except urllib.error.HTTPError as error:
                code, result = error.code, error.read()
            assert code == expected, (code, result)
            assert candidate.encode() not in result
            if code == 200:
                assert json.loads(result) == {"verified": True}
        assert (state / "cc2-control.conf").read_bytes() == original
        status, _ = get(base + "/api/access/verify")
        assert status == 404, "verification must require POST and the request marker"
        assert process.poll() is None, "cc2-control stopped during the smoke test"
    finally:
        process.terminate()
        process.wait(timeout=10)

print(f"PASS: {'emulated ' if runner else ''}cc2-control {health['version']} serves /, /api/health and /api/preferences")
