"""Exercise packaging and updater rollback without SSH or a real printer."""
import gzip, hashlib, importlib.util, io, os, pathlib, subprocess, tarfile, tempfile, zipfile
ROOT=pathlib.Path(__file__).resolve().parents[1]
spec=importlib.util.spec_from_file_location('updater',ROOT/'installer/package.py')
pkg=importlib.util.module_from_spec(spec);spec.loader.exec_module(pkg)
with tempfile.TemporaryDirectory() as tmp:
    base=pathlib.Path(tmp);prepared=base/'prepared';(prepared/'web/locales').mkdir(parents=True)
    binary=bytearray(64);binary[:6]=b'\x7fELF\x01\x01';binary[18]=40
    (prepared/'cc2-control').write_bytes(binary)
    packed_index = gzip.compress(b'UI', mtime=0)
    packed_locale = gzip.compress(b'{}', mtime=0)
    (prepared/'web/index.html.gz').write_bytes(packed_index)
    (prepared/'web/locales/en.json.gz').write_bytes(packed_locale)
    source=base/'source.zip';source.write_bytes(b'test source');output=base/'updater.zip'
    (prepared/'cc2-https-download').write_bytes((prepared/'cc2-control').read_bytes())
    (prepared/'ca-bundle.pem').write_bytes((ROOT/'updater/ca-bundle.pem').read_bytes())
    (prepared/'cc2-update-worker').write_bytes((prepared/'cc2-control').read_bytes())
    (prepared/'update-runner.sh').write_bytes((ROOT/'scripts/update-runner.sh').read_bytes())
    (prepared/'updater-trusted-key.json').write_bytes((ROOT/'updater/trusted-key.json').read_bytes())
    (prepared/'THIRD_PARTY_NOTICES.txt').write_bytes((ROOT/'third-party/monocypher/LICENCE.md').read_bytes())
    for plain in ('en.json','fr.json'):
        stale = prepared/'web/locales'/plain
        stale.write_text('{}')
        try:pkg.package(prepared,ROOT/'scripts',source,output)
        except ValueError as error:assert 'mixes plain and gzip' in str(error)
        else:raise AssertionError('Ambiguous locale formats accepted')
        stale.unlink()
    pkg.package(prepared,ROOT/'scripts',source,output)
    with zipfile.ZipFile(output) as z:
        files={pathlib.Path(n).name:z.read(n) for n in z.namelist()}
        runner = files['pc-stage.sh']
        assert hashlib.sha256(files['cc2-control-payload.tar.gz']).hexdigest().encode() in runner
        assert b'@PAYLOAD_SHA@' not in runner
        assert b'/opt/usr/cc2-control-install-' in runner and b'/tmp/cc2-control' not in runner
        for launcher in ('Install-CC2-Control.ps1', 'install-cc2-control.sh'):
            assert b'/tmp/cc2-control' not in files[launcher], launcher
            assert b'/opt/usr/cc2-control-install-' in files[launcher], launcher
            assert b'pc-stage.sh' in files[launcher], launcher
        assert not any(name.endswith('.it.md') for name in files), 'Package documentation must use English'
        for name in ('README-TEST.md',):
            notes=ROOT/'installer'/name
            if notes.is_file(): assert files[name]==notes.read_bytes()
        for line in files['SHA256SUMS'].decode().splitlines():
            digest,name=line.split('  ',1);assert hashlib.sha256(files[name]).hexdigest()==digest
    for scenario in ('success','low-memory','missing-memory','slow-http','http-timeout','delayed','stop-delayed','busy','rollback','old-firmware','stock-firmware','runtime-mismatch','hot','heating'):
        fixture=base/scenario;fixture.mkdir();stage=fixture/'stage';stage.mkdir()
        with tarfile.open(fileobj=io.BytesIO(files['cc2-control-payload.tar.gz']),mode='r:gz') as t:
            for m in t.getmembers():
                p=stage/m.name;p.parent.mkdir(parents=True,exist_ok=True);p.write_bytes(t.extractfile(m).read());p.chmod(m.mode)
                assert m.mode==(0o755 if m.name in ('cc2-control','cc2-update-worker','cc2-https-download') or m.name.endswith(('.sh','.init')) else 0o644)
        for line in (stage/'SHA256SUMS').read_text().splitlines():
            digest,name=line.split('  ',1);assert hashlib.sha256((stage/name).read_bytes()).hexdigest()==digest
        assert (stage/'web/index.html').read_bytes() == packed_index
        assert not (stage/'web/index.html.gz').exists()
        assert (stage/'web/locales/en.json').read_bytes() == packed_locale
        assert not (stage/'web/locales/en.json.gz').exists()
        target=fixture/'opt/usr/cc2-control';target.mkdir(parents=True);(target/'cc2-control').write_bytes(b'OLD')
        (target/'web/locales').mkdir(parents=True)
        (target/'web/locales/en.json').write_bytes(b'OLD JSON')
        (target/'web/index.html').write_bytes(b'OLD UI')
        keep=('cc2-control.conf','material-presets.json','ui-preferences.json','appearance.json','appearance.json.bak','bed-plates.json','spools.json','print-queue.json')
        for name in keep:(target/name).write_text('KEEP '+name)
        init=fixture/'init';marker=fixture/'running'
        init.write_text('#!/bin/sh\ncase "$1" in start) touch "'+str(marker)+'";; stop) rm -f "'+str(marker)+'";; esac\n');init.chmod(0o755)
        (stage/'cc2-control.init').write_bytes(init.read_bytes())
        commands=fixture/'bin';commands.mkdir()
        state=2 if scenario=='busy' else 1
        printer=fixture/'vendor-printer';printer.write_bytes(b'vendor-printer')
        daemon=fixture/'vendor-daemon';daemon.write_bytes(b'vendor-daemon')
        runtime=fixture/'runtime-printer';runtime.write_bytes(b'vendor-printer' if scenario!='runtime-mismatch' else b'other-runtime')
        expected_printer=hashlib.sha256(printer.read_bytes()).hexdigest() if scenario!='old-firmware' else '0'*64
        expected_daemon=hashlib.sha256(daemon.read_bytes()).hexdigest() if scenario!='stock-firmware' else '0'*64
        temperature=80 if scenario=='hot' else 24
        heater_target=60 if scenario=='heating' else 0
        status='{"connected":true,"machine":{"status":'+str(state)+',"x":0},"last_message_age":0,"extruder":{"temperature":'+str(temperature)+',"target":'+str(heater_target)+'},"heater_bed":{"temperature":24,"target":0},"x":0}'
        (commands/'wget').write_text('#!/bin/sh\ncase "$*" in *api/printer*) echo \''+status+'\';; *) echo \'{"service":"cc2-control","version":"'+pkg.VERSION+'","mqtt_registered":true,"snapshot_received":true}\';; esac\n')
        if scenario == 'slow-http':
            # Reproduce the race: a real child must get time to respond even
            # when the fixture accelerates the installer's retry backoff.
            wget = commands / 'wget'
            wget.write_text(wget.read_text().replace('#!/bin/sh\n', '#!/bin/sh\n/bin/sleep 0.2\n', 1))
        if scenario == 'http-timeout':
            # exec keeps the stalled reader in the PID the real watchdog owns.
            (commands/'wget').write_text('#!/bin/sh\nexec /bin/sleep 30\n')
        if scenario == 'delayed':
            # Simulate health becoming available after the 60-second launcher
            # delay. The old 30-attempt limit must fail this scenario.
            counter = fixture / 'health-attempts'
            wget = commands / 'wget'
            text = wget.read_text()
            text = text.replace('case "$*" in',
                'if [ -f "' + str(marker) + '" ]; then\n'
                '  case "$*" in *api/health*)\n'
                '    n=$(cat "' + str(counter) + '" 2>/dev/null || echo 0)\n'
                '    n=$((n+1)); echo "$n" > "' + str(counter) + '"\n'
                '    [ "$n" -gt 35 ] || exit 1;; esac\nfi\ncase "$*" in')
            wget.write_text(text)
        (commands/'pidof').write_text('#!/bin/sh\nif [ "$1" = elegoo_printer ]; then echo 2024; exit 0; fi\nif [ -f "'+str(marker)+'" ]; then echo 999; else exit 1; fi\n')
        # Only skip the outer two-second retry backoff. The HTTP watchdog's
        # one-second waits must remain real: no-op waits used to exhaust its
        # five-second budget before wget was scheduled, killing valid replies
        # and making the delayed-attempt count nondeterministic.
        sleep_script = '#!/bin/sh\n[ "$1" != 2 ] || exit 0\nexec /bin/sleep "$@"\n'
        (commands/'sleep').write_text(sleep_script)
        if scenario == 'stop-delayed':
            marker.touch()
            stopping=fixture/'stopping'
            init.write_text('#!/bin/sh\ncase "$1" in start) touch "'+str(marker)+'";; stop) touch "'+str(stopping)+'";; esac\n')
            (stage/'cc2-control.init').write_bytes(init.read_bytes())
            (commands/'sleep').write_text(sleep_script.replace('exec /bin/sleep', 'if [ -f "'+str(stopping)+'" ]; then rm -f "'+str(marker)+'" "'+str(stopping)+'"; fi\nexec /bin/sleep'))
        for p in commands.iterdir():p.chmod(0o755)
        (stage/'SHA256SUMS').write_text(''.join(hashlib.sha256(p.read_bytes()).hexdigest()+'  '+p.relative_to(stage).as_posix()+'\n' for p in sorted(stage.rglob('*')) if p.is_file() and p.name!='SHA256SUMS'))
        script=(stage/'install-on-printer.sh').read_text().replace('/opt/usr/cc2-control',str(target)).replace('/etc/init.d/cc2-control',str(init)).replace('/tmp/cc2-control-install.lock',str(fixture/'lock')).replace('/proc/$RUN_PID/exe',str(target/'cc2-control'))
        script=script.replace('/opt/bin/elegoo_printer',str(printer)).replace('/opt/inst/daemon-000/daemon-000',str(daemon)).replace('/proc/$printer_pid/exe',str(runtime)).replace(pkg.COMPATIBILITY['printer_sha256'],expected_printer).replace(pkg.COMPATIBILITY['daemon_sha256'],expected_daemon)
        memory = fixture / 'meminfo'
        memory.write_text('MemAvailable: 8192 kB\n' if scenario == 'low-memory' else '' if scenario == 'missing-memory' else 'MemAvailable: 65536 kB\n')
        script = script.replace('/proc/meminfo', str(memory))
        script=script.replace('STAGE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)','STAGE="'+str(stage)+'"')
        script=script.replace('"$STAGE/cc2-control" --installer-native-idle', 'exit 3' if scenario in ('busy','hot','heating') else ':')
        if scenario=='http-timeout':script=script.replace('"$tries" -lt 120','"$tries" -lt 1')
        if scenario=='rollback':
            script=script.replace(hashlib.sha256(binary).hexdigest(),'0'*64)
            # Exercise the same failure/rollback path without 120 real HTTP
            # polling sleeps. The delayed scenario keeps the production limit.
            assert '"$tries" -lt 120' in script
            script=script.replace('"$tries" -lt 120', '"$tries" -lt 3')
        path=fixture/'run.sh';path.write_text(script)
        result=subprocess.run(['sh',str(path)],env=dict(os.environ,PATH=str(commands)+':'+os.environ['PATH']),capture_output=True,text=True,timeout=120)
        assert (result.returncode==0)==(scenario in ('success','slow-http','delayed','stop-delayed')),scenario+'\n'+result.stdout+result.stderr
        assert (target/'cc2-control').read_bytes()==(bytes(binary) if scenario in ('success','slow-http','delayed','stop-delayed') else b'OLD')
        if scenario == 'delayed': assert int(counter.read_text()) == 36
        if scenario == 'http-timeout': assert 'Updater health/binary verification failed.' in result.stderr
        for name in keep:assert (target/name).read_text()=='KEEP '+name
        assert not (fixture/'lock').exists()
        if scenario in ('low-memory','missing-memory','old-firmware','stock-firmware','runtime-mismatch','hot','heating','busy'):
            assert not list(target.parent.glob('cc2-control-backup-*')), scenario
            assert not marker.exists(), scenario
        if scenario == 'success':
            assert (target/'web/index.html.gz').read_bytes() == packed_index
            assert not (target/'web/index.html').exists()
            assert (target/'web/locales/en.json.gz').read_bytes() == packed_locale
            assert not (target/'web/locales/en.json').exists()
            # Firmware installations keep their binary in /opt/inst; their
            # /opt/usr backup contains configuration only.
            backup = next(target.parent.glob('cc2-control-backup-*'))
            (backup/'installation/cc2-control').unlink()
            restore = (backup/'restore.sh').read_text().replace('/opt/usr/cc2-control',str(target)).replace('/etc/init.d/cc2-control',str(init)).replace('/tmp/cc2-control-install.lock',str(fixture/'lock'))
            restore=restore.replace('/opt/bin/elegoo_printer',str(printer)).replace('/opt/inst/daemon-000/daemon-000',str(daemon)).replace('/proc/$printer_pid/exe',str(runtime)).replace(pkg.COMPATIBILITY['printer_sha256'],expected_printer).replace(pkg.COMPATIBILITY['daemon_sha256'],expected_daemon)
            (backup/'restore.sh').write_text(restore)
            wget_script=(commands/'wget').read_text()
            (commands/'wget').write_text(wget_script.replace('"temperature":24','"temperature":80'))
            refused=subprocess.run(['sh',str(backup/'restore.sh')],env=dict(os.environ,PATH=str(commands)+':'+os.environ['PATH']),capture_output=True,text=True,timeout=10)
            assert refused.returncode != 0, 'Hot restore accepted'
            assert (target/'cc2-control').read_bytes() == bytes(binary)
            assert marker.exists()
            (commands/'wget').write_text(wget_script)
            result = subprocess.run(['sh',str(backup/'restore.sh')],env=dict(os.environ,PATH=str(commands)+':'+os.environ['PATH']),capture_output=True,text=True,timeout=10)
            assert result.returncode == 0, result.stdout + result.stderr
            assert not (target/'cc2-control').exists()
            for name in keep: assert (target/name).read_text() == 'KEEP '+name
            assert marker.exists() and not (fixture/'lock').exists()
    (prepared/'cc2-control').write_bytes(b'wrong architecture')
    try:pkg.package(prepared,ROOT/'scripts',source,output)
    except ValueError:pass
    else:raise AssertionError('Non-ARM binary accepted')
print('PASS: package checksums/modes, ARM guard, Idle rejection, config preservation, install/rollback simulation and configuration-only firmware backup restore')

