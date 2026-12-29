"""New HA-only scenarios. No AF_INET sockets, no real credentials or printer."""
import os,subprocess,json,ssl,socket,tempfile
from pathlib import Path
def take(s,n):
    out=b''
    while len(out)<n:
        b=s.recv(n-len(out))
        if not b: raise EOFError('Broker peer disconnected')
        out+=b
    return out

def packet(sock):
    kind=take(sock,1)[0]
    n=take(sock,1)[0]
    if n & 128:n=n%128+128*take(sock,1)[0]
    assert n<=2048
    value=take(sock,n)
    assert b'PRIVATE_SERIAL' not in value and b'never-publish.gcode' not in value
    return kind,value

def publish(sock):
    kind,body=packet(sock)
    assert kind in (0x30,0x31)
    pos=2+int.from_bytes(body[:2],'big')
    return kind,body[2:pos].decode(),body[pos:]

def run(app,model,mode):
    with tempfile.TemporaryDirectory() as working:
        profile=Path(working)/'private'
        profile.mkdir(mode=0o700)
        key=Path(working)/'key.pem'
        cert=profile/'ca.pem'
        tls=mode!='plain'
        if tls:
            subprocess.run(['openssl','req','-x509','-newkey','rsa:2048','-sha256','-nodes','-days','1',
                            '-subj','/CN=broker.test','-addext','subjectAltName=DNS:broker.test',
                            '-keyout',str(key),'-out',str(cert)],stderr=subprocess.DEVNULL,check=True)
            cert.chmod(0o600)
            name='other.test' if mode=='wrongname' else 'broker.test'
            p=profile/'broker.json'
            p.write_text(json.dumps(dict(server=name,ip='192.168.10.11',port=8883,username='lab',password='secret')))
            p.chmod(0o600)
        left,right=socket.socketpair()
        with left,right,subprocess.Popen([str(app),str(right.fileno()),model,mode],cwd=working,
                                          pass_fds=(right.fileno(),),stdin=subprocess.PIPE) as proc:
            try:
                right.close()
                left.settimeout(14)
                sock=left
                if tls and mode!='clock':
                    context=ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
                    context.load_cert_chain(cert,key)
                    try:
                        sock=context.wrap_socket(left,server_side=True)
                    except (ssl.SSLError,ConnectionError):
                        if mode!='wrongname':raise
                    else:
                        assert mode!='wrongname'
                if mode in ('plain','tls'):
                    with sock:
                        kind,msg=packet(sock)
                        assert kind==0x10 and msg[:7]==b'\0\4MQTT\4' and msg[7]==(0xee if tls else 0x2e)
                        assert (b'secret' in msg)==tls
                        device=msg[12:35].decode()
                        assert len(device)==23 and device.startswith('cc2')
                        root='cc2control/'+device+'/'
                        discovery='homeassistant/device/'+device+'/config'
                        assert (root+'availability').encode() in msg and b'offline' in msg
                        sock.sendall(b'\x20\x02\0\0')
                        cmd,sub=packet(sock)
                        assert cmd==0x82 and sub[4:]==b'homeassistant/status\0'
                        sock.sendall(b'\x90\x03\0\1\0')
                        kind,topic,initial=publish(sock)
                        assert topic==discovery and kind==0x30
                        doc=json.loads(initial)
                        assert doc['device']['model'].endswith('2L' if model=='cc2l' else '2')
                        assert len(doc['components'])==4 and 'command_topic' not in json.dumps(doc)
                        for _ in range(3):
                            kind,topic,body=publish(sock)
                            if topic==root+'availability' and body==b'offline':continue
                            assert topic==root+'state' and kind==0x30
                            assert json.loads(body)==dict(status='Printing',progress=42,bed=60,nozzle=210)
                            break
                        else: raise AssertionError('no live state')
                        assert publish(sock)==(0x31,root+'availability',b'online')
                        sock.sendall(b'\x30\x1c\0\x14homeassistant/statusonline')
                        assert publish(sock)==(0x30,discovery,initial)
                        assert publish(sock)[1]==root+'state'
                        assert publish(sock)==(0x31,root+'availability',b'online')
                        proc.stdin.write(b'x');proc.stdin.flush()
                        assert publish(sock)==(0x31,root+'availability',b'offline')
                        assert publish(sock)==(0x31,discovery,b'')
                        assert packet(sock)==(0xe0,b'')
                assert proc.wait(timeout=8)==0
            finally:
                if proc.poll() is None:proc.kill()
if __name__=='__main__':
    import sys
    for model,mode in [('cc2','plain'),('cc2l','tls'),('cc2','clock'),('cc2l','wrongname')]:
        run(Path(sys.argv[1]).resolve(),model,mode)
