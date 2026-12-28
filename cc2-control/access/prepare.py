"""Offline preflight and staging of a trusted certificate for one printer.
Does not connect anywhere or install keys. Never accept passwords on the CLI.
"""
import argparse, ssl, os, stat, tempfile, pathlib, shutil

def regular(path,limit):
    flags=path.lstat()
    if not stat.S_ISREG(flags.st_mode) or flags.st_nlink!=1 or not 1<=flags.st_size<=limit:
        raise ValueError('Expected a non-empty private regular file within the size limit')
    data=path.read_bytes()
    if b'\0' in data or len(data)!=flags.st_size:
        raise ValueError('Unexpected PEM file')
    return data

def verify(host,ca,cert,key):
    # Local memory BIO handshake verifies trust, name, dates and key pair.
    client=ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
    client.hostname_checks_common_name=False
    client.load_verify_locations(cafile=str(ca))
    server=ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    server.load_cert_chain(str(cert),str(key),password=lambda:b'')
    ci,co,si,so=[ssl.MemoryBIO() for _ in range(4)]
    a=client.wrap_bio(ci,co,server_hostname=host)
    b=server.wrap_bio(si,so,server_side=True)
    for _ in range(24):
        done=0
        for end,out,other in ((a,co,si),(b,so,ci)):
            try:
                end.do_handshake()
                done+=1
            except ssl.SSLWantReadError:pass
            if out.pending:other.write(out.read())
        if done==2:return
    raise ValueError('Local TLS handshake did not finish')

def stage(ca,cert,key,hosts,target):
    if not hosts or not all(host.strip()==host and host for host in hosts):
        raise ValueError('Expected printer addresses or names')
    if target.exists() or target.is_symlink():raise FileExistsError(target)
    chain=regular(cert,16384)
    private=regular(key,8192)
    if b'PRIVATE KEY' in chain or b'CERTIFICATE' not in chain or b'ENCRYPTED' in private:
        raise ValueError('Provide a PEM certificate chain and its separate unencrypted PEM key')
    if b'PRIVATE KEY' in regular(ca,262144):
        raise ValueError('Provide only public trust certificates')
    tmp=pathlib.Path(tempfile.mkdtemp(dir=target.parent,prefix='.cc2-prepare-'))
    try:
        for name,data in [('fullchain.pem',chain),('key.pem',private)]:
            p=tmp/name
            with p.open('xb') as f:f.write(data)
            p.chmod(0o600)
        for host in hosts:verify(host,ca,tmp/'fullchain.pem',tmp/'key.pem')
        with (tmp/'state').open('xb') as f:f.write(b'CC2-OFF\n')
        (tmp/'state').chmod(0o600)
        # Exclusive destination. Do not update an existing protection state.
        target.mkdir(mode=0o700)
        for name in ['fullchain.pem','key.pem','state']:(tmp/name).rename(target/name)
    finally:
        shutil.rmtree(tmp)
    print('CC2_CERT_PC_ONLY. Private folder. Do not share or overwrite an existing setup.')

if __name__=='__main__':
    os.umask(0o077)
    parser=argparse.ArgumentParser(description=__doc__)
    for name in ['ca','cert','key','target']:
        parser.add_argument('--'+name,required=True,type=pathlib.Path)
    parser.add_argument('--host',action='append',dest='hosts',required=True)
    stage(**vars(parser.parse_args()))
