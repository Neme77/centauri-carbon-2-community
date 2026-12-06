#!/usr/bin/env python3
"""Private offline client. All remote actions are disabled until proof approval.
Python 3.10+ standard library; native OpenSSH owns interactive SSH authentication.
"""
from __future__ import annotations
import argparse, getpass, hashlib, http.client, io, ipaddress, json, os, re
import shlex, shutil, subprocess, sys, tarfile, time, uuid
import legacy_support
from pathlib import Path, PurePosixPath

ROOT = Path(__file__).resolve().parent
APP129 = '29cba60c7ac3e46368d58ad16f59e89c21b17c4b88c87e1021c7f8162d4b55d1'
APP130 = '6c805fe9c9d4beaa7c2c5354bf08660890be33979ff889bc5d22aba01acbed06'
INITIAL = '5140e88e6a62e7647aedffc5bc81e8e83448f0034d5ceead6174f1033af0e419'
TARGET = '8b848aae5cf3410856f02cdd9db438bc362121957dd4a0ba14036c55bb1e786e'
MANAGER130 = '918b5cb987a17bcf12bee8042e88cf3f0f4f46b63b52dbb256c234eb7a8beb91'
TRANSITION = 'eb82a314c0c8750a2cc6ecd5477b808fc90ab1480d258b5e83fad46c9b196c99'
VERIFIER = '44f5e400c7ea6dd5563af7c594beb0ed1a23ec880e15a79ac438f9315cba72b4'
RUNNERS = frozenset(('910877256b01bda1ec7865fd3c4948ffd287f46f195574a117c001371bb3035b', 'f108464d0f5fbefc41a38bbab67c0bec42e609a27bf0f9b16bbce407ff67b8ad'))
LEGACY_RUNNER = '9b0aee40698d928165dc38e127b398b4fc5d634e78e44ea813713647f7855ff5'
DOWNLOADER = '1bc364189ca11461633656f44ab11cb9e2177b99e8fc2a7e6cfc0948c7ef0cdd'
NATIVE = '768a9e8c307d2398dc486be3a3ca8dfa6e9265677627d133f03b6914a1a34e59'
APP444='1cfce43da4c161e194f3cfa5636d62b782b1269abbb6856be59521edc150175f'
MANAGED_APPS=frozenset((APP130,'8362ee966be217fef3b4b803427d15e2bfae2a2f0bba7b828c18fd999448bd8e','8c072aa323900c749da6566307b903ea7b0a66d132313296b79c85c4605dd766'))
SOURCE_MANAGERS={'64b6114bb9f4c7cbcfa79081b7a56ec1f383b1c63356dedcd9f45c5c40f5c66f':'published-444','9e3d90541071eaefec7d44e4f0f8faa9053ce2f470cd30abe691f4a0341d9202':'universal07-pre-hu',MANAGER130:'published-universal07-hu'}
MANAGER_PATH = '/opt/usr/cc2-managed-bell-v1/cc2-control'
TRANSITION_PATH = '/opt/usr/cc2-transition-6bea668f2fac296e/cc2-control'
VERIFIER_PATH = '/opt/inst/cc2-control/cc2-update-worker'
PROOF_KINDS = frozenset(('signed-envelope', 'partial130-five-arm', 'initial5140-check', 'partial130-entry-check'))
HEX64 = re.compile(r'[0-9a-f]{64}\Z')
TOKEN = re.compile(r'[0-9a-f]{32}\Z')
BOOT = re.compile(r'[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}\Z')
FINAL_MANAGERS = frozenset(('c574fc033398b1bc8c2d49392b7cd69811c83b2d2e5594ff4f4e10d89603f56a', 'cd70154e4a357d2d49f941bace779fc903d1fca1db4d48893e939c9b53d566e8', '93687e35472e533220c2990b87f827685b17304d0291c46f460c3d692d35fb6c'))

class Refused(RuntimeError): pass
class WriteUncertain(Refused): pass
class FinalProofRefused(Refused): pass

def digest(data: bytes) -> str: return hashlib.sha256(data).hexdigest()
def file_digest(path: Path) -> str:
    with path.open('rb') as f: return hashlib.file_digest(f, 'sha256').hexdigest() if hasattr(hashlib, 'file_digest') else digest(f.read())
def field(obj, dotted):
    for key in dotted.split('.'):
        if not isinstance(obj, dict) or key not in obj: raise Refused('Qualification proof field missing.')
        obj = obj[key]
    return obj

def local_file(root: Path, relative: str) -> Path:
    if not isinstance(relative, str) or not re.fullmatch(r'[A-Za-z0-9_./-]+', relative): raise Refused('Invalid local artifact path.')
    p = PurePosixPath(relative)
    if p.is_absolute() or any(v in ('.','..','') for v in relative.split('/')): raise Refused('Artifact escapes the kit directory.')
    target = root.joinpath(*p.parts)
    if any(v.is_symlink() for v in (target, *target.parents) if v != root.parent) or not target.is_file() or root.resolve() not in target.resolve().parents: raise Refused('Artifact missing or linked outside the kit.')
    return target

def qualification(root, spec, required_binding):
    if not isinstance(spec, dict) or not HEX64.fullmatch(str(spec.get('sha256', ''))): raise Refused('Qualification proof identity missing.')
    p = local_file(root, spec.get('file'))
    if file_digest(p) != spec['sha256']: raise Refused('Qualification proof file changed.')
    proof = json.loads(p.read_text(encoding='utf-8-sig'))
    status = spec.get('expected_status', '')
    if not isinstance(status, str) or not re.fullmatch(r'[A-Z0-9_]*(?:PASSED|VERIFIED)[A-Z0-9_]*', status) or re.search(r'PENDING|NOT_PASSED|FAILED|PREPARATION', status): raise Refused('Non-final qualification proof status.')
    bindings = spec.get('bindings')
    if proof.get('status') != status or not isinstance(bindings, list) or not bindings: raise Refused('Qualification proof is not final or not bound to the artifact.')
    bound = []
    for binding in bindings:
        if not isinstance(binding, dict) or set(binding) != {'field', 'equals'} or field(proof, binding['field']) != binding['equals']: raise Refused('Qualification proof binding differs.')
        bound.append(binding['equals'])
    if any(v not in bound for v in required_binding): raise Refused('Qualification proof does not bind this exact artifact.')

