#!/usr/bin/env python3
"""Only the new bed PID duration and unchanged-deadline boundaries."""
import os
import pathlib
import shlex
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix="cc2-pid-timeout-") as temporary:
    binary = pathlib.Path(temporary) / "test-pid-timeout"
    subprocess.run([
        "cc", "-O2", "-std=c11", "-Wall", "-Wextra", "-Wpedantic", "-Werror",
        "-D_POSIX_C_SOURCE=200809L", "-pthread",
        *shlex.split(os.environ.get("CC2_TEST_CFLAGS", "")),
        str(ROOT / "tests/test_pid_console_timeout.c"), "-o", str(binary),
    ], check=True)
    subprocess.run([str(binary)], check=True)
