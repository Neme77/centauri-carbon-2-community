"""One NEW OS/CPU runtime+SSH composition; no firmware packet or printer needed."""
from pathlib import Path
import ast
import hashlib
import importlib.util
import json
import os
import platform
import socket
import subprocess
import sys
import tarfile
import tempfile
import threading
import time
import urllib.request
import zipfile

A = Path(__file__).resolve().parent


def sha(value):
    return hashlib.sha256(value).hexdigest()


def child(root, target):
    assert sys.version_info[:3] == (3, 13, 18)
    assert Path(sys.executable).resolve().is_relative_to(root.resolve())
    sys.path[:0] = [str(root / 'vendor'), str(A), str(A / 'core')]
    import paramiko
    import embedded_ssh
    import cc2_offline as core
    core._QualifiedOpenSSH = core.SSH
    # Reuse the exact fixture class bodies from the Windows test; no original
    # test matrix is replayed. Only this native OS/CPU composition is new.
    tree = ast.parse((A / 'test_embedded_transport.py').read_bytes())
    chosen = [node for node in tree.body if isinstance(node, ast.ClassDef) and node.name in ('FixtureServer', 'Fixture')]
    assert len(chosen) == 2
    ns = dict(paramiko=paramiko, socket=socket, threading=threading, time=time, hashlib=hashlib)
    exec(compile(ast.Module(body=chosen, type_ignores=[]), '<reused-loopback-fixture>', 'exec'), ns)
    fixture = ns['Fixture']()
    client = embedded_ssh.EmbeddedSSH('127.0.0.1', core=core, state=root / 'qa-state', port=fixture.port,
                                    ask=lambda _: 'yes', password=lambda _: 'synthetic-only-password')
    try:
        payload = bytes(range(256)) * 16384
        expected = (str(len(payload)) + ':' + sha(payload) + '\n').encode()
        assert client.run('fixture:echo', payload, timeout=60) == expected
        assert client.executed_commands == 1
        expected_os, expected_cpu = {'Linux-x64': ('Linux', 'x86_64'), 'Linux-ARM64': ('Linux', 'aarch64'),
                                     'macOS-Intel': ('Darwin', 'x86_64'), 'macOS-AppleSilicon': ('Darwin', 'arm64')}[target]
        assert platform.system() == expected_os and platform.machine().lower() == expected_cpu
        report = dict(status='NEW_NATIVE_PORTABLE_RUNTIME_AND_EMBEDDED_SSH_COMPOSITION_PASSED', target=target,
                      actual_system=platform.system(), actual_machine=platform.machine(), Python=platform.python_version(),
                      executable=sys.executable, paramiko=paramiko.__version__, payload_bytes=len(payload), payload_sha256=sha(payload),
                      backend_sha256=sha((A / 'embedded_ssh.py').read_bytes()), qualified_core_sha256=sha((A / 'core/cc2_offline.py').read_bytes()),
                      bundled_runtime_and_vendor_only=True, system_Python_or_OpenSSH_used_for_operation=False,
                      actual_loopback_SSH_session_and_binary_payload_verified=True, printer_accessed=False,
                      old_feature_matrix_repeated=False, physical_hardware_proven=False,
                      automatic_reboot=False, firmware_packet_uploaded_to_CI=False)
        (A / ('native-' + target + '-result.json')).write_text(json.dumps(report, indent=2) + '\n')
        print(json.dumps(report, indent=2), flush=True)
    finally:
        client.close();fixture.close()


def parent(target):
    spec = json.loads((A / 'dependency-inputs.json').read_text())[target]
    root = Path(tempfile.mkdtemp(prefix='cc2-autonomous-qa-')).resolve()
    def download(item):
        name = Path(item['file']).name
        dest = root / name
        url = item.get('upstream_url')
        assert url.startswith(('https://github.com/astral-sh/python-build-standalone/releases/download/', 'https://files.pythonhosted.org/'))
        with urllib.request.urlopen(urllib.request.Request(url, headers={'User-Agent':'CC2-native-runtime-QA'}), timeout=120) as response:
            body = response.read(150 * 1024 * 1024)
        assert len(body) == item['bytes'] and sha(body) == item['sha256']
        dest.write_bytes(body)
        return dest
    runtime = download(spec['runtime'])
    with tarfile.open(runtime) as tar:
        # Official archive hash checked above; the data filter also enforces
        # relative links and extraction boundaries on the native QA runner.
        tar.extractall(root / 'runtime', filter='data')
    vendor = root / 'vendor';vendor.mkdir()
    for item in spec['wheels']:
        wheel = download(item)
        with zipfile.ZipFile(wheel) as z:
            for entry in z.infolist():
                assert not entry.filename.startswith('/') and '..' not in entry.filename.split('/')
            z.extractall(vendor)
    exe = root / 'runtime/python/bin/python3'
    env = dict(os.environ, PATH='', PYTHONPATH='/nonexistent/cc2-path', PYTHONHOME='/nonexistent/cc2-home')
    result = subprocess.run([str(exe), '-I', '-S', '-B', str(A / 'native_foreign_smoke.py'), '--child', str(root), target],
                            env=env, timeout=120)
    assert result.returncode == 0


if __name__ == '__main__':
    if sys.argv[1] == '--child':
        child(Path(sys.argv[2]), sys.argv[3])
    else:
        parent(sys.argv[1])