def validate_manifest(root: Path, data: dict) -> dict:
    # This gate precedes every SSH/HTTP operation, including read-only checks.
    if data.get('schema') != 1 or data.get('state') != 'APPROVED' or data.get('approved') is not True:
        raise Refused('Operational use is PENDING: final signed envelope and required ARM/entry proofs have not been approved. --self-test is local only.')
    packet = data.get('packet', {})
    if not HEX64.fullmatch(str(packet.get('sha256', ''))) or type(packet.get('bytes')) is not int or not 1108 <= packet['bytes'] <= 33555540: raise Refused('Invalid signed packet identity.')
    path = local_file(root, packet.get('file'))
    if path.stat().st_size != packet['bytes'] or file_digest(path) != packet['sha256']: raise Refused('Signed packet bytes differ from the approved artifact.')
    if packet.get('version') != '1.2.31' or packet.get('verifier_sha256') != VERIFIER: raise Refused('Unsupported packet/verifier policy.')
    proofs = data.get('proofs', {})
    if not isinstance(proofs, dict) or set(proofs) != PROOF_KINDS: raise Refused('Signed envelope, five partial130 ARM cases and both focused entry proofs are required.')
    for kind in sorted(PROOF_KINDS):
        route = 'initial5140' if kind == 'initial5140-check' else 'partial130'
        required = packet['sha256'] if kind == 'signed-envelope' else data.get('recovery', {}).get(route, {}).get('module_sha256')
        if not isinstance(required, str) or not HEX64.fullmatch(required): raise Refused('Recovery qualification identity missing.')
        qualification(root, proofs[kind], [required])
    source = local_file(root, data.get('source_collector', {}).get('file'))
    if file_digest(source) != data['source_collector'].get('sha256'): raise Refused('Source collector changed.')
    if data.get('source_collector', {}).get('protocol') != 'CC2_SOURCE_V1': raise Refused('Unsupported source collector protocol.')
    qualification(root,data['source_collector'].get('qualification'),[packet['sha256'],data['source_collector']['sha256'],'original-tina-arm'])
    if not isinstance(data.get('completion'),dict) or not data['completion']: raise Refused('A qualified exact completion collector is required before remote access.')
    for key, spec in data.get('completion', {}).items():
        if key=='legacy129':
            hashes=[packet['sha256']]
            if spec.get('protocol')!='LEGACY129_V1':raise Refused('Unknown legacy completion protocol.')
            for name in ('collector','ready','inventory','personal'):
                leaf=spec.get(name,{})
                p=local_file(root,leaf.get('file'))
                if file_digest(p)!=leaf.get('sha256') or re.search(rb'@[A-Z_]+@',p.read_bytes()):raise Refused('Legacy collector is changed or not rendered for the approved packet.')
                hashes.append(leaf['sha256'])
            qualification(root,spec.get('qualification'),hashes)
            continue
        p = local_file(root, spec.get('file'))
        if file_digest(p) != spec.get('sha256') or spec.get('protocol') != 'BETA_V1' or key != 'managed130': raise Refused('This route has no implemented qualified raw-receipt completion protocol. Legacy129 remains blocked pending its own collector.')
        hashes=[packet['sha256'],spec['sha256']]
        for name in ('ready','inventory','personal'):
            leaf=spec.get(name,{});p=local_file(root,leaf.get('file'))
            if file_digest(p)!=leaf.get('sha256') or re.search(rb'@[A-Z_]+@',p.read_bytes()):raise Refused('A shared preservation collector is changed or not rendered.')
            hashes.append(leaf['sha256'])
        qualification(root, spec.get('qualification'), hashes)
        if spec.get('literal_replacements'): raise Refused('Completion collector must be approved in its final exact form; runtime substitutions are refused.')
    data = dict(data); data['_packet_path'] = path; data['_source_path'] = source
    return data

