"""Actual coordinator -> actual normal worker -> PTY/RAM Canvas.

Kernel boot IDs and native/app processes are fixtures. No vendor executable,
physical UART or printer is accessed. ARM child exec uses an explicit emulator
launcher because Docker need not provide kernel binfmt registration.
"""
from pathlib import Path
import errno
import hashlib
import json
import os
import pty
import select
import signal
import struct
import subprocess
import tempfile
import threading
import time
from urllib.error import URLError
from urllib.request import urlopen

from test_stage_worker import fixture,put,spawn,MODULES,PATHS
from test_post_boot import Server,Handler
HERE=Path(__file__).resolve().parent
sha=lambda b:hashlib.sha256(b).hexdigest()
ABORT_CASES = ('abort-staged', 'abort-guarded', 'partial-snapshots', 'partial-applied',
               'rollback-failed', 'rollback-interrupted')
CASES=['install','cycle','bad-offset','cancel','guard-refused','wrong-phase','changed-worker','busy',*ABORT_CASES]

def crc(data):
    value=0xffff
    for b in data:
        value^=b
        for _ in range(8):value=(value>>1)^(0x8408 if value&1 else 0)
    return value
def packet(command,data):return b'\xa5\x5a'+bytes([command])+len(data).to_bytes(2,'big')+data+crc(data).to_bytes(2,'big')

class Canvas:
    def __init__(self,master,stock,case):
        self.master=master;self.stock=stock;self.case=case;self.process=None
        self.memory=bytearray(b'B'*0x4000+stock+b'\xff'*(53248-len(stock)))
        self.erases=0;self.runs=[];self.errors=[];self.frames=[];self.stop=threading.Event()
        self.thread=threading.Thread(target=self.peer,daemon=True);self.thread.start()
    def peer(self):
        data=b'';entered=False;offset=0;injected=False
        try:
            while not self.stop.is_set():
                if not select.select([self.master],[],[],.02)[0]:continue
                try:part=os.read(self.master,4096)
                except OSError as error:
                    if error.errno==errno.EIO:time.sleep(.01);continue
                    raise
                if not part:continue
                data+=part
                if not entered:
                    magic=b' \x1c Request Serial Bootloader!! ~'
                    if len(data)<len(magic):continue
                    assert data.startswith(magic),'bad boot request'
                    data=data[len(magic):];entered=True
                while len(data)>=5:
                    # A new normal transfer after a simulated reboot starts
                    # with the non-writing application boot request again.
                    magic=b' \x1c Request Serial Bootloader!! ~'
                    if data.startswith(magic):data=data[len(magic):];offset=0;continue
                    if data.startswith(magic[:min(len(data),len(magic))]) and len(data)<len(magic):break
                    assert data[:2]==b'\xa5\x5a'
                    length=int.from_bytes(data[3:5],'big');assert length<=1036
                    if len(data)<length+7:break
                    frame,data=data[:length+7],data[length+7:];command=frame[2];payload=frame[5:5+length]
                    assert crc(payload)==int.from_bytes(frame[-2:],'big')
                    self.frames.append(command)
                    if command==3:os.write(self.master,packet(3,payload));continue
                    if command==2:
                        assert offset==len(self.stock),'jump before full image'
                        self.runs.append(bytes(self.memory[0x4000:0x4000+len(self.stock)]));continue
                    if command==0:
                        assert payload==struct.pack('<I',len(self.stock))
                        self.erases+=1;offset=0;self.memory[0x4000:]=b'\xff'*53248
                        os.write(self.master,packet(0,struct.pack('<I',53248)));continue
                    assert command==1 and length>=16
                    position,size,total=struct.unpack_from('<III',payload)
                    assert position==offset and 4<=size<=1024 and size%4==0 and total==len(self.stock) and length==size+12 and position+size<=len(self.stock)
                    self.memory[0x4000+position:0x4000+position+size]=payload[12:];offset+=size
                    if offset==10240 and not injected and self.case in ['bad-offset','cancel']:
                        injected=True
                        if self.case=='cancel':
                            assert self.process is not None
                            os.kill(self.process.pid,signal.SIGTERM)
                            continue
                        os.write(self.master,packet(1,struct.pack('<II',size,offset-4)));continue
                    os.write(self.master,packet(1,struct.pack('<II',size,offset)))
        except Exception as error:self.errors.append(repr(error))
    def close(self):self.stop.set();self.thread.join(timeout=3)

