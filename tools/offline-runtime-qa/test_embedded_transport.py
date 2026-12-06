"""NEW bundled SSH boundary tests. Loopback fixture only, no printer/shell."""
from pathlib import Path
import contextlib
import hashlib
import io
import json
import os
import socket
import sys
import threading
import time
import uuid

A = Path(__file__).resolve().parent
RUNTIME = A / 'transport-test-runtime'
sys.path[:0] = [str(RUNTIME / 'vendor'), str(A), str(A.parent / 'private-offline-kit-876/CC2-Control-1.2.31-Offline-PRIVATE')]
import paramiko
import embedded_ssh
import cc2_offline as core
core._QualifiedOpenSSH = core.SSH


class FixtureServer(paramiko.ServerInterface):
    def __init__(self):
        self.commands = {};self.auth_attempts = 0
    def get_allowed_auths(self, username):
        return 'password'
    def check_auth_password(self, username, password):
        self.auth_attempts += 1
        return paramiko.AUTH_SUCCESSFUL if username == 'root' and password == 'synthetic-only-password' else paramiko.AUTH_FAILED
    def check_channel_request(self, kind, channel_id):
        return paramiko.OPEN_SUCCEEDED if kind == 'session' else paramiko.OPEN_FAILED_ADMINISTRATIVELY_PROHIBITED
    def check_channel_exec_request(self, channel, command):
        if not command.startswith(b'fixture:'):
            return False
        self.commands[channel.get_id()] = command
        return True


class Fixture:
    def __init__(self):
        self.socket = socket.socket();self.socket.bind(('127.0.0.1', 0));self.socket.listen(8);self.socket.settimeout(0.2)
        self.port = self.socket.getsockname()[1]
        self.key = paramiko.RSAKey.generate(2048)
        self.closed = False;self.transports = [];self.executed = [];self.servers = []
        self.thread = threading.Thread(target=self.accept, daemon=True);self.thread.start()
    def accept(self):
        while not self.closed:
            try:
                client, address = self.socket.accept()
            except socket.timeout:
                continue
            except OSError:
                break
            assert address[0] == '127.0.0.1'
            threading.Thread(target=self.connection, args=(client,), daemon=True).start()
    def connection(self, client):
        transport = paramiko.Transport(client);transport.add_server_key(self.key)
        server = FixtureServer();self.servers.append(server);self.transports.append(transport)
        try:
            transport.start_server(server=server)
            while transport.is_active() and not self.closed:
                channel = transport.accept(0.2)
                if channel is not None:
                    threading.Thread(target=self.channel, args=(transport, server, channel), daemon=True).start()
        except (paramiko.SSHException, OSError, EOFError):
            pass
        finally:
            transport.close()
    def channel(self, transport, server, channel):
        try:
            until = time.monotonic() + 3
            while channel.get_id() not in server.commands and time.monotonic() < until:
                time.sleep(0.005)
            command = server.commands[channel.get_id()];self.executed.append(command)
            if command == b'fixture:disconnect':
                transport.close();return
            if command == b'fixture:timeout':
                time.sleep(1);return
            if command == b'fixture:duplex':
                channel.sendall(b'prefix-' * 32768)
                channel.sendall_stderr(b'diagnostic-' * 4096)
            digest = hashlib.sha256();size = 0
            while True:
                block = channel.recv(65536)
                if not block:
                    break
                digest.update(block);size += len(block)
            if command == b'fixture:exit125':
                channel.sendall(b'synthetic-refusal\n');channel.send_exit_status(125)
            else:
                channel.sendall((str(size) + ':' + digest.hexdigest() + '\n').encode());channel.send_exit_status(0)
        except (paramiko.SSHException, OSError, EOFError, KeyError):
            pass
        finally:
            channel.close()
    def close(self):
        self.closed = True;self.socket.close()
        for transport in self.transports:
            transport.close()
        self.thread.join(1)