def parse_source(text: str) -> dict:
    if re.search(r'^SOURCE_REFUSED',text,re.M):raise Refused('Source collector refused unsafe or unknown updater metadata.')
    if len(text) > 1024 * 1024 or text.count('CC2_SOURCE_V1') != 1 or text.count('CC2_SOURCE_COMPLETE') != 1: raise Refused('Source observation incomplete.')
    result = {'processes': [], 'files': {}, 'args': {}, 'leases': [], 'current': None, 'status': None, 'health': None, 'boot': None,'store_root':None,'current_state':None}
    for line in text.splitlines():
        if line.startswith('STORE_ROOT='):
            if result['store_root']is not None or line[11:]not in ('ABSENT','PRIVATE'):raise Refused('Update store identity is invalid.')
            result['store_root']=line[11:]
        elif line.startswith('CURRENT_STATE='):
            if result['current_state']is not None or line[14:]not in ('ABSENT','VALID'):raise Refused('Current pointer identity is invalid.')
            result['current_state']=line[14:]
        elif line.startswith('BOOT '):
            if result['boot'] is not None or not BOOT.fullmatch(line[5:]): raise Refused('Kernel identity missing or malformed.')
            result['boot'] = line[5:]
        elif line.startswith('FILE_SHA '):
            m = re.fullmatch(r'FILE_SHA ([0-9a-f]{64}) (/opt/[A-Za-z0-9_./-]+)', line)
            if not m or (m[2] in result['files'] and result['files'][m[2]] != m[1]): raise Refused('Contradictory source file identity.')
            result['files'][m[2]] = m[1]
        elif line.startswith('PROCESS '):
            m = re.fullmatch(r'PROCESS ([0-9]+) ([0-9]+) ([0-9a-f]{64}) (/opt/[A-Za-z0-9_./-]+)', line)
            if not m: raise Refused('Malformed process identity.')
            result['processes'].append({'pid': int(m[1]), 'start': int(m[2]), 'sha256': m[3], 'path': m[4]})
        elif line.startswith('ARG '):
            m = re.fullmatch(r'ARG ([0-9]+) (--[a-z-]+) (EMPTY|/opt/[A-Za-z0-9_./-]+)', line)
            if not m: raise Refused('Invalid updater argument.')
            k = (int(m[1]), m[2])
            if k in result['args']: raise Refused('Duplicate updater argument.')
            result['args'][k] = '' if m[3] == 'EMPTY' else m[3]
        elif line.startswith('LEASE_PRESENT '): result['leases'].append(line[14:])
        elif line.startswith('CURRENT '):
            if result['current'] is not None or not TOKEN.fullmatch(line[8:]): raise Refused('Invalid current job pointer.')
            result['current'] = line[8:]
        elif line.startswith('RAW_STATUS '):
            if result['status'] is not None: raise Refused('Duplicate current status.')
            result['status'] = json.loads(line[11:])
        elif line.startswith('HEALTH '):
            if result['health'] is not None: raise Refused('Duplicate health response.')
            result['health'] = json.loads(line[7:])
    pids = [p['pid'] for p in result['processes']]
    if len(set(pids)) != len(pids) or any(p['pid'] < 2 or p['start'] < 1 for p in result['processes']): raise Refused('Invalid/duplicate process set.')
    if result['boot'] is None: raise Refused('Kernel identity is unavailable.')
    if result['store_root']is None or result['current_state']is None:raise Refused('Update-store/current absence or private identity is not proven.')
    if result['current_state']=='VALID':
        st=result['status']
        if result['store_root']!='PRIVATE' or result['current']is None or not isinstance(st,dict) or not {'phase','pid'}<=set(st) or not set(st)<={'phase','pid','started'} or type(st.get('pid'))is not int or st['pid']<0 or ('started'in st and(type(st['started'])is not int or st['started']<0)):raise Refused('Selected current status is missing or malformed.')
    elif result['current']is not None or result['status']is not None:raise Refused('Current absence contradicts the selected job.')
    return result

def source_fingerprint(s):
    # Uptime, message counters and load change normally. They are not file/process identities.
    stable = {k: s.get(k) for k in ('boot', 'processes', 'files', 'leases', 'current', 'status','store_root','current_state')}
    stable['args'] = sorted([pid, flag, value] for (pid, flag), value in s['args'].items())
    stable['processes'] = sorted(stable['processes'], key=lambda p:p['pid'])
    return digest(json.dumps(stable, sort_keys=True).encode())

def classify_source(s: dict) -> str:
    if s.get('leases'): raise Refused('An update/maintenance lease is present; retain all state.')
    if s.get('current') and (not isinstance(s.get('status'), dict) or s['status'].get('phase') not in ('complete', 'failed', 'interrupted', 'reconciled', 'ready')): raise Refused('Current updater state is active or unknown.')
    health = s.get('health')
    if not isinstance(health, dict) or health.get('service') != 'cc2-control' or health.get('mode') != 'protected-control' or any(health.get(k) is not True for k in ('mqtt_connected', 'mqtt_registered', 'snapshot_received')): raise Refused('Current native/MQTT health is not ready.')
    procs = s['processes']; apps = [p for p in procs if p['path'] != MANAGER_PATH and p['path'] != TRANSITION_PATH]
    if len(apps) != 1: raise Refused('One exact active application is required.')
    app = apps[0]; a = s['args']; files = s['files']; others = [p for p in procs if p is not app]
    # These defaults apply only after identifying the exact published binary.
    # An explicit empty argument is an intentional disabled gate, never a default.
    known_defaults=app['sha256'] in (APP444,APP129,APP130)
    verifier = a.get((app['pid'], '--update-verifier'), '/opt/usr/cc2-control/cc2-update-worker' if known_defaults else None)
    runner = a.get((app['pid'], '--update-runner'), '/opt/usr/cc2-control/update-runner.sh' if known_defaults else None)
    updates_root = a.get((app['pid'], '--updates-root'), '/opt/usr/cc2-control-updates')
    if updates_root != '/opt/usr/cc2-control-updates': raise Refused('Unqualified update root; keep the installation unchanged.')
    if app['sha256'] == TARGET and app['path'] == '/opt/usr/cc2-panel-releases/' + TARGET + '/cc2-control': return 'target_requires_receipts'
    disabled = verifier == '' and runner == ''
    if len(others) == 1 and others[0]['path'] == TRANSITION_PATH and others[0]['sha256'] == TRANSITION and disabled:
        if app['path'] == '/opt/usr/cc2-panel-releases/' + app['sha256'] + '/cc2-control':
            if app['sha256'] == INITIAL: return 'initial5140'
            if app['sha256'] == APP130: return 'partial130'
    if verifier not in (VERIFIER_PATH,'/opt/usr/cc2-control/cc2-update-worker') or files.get(verifier) != VERIFIER: raise Refused('Updater verifier is absent, disabled or unqualified.')
    downloader = a.get((app['pid'], '--update-downloader'), '/opt/usr/cc2-control/cc2-https-download' if known_defaults else None)
    if downloader not in ('/opt/inst/cc2-control/cc2-https-download','/opt/usr/cc2-control/cc2-https-download') or files.get(downloader) != DOWNLOADER: raise Refused('Updater downloader identity is unqualified.')
    if app['path'] == '/opt/inst/cc2-control/cc2-control' and app['sha256'] in (APP129,APP444) and not others and runner in ('/opt/inst/cc2-control/update-runner.sh','/opt/usr/cc2-control/update-runner.sh') and files.get(runner) == LEGACY_RUNNER: return 'legacy129'
    if app['sha256'] in MANAGED_APPS and app['path'] == '/opt/usr/cc2-panel-releases/' + app['sha256'] + '/cc2-control' and len(others) == 1 and others[0]['path'] == MANAGER_PATH and others[0]['sha256'] in SOURCE_MANAGERS and runner == '/opt/usr/cc2-managed-bell-v1/update-runner.sh' and files.get(runner) in RUNNERS: return 'managed130'
    raise Refused('Unknown source combination; no installation or repair is admitted.')

