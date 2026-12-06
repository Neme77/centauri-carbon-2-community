"""Bundled SSH transport for the unchanged qualified CC2 client engine.

This PC-only adapter never invokes an installed SSH program or shell. Host keys
require explicit trust and cannot be silently replaced. Passwords stay in memory.
"""
import base64
import getpass
import hashlib
import ipaddress
import json
import os
from pathlib import Path
import socket
import sys
import time
import uuid
import paramiko


class EmbeddedSSH:
    def __init__(self, host, *, core, state, port=22, ask=input, password=getpass.getpass):
        self.host = str(ipaddress.IPv4Address(host))
        self.core, self.state, self.port = core, Path(state), port
        self.ask, self.password = ask, password
        self.transport = None
        self.executed_commands = 0

    def _safe(self, path):
        for item in (path, *path.parents):
            if item.is_symlink():
                raise self.core.Refused('Linked local SSH trust store; no connection admitted.')

    def _known(self):
        self._safe(self.state)
        if not self.state.exists():
            self.state.mkdir(mode=0o700)
        if not self.state.is_dir():
            raise self.core.Refused('Invalid local SSH trust directory.')
        path = self.state / 'ssh-host-keys.json'
        self._safe(path)
        if not path.exists():
            return path, {}, None
        info = path.stat()
        if not path.is_file() or info.st_nlink != 1 or info.st_size > 65536:
            raise self.core.Refused('Invalid local SSH trust file.')
        if os.name == 'posix' and (info.st_uid != os.getuid() or info.st_mode & 0o077):
            raise self.core.Refused('Local SSH trust file permissions require review.')
        raw = path.read_bytes()
        try:
            data = json.loads(raw)
            if not isinstance(data, dict):
                raise ValueError()
            for name, row in data.items():
                if not isinstance(name, str) or not isinstance(row, dict) or set(row) != {'type', 'key'}:
                    raise ValueError()
                if not all(isinstance(v, str) for v in row.values()):
                    raise ValueError()
                base64.b64decode(row['key'], validate=True)
        except (ValueError, TypeError):
            raise self.core.Refused('Malformed local SSH trust file; retained for review.') from None
        return path, data, raw

    def _verify_host_key(self, key):
        path, known, raw = self._known()
        identity = self.host if self.port == 22 else '[' + self.host + ']:' + str(self.port)
        actual = {'type': key.get_name(), 'key': key.get_base64()}
        if identity in known:
            if known[identity] != actual:
                raise self.core.Refused('SSH host key changed. Retain the report; no password or command was sent. Verify the printer identity before replacing any trust record.')
            return
        fingerprint = 'SHA256:' + base64.b64encode(hashlib.sha256(key.asbytes()).digest()).decode().rstrip('=')
        print('New printer SSH key:', identity, key.get_name(), fingerprint)
        if self.ask('Type yes to trust this printer key: ').strip() != 'yes':
            raise self.core.Refused('SSH key was not trusted; no password or command was sent.')
        lock = self.state / 'ssh-host-keys.lock'
        self._safe(lock)
        fd = os.open(lock, os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o600)
        try:
            current_path, current, current_raw = self._known()
            if current_path != path or current_raw != raw:
                raise self.core.Refused('SSH trust store changed during confirmation; no automatic retry.')
            current[identity] = actual
            temp = self.state / ('host-keys-' + uuid.uuid4().hex + '.tmp')
            temp_fd = os.open(temp, os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o600)
            with os.fdopen(temp_fd, 'w', encoding='utf8') as output:
                json.dump(current, output, sort_keys=True);output.write('\n');output.flush();os.fsync(output.fileno())
            os.replace(temp, path)
        finally:
            os.close(fd)
            lock.unlink()

    def _connect(self):
        if self.transport is not None:
            if self.transport.is_active() and self.transport.is_authenticated():
                return self.transport
            raise self.core.WriteUncertain('SSH connection ended. No reconnect or write retry was attempted; retain the report.')
        transport = None
        try:
            connection = socket.create_connection((self.host, self.port), timeout=15)
            transport = paramiko.Transport(connection)
            transport.start_client(timeout=15)
            self._verify_host_key(transport.get_remote_server_key())
            secret = self.password('Printer root SSH password (memory only): ')
            try:
                transport.auth_password('root', secret, fallback=False)
            finally:
                secret = ''
            if not transport.is_authenticated():
                raise self.core.Refused('SSH authentication refused; no command sent.')
            transport.set_keepalive(10)
            self.transport = transport
            return transport
        except self.core.Refused:
            if transport is not None:
                transport.close()
            raise
        except (paramiko.SSHException, OSError, EOFError) as error:
            if transport is not None:
                transport.close()
            # Do not log exception internals, connection state or credentials.
            raise self.core.Refused('SSH handshake/authentication failed (' + type(error).__name__ + '); no command sent or retry attempted.') from None

    def run(self, command, data=None, timeout=900, accepted_codes=(0,)):
        transport = self._connect()
        channel = None
        try:
            channel = transport.open_session(timeout=15)
            channel.exec_command(command)
            self.executed_commands += 1
            channel.settimeout(0.0)
            outgoing = memoryview(data if data is not None else b'')
            at = 0;write_closed = False
            output = bytearray();errors = bytearray()
            until = time.monotonic() + timeout
            while True:
                moved = False
                if at < len(outgoing) and channel.send_ready():
                    try:
                        size = channel.send(outgoing[at:at + 65536])
                    except socket.timeout:
                        size = 0
                    if size:
                        at += size;moved = True
                if at == len(outgoing) and not write_closed:
                    channel.shutdown_write();write_closed = True
                while channel.recv_ready():
                    block = channel.recv(65536)
                    if not block:
                        break
                    output.extend(block);moved = True
                    if len(output) > 8 * 1024 * 1024:
                        raise self.core.WriteUncertain('SSH report exceeded its bound; no automatic retry.')
                while channel.recv_stderr_ready():
                    block = channel.recv_stderr(65536)
                    if not block:
                        break
                    errors.extend(block);moved = True
                    if len(errors) > 1024 * 1024:
                        raise self.core.WriteUncertain('SSH diagnostic exceeded its bound; no automatic retry.')
                if channel.exit_status_ready() and not channel.recv_ready() and not channel.recv_stderr_ready():
                    break
                if time.monotonic() >= until:
                    raise self.core.WriteUncertain('SSH operation timed out; no automatic retry. Retain the report and stage.')
                if not transport.is_active() or channel.closed:
                    raise self.core.WriteUncertain('SSH transport ended before a complete result; no automatic retry.')
                if not moved:
                    time.sleep(0.005)
            code = channel.recv_exit_status()
            if code < 0:
                raise self.core.WriteUncertain('SSH ended without a remote exit status; no automatic reconnect or write retry. Retain the report and stage.')
            if errors:
                sys.stderr.write(errors.decode('utf8', 'replace'));sys.stderr.flush()
            if code not in accepted_codes:
                raise self.core.Refused('SSH operation stopped (' + str(code) + '); no automatic retry.')
            return bytes(output)
        except (paramiko.SSHException, OSError, EOFError):
            raise self.core.WriteUncertain('SSH transfer/result was interrupted; no automatic retry. Retain the report and stage.') from None
        finally:
            if channel is not None:
                channel.close()

    def script(self, script, completion=False, arguments=()):
        # Reuse the qualified argument validation and exact remote command text.
        return self.core._QualifiedOpenSSH.script(self, script, completion, arguments)

    def command(self, script, data=None):
        return self.core._QualifiedOpenSSH.command(self, script, data)

    def close(self):
        if self.transport is not None:
            self.transport.close()