def main():
    assert sys.version_info[:3] == (3, 13, 18)
    assert Path(sys.executable).resolve().is_relative_to(RUNTIME.resolve())
    root = A / ('transport-probe-' + uuid.uuid4().hex)
    root.mkdir(mode=0o700)
    fixture = Fixture();results = [];sessions = []
    packet = A.parent / 'private-offline-kit-876/CC2-Control-1.2.31-Offline-PRIVATE/CC2-Control-1.2.31-All-Profiles-PRIVATE.cc2update'
    expected = hashlib.sha256(packet.read_bytes()).hexdigest()
    assert expected == '876de8caa9499d51d92a8554c415eae4d7b7fa3e63dd23532dab2f788f16c773'
    prompt_counts = {'trust': 0, 'password': 0}
    def ask(_):
        prompt_counts['trust'] += 1;return 'yes'
    def password(_):
        prompt_counts['password'] += 1;return 'synthetic-only-password'
    def client(state='trusted', **kwargs):
        instance = embedded_ssh.EmbeddedSSH('127.0.0.1', core=core, state=root / state, port=fixture.port,
                                          ask=kwargs.get('ask', ask), password=kwargs.get('password', password))
        sessions.append(instance);return instance
    def refused(call, cls):
        try:
            call()
        except cls:
            return
        raise AssertionError('Expected refusal not observed')
    try:
        first = client()
        value = first.run('fixture:echo', b'abc')
        assert value == ('3:' + hashlib.sha256(b'abc').hexdigest() + '\n').encode()
        assert prompt_counts == {'trust': 1, 'password': 1}
        results.append('first_host_key_explicit_trust_then_auth_and_exact_bytes')
        diagnostic = io.StringIO()
        with contextlib.redirect_stderr(diagnostic):
            value = first.run('fixture:duplex', packet.read_bytes(), timeout=60)
        assert value == b'prefix-' * 32768 + (str(packet.stat().st_size) + ':' + expected + '\n').encode()
        assert diagnostic.getvalue() == 'diagnostic-' * 4096
        assert prompt_counts == {'trust': 1, 'password': 1}
        results.append('same_signed_33MB_payload_full_duplex_stdout_stderr_no_deadlock')
        assert first.run('fixture:exit125', accepted_codes=(0, 125)) == b'synthetic-refusal\n'
        refused(lambda: first.run('fixture:exit125'), core.Refused)
        results.append('qualified_accept_codes_and_nonaccepted_refusal_no_retry')
        second = client()
        second.run('fixture:echo', b'known')
        assert prompt_counts == {'trust': 1, 'password': 2}
        results.append('known_host_key_reused_without_trust_bypass')
        changed = paramiko.RSAKey.generate(2048)
        refused(lambda: second._verify_host_key(changed), core.Refused)
        assert prompt_counts == {'trust': 1, 'password': 2}
        results.append('changed_host_key_refused_without_password_or_overwrite')
        before = len(fixture.executed)
        denied = client('denied', ask=lambda _: 'no', password=lambda _: (_ for _ in ()).throw(AssertionError('Password requested before trust')))
        refused(lambda: denied.run('fixture:echo'), core.Refused)
        assert len(fixture.executed) == before
        results.append('untrusted_host_refused_before_password_and_commands')
        wrong = client(password=lambda _: 'wrong-synthetic-password')
        refused(lambda: wrong.run('fixture:echo'), core.Refused)
        assert len(fixture.executed) == before
        results.append('failed_authentication_sends_no_command_and_does_not_retry')
        lost = client()
        refused(lambda: lost.run('fixture:disconnect'), core.WriteUncertain)
        assert lost.executed_commands == 1
        refused(lambda: lost.run('fixture:echo'), core.WriteUncertain)
        assert lost.executed_commands == 1
        results.append('uncertain_transport_never_reconnects_or_repeats_a_write')
        late = client()
        refused(lambda: late.run('fixture:timeout', timeout=0.1), core.WriteUncertain)
        assert late.executed_commands == 1
        results.append('bounded_timeout_without_automatic_retry')
        malformed = root / 'malformed';malformed.mkdir(mode=0o700)
        (malformed / 'ssh-host-keys.json').write_text('broken')
        if os.name == 'posix':
            (malformed / 'ssh-host-keys.json').chmod(0o600)
        invalid = client('malformed', password=lambda _: (_ for _ in ()).throw(AssertionError('Password requested for invalid trust store')))
        refused(lambda: invalid.run('fixture:echo'), core.Refused)
        results.append('malformed_local_trust_store_refused_before_authentication')
        for file in root.rglob('*'):
            if file.is_file():
                assert b'synthetic-only-password' not in file.read_bytes()
        results.append('no_password_saved_in_local_trust_files')
        result = dict(status='NEW_BUNDLED_SSH_TRANSPORT_WINDOWS_RUNTIME_LOOPBACK_CHECKS_PASSED',
                      cases=results, tests=len(results), runtime=sys.version, runtime_executable=sys.executable,
                      paramiko=paramiko.__version__, packet_sha256=expected,
                      backend_sha256=hashlib.sha256((A / 'embedded_ssh.py').read_bytes()).hexdigest(),
                      wrapper_sha256=hashlib.sha256((A / 'cc2_autonomous.py').read_bytes()).hexdigest(),
                      old_feature_or_ARM_matrices_repeated=False,
                      loopback_fixture_only=True, real_printer_accessed=False,
                      firmware_or_journal_or_credentials_or_calibrations_or_Canvas_changed=False,
                      automatic_reboot=False, public_release_allowed=False)
        (A / 'transport-test-result.json').write_text(json.dumps(result, indent=2) + '\n')
        print(result['status']);print('NEW_TRANSPORT_CASES=' + str(len(results)))
    finally:
        for instance in sessions:
            instance.close()
        fixture.close()


if __name__ == '__main__':
    main()