def source_family(s):
    managers=[p['sha256'] for p in s['processes'] if p['path']==MANAGER_PATH]
    if len(managers)==1 and managers[0]in SOURCE_MANAGERS:return SOURCE_MANAGERS[managers[0]]
    apps=[p['sha256'] for p in s['processes'] if p['path']=='/opt/inst/cc2-control/cc2-control']
    if apps==[APP444]:return 'published-444'
    if apps==[APP129]:return 'universal07-family-requires-exact-selector'
    return 'requires-exact-route-receipts'

def json_http_response(status: int, body: bytes) -> dict:
    if 300 <= status < 400: raise Refused('HTTP redirects are refused; use the direct printer address.')
    if len(body) > 65536: raise Refused('Oversized printer response.')
    try: data = json.loads(body)
    except (ValueError, UnicodeError): raise Refused('Printer returned a non-JSON response.') from None
    if not 200 <= status < 300: raise Refused('Printer rejected the request (HTTP %d).' % status)
    if not isinstance(data, dict): raise Refused('Unexpected printer response schema.')
    return data

class HTTP:
    """Direct numeric-address connection: no environment proxy or redirects."""
    def __init__(self, host): self.host = str(ipaddress.IPv4Address(host))
    def post(self, path, body, lan_code, length=None):
        if path not in ('/api/app-update/upload', '/api/app-update/install'): raise Refused('Unapproved HTTP write endpoint.')
        if not isinstance(lan_code, str) or not 1 <= len(lan_code.strip()) < 128 or any(ord(v)<32 or ord(v)>126 for v in lan_code): raise Refused('A valid LAN code is required; it is never saved.')
        c = http.client.HTTPConnection(self.host, 8081, timeout=360)
        headers = {'Content-Type': 'application/octet-stream', 'Content-Length': str(length if length is not None else len(body)), 'X-CC2-Request': '1', 'X-CC2-LAN': lan_code.strip()}
        try:
            c.request('POST', path, body=body, headers=headers)
            r = c.getresponse(); data = r.read(65537)
            return r.status, json_http_response(r.status, data)
        except Refused: raise
        except (OSError, http.client.HTTPException): raise WriteUncertain('HTTP response was lost. The write was not retried; inspect the retained report.') from None
        finally: c.close()

class SSH:
    def __init__(self, host, executable=None):
        self.host = str(ipaddress.IPv4Address(host)); self.executable = executable or shutil.which('ssh')
        if not self.executable: raise Refused('Native OpenSSH ssh is required.')
    def run(self, command, data=None, timeout=900, accepted_codes=(0,)):
        args = [self.executable, '-T', '-o', 'ConnectTimeout=15', '-o', 'ServerAliveInterval=10', '-o', 'ServerAliveCountMax=3', 'root@' + self.host, command]
        # stderr belongs to the interactive native client; passwords never enter Python.
        try:
            p = subprocess.run(args, input=data, stdout=subprocess.PIPE, stderr=None, timeout=timeout, shell=False)
        except (OSError, subprocess.TimeoutExpired): raise WriteUncertain('SSH transport stopped. Retain the report/stage; no automatic retry.') from None
        if len(p.stdout) > 8 * 1024 * 1024: raise Refused('Remote report exceeds its size bound.')
        if p.returncode not in accepted_codes: raise Refused('SSH operation stopped (%d); no automatic retry.' % p.returncode)
        return p.stdout
    def script(self, script, completion=False,arguments=()):
        for arg in arguments:
            if not isinstance(arg,str) or not re.fullmatch(r'(?:[0-9a-f]{32}|/opt/usr/cc2-offline-inventory-[0-9a-f]{32}|before|preinstall|after)',arg):raise Refused('Unapproved read-only script argument.')
        command="unset LD_LIBRARY_PATH LD_PRELOAD LD_AUDIT; tr -d '\\r' | sh -s --"+''.join(' '+shlex.quote(v)for v in arguments)
        return self.run(command,script.encode(),accepted_codes=(0,2,125)if completion else(0,))
    def command(self, script, data=None): return self.run('unset LD_LIBRARY_PATH LD_PRELOAD LD_AUDIT; /bin/sh -c ' + shlex.quote(script), data)

class Report:
    def __init__(self, root):
        self.path = root / 'reports' / ('Session-' + time.strftime('%Y%m%d-%H%M%S') + '-' + uuid.uuid4().hex[:8]); self.path.mkdir(mode=0o700, parents=True)
    def text(self, name, value): (self.path / name).write_text(value, encoding='utf-8')
    def json(self, name, value): self.text(name, json.dumps(value, indent=2, default=str) + '\n')

def archive_files(blob: bytes, max_bytes=67108864) -> dict:
    out = {}; total = 0
    try:
        with tarfile.open(fileobj=io.BytesIO(blob), mode='r:*') as archive:
            for m in archive:
                if len(out) >= 64 or not m.isfile() or m.size<0 or not re.fullmatch(r'[A-Za-z0-9_./-]+', m.name) or any(v in ('.','..','') for v in m.name.split('/')) or m.name.startswith('/') or m.name in out: raise Refused('Unsupported or linked signed archive member.')
                total += m.size
                if total > max_bytes: raise Refused('Signed archive exceeds the extraction budget.')
                out[m.name] = archive.extractfile(m).read()
    except (tarfile.TarError, OSError): raise Refused('Signed archive structure is invalid.') from None
    return out