def panel_fixture(folder, component, coordinator, profile, flags):
    """Run the actual panel HTTP service alongside the inert pinned app."""
    src=HERE.parents[2]/'cc2-control/src'
    api=folder/'base-api';api.mkdir(mode=0o700)
    executable=folder/'panel-probe'
    defines={'CC2_RFID_NATIVE_ROOT':str(component),'CC2_BASE_API_ROOT':str(api),
             'CC2_MAINTENANCE_LOCK':str(folder/'install.lock')}
    subprocess.run(['gcc',*flags,'-pthread','-DCC2_NETWORK_STATUS_LIBRARY',
                    *['-D'+key+'='+json.dumps(value) for key,value in defines.items()],
                    *[src/(name+'.c') for name in ('main','mqtt','console','control','panda','uds','network_status')],
                    '-lm','-o',executable],check=True,timeout=120)
    worker=coordinator.read_bytes()
    put(api/'coordinator',worker,0o700)
    put(api/'app-integration.json',json.dumps(dict(protocol=1,app_sha256=sha(executable.read_bytes()),
        coordinator_sha256=sha(worker),capture_sha256=sha(b'unused'),profile_sha256=sha(profile))).encode())
    return executable

def panel_status():
    deadline=time.monotonic()+12
    while time.monotonic()<deadline:
        try:
            with urlopen('http://127.0.0.1:8092/api/rfid/lifecycle',timeout=1) as response:
                status=json.load(response)
            if not status['busy']:
                return status
        except URLError:
            pass
        time.sleep(.1)
    raise AssertionError('No settled lifecycle status from panel fixture')

