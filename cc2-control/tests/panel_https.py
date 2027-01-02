"""Black box loopback tests using the real access gate in a mock dispatcher."""
import sys,subprocess,os,ssl,hashlib,hmac,threading,socket,json,http.client,secrets,contextlib
from pathlib import Path
assert __debug__ and sys.flags.isolated
exe=sys.argv[1:]
tls=38443
host="127.0.0.1"
ca=Path('fixture-ca.pem')
d=Path('fixture')
pw='Only lab data, no printer password'
pw2='A different password for this test'
os.umask(0o077)

@contextlib.contextmanager
def serve(mode,https):
    p=subprocess.Popen(exe,stdout=subprocess.PIPE,text=True)
    try:
        actual=p.stdout.readline().strip()
        assert actual==f'TEST_READY {mode} {int(https)}',actual
        yield
    finally:
        p.terminate()
        try:p.wait(5)
        except subprocess.TimeoutExpired:p.kill();p.wait()

def call(path,code=200,*,secure=True,method='GET',body=None,cookie=None,lan=None,origin=None,more=None,marker=True,untrusted=False,local=False):
    port=tls if secure else 38441
    kw=dict(timeout=85,source_address=(host if local else '127.0.0.2',0))
    scheme='https' if secure else 'http'
    if secure:
        ctx=ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
        if not untrusted:ctx.load_verify_locations(str(ca))
        c=http.client.HTTPSConnection(host,port,context=ctx,**kw)
    else:c=http.client.HTTPConnection(host,port,**kw)
    headers={'Connection':'close'}
    if not local:headers['Origin']=origin or f'{scheme}://{host}:{port}'
    if marker:headers['X-CC2-Request']='1'
    if cookie:headers['Cookie']=cookie
    if lan:headers['X-CC2-LAN']=lan
    headers.update(more or {})
    try:
        c.request(method,path,body,headers)
        r=c.getresponse()
        data=r.read()
        assert r.status==code,(path,r.status,code,data[:50])
        token=r.getheader('Set-Cookie','')
        if token:
            assert token.startswith('__Host-cc2access=') and 'Secure' in token and 'HttpOnly' in token and 'SameSite=Strict' in token and 'Path=/' in token
        return data,token.split(';')[0]
    finally:c.close()

def account(op,body=b'',code=200,cookie='',lan='987654',**kw):
    if isinstance(body,str):body=body.encode()
    return call('/api/access/'+op,code,method='POST',body=body,lan=lan,cookie=cookie,**kw)[1]

def certs():
    def openssl(*args):
        subprocess.run(['openssl',*args],check=True,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE,timeout=20)
    openssl('req','-new','-newkey','ec','-pkeyopt','ec_paramgen_curve:prime256v1','-nodes','-x509','-days','1',
            '-subj','/CN=Temporary CC2 laboratory','-keyout','ca.key','-out',str(ca),'-addext','basicConstraints=critical,CA:TRUE')
    openssl('req','-new','-newkey','ec','-pkeyopt','ec_paramgen_curve:prime256v1','-nodes',
            '-subj','/CN=localhost','-keyout',str(d/'key.pem'),'-out','test.csr')
    Path('san.cnf').write_text('subjectAltName=IP:127.0.0.1\nextendedKeyUsage=serverAuth\nbasicConstraints=critical,CA:FALSE\n')
    openssl('x509','-req','-in','test.csr','-CA',str(ca),'-CAkey','ca.key','-set_serial','42','-days','1','-out',str(d/'fullchain.pem'),'-extfile','san.cnf')
    for f in d.iterdir():f.chmod(0o600)

def check_state(password,iterations):
    s=(d/'state').read_bytes()
    assert len(s)==56 and s[:8]==b'CC2PASS1' and password.encode() not in s
    assert hmac.compare_digest(s[24:],hashlib.pbkdf2_hmac('sha256',password.encode(),s[8:24],iterations))
    assert (d/'state').stat().st_mode&0o777==0o600 and not (d/'state.new').exists()

def camera(cookie):
    captured=[]
    with socket.socket() as sock:
        sock.setsockopt(socket.SOL_SOCKET,socket.SO_REUSEADDR,1)
        sock.bind((host,38480));sock.listen();sock.settimeout(8)
        def run():
            with sock.accept()[0] as c:
                captured.append(c.recv(4096))
                c.sendall(b'HTTP/1.0 200 OK\r\nContent-Type: image/jpeg\r\nSet-Cookie: nope=1\r\n\r\n'+b'x'*70000)
        th=threading.Thread(target=run,daemon=True);th.start()
        x,y=call('/camera/?snapshot=123',cookie=cookie)
        th.join(10)
        assert not y and x==b'x'*70000 and b'Cookie:' not in captured[0] and b'snapshot=1' in captured[0]
if 'real-kdf' in exe:
    # Production work factor and TLS, independently checked against Python.
    d.mkdir();certs();(d/'state').write_bytes(b'CC2-OFF\n')
    with serve(1,True):
        token=account('enable','\n'+pw)
        check_state(pw,600000)
        assert token and b'cc2-control' in call('/api/health',cookie=token)[0]
    print('ARM_KDF_600000_OK');sys.exit(0)