def recovery_assets(root: Path, m: dict, route: str) -> tuple[dict, dict]:
    spec = m.get('recovery', {}).get(route)
    allowed = {'partial130': ('bootstrap-partial130.sh', 'recovery-partial130-module.tgz', '--restore'), 'initial5140': ('bootstrap5140.sh', 'recovery5140-module.tgz', '--rollback')}
    if route not in allowed or not isinstance(spec, dict): raise Refused('This recovery route has no approved same-packet component.')
    bootstrap, module, restore = allowed[route]
    if spec.get('bootstrap') != bootstrap or spec.get('module') != module or spec.get('restore_action') != restore: raise Refused('Recovery interface differs from its fixed allowed actions.')
    payload = m['packet']
    if payload.get('payload_offset') != 407: raise Refused('Unqualified signed packet format offset.')
    outer = archive_files(m['_packet_path'].read_bytes()[407:])
    entry = outer.get('install-on-printer.sh', b'')
    if digest(entry) != payload.get('outer_entry_sha256'): raise Refused('Signed outer entry identity differs.')
    offset = payload.get('embedded_archive_offset')
    if not isinstance(offset, int) or offset < 4096 or offset % 4096: raise Refused('Invalid signed embedded archive offset.')
    embedded = entry[offset:]
    if digest(embedded) != payload.get('embedded_archive_sha256'): raise Refused('Embedded component archive differs.')
    nested = archive_files(embedded)
    names = (bootstrap, module, 'original-managed-entry.sh')
    assets = {}
    for name in names:
        b = nested.get(name)
        if b is None or digest(b) != spec.get('files', {}).get(name): raise Refused('Same-packet recovery asset differs: ' + name)
        assets[name] = b
    if spec.get('module_sha256') != digest(assets[module]): raise Refused('Recovery proof is not bound to the selected module.')
    return spec, assets

def stage_recovery(ssh, root, m, route):
    spec, assets = recovery_assets(root, m, route)
    nonce = uuid.uuid4().hex
    offline = '/opt/usr/cc2-offline-' + nonce
    trial = '/opt/usr/cc2-common-trial-' + nonce
    packet = offline + '/packet.cc2update'; trial_packet = trial + '/package.cc2update'
    data = m['_packet_path'].read_bytes(); expected = m['packet']['sha256']
    # All interpolated values below are generated hex identifiers or fixed paths.
    script = 'set -eu;umask 077;[ "$(id -u)" = 0 ];[ ! -L /opt ];[ ! -L /opt/usr ];[ ! -e '+offline+' ];[ ! -L '+offline+' ];mkdir -m 700 '+offline+';(set -C;cat > '+packet+');[ "$(wc -c < '+packet+')" = '+str(len(data))+' ];printf "%s  %s\\n" '+expected+' '+packet+' | sha256sum -c -'
    ssh.command(script, data)
    script = 'set -eu;umask 077;printf "%s  %s\\n" '+VERIFIER+' '+VERIFIER_PATH+' | sha256sum -c -;'+VERIFIER_PATH+' --verify '+packet+';[ ! -e '+trial+' ];[ ! -L '+trial+' ];mkdir -m 700 '+trial+';mkdir -m 700 '+trial+'/adapters;(set -C;cat '+packet+' > '+trial_packet+');printf "%s  %s\\n" '+expected+' '+trial_packet+' | sha256sum -c -'
    ssh.command(script)
    for name, blob in assets.items():
        dst = trial + '/adapters/' + name
        ssh.command('set -eu;umask 077;[ ! -L '+trial+' ];[ ! -L '+trial+'/adapters ];(set -C;cat > '+dst+');printf "%s  %s\\n" '+digest(blob)+' '+dst+' | sha256sum -c -', blob)
    return {'route': route, 'trial': trial, 'packet': trial_packet, 'bootstrap': spec['bootstrap'], 'offline': offline, 'packet_sha256':expected, 'assets':{name:digest(blob) for name,blob in assets.items()}}

def recovery_action(ssh, session, action):
    if action not in ('--check', '--apply'): raise Refused('PC client permits only explicit Check/Apply; recovery restore remains a separately reviewed operation.')
    base = session['trial']
    if not re.fullmatch(r'/opt/usr/cc2-common-trial-[0-9a-f]{32}', base): raise Refused('Invalid private recovery stage.')
    allowed = {'bootstrap-partial130.sh','bootstrap5140.sh'}
    if session.get('bootstrap') not in allowed or not HEX64.fullmatch(session.get('packet_sha256','')) or len(session.get('assets',{})) != 3: raise Refused('Recovery session is not sealed.')
    command = 'set -eu;[ ! -L '+base+' ];[ ! -L '+base+'/adapters ];'
    for leaf,sha in [('package.cc2update',session['packet_sha256'])]+[('adapters/'+name,sha) for name,sha in session['assets'].items()]:
        if not re.fullmatch(r'(?:adapters/)?[A-Za-z0-9_.-]+',leaf) or not HEX64.fullmatch(sha): raise Refused('Recovery identity invalid.')
        path=base+'/'+leaf;command+='[ ! -L '+path+' ];printf "%s  %s\\n" '+sha+' '+path+' | sha256sum -c -;'
    command += 'sh '+base+'/adapters/'+session['bootstrap']+' '+action+' '+base+'/package.cc2update'
    return ssh.command(command).decode('utf-8', 'replace')

def one_field(text, name):
    rows = re.findall(r'^'+re.escape(name)+r'=([^\r\n]*)\r?$', text, re.M)
    if len(rows) != 1: raise Refused('Completion field missing or duplicated: '+name)
    return rows[0]

def decode_journal(data):
    if len(data)!=192 or data[:14]!=b'CC2-CANVAS-LC1' or data[128:]!=digest(data[:128]).encode(): raise Refused('Raw journal size, magic or checksum differs.')
    if any(data[i] for i in (14,15,17,18,19,20,21,22,23,*range(116,128))): raise Refused('Raw journal reserved bytes differ.')
    phase=data[16];generation=int.from_bytes(data[24:32],'little')
    if phase not in (5,10) or not generation or not any(data[32:48]) or not any(data[84:116]) or not BOOT.fullmatch(data[48:84].decode('ascii','replace')): raise Refused('Journal is outside the stable phase 5/10 scope.')
    return {'phase':phase,'generation':generation,'sha256':digest(data),'checksum_valid':True}