def run(architectures=None,cases=CASES,panel_restart=False):
    stock=Path(os.environ.get('CC2_TEST_STOCK_CANVAS','/stock-canvas.bin')).read_bytes();patched=stock[:0x88d4]+bytes.fromhex('22e000bf')+stock[0x88d8:]
    flags=['-O2','-std=c11','-Wall','-Wextra','-Wpedantic','-Werror','-D_POSIX_C_SOURCE=200809L']
    count=0
    with tempfile.TemporaryDirectory(prefix='cc2-coordinated-flow-') as temporary:
        root=Path(temporary);dummy=root/'dummy';dummy_source=root/'dummy.c'
        dummy_source.write_text('#include <fcntl.h>\n#include <stdio.h>\n#include <sys/mman.h>\n#include <unistd.h>\nint main(int n,char**v){for(int i=1;i<n;i++){int f=open(v[i],O_RDONLY);if(f<0||mmap(0,4096,PROT_READ,MAP_PRIVATE,f,0)==MAP_FAILED)return 2;close(f);}puts("READY");fflush(stdout);for(;;)pause();}\n')
        fault=root/'fault.h'
        fault.write_text(r'''#define _GNU_SOURCE
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <stdio.h>
static void fixture_fault(const char *point,unsigned index){
    const char *phase=getenv("TX_FIXTURE_POINT"),*at=getenv("TX_FIXTURE_INDEX");
    if(!phase||!at||strcmp(phase,point)||index!=strtoul(at,NULL,10))return;
    const char *target=getenv("TX_FIXTURE_TARGET"),*saved=getenv("TX_FIXTURE_SAVED");
    if(!target)_exit(91);
    if(!saved||rename(target,saved)||symlink("/nonexistent-test-target",target))_exit(92);
}
#define TX_FAULT(point,index) fixture_fault(point,index)
''')
        subprocess.run(['gcc',*flags,dummy_source,'-o',dummy],check=True,timeout=60);dummy_bytes=dummy.read_bytes()
        with Server(('127.0.0.1',0),Handler) as server:
            server.mode='host';http_thread=threading.Thread(target=server.serve_forever,daemon=True);http_thread.start()
            try:
                for arch,compiler,extra,runner in architectures or [('host','gcc',[],[]),('arm','arm-linux-gnueabihf-gcc',['-static','-D_TIME_BITS=32','-D_FILE_OFFSET_BITS=32'],['qemu-arm'])]:
                    for case in cases:
                        folder=root/f'{arch}-{case}'
                        component,tree,native,app,old,new,profile,fresh=fixture(folder,dummy_bytes,stock);folder.chmod(0o700)
                        boot_file=folder/'kernel-boot-id';put(boot_file,Path('/proc/sys/kernel/random/boot_id').read_bytes())
                        master,slave=pty.openpty();device=os.ttyname(slave);os.close(slave)
                        memory=Canvas(master,stock,case);processes=[]
                        try:
                            worker=component/'worker.arm' if runner else component/'transfer-worker'
                            defines={'CV_BASE':str(component),'CV_ORIGINAL':str(folder/'stock.bin'),'CV_CHANNEL':str(folder),
                                'CV_MODULE':str(component/'libcc2-rfid.so'),'CV_MODULE_SHA':sha((component/'libcc2-rfid.so').read_bytes()),
                                'CV_EXE_SHA':sha(dummy_bytes),'CV_GUARD':str(component/'fresh-guard.sh'),'CV_GUARD_SHA':sha(fresh),
                                'CV_TTY':device,'CV_BOOT_ID':str(boot_file)}
                            subprocess.run([compiler,*flags,*extra,'-DCV_COORDINATED=1',
                                *['-D'+key+'='+json.dumps(value) for key,value in defines.items()],
                                '-I'+str(HERE.parent/'host'),HERE.parent/'transfer/canvas_worker.c','-o',worker],check=True,timeout=120)
                            worker.chmod(0o700)
                            if runner:
                                put(component/'transfer-worker',f'#!/bin/sh\nset -eu\n[ "$(sha256sum "{worker}" | cut -d " " -f 1)" = {sha(worker.read_bytes())} ] || exit 125\nexec qemu-arm "{worker}" "$@"\n'.encode(),0o700)
                            config={'SC_BASE':str(component),'SC_PREFIX':str(tree),'SC_PROFILE_SHA':sha(profile),
                                'SC_APP_SHA':sha(dummy_bytes),'SC_NATIVE_SHA':sha(dummy_bytes),'SC_FRESH_SHA':sha(fresh),
                                'SC_RUN_SHA':sha((tree/'opt/bin/run_printer.sh').read_bytes()),
                                'SC_READY':str(folder/'ready'),'SC_ORIGINAL':str(folder/'stock.bin'),'SC_BOOT_ID':str(boot_file),
                                'CC2_MAINTENANCE_LOCK':str(folder/'install.lock'),
                                'SC_STRICT_SHA':sha((component/'libcc2-rfid.so').read_bytes()),
                                'SC_TRANSFER_SHA':sha((component/'transfer-worker').read_bytes())}
                            for key,path in zip(['SC_REACTOR_SHA','SC_CAVITY_SHA','SC_NETWORK_SHA','SC_OLD_RFID_SHA'],MODULES):config[key]=sha((tree/path[1:]).read_bytes())
                            coordinator=folder/'coordinator'
                            subprocess.run([compiler,*flags,*extra,'-DVC_PORT='+str(server.server_address[1]),
                                *['-D'+key+'='+json.dumps(value) for key,value in config.items()],
                                *(['-include',str(fault)] if case in ABORT_CASES else []),
                                '-I'+str(HERE.parent/'host'),HERE/'coordinator.c','-lm','-o',coordinator],check=True,timeout=120)
                            a=spawn(app,[]);processes.append(a)
                            n=spawn(native,[tree/p[1:] for p in MODULES]);processes.append(n)
                            put(folder/'ready',struct.pack('<8sQQQII',b'CC2RF1\0\0',123,0,0,n.pid,1))
                            env=dict(os.environ,SC_CASE='ready',SC_TRACE=str(folder/'fresh-count'))
                            def invoke(action,timeout=30):
                                return subprocess.run([*runner,coordinator,action],env=env,capture_output=True,text=True,timeout=timeout)
                            def inject(point,index,target=None):
                                env.update(TX_FIXTURE_POINT=point,TX_FIXTURE_INDEX=str(index))
                                if target is not None:
                                    env.update(TX_FIXTURE_TARGET=str(target),TX_FIXTURE_SAVED=str(folder/'saved'))
                            def remove_fault(target=None):
                                for key in ('POINT','INDEX','TARGET','SAVED'):
                                    env.pop('TX_FIXTURE_'+key,None)
                                if target is not None:
                                    assert target.is_symlink()
                                    target.unlink();(folder/'saved').rename(target)
                            if case in ('partial-snapshots','partial-applied'):
                                target=tree/PATHS[1][1:]
                                inject('snapshot' if case=='partial-snapshots' else 'renamed',0,target)
                                staged=invoke('--stage-host')
                                assert staged.returncode==1 and not (folder/'install.lock').exists(),(case,staged.stderr)
                                remove_fault(target)
                            else:
                                staged=invoke('--stage-host');assert staged.returncode==0,(arch,case,staged.stdout,staged.stderr)
                            if case not in ABORT_CASES or case=='abort-guarded':
                                n.terminate();n.wait(timeout=5)
                                n=spawn(native,[tree/p[1:] for p in MODULES[:3]]+[component/'libcc2-rfid.so']);processes.append(n)
                                put(folder/'ready',struct.pack('<8sQQQII',b'CC2RF1\0\0',456,0,0,n.pid,1))
                                put(boot_file,b'00000000-0000-0000-0000-000000000002\n')
                            if case in ABORT_CASES:
                                before=(component/'lifecycle').read_bytes()
                                generation=int.from_bytes(before[24:32],'little')
                                action=f'--abort-staged-host={generation}'
                                targets=[tree/path[1:] for path in PATHS]
                                original_modes=[path.stat().st_mode for path in targets]
                                staged_bytes=[path.read_bytes() for path in targets]
                                ready=component/'startup-tx/ready'
                                if case=='partial-snapshots':
                                    assert staged_bytes==old and not ready.exists()
                                    assert (component/'startup-tx/0.old').exists()
                                if case=='partial-applied':
                                    assert staged_bytes==new[:1]+old[1:] and ready.is_file()
                                    ready.rename(ready.with_name('ready-saved'))
                                    assert invoke(action).returncode==1
                                    assert (component/'lifecycle').read_bytes()==before
                                    assert [path.read_bytes() for path in targets]==staged_bytes
                                    ready.with_name('ready-saved').rename(ready)

                                def still_staged():
                                    assert (component/'lifecycle').read_bytes()==before
                                    assert [path.read_bytes() for path in targets]==staged_bytes
                                    assert not memory.frames

                                assert invoke(f'--abort-staged-host={generation+1}').returncode!=0
                                still_staged()
                                env['SC_CASE']='first-guard-refused'
                                (folder/'fresh-count').unlink()
                                assert invoke(action).returncode!=0
                                still_staged()
                                env['SC_CASE']='ready'
                                put(component/'original-stock-44.bin',b'bad')
                                assert invoke(action).returncode!=0
                                still_staged()
                                put(component/'original-stock-44.bin',stock)
                                check_panel=panel_restart and arch=='host' and case=='rollback-failed'
                                if check_panel:
                                    panel=panel_fixture(folder,component,coordinator,profile,flags)
                                    command=[panel,'--port','8092','--panda-port','0','--config',folder/'no-mqtt']
                                    first_panel=subprocess.Popen(command,cwd=folder,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
                                    processes.append(first_panel)
                                    assert panel_status()['phase']==1
                                if case=='rollback-failed':
                                    inject('renamed',7,targets[6])
                                elif case=='rollback-interrupted':
                                    inject('renamed',7)
                                stopped=invoke(action)
                                expected={'rollback-failed':1,'rollback-interrupted':91}.get(case,0)
                                assert stopped.returncode==expected,(arch,case,stopped.stdout,stopped.stderr)
                                after=(component/'lifecycle').read_bytes()
                                assert after[16]==9 and int.from_bytes(after[24:32],'little')==generation+1
                                status=json.loads(invoke('--status').stdout)
                                assert status['reboot_required']==(expected==0)
                                assert status['barrier']==(case=='rollback-interrupted')
                                if case=='rollback-failed':
                                    assert 'staged_host_abort_incomplete' in stopped.stderr
                                    assert targets[7].read_bytes()==old[7] and targets[6].is_symlink()
                                    assert invoke('--remove-host').returncode!=0
                                    if check_panel:
                                        previous_boot=boot_file.read_bytes()
                                        first_panel.terminate();first_panel.wait(timeout=5)
                                        restarted=subprocess.Popen(command,cwd=folder,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
                                        processes.append(restarted)
                                        assert restarted.pid!=first_panel.pid
                                        failed=panel_status()
                                        assert failed['phase']==9 and failed['result']==0 and not failed['host_restore_blocked'],failed
                                        assert not failed['reboot_required'],('premature reboot after CC2 process restart',failed)
                                        assert failed['host_restore_incomplete'],failed
                                        assert boot_file.read_bytes()==previous_boot
                                    remove_fault(targets[6])
                                    assert invoke('--remove-host').returncode==0
                                    if check_panel:
                                        deadline=time.monotonic()+10
                                        while time.monotonic()<deadline:
                                            success=panel_status()
                                            if success['reboot_required']:break
                                            time.sleep(.2)
                                        assert success['phase']==9 and success['reboot_required'] and not success['host_restore_incomplete'],success
                                        assert boot_file.read_bytes()==previous_boot
                                        helper=folder/'base-api/coordinator'
                                        saved=helper.with_name('saved-coordinator')
                                        helper.rename(saved)
                                        put(helper,saved.read_bytes()+b'changed',0o700)
                                        changed=panel_status()
                                        assert changed['phase']==9 and changed['generation']==success['generation'],changed
                                        assert not changed['reboot_required'] and changed['host_restore_incomplete'],changed
                                        saved.replace(helper)
                                        deadline=time.monotonic()+10
                                        while time.monotonic()<deadline:
                                            recovered=panel_status()
                                            if recovered['reboot_required']:break
                                            time.sleep(.2)
                                        assert recovered['generation']==success['generation'] and recovered['reboot_required'],recovered
                                        assert not recovered['host_restore_incomplete'] and boot_file.read_bytes()==previous_boot
                                        print('PASS: restored phase-9 status after replacing and restoring the pinned helper',flush=True)
                                        restarted.terminate();restarted.wait(timeout=5)
                                        print('PANEL_RESTART_EVIDENCE='+json.dumps([failed,success]),flush=True)
                                if case=='rollback-interrupted':
                                    assert targets[7].read_bytes()==old[7] and targets[0].read_bytes()==new[0]
                                    assert invoke('--remove-host').returncode!=0
                                    remove_fault()
                                    # Only the fixture reboot clears the volatile lock.
                                    (folder/'install.lock').rmdir()
                                else:
                                    assert [path.read_bytes() for path in targets]==old
                                    assert invoke('--advance').returncode==0
                                    assert json.loads(invoke('--status').stdout)['reboot_required']
                                assert invoke(action).returncode!=0 and (component/'lifecycle').read_bytes()==after
                                n.terminate();n.wait(timeout=5)
                                n=spawn(native,[tree/p[1:] for p in MODULES]);processes.append(n)
                                put(folder/'ready',struct.pack('<8sQQQII',b'CC2RF1\0\0',901,0,0,n.pid,1))
                                put(boot_file,b'00000000-0000-0000-0000-000000000003\n')
                                disabled=invoke('--advance')
                                assert disabled.returncode==0,(arch,case,disabled.stdout,disabled.stderr)
                                assert (component/'lifecycle').read_bytes()[16]==10
                                assert [path.read_bytes() for path in targets]==old
                                assert [path.stat().st_mode for path in targets]==original_modes
                                assert not (folder/'install.lock').exists()
                                assert invoke('--stage-host').returncode==0
                                assert invoke(action).returncode!=0
                                assert (component/'lifecycle').read_bytes()[16]==1
                                assert [path.read_bytes() for path in targets]==new
                                assert (component/'original-stock-44.bin').read_bytes()==stock
                                assert not memory.frames and not memory.errors and not (component/'worker.lock').exists()
                                assert n.poll() is None and a.poll() is None
                                count+=1
                                continue
                            if case!='install':
                                verified=invoke('--verify-host-boot');assert verified.returncode==0,(arch,case,verified.stdout,verified.stderr)
                            before=(component/'lifecycle').read_bytes()
                            if case=='guard-refused':env['SC_CASE']='first-guard-refused'
                            if case=='wrong-phase':
                                from test_stage_worker import seed_journal
                                seed_journal(component,profile,1);before=(component/'lifecycle').read_bytes()
                            if case=='changed-worker':put(component/'transfer-worker',(component/'transfer-worker').read_bytes()+b'changed',0o700)
                            if case=='busy':(folder/'install.lock').mkdir(mode=0o700)
                            action='--advance' if case=='install' else '--install-filter'
                            active=subprocess.Popen([*runner,coordinator,action],env=env,stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True)
                            memory.process=active;stdout,stderr=active.communicate(timeout=30)
                            success=case in ['install','cycle']
                            assert (active.returncode==0)==success,(arch,case,stdout,stderr,memory.errors)
                            if case in ['install','cycle','bad-offset','cancel']:
                                deadline=time.monotonic()+1
                                while len(memory.runs)<1 and not memory.errors and time.monotonic()<deadline:time.sleep(.01)
                                assert n.poll() is not None and a.poll() is None
                                assert (component/'lifecycle').read_bytes()[16]==(4 if success else 7)
                                assert memory.runs==([patched] if success else [stock]),(arch,case,stdout,stderr,memory.runs,memory.errors)
                                assert (folder/'install.lock').is_dir()
                                state=json.loads(invoke('--status').stdout);assert not state['busy'] and state['reboot_required'] and state['barrier']
                                old_erases=memory.erases
                                waiting=invoke('--advance');assert waiting.returncode==0 and memory.erases==old_erases
                                # Simulated complete boot clears only the owned,
                                # empty volatile lock. Persistent evidence stays.
                                os.rmdir(folder/'install.lock')
                                n=spawn(native,[tree/p[1:] for p in MODULES[:3]]+[component/'libcc2-rfid.so']);processes.append(n)
                                put(folder/'ready',struct.pack('<8sQQQII',b'CC2RF1\0\0',789,0,0,n.pid,1))
                                put(boot_file,b'00000000-0000-0000-0000-000000000003\n')
                                checked=invoke('--verify-filter-boot' if success else '--verify-stock-boot')
                                assert checked.returncode==0,(arch,case,checked.stdout,checked.stderr)
                                assert (component/'lifecycle').read_bytes()[16]==(5 if success else 8)
                                stable=invoke('--advance');assert stable.returncode==0 and memory.erases==old_erases
                                if case=='cycle':
                                    untouched_frames=len(memory.frames)
                                    checked=invoke('--check-active')
                                    assert checked.returncode==0,(arch,checked.stdout,checked.stderr)
                                    assert len(memory.frames)==untouched_frames and (component/'lifecycle').read_bytes()[16]==5
                                    restored=invoke('--restore-original');assert restored.returncode==0,(arch,restored.stdout,restored.stderr,memory.errors)
                                    deadline=time.monotonic()+1
                                    while len(memory.runs)<2 and not memory.errors and time.monotonic()<deadline:time.sleep(.01)
                                    assert memory.runs==[patched,stock] and (component/'lifecycle').read_bytes()[16]==7
                                    os.rmdir(folder/'install.lock');put(boot_file,b'00000000-0000-0000-0000-000000000004\n')
                                    n=spawn(native,[tree/p[1:] for p in MODULES[:3]]+[component/'libcc2-rfid.so']);processes.append(n)
                                    put(folder/'ready',struct.pack('<8sQQQII',b'CC2RF1\0\0',890,0,0,n.pid,1))
                                    assert invoke('--verify-stock-boot').returncode==0
                                    assert (component/'lifecycle').read_bytes()[16]==8
                                    # Explicit host removal follows a verified
                                    # stock boot; it is never an automatic side
                                    # effect of observing phase 8.
                                    frames_before=len(memory.frames)
                                    assert invoke('--advance').returncode==0
                                    assert (component/'lifecycle').read_bytes()[16]==8
                                    removed=invoke('--remove-host')
                                    assert removed.returncode==0,(arch,removed.stdout,removed.stderr)
                                    assert (component/'lifecycle').read_bytes()[16]==9
                                    for i,path in enumerate(PATHS):assert (tree/path[1:]).read_bytes()==old[i]
                                    assert invoke('--advance').returncode==0
                                    assert (component/'lifecycle').read_bytes()[16]==9
                                    n.terminate();n.wait(timeout=5)
                                    n=spawn(native,[tree/p[1:] for p in MODULES]);processes.append(n)
                                    put(folder/'ready',struct.pack('<8sQQQII',b'CC2RF1\0\0',901,0,0,n.pid,1))
                                    put(boot_file,b'00000000-0000-0000-0000-000000000005\n')
                                    disabled=invoke('--advance')
                                    assert disabled.returncode==0,(arch,disabled.stdout,disabled.stderr)
                                    assert (component/'lifecycle').read_bytes()[16]==10
                                    assert invoke('--advance').returncode==0
                                    assert len(memory.frames)==frames_before
                                    # Reactivation reuses exact verified backup
                                    # and transaction, but requires a new boot.
                                    previous=(component/'lifecycle').read_bytes()
                                    staged=invoke('--stage-host')
                                    assert staged.returncode==0,(arch,staged.stdout,staged.stderr)
                                    after=(component/'lifecycle').read_bytes()
                                    assert after[16]==1 and after[32:48]==previous[32:48]
                                    assert int.from_bytes(after[24:32],'little')>int.from_bytes(previous[24:32],'little')
                                    assert after[48:84]==b'00000000-0000-0000-0000-000000000005'
                                    for i,path in enumerate(PATHS):assert (tree/path[1:]).read_bytes()==new[i]
                                    assert invoke('--advance').returncode==0
                                    assert (component/'lifecycle').read_bytes()[16]==1 and len(memory.frames)==frames_before
                            else:
                                assert not memory.frames and n.poll() is None and a.poll() is None
                                assert (component/'lifecycle').read_bytes()==before
                                if case!='busy':assert not (folder/'install.lock').exists()
                            assert not memory.errors,(arch,case,memory.errors)
                            assert bytes(memory.memory[:0x4000])==b'B'*0x4000
                            assert (component/'original-stock-44.bin').read_bytes()==stock
                            count+=1
                        finally:
                            memory.close();os.close(master)
                            for process in processes:
                                if process.poll() is None:process.terminate()
                                process.wait(timeout=5)
            finally:server.shutdown();http_thread.join(timeout=5)
    print(f'PASS: {count} actual coordinator/transfer-worker flows, PTY/RAM only; qualified normal flow and staged-abort cases')
    return count
if __name__=='__main__':run()