with serve(0,False):
    expected = (Path(__file__).resolve().parents[1] / 'VERSION').read_text(encoding='ascii').strip()
    assert json.loads(call('/api/health',secure=False)[0])['version'] == expected
    assert b'mock' in call('/api/ha-mqtt',secure=False)[0]
    call('/api/access/login',403,secure=False,method='POST',body=b'not-a-password')
    account('verify',secure=False)
    account('verify',code=403,secure=False,marker=False)
    account('verify/other',code=403,secure=False)
    call('/api/control',403,secure=False,method='POST',marker=False)
    print('OFF_HTTP_OK')
d.mkdir();certs();(d/'state').write_bytes(b'CC2-OFF\n')
with serve(1,True):
    assert b'data-mode="1"' in call('/access')[0]
    try:call('/access',untrusted=True)
    except ssl.SSLCertVerificationError:pass
    else:raise AssertionError('untrusted certificate accepted')
    call('/access',403,origin='http://127.0.0.1:38443')
    account('verify')
    account('enable','\n'+pw,403,lan='bad')
    account('enable','\n'+pw,403,marker=False)
    account('enable','\nshort',400)
    token=account('enable','\n'+pw)
    check_state(pw,2500)
    print('SETUP_TLS_LAN_OK')
    account('verify',code=403,secure=False,cookie=token)
    account('verify',code=403,secure=False,local=True)
    account('verify',code=401)
    account('verify',code=403,cookie=token,marker=False)
    account('verify',code=401,cookie=token,lan='bad')
    account('verify',cookie=token)
    call('/api/health',403,secure=False,more={'X-Forwarded-Proto':'https'},cookie=token)
    call('/api/health',local=True,secure=False)
    call('/api/printer',local=True,secure=False)
    call('/api/uds',local=True,secure=False)
    call('/api/spoolman/linked',403,local=True,secure=False)
    call('/api/spoolman/linked?page=0',401)
    call('/api/health',403,local=True,secure=False,more={'X-Forwarded-Host':'relay.invalid'})
    call('/api/control',403,local=True,secure=False,method='POST')
    assert b'data-mode="2"' in call('/')[0]
    assert b'data-mode="3"' in call('/access',cookie=token)[0]
    for path in ['/api/health','/api/ha-mqtt','/api/app-update/status','/api/printer','/api/rfid/lifecycle','/camera/','/api/backup','/server/info','/api/console']:
        call(path,401)
    for path in ['/api/control','/api/files/local','/api/app-update/upload','/api/gcode-files/upload?fixture','/api/plates/native']:
        call(path,401,method='POST',body=b'blocked')
    call('/api/health',401,cookie=token+'; '+token)
    call('/api/health',401,cookie='other='+token)
    call('/api/health',403,cookie=token,origin='https://invalid.example')
    call('/api/control',403,cookie=token,method='POST',marker=False)
    call('/api/control',403,cookie=token,method='POST',more={'Sec-Fetch-Site':'cross-site'})
    call('/api/gcode-files/upload?fixture',method='POST',body=b'a'*310000,cookie=token)
    camera(token)
    print('SESSION_LOOPBACK_STREAMING_OK')
    account('change',pw+'\n'+pw2,403,cookie=token,lan=None)
    account('disable','wrong password',401,cookie=token)
    second=account('login',pw,lan=None)
    call('/api/health',cookie=second,more={'X-Forwarded-Host':'remote.example','X-Forwarded-Proto':'https'})
    account('logout',cookie=second)
    call('/api/health',401,cookie=second)
    rotated=account('change',pw+'\n'+pw2,cookie=token)
    check_state(pw2,2500)
    call('/api/health',401,cookie=token)
    call('/api/health',cookie=rotated)
    print('ROTATE_LOGOUT_OK')
with serve(2,True):
    call('/api/health',401,cookie=rotated)
    account('login',pw,401)
    valid=account('login',pw2)
    for i in range(5):account('login','wrong',401)
    account('login',pw2,429)
    call('/api/health',cookie=valid)
    print('RESTART_LIMIT_OK')
saved=(d/'state').read_bytes()
for test in ('malformed','mode','key','symlink'):
    state=d/'state'
    if test=='malformed':state.write_bytes(b'')
    if test=='mode':state.chmod(0o644)
    if test=='key':(d/'key.pem').rename('hold')
    if test=='symlink':state.rename('state-hold');state.symlink_to('../state-hold')
    with serve(3,False):
        account('verify',code=503,secure=False)
        call('/api/health',503,secure=False)
        call('/api/health',local=True,secure=False)
    if test=='key':Path('hold').rename(d/'key.pem')
    if test=='symlink':state.unlink();Path('state-hold').rename(state)
    state.write_bytes(saved);state.chmod(0o600)
print('NO_DOWNGRADE_OK')
with serve(2,True):
    token=account('login',pw2)
    account('disable',pw2,cookie=token)
    assert (d/'state').read_bytes()==b'CC2-OFF\n'
    call('/api/health',secure=False)
print('ACCESS_LAB_OK')