def validate_evidence(snapshot, journal):
    if not 1<=len(snapshot)<=1048576: raise Refused('Protected snapshot exceeds bounds.')
    rows=snapshot.decode('ascii').splitlines();seen=set();directories=set();files=0;found='ABSENT'
    for row in rows:
        m=re.fullmatch(r'D (/opt/usr/[A-Za-z0-9_./-]+) ([0-9]+:[0-9]+:[0-9]+:[0-9]+)|F (/opt/usr/[A-Za-z0-9_./-]+) ([0-9]+:[0-9]+:[0-9]+:[0-9]+:[0-9]+) ([0-9a-f]{64})',row)
        if not m: raise Refused('Protected snapshot schema differs.')
        path=m[1] or m[3]
        if path in seen or '..' in PurePosixPath(path).parts or '.' in PurePosixPath(path).parts: raise Refused('Protected snapshot path invalid or duplicated.')
        seen.add(path)
        if m[1]: directories.add(path)
        else:
            files+=1
            if path=='/opt/usr/cc2-rfid/lifecycle':found=m[5]
    if not {'/opt/usr/cc2-rfid','/opt/usr/cfg'}<=directories or not files or found!=journal: raise Refused('Protected snapshot roots/journal are incomplete.')

def evaluate_completion(text, protocol, packet_sha, outer_job=None, journal_bytes=None, evidence_files=None, absence_verified=False):
    # A generic JSON boolean summary is insufficient. New routes need their own
    # source-backed raw-receipt parser and qualification before they are enabled.
    if protocol != 'BETA_V1': raise Refused('Completion protocol is not qualified.')
    state = one_field(text, 'BETA_REMOTE_STATE')
    if state == 'IN_PROGRESS': return {'state': 'IN_PROGRESS','reboot_authorized':False}
    if state != 'READY_FOR_REVIEW' or re.search(r'^BETA_ISSUE=', text, re.M) or one_field(text, 'BETA_RAW_SIGNED_CHAIN_VERIFIED') != '1': raise Refused('Final signed chain is not verified.')
    job = one_field(text, 'BETA_CURRENT_BEFORE'); origin = one_field(text, 'BETA_LINKED_OUTER')
    if not TOKEN.fullmatch(job) or not TOKEN.fullmatch(origin) or job == origin or one_field(text, 'BETA_CURRENT_AFTER') != job or (outer_job and origin != outer_job): raise Refused('Fresh/outer job chain changed or differs from this upload.')
    status=json.loads(one_field(text,'BETA_STATUS_AFTER'))
    if one_field(text, 'BETA_STATUS_BEFORE') != one_field(text, 'BETA_STATUS_AFTER') or status.get('phase') != 'complete' or type(status.get('pid')) is not int or status['pid']<2: raise Refused('Fresh raw job is not stably complete.')
    boot = one_field(text, 'BETA_BOOT_BEFORE')
    if not BOOT.fullmatch(boot) or one_field(text, 'BETA_BOOT_AFTER') != boot: raise Refused('Kernel boot changed during final collection.')
    health = json.loads(one_field(text, 'BETA_HEALTH_JSON'))
    if health.get('service')!='cc2-control' or health.get('version') != '1.2.31' or health.get('mode') != 'protected-control' or any(health.get(k) is not True for k in ('mqtt_connected', 'mqtt_registered', 'snapshot_received')): raise Refused('Final target health/MQTT not ready.')
    blocks = []
    for side in ('BEFORE', 'AFTER'):
        values = re.findall(r'^BETA_PROCESSES_'+side+r'_BEGIN\r?\n(.*?)^BETA_PROCESSES_'+side+r'_END\r?$', text, re.M|re.S)
        if len(values) != 1: raise Refused('Process completion inventory missing.')
        blocks.append(values[0].replace('\r\n', '\n').strip())
    if blocks[0] != blocks[1] or len(blocks[0].splitlines()) != 3: raise Refused('Target/native process identities changed or are incomplete.')
    profiles={'published-444':'c574fc033398b1bc8c2d49392b7cd69811c83b2d2e5594ff4f4e10d89603f56a','universal07-pre-hu':'cd70154e4a357d2d49f941bace779fc903d1fca1db4d48893e939c9b53d566e8','published-universal07-hu':'93687e35472e533220c2990b87f827685b17304d0291c46f460c3d692d35fb6c'}
    profile=one_field(text,'BETA_MANAGER_PROFILE');manager=profiles.get(profile)
    if manager is None: raise Refused('Final manager profile is unknown.')
    expected={('/opt/usr/cc2-panel-releases/'+TARGET+'/cc2-control',TARGET), (MANAGER_PATH,manager),('/opt/usr/cc2-reactor-runtime-v2/elegoo_printer',NATIVE)};seen=set();pids=set()
    for row in blocks[0].splitlines():
        p=re.fullmatch(r'([0-9]+) ([0-9]+) ([0-9a-f]{64}) (/opt/[A-Za-z0-9_./-]+)',row)
        if not p or int(p[1])<2 or int(p[2])<1 or p[1] in pids or (p[4],p[3]) not in expected or (p[4],p[3]) in seen: raise Refused('Unexpected final process role or identity.')
        pids.add(p[1]);seen.add((p[4],p[3]))
    count = int(one_field(text, 'BETA_EVIDENCE_COUNT')); markers = re.findall(r'^BETA_EVIDENCE=(/opt/usr/cc2-control-updates/job-[0-9a-f]{32}/evidence\.[A-Za-z0-9]{6}) ([0-9a-f]{64})\r?$', text, re.M)
    if count < 1 or count > 8 or len(markers) != count: raise Refused('Mandatory three-snapshot evidence is missing.')
    journal = one_field(text, 'BETA_JOURNAL_BEFORE')
    if journal != one_field(text, 'BETA_JOURNAL_AFTER') or re.findall(r'^BETA_EVIDENCE_JOURNAL=(\S+)\r?$', text, re.M) != [journal]*count: raise Refused('Current journal differs from installation evidence.')
    if journal=='ABSENT':
        if journal_bytes or not absence_verified: raise Refused('Dormant journal/enable/activation-marker absence has not been independently confirmed.')
        decoded={'phase':-1,'generation':0,'state':'dormant_no_journal_no_enabled_marker'}
    else:
        if not HEX64.fullmatch(journal) or journal_bytes is None: raise Refused('Raw journal bytes are required.')
        decoded=decode_journal(journal_bytes)
        if decoded['sha256']!=journal: raise Refused('Raw journal differs from live/evidence hashes.')
    evidence_files=evidence_files or {};paths=set()
    if len(evidence_files)!=count: raise Refused('Downloaded installation evidence is incomplete.')
    for path,sha in markers:
        if not path.startswith('/opt/usr/cc2-control-updates/job-'+job+'/evidence.') or path in paths or path not in evidence_files: raise Refused('Evidence belongs to a different job or is duplicated.')
        paths.add(path);parts=evidence_files[path]
        if set(parts)!={'protected.before','protected.preinstall','protected.after'} or any(digest(v)!=sha for v in parts.values()): raise Refused('The three protected snapshots differ.')
        validate_evidence(parts['protected.before'],journal)
    return {'state': 'COMPLETE_FOR_REVIEW', 'current_job': job, 'origin_job': origin, 'evidence_count': count, 'journal': decoded, 'full_live_user_data_vs_preinstall_comparison':False,'reboot_authorized': False}

