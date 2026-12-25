#!/usr/bin/env python3
"""Runtime test for printer-persistent UI language preferences."""

import json
import socket
import subprocess
import sys
import tempfile
import time
import urllib.error
import urllib.request
from pathlib import Path


def free_port():
    with socket.socket() as probe:
        probe.bind(("127.0.0.1", 0))
        return probe.getsockname()[1]


binary = Path(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory(prefix="cc2-preferences-") as temporary:
    root = Path(temporary)
    preferences = root / "ui-preferences.json"
    port = free_port()
    process = subprocess.Popen([
        str(binary), "--port", str(port), "--panda-port", "0",
        "--web-root", str(root), "--config", str(root / "missing.conf"),
        "--presets", str(root / "presets.json"),
        "--preferences", str(preferences), "--spools", str(root / "spools.json"),
    ], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        endpoint = f"http://127.0.0.1:{port}/api/preferences"
        for _ in range(30):
            try:
                with urllib.request.urlopen(endpoint, timeout=1) as response:
                    assert json.load(response) == {"language": "", "theme": "dark", "quick_actions": ["home:ALL", "system:heaters_off", "system:fans_off", "system:motors_off"], "camera_persistent": False, "adaptive_leveling": False, "printer_name": "CC2"}
                break
            except OSError:
                time.sleep(0.1)
        else:
            raise AssertionError("preferences endpoint did not start")

        # Saving only a theme must not invent a language choice.
        request = urllib.request.Request(
            endpoint, data=b'{"theme":"dark"}', method="PUT",
            headers={"X-CC2-Request": "1", "Content-Type": "application/json"})
        with urllib.request.urlopen(request, timeout=1):
            pass
        with urllib.request.urlopen(endpoint, timeout=1) as response:
            assert json.load(response)["language"] == ""

        request = urllib.request.Request(
            endpoint, data=b'{"language":"it"}', method="PUT",
            headers={"X-CC2-Request": "1", "Content-Type": "application/json"})
        with urllib.request.urlopen(request, timeout=1) as response:
            assert json.load(response) == {"saved": True}
        assert preferences.read_text(encoding="ascii") == '{"language":"it","theme":"dark","quick1":"home:ALL","quick2":"system:heaters_off","quick3":"system:fans_off","quick4":"system:motors_off","camera_persistent":false}\n'
        assert preferences.stat().st_mode & 0o777 == 0o600
        with urllib.request.urlopen(endpoint, timeout=1) as response:
            assert json.load(response) == {"language": "it", "theme": "dark", "quick_actions": ["home:ALL", "system:heaters_off", "system:fans_off", "system:motors_off"], "camera_persistent": False, "adaptive_leveling": False, "printer_name": "CC2"}

        request = urllib.request.Request(
            endpoint, data=b'{"language":"it","theme":"light"}', method="PUT",
            headers={"X-CC2-Request": "1", "Content-Type": "application/json"})
        with urllib.request.urlopen(request, timeout=1) as response:
            assert json.load(response) == {"saved": True}
        assert preferences.read_text(encoding="ascii") == '{"language":"it","theme":"light","quick1":"home:ALL","quick2":"system:heaters_off","quick3":"system:fans_off","quick4":"system:motors_off","camera_persistent":false}\n'
        with urllib.request.urlopen(endpoint, timeout=1) as response:
            assert json.load(response) == {"language": "it", "theme": "light", "quick_actions": ["home:ALL", "system:heaters_off", "system:fans_off", "system:motors_off"], "camera_persistent": False, "adaptive_leveling": False, "printer_name": "CC2"}

        request = urllib.request.Request(
            endpoint, data=b'{"quick1":"page:files","quick2":"light:toggle","quick3":"home:Z","quick4":"page:canvas"}', method="PUT",
            headers={"X-CC2-Request": "1", "Content-Type": "application/json"})
        with urllib.request.urlopen(request, timeout=1) as response:
            assert json.load(response) == {"saved": True}
        with urllib.request.urlopen(endpoint, timeout=1) as response:
            assert json.load(response)["quick_actions"] == ["page:files", "light:toggle", "home:Z", "page:canvas"]

        invalid_quick = urllib.request.Request(
            endpoint, data=b'{"quick1":"console:arbitrary"}', method="PUT",
            headers={"X-CC2-Request": "1", "Content-Type": "application/json"})
        try:
            urllib.request.urlopen(invalid_quick, timeout=1)
            raise AssertionError("unsupported quick action accepted")
        except urllib.error.HTTPError as error:
            assert error.code == 400

        # Any locale code shaped like web/locales/<code>.json is accepted:
        # the backend only stores it, the frontend falls back to English for
        # one it has no translation file for. "fr" is a real, shipped locale.
        request = urllib.request.Request(
            endpoint, data=b'{"language":"fr"}', method="PUT",
            headers={"X-CC2-Request": "1", "Content-Type": "application/json"})
        with urllib.request.urlopen(request, timeout=1) as response:
            assert json.load(response) == {"saved": True}
        with urllib.request.urlopen(endpoint, timeout=1) as response:
            assert json.load(response) == {"language": "fr", "theme": "light", "quick_actions": ["page:files", "light:toggle", "home:Z", "page:canvas"], "camera_persistent": False, "adaptive_leveling": False, "printer_name": "CC2"}

        # Themes are identifiers too (the frontend owns the palettes): lowercase words joined by hyphens.
        for theme in ("dracula", "solarized-light"):
            request = urllib.request.Request(
                endpoint, data=json.dumps({"theme": theme}).encode(), method="PUT",
                headers={"X-CC2-Request": "1", "Content-Type": "application/json"})
            with urllib.request.urlopen(request, timeout=1) as response:
                assert json.load(response) == {"saved": True}
            with urllib.request.urlopen(endpoint, timeout=1) as response:
                stored = json.load(response)
            assert stored["theme"] == theme and stored["language"] == "fr", stored
        for malformed_theme in (b'{"theme":"Dracula"}', b'{"theme":"../x"}', b'{"theme":""}', b'{"theme":"a"}',
                                b'{"theme":"-nord"}', b'{"theme":"nord-"}', b'{"theme":"a--b"}',
                                b'{"theme":"abcdefghijklmnopqrstuvwxyz"}', b'{"theme":"nord2"}'):
            invalid = urllib.request.Request(
                endpoint, data=malformed_theme, method="PUT",
                headers={"X-CC2-Request": "1", "Content-Type": "application/json"})
            try:
                urllib.request.urlopen(invalid, timeout=1)
                raise AssertionError(f"malformed theme accepted: {malformed_theme!r}")
            except urllib.error.HTTPError as error:
                assert error.code == 400
        with urllib.request.urlopen(endpoint, timeout=1) as response:
            assert json.load(response)["theme"] == "solarized-light"  # rejected values change nothing

        for malformed in (b'{"language":"../x"}', b'{"language":""}',
                          b'{"language":"toolongcode"}', b'{"language":"e1"}'):
            invalid = urllib.request.Request(
                endpoint, data=malformed, method="PUT",
                headers={"X-CC2-Request": "1", "Content-Type": "application/json"})
            try:
                urllib.request.urlopen(invalid, timeout=1)
                raise AssertionError(f"malformed language accepted: {malformed!r}")
            except urllib.error.HTTPError as error:
                assert error.code == 400
        shortcuts = ["calibration:shaper", "calibration:hotend", "calibration:bed", "page:control"]
        update = urllib.request.Request(endpoint, data=json.dumps({f"quick{i+1}": action for i, action in enumerate(shortcuts)}).encode(), method="PUT", headers={"X-CC2-Request": "1", "Content-Type": "application/json"})
        with urllib.request.urlopen(update, timeout=1) as response:
            assert json.load(response) == {"saved": True}
        with urllib.request.urlopen(endpoint, timeout=1) as response:
            assert json.load(response)["quick_actions"] == shortcuts
        assert all(action in preferences.read_text() for action in shortcuts)
        # The new shipped languages persist on the printer like existing ones.
        for language in ("pl", "cs"):
            update = urllib.request.Request(endpoint, data=json.dumps({"language": language}).encode(), method="PUT",
                headers={"X-CC2-Request": "1", "Content-Type": "application/json"})
            with urllib.request.urlopen(update, timeout=1) as response:
                assert json.load(response) == {"saved": True}
            with urllib.request.urlopen(endpoint, timeout=1) as response:
                assert json.load(response)["language"] == language
            assert json.loads(preferences.read_text(encoding="ascii"))["language"] == language
        # Persist the camera option while preserving other preferences.
        before = json.loads(preferences.read_text())
        for enabled in (True, False, True):
            update = urllib.request.Request(endpoint, data=json.dumps({"camera_persistent": enabled}).encode(), method="PUT",
                headers={"X-CC2-Request": "1", "Content-Type": "application/json"})
            with urllib.request.urlopen(update, timeout=1): pass
            with urllib.request.urlopen(endpoint, timeout=1) as response:
                assert json.load(response)["camera_persistent"] is enabled
            saved = json.loads(preferences.read_text())
            assert all(saved[k] == v for k, v in before.items() if k != "camera_persistent")
        for invalid in ('"true"', '1', 'null', 'truex'):
            update = urllib.request.Request(endpoint, data=('{"camera_persistent":' + invalid + '}').encode(), method="PUT",
                headers={"X-CC2-Request": "1", "Content-Type": "application/json"})
            try:
                urllib.request.urlopen(update, timeout=1)
                raise AssertionError("invalid camera option accepted")
            except urllib.error.HTTPError as error:
                assert error.code == 400
        # The default bed calibration option: persisted, validated and carried across a restart.
        update = urllib.request.Request(endpoint, data=json.dumps({"adaptive_leveling": True}).encode(), method="PUT",
            headers={"X-CC2-Request": "1", "Content-Type": "application/json"})
        with urllib.request.urlopen(update, timeout=1) as response:
            assert json.load(response) == {"saved": True}
        with urllib.request.urlopen(endpoint, timeout=1) as response:
            assert json.load(response)["adaptive_leveling"] is True
        assert json.loads(preferences.read_text())["adaptive_leveling"] is True
        for invalid in ('"true"', '1', 'null', 'truex'):
            update = urllib.request.Request(endpoint, data=('{"adaptive_leveling":' + invalid + '}').encode(), method="PUT",
                headers={"X-CC2-Request": "1", "Content-Type": "application/json"})
            try:
                urllib.request.urlopen(update, timeout=1)
                raise AssertionError("invalid adaptive leveling option accepted")
            except urllib.error.HTTPError as error:
                assert error.code == 400
        process.terminate(); process.wait(timeout=3)
        process = subprocess.Popen([str(binary), "--port", str(port), "--panda-port", "0",
            "--web-root", str(root), "--config", str(root / "missing.conf"), "--preferences", str(preferences),
            "--spools", str(root / "spools.json")],
            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        for _ in range(30):
            try:
                with urllib.request.urlopen(endpoint, timeout=1) as response:
                    restored_preferences = json.load(response)
                    assert restored_preferences["camera_persistent"] is True
                    assert restored_preferences["adaptive_leveling"] is True
                break
            except OSError: time.sleep(0.1)
        else: raise AssertionError("camera preference not restored after restart")
        # The printer name: kept with a space inside, in the system info, across a restart; the default is not written.
        def put(body):
            return urllib.request.Request(endpoint, data=json.dumps(body).encode(), method="PUT",
                headers={"X-CC2-Request": "1", "Content-Type": "application/json"})
        with urllib.request.urlopen(put({"printer_name": "Farm 07 left"}), timeout=1) as response:
            assert json.load(response) == {"saved": True}
        with urllib.request.urlopen(endpoint, timeout=1) as response:
            got = json.load(response)
            assert got["printer_name"] == "Farm 07 left" and got["camera_persistent"] is True, got
        assert json.loads(preferences.read_text())["printer_name"] == "Farm 07 left"
        info = f"http://127.0.0.1:{port}/api/v1/system/info"
        with urllib.request.urlopen(info, timeout=1) as response:
            assert json.load(response)["printer_name"] == "Farm 07 left"
        with urllib.request.urlopen(f"http://127.0.0.1:{port}/server/info", timeout=1) as response:
            assert json.load(response)["result"]["hostname"] == "CC2"      # what OrcaSlicer reads stays as it was
        for invalid in (" lead", "trail ", "a  b", "a\"b", "", "x" * 25, "<b>", 7):
            try:
                urllib.request.urlopen(put({"printer_name": invalid}), timeout=1)
                raise AssertionError(f"invalid printer name accepted: {invalid!r}")
            except urllib.error.HTTPError as error:
                assert error.code == 400
        process.terminate(); process.wait(timeout=3)
        process = subprocess.Popen([str(binary), "--port", str(port), "--panda-port", "0",
            "--web-root", str(root), "--config", str(root / "missing.conf"), "--preferences", str(preferences),
            "--spools", str(root / "spools.json")],
            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        for _ in range(30):
            try:
                with urllib.request.urlopen(endpoint, timeout=1) as response:
                    assert json.load(response)["printer_name"] == "Farm 07 left"
                break
            except OSError: time.sleep(0.1)
        else: raise AssertionError("printer name not restored after restart")
        with urllib.request.urlopen(put({"printer_name": "CC2"}), timeout=1): pass
        assert "printer_name" not in json.loads(preferences.read_text())
        with urllib.request.urlopen(put({"adaptive_leveling": False}), timeout=1) as response:
            assert json.load(response) == {"saved": True}
        assert "adaptive_leveling" not in json.loads(preferences.read_text())
        with urllib.request.urlopen(endpoint, timeout=1) as response:
            assert json.load(response)["adaptive_leveling"] is False
        print("PASS: persistent UI language, theme, camera and printer name API")
    finally:
        process.terminate()
        process.wait(timeout=3)
