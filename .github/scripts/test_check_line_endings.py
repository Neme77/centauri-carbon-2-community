"""Self-test for check-line-endings.py on a throwaway Git repository."""

import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

SCRIPT = Path(__file__).resolve().with_name("check-line-endings.py")


class LineEndingCheck(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.repo = Path(self.tmp.name)
        self.git("init", "-q", "-b", "develop")
        # Store bytes exactly as written, like the -text trees of this repository.
        (self.repo / ".gitattributes").write_bytes(b"* -text\n")
        self.write("crlf.c", b"int a;\r\nint b;\r\n")
        self.write("lf.sh", b"#!/bin/sh\necho ok\n")
        self.write("mixed.py", b"a = 1\r\nb = 2\n")
        self.write("image.bin", b"\0\1\2\r\n")
        self.commit("base")
        self.git("tag", "base")

    def tearDown(self):
        self.tmp.cleanup()

    def git(self, *args):
        env = {**os.environ, "GIT_CONFIG_GLOBAL": os.devnull, "GIT_CONFIG_NOSYSTEM": "1"}
        subprocess.run(["git", "-c", "core.autocrlf=false", "-c", "user.name=t", "-c", "user.email=t@example.invalid", *args],
                       cwd=self.repo, env=env, check=True, capture_output=True)

    def write(self, name, data):
        (self.repo / name).write_bytes(data)

    def commit(self, message):
        self.git("add", "-A")
        self.git("commit", "-q", "--allow-empty", "-m", message)

    def check(self, *args):
        env = {k: v for k, v in os.environ.items() if k != "GITHUB_ACTIONS"}
        return subprocess.run([sys.executable, str(SCRIPT), "base", *args], cwd=self.repo, env=env,
                              capture_output=True, text=True)

    def test_edit_keeping_endings_passes(self):
        self.write("crlf.c", b"int a;\r\nint c;\r\n")
        self.write("lf.sh", b"#!/bin/sh\necho changed\n")
        self.commit("edit")
        result = self.check()
        self.assertEqual(result.returncode, 0, result.stdout)

    def test_crlf_to_lf_fails(self):
        self.write("crlf.c", b"int a;\nint b;\n")
        self.commit("flip")
        result = self.check()
        self.assertEqual(result.returncode, 1)
        self.assertIn("crlf.c: whole file converted from CRLF to LF", result.stdout)

    def test_lf_to_crlf_fails(self):
        self.write("lf.sh", b"#!/bin/sh\r\necho ok\r\n")
        self.commit("flip")
        result = self.check()
        self.assertEqual(result.returncode, 1)
        self.assertIn("lf.sh: whole file converted from LF to CRLF", result.stdout)

    def test_rename_with_flip_fails(self):
        (self.repo / "crlf.c").unlink()
        self.write("renamed.c", b"int a;\nint b;\n")
        self.commit("rename")
        result = self.check()
        self.assertEqual(result.returncode, 1)
        self.assertIn("renamed.c", result.stdout)

    def test_mixed_and_new_and_binary_only_warn(self):
        self.write("mixed.py", b"a = 1\nb = 2\n")
        self.write("crlf.c", b"int a;\r\nint b;\nint c;\n")
        self.write("image.bin", b"\0\1\2\n")
        self.write("new.txt", b"new\n")
        self.commit("mixed")
        result = self.check()
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertIn("WARNING: mixed.py", result.stdout)
        self.assertIn("WARNING: crlf.c", result.stdout)
        self.assertNotIn("image.bin", result.stdout)
        self.assertNotIn("new.txt", result.stdout)

    def test_fix_restores_base_endings(self):
        self.write("crlf.c", b"int a;\nint b;\nint c;\n")
        self.commit("flip")
        self.assertEqual(self.check("--fix").returncode, 0)
        self.assertEqual((self.repo / "crlf.c").read_bytes(), b"int a;\r\nint b;\r\nint c;\r\n")
        self.commit("fixed")
        self.assertEqual(self.check().returncode, 0)


if __name__ == "__main__":
    unittest.main()