def read_proof_file(ssh,path,bound):
    if not re.fullmatch(r'/opt/usr/cc2-(?:rfid/lifecycle|control-updates/job-[0-9a-f]{32}/evidence\.[A-Za-z0-9]{6}/protected\.(?:before|preinstall|after))',path): raise Refused('Unapproved proof-file path.')
    command='set -eu;p='+path+';q=$p;while [ "$q" != / ];do [ ! -L "$q" ];q=${q%/*};[ -n "$q" ] || q=/;done;[ -f "$p" ];n=$(/bin/busybox wc -c < "$p");[ "$n" -gt 0 ];[ "$n" -le '+str(bound)+' ];/bin/busybox cat "$p"'
    data=ssh.command(command)
    if not 1<=len(data)<=bound: raise Refused('Proof-file byte bound differs.')
    return data

class Engine:
    def __init__(self, root, manifest, ssh, http, report):
        self.root,self.m,self.ssh,self.http,self.report=root,manifest,ssh,http,report;self.legacy=None
    def source(self):
        text = self.ssh.script(self.m['_source_path'].read_text(),completion=True).decode('utf-8', 'replace')
        self.report.text('source.txt', text)
        s = parse_source(text);return s,classify_source(s)
    def check(self):
        s,route=self.source(); completion_route='managed130' if route in ('partial130','initial5140','target_requires_receipts') else route
        if completion_route not in self.m.get('completion', {}): raise Refused('No qualified completion policy for this source route; remote installation remains blocked.')
        session=None
        if route!='target_requires_receipts':
            self.legacy=legacy_support.Session(self,completion_route);self.legacy.setup()
        if route in ('partial130','initial5140'):
            session=stage_recovery(self.ssh,self.root,self.m,route)
            self.report.text('recovery-check.txt', recovery_action(self.ssh,session,'--check'))
        if route == 'target_requires_receipts':
            proof=self.collect(completion_route,None)
            if proof.get('state') == 'IN_PROGRESS': raise Refused('Target state is still in progress.')
            self.report.json('already-installed-proof.json',proof)
            return {'route':route,'already_installed':True,'completion_route':completion_route}
        check={'route':route,'source_family':source_family(s),'completion_route':completion_route,'session':session,'source_fingerprint':source_fingerprint(s),'packet_sha256':self.m['packet']['sha256'],'already_installed':False,'legacy_inventory_stage':self.legacy.stage if self.legacy else None}
        self.report.json('check-result.json',check);return check
    def collect(self,route,outer_job):
        if route=='legacy129':
            if self.legacy is None:raise Refused('Legacy client preservation baseline is unavailable.')
            return self.legacy.collect(outer_job)
        spec=self.m['completion'][route];script=local_file(self.root,spec['file']).read_text()
        text=self.ssh.script(script,completion=True).decode('utf-8','replace');self.report.text('completion-latest.txt',text)
        journal=None;evidence={};absence_verified=False
        if spec['protocol']=='BETA_V1' and one_field(text,'BETA_REMOTE_STATE')=='READY_FOR_REVIEW':
            if one_field(text,'BETA_JOURNAL_BEFORE')!='ABSENT':
                journal=read_proof_file(self.ssh,'/opt/usr/cc2-rfid/lifecycle',192)
                (self.report.path/'journal.PRIVATE.bin').write_bytes(journal)
            else:
                markers=('/opt/usr/cc2-rfid/lifecycle','/opt/usr/cc2-rfid/enabled','/opt/usr/cc2-rfid/activate-on-ready')
                cmd='set -eu;'+''.join('[ ! -e '+p+' ];[ ! -L '+p+' ];' for p in markers)+'printf "DORMANT_ABSENCE_VERIFIED\\n"'
                if self.ssh.command(cmd)!=b'DORMANT_ABSENCE_VERIFIED\n': raise Refused('Dormant marker absence is not confirmed.')
                absence_verified=True
            for path,sha in re.findall(r'^BETA_EVIDENCE=(/opt/usr/cc2-control-updates/job-[0-9a-f]{32}/evidence\.[A-Za-z0-9]{6}) ([0-9a-f]{64})\r?$',text,re.M):
                if path in evidence or len(evidence)>=8: raise Refused('Evidence is duplicated or exceeds the bound.')
                evidence[path]={}
                for part in ('protected.before','protected.preinstall','protected.after'):
                    data=read_proof_file(self.ssh,path+'/'+part,1048576);evidence[path][part]=data
                    (self.report.path/(path.rsplit('/',1)[1]+'-'+part+'.PRIVATE')).write_bytes(data)
        proof=evaluate_completion(text,spec['protocol'],self.m['packet']['sha256'],outer_job,journal,evidence,absence_verified)
        if proof.get('state')=='COMPLETE_FOR_REVIEW':
            if self.legacy is not None:return self.legacy.finish_managed(proof)
            proof.update(personal_before_baseline_available=False,personal_preservation_claimed=False)
        return proof
    def install(self,check,lan_code,confirm):
        if check.get('already_installed'): return {'state':'ALREADY_INSTALLED_WITH_RECEIPTS','personal_before_baseline_available':False,'personal_preservation_claimed':False,'reboot_authorized':False}
        if self.legacy is None:raise Refused('Authenticated preservation baseline is missing; no upload or Install sent.')
        # Fresh source/Check is rerun before confirmation; no cached Check grants a write.
        fresh_s,fresh_route=self.source()
        if fresh_route != check['route'] or source_fingerprint(fresh_s) != check['source_fingerprint']: raise Refused('Source changed after Check; no write performed.')
        if check['session']: self.report.text('recovery-fresh-check.txt',recovery_action(self.ssh,check['session'],'--check'))
        if not confirm(check): raise Refused('Installation was not confirmed; no Apply/upload/install was sent.')
        if check['session']:
            self.report.text('recovery-apply.txt',recovery_action(self.ssh,check['session'],'--apply'))
            _,route=self.source()
            if route != 'managed130': raise Refused('Recovery did not reach the qualified normal panel path; do not retry.')
        packet=self.m['_packet_path'];sha_before=file_digest(packet)
        if sha_before != self.m['packet']['sha256']: raise Refused('Packet changed before upload.')
        with packet.open('rb') as stream: status,body=self.http.post('/api/app-update/upload',stream,lan_code,packet.stat().st_size)
        token=body.get('job')
        if status != 201 or body.get('verified') is not True or not isinstance(token,str) or not TOKEN.fullmatch(token): raise Refused('HTTP upload did not return one verified fresh job; no install was sent.')
        self.report.json('http-upload-result.json',{'status':status,'verified':True,'job':token})
        if file_digest(packet) != sha_before: raise Refused('Local packet changed during upload; no install sent.')
        s,_=self.source()
        if s['current'] != token or not s['status'] or s['status'].get('phase') != 'ready': raise Refused('The raw fresh upload job is not ready; no install sent.')
        if self.legacy is None:raise Refused('Authenticated preservation baseline is missing; no Install sent.')
        self.legacy.prepare_install(token)
        uncertain=False
        try:
            status,body=self.http.post('/api/app-update/install',token.encode(),lan_code)
            if status != 202 or body.get('accepted') is not True: raise Refused('HTTP install was not accepted.')
        except WriteUncertain: uncertain=True
        self.report.json('http-install-result.json',{'job':token,'response_uncertain':uncertain,'automatic_retry':False})
        deadline=time.monotonic()+900
        while time.monotonic()<deadline:
            try:
                proof=self.collect(check['completion_route'],token)
                if proof.get('state') != 'IN_PROGRESS': self.report.json('final-proof.json',proof);return proof
            except FinalProofRefused:raise
            except Refused as e: self.report.json('completion-review.json',{'reason':str(e),'automatic_write_retry':False})
            time.sleep(3)
        raise Refused('Final completion was not proven. Retain reports; no reupload, retry or reboot.')

def load_approved(root):
    try: data=json.loads((root/'qualification-manifest.json').read_text(encoding='utf-8-sig'))
    except (OSError,ValueError): raise Refused('Qualification manifest unavailable.') from None
    return validate_manifest(root,data)

def main(argv=None):
    p=argparse.ArgumentParser(description='Offline universal CC2 client. Operational use is gated by signed artifacts and independent qualification proofs.')
    g=p.add_mutually_exclusive_group();g.add_argument('--check',action='store_true');g.add_argument('--install',action='store_true');g.add_argument('--self-test',action='store_true')
    p.add_argument('--host',help='Direct printer IPv4; no URL, proxy, hostname or stored credentials.')
    args=p.parse_args(argv)
    if args.self_test:
        import unittest
        suite=unittest.defaultTestLoader.discover(str(ROOT),pattern='test_*.py')
        if suite.countTestCases()<1: raise Refused('Local test suite is missing; no empty success result is accepted.')
        return 0 if unittest.TextTestRunner(verbosity=2).run(suite).wasSuccessful() else 1
    # Do not even resolve ssh or ask for credentials before approval.
    m=load_approved(ROOT)
    if not args.host: raise Refused('Specify --host with the direct printer IPv4 address.')
    host=str(ipaddress.IPv4Address(args.host));report=Report(ROOT);print('PRIVATE REPORT:',report.path)
    engine=Engine(ROOT,m,SSH(host),HTTP(host),report)
    try:
        check=engine.check();print('CHECK:',check['route'])
        if not args.install: print('Check collected. Review this private report before Install. No reboot.');return 0
        lan=getpass.getpass('Printer LAN code (kept in memory only): ')
        def confirm(plan):
            print('Planned route:',plan['route']);print('The authenticated recovery, if needed, precedes ONE protected HTTP upload and Install. No automatic reboot or retry.')
            return input('Type INSTALL to continue: ').strip()=='INSTALL'
        try: result=engine.install(check,lan,confirm)
        finally: lan=''
        print(json.dumps(result,indent=2));print('Send the private report for review before any reboot.');return 0
    except (Refused,OSError,ValueError) as e:
        report.json('stopped.json',{'status':'STOPPED_REVIEW_REQUIRED','reason':str(e),'automatic_retry':False,'reboot_requested':False})
        raise

if __name__=='__main__':
    try: sys.exit(main())
    except (Refused,OSError,ValueError,KeyboardInterrupt) as e:
        print('STOP:',str(e) or 'Interrupted. Retain reports; no automatic retry.',file=sys.stderr);sys.exit(125)
