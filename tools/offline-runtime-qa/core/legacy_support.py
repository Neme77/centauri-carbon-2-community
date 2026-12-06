"""Distinct raw-receipt legacy129 completion. Pending real ARM qualification."""
import io,json,re,sys,tarfile,uuid
import personal_evidence
from pathlib import Path

ASSETS={'filemeta':'fe9135bc318a5c7140e3e87808e92b0cbe2ec7c61f35de8f3762489e85b63be4','inventory.sh':'cdb021a2bb2553ef2bd1f8c946f08e35e67aa6384c18bbe834c085396e6786bf','protected.paths':'2b693c9f172f7fb447466a414b1b7bdf059d2b3ba9cd6f5ae7c9f7814ce95898'}
MANAGED_ENTRY='5a406477cab2988d983a6e45dd9d58d055c17a17937fa2021ad6af4a1b174ffd'
BRIDGE_ENTRY='52c7c8d8bd632efaac9cf0d469930d7997d8a1ffcb8a71d74f6a2a0ef6dfc1a8'
INNER_ENTRY='03e3e618aa8cb4f7baea418f2f5242d3cf6fa42b9966475c8c133c122d2694f9'
INNER_PACKET='152aeab8b5d6d774dd07438b8e82b6558c4246c80e525c45339dc256be886842'
MANAGERS={'published-444':'c574fc033398b1bc8c2d49392b7cd69811c83b2d2e5594ff4f4e10d89603f56a','universal07-pre-hu':'cd70154e4a357d2d49f941bace779fc903d1fca1db4d48893e939c9b53d566e8','published-universal07-hu':'93687e35472e533220c2990b87f827685b17304d0291c46f460c3d692d35fb6c'}

def take(c,blob,name):
    # The same immutable archive hashes were qualified for the existing bridge.
    # Directories are allowed as metadata only; no archive is extracted on PC.
    with tarfile.open(fileobj=io.BytesIO(blob),mode='r:*') as archive:
        seen=set();answer=None;total=0
        for m in archive:
            if m.name in seen or m.name.startswith('/') or any(p in ('','..','.') for p in m.name.split('/')) or not re.fullmatch(r'[A-Za-z0-9_./-]+',m.name) or (not m.isfile() and not m.isdir()):raise c.Refused('Nested same-packet archive is unsafe.')
            seen.add(m.name);total+=m.size
            if m.size<0 or total>67108864 or len(seen)>64:raise c.Refused('Nested same-packet archive exceeds bounds.')
            if m.name==name:
                if not m.isfile():raise c.Refused('Requested asset is not a regular file.')
                answer=archive.extractfile(m).read()
        if answer is None:raise c.Refused('Requested signed asset is absent.')
        return answer

def inventory_assets(c,m):
    p=m['packet'];packet=m['_packet_path'].read_bytes()
    if c.digest(packet)!=p['sha256'] or len(packet)!=p['bytes'] or p.get('payload_offset')!=407:raise c.Refused('Inventory source packet changed.')
    entry=take(c,packet[407:],'install-on-printer.sh')
    if c.digest(entry)!=p['outer_entry_sha256']:raise c.Refused('Signed outer entry changed.')
    offset=p.get('embedded_archive_offset')
    if type(offset)is not int or offset<4096 or offset%4096 or c.digest(entry[offset:])!=p['embedded_archive_sha256']:raise c.Refused('Signed outer archive differs.')
    managed=take(c,entry[offset:],'original-managed-entry.sh')
    if c.digest(managed)!=MANAGED_ENTRY or c.digest(managed[4096:])!='da151063a8edf353a61b12a0e5e65ff403332e131bf5af491969cefe6ba0d2b8':raise c.Refused('Original managed asset source differs.')
    bridge=take(c,managed[4096:],'panel-preparation.sh')
    if c.digest(bridge)!=BRIDGE_ENTRY or c.digest(bridge[12288:])!='11b97b9167295b3d8319e265cf5f8987b69c789cc6930e1c50e51b5e167cee87':raise c.Refused('Original canonical bridge archive differs.')
    assets={name:take(c,bridge[12288:],name) for name in ASSETS}
    if any(c.digest(v)!=ASSETS[k] for k,v in assets.items()):raise c.Refused('Canonical read-only inventory asset differs.')
    return assets

def parse_snapshot(c,text,kind):
    if len(text)>2097152 or c.one_field(text,'L129_SNAPSHOT_COMPLETE')!='1' or c.one_field(text,'L129_SNAPSHOT_KIND')!=kind:raise c.Refused('Native protected snapshot is incomplete.')
    values=re.findall(r'^L129_SNAPSHOT_BEGIN\r?\n(.*?)^L129_SNAPSHOT_END\r?$',text,re.M|re.S)
    if len(values)!=1:raise c.Refused('Protected snapshot is missing or duplicated.')
    snapshot=values[0].replace('\r\n','\n').encode('ascii')
    raw=c.one_field(text,'L129_JOURNAL_HEX')
    if raw=='ABSENT':journal='ABSENT';decoded={'phase':-1,'generation':0,'state':'dormant_no_journal_no_enable_or_activation_marker'}
    else:
        if not re.fullmatch(r'[0-9a-f]{384}',raw):raise c.Refused('Raw RFID journal is incomplete.')
        decoded=c.decode_journal(bytes.fromhex(raw));journal=decoded['sha256']
    c.validate_evidence(snapshot,journal)
    native=c.one_field(text,'L129_NATIVE')
    match=re.fullmatch(r'([0-9]+) ([0-9]+) '+c.NATIVE+r' /opt/usr/cc2-reactor-runtime-v2/elegoo_printer',native)
    if not match or int(match[1])<2 or int(match[2])<1:raise c.Refused('Native process identity is unknown.')
    boot=c.one_field(text,'L129_BOOT')
    if not c.BOOT.fullmatch(boot):raise c.Refused('Native snapshot boot identity is invalid.')
    return {'snapshot':snapshot,'sha256':c.digest(snapshot),'journal':journal,'decoded_journal':decoded,'native':native,'boot':boot}

def parse_ready(c,text,packet,token):
    if c.one_field(text,'READY_PROTOCOL')!='1' or c.one_field(text,'READY_JOB')!=token or not c.TOKEN.fullmatch(token):raise c.Refused('Ready receipt belongs to a different upload.')
    status=json.loads(c.one_field(text,'READY_STATUS'));verified=json.loads(c.one_field(text,'READY_VERIFIED_JSON'))
    if status.get('phase')!='ready' or type(status.get('pid'))is not int or status['pid']<0:raise c.Refused('Uploaded job is not ready.')
    if c.one_field(text,'READY_PACKET_SHA')!=packet['sha256'] or c.one_field(text,'READY_PACKET_BYTES')!=str(packet['bytes']):raise c.Refused('Ready uploaded packet differs.')
    if verified!={'verified':True,'version':'1.2.31','payload_bytes':packet['bytes']-407}:raise c.Refused('Ready signed verifier receipt differs.')
    return {'job':token,'packet_sha256':packet['sha256'],'packet_bytes':packet['bytes'],'verified':verified,'status':status}

def evaluate(c,text,ready,before,preinstall,after,packet):
    if c.one_field(text,'L129_PROTOCOL')!='1':raise c.Refused('Unknown legacy completion protocol.')
    state=c.one_field(text,'L129_REMOTE_STATE')
    if state=='IN_PROGRESS':return {'state':'IN_PROGRESS','reboot_authorized':False}
    if state!='READY_FOR_REVIEW' or re.search(r'^L129_ISSUE=',text,re.M):raise c.Refused('Legacy completion requires review.')
    token=c.one_field(text,'L129_CURRENT_BEFORE')
    if not ready or not c.TOKEN.fullmatch(token) or token!=ready.get('job') or c.one_field(text,'L129_CURRENT_AFTER')!=token or ready.get('packet_sha256')!=packet['sha256'] or ready.get('packet_bytes')!=packet['bytes']:raise c.Refused('Legacy job does not match the saved authenticated Ready packet.')
    raw=c.one_field(text,'L129_STATUS_BEFORE');status=json.loads(raw)
    if c.one_field(text,'L129_STATUS_AFTER')!=raw or status.get('phase')!='complete' or type(status.get('pid'))is not int or status['pid']<2:raise c.Refused('Legacy raw job is not stably complete.')
    if json.loads(c.one_field(text,'L129_VERIFIED_JSON'))!=ready['verified']:raise c.Refused('Legacy verifier receipt changed after upload.')
    exact={'L129_RUNTIME_PHASE':'COMPLETE','L129_RUNTIME_ROUTE':'direct','L129_RUNTIME_MANIFEST_SHA':'465b73235ee010967763d9511ae9ce20916956df678ef55d38dd5e547d5f5ee4','L129_SEQUENCE_STATE':'COMPLETE','L129_COMPLETED_STEPS':'base,panel,display,bell'}
    if any(c.one_field(text,k)!=v for k,v in exact.items()):raise c.Refused('Legacy direct/runtime component receipts are incomplete.')
    events=set(re.findall(r'^L129_INSTALL_EVENT=([^\r\n]+)$',text,re.M))
    if events!={'UNIFIED_LEGACY129_INDEPENDENT_SIGNED_CUMULATIVE_SELECTED','CC2_CUMULATIVE_OPERATION_COMPLETE','INSTALLER_EXIT=0 LAST_PHASE=startup-verification'}:raise c.Refused('Actual legacy installer completion events are missing.')
    host_events=set(re.findall(r'^L129_HOST_EVENT=([^\r\n]+)$',text,re.M))
    if host_events!={'HOST_COHORT_DURABLE_PREFIX=6','HOST_COHORT_CC2_SERVICE_VERIFIED','HOST_COHORT_APPLIED_AND_SERVICE_VERIFIED'}:raise c.Refused('Actual direct-host completion events are missing.')
    profile=c.one_field(text,'L129_MANAGER_PROFILE');legacy=c.one_field(text,'L129_LEGACY_PROFILE')
    if profile not in MANAGERS or (legacy!=profile and (legacy,profile)!=('private-upgrade04','universal07-pre-hu')):raise c.Refused('Legacy source/final family mismatch.')
    boot=c.one_field(text,'L129_BOOT_BEFORE')
    if not c.BOOT.fullmatch(boot) or c.one_field(text,'L129_BOOT_AFTER')!=boot:raise c.Refused('Kernel changed during collection.')
    health=json.loads(c.one_field(text,'L129_HEALTH_JSON'))
    if health.get('service')!='cc2-control' or health.get('version')!='1.2.31' or health.get('mode')!='protected-control' or any(health.get(k)is not True for k in ('mqtt_connected','mqtt_registered','snapshot_received')):raise c.Refused('Actual final panel/MQTT is not ready.')
    blocks=[]
    for side in ('BEFORE','AFTER'):
        rows=re.findall(r'^L129_PROCESSES_'+side+r'_BEGIN\r?\n(.*?)^L129_PROCESSES_'+side+r'_END\r?$',text,re.M|re.S)
        if len(rows)!=1:raise c.Refused('Final process inventory is incomplete.')
        blocks.append(rows[0].replace('\r\n','\n').strip())
    if blocks[0]!=blocks[1] or len(blocks[0].splitlines())!=3:raise c.Refused('Final processes changed during collection.')
    expected={(c.MANAGER_PATH,MANAGERS[profile]),('/opt/usr/cc2-panel-releases/'+c.TARGET+'/cc2-control',c.TARGET),('/opt/usr/cc2-reactor-runtime-v2/elegoo_printer',c.NATIVE)};seen=set();pids=set();native=None
    for row in blocks[0].splitlines():
        m=re.fullmatch(r'([0-9]+) ([0-9]+) ([0-9a-f]{64}) (/opt/[A-Za-z0-9_./-]+)',row)
        if not m or int(m[1])<2 or int(m[2])<1 or m[1]in pids or (m[4],m[3])not in expected or (m[4],m[3])in seen:raise c.Refused('Unexpected final legacy process role.')
        seen.add((m[4],m[3]));pids.add(m[1])
        if m[3]==c.NATIVE:native=row
    journal=c.one_field(text,'L129_JOURNAL_BEFORE')
    if c.one_field(text,'L129_JOURNAL_AFTER')!=journal:raise c.Refused('Journal changed during final collection.')
    if not all(isinstance(s,dict)for s in (before,preinstall,after)):raise c.Refused('Actual client preservation snapshots are missing.')
    if not(before['snapshot']==preinstall['snapshot']==after['snapshot']) or any(s['journal']!=journal or s['boot']!=boot or s['native']!=native for s in (before,preinstall,after)):raise c.Refused('Protected bytes/metadata/inodes, journal, kernel or native process changed across installation.')
    return {'state':'COMPLETE_FOR_REVIEW','route':'legacy129','current_job':token,'packet_sha256':packet['sha256'],'profile':profile,'journal':after['decoded_journal'],'client_before_preinstall_after_identical':True,'kernel_and_native_unchanged_across_install':True,'reboot_authorized':False}

class Session:
    def __init__(self,engine,route='legacy129'):self.e=engine;self.route=route;self.c=sys.modules[engine.__class__.__module__];self.stage=None;self.snapshots={};self.ready=None;self.final_attempted=False
    def script(self,key,*args):
        c=self.c;spec=self.e.m['completion'][self.route];path=c.local_file(self.e.root,spec[key]['file'])
        if c.file_digest(path)!=spec[key]['sha256']:raise c.Refused('Qualified legacy collector changed.')
        text=path.read_text()
        if re.search(r'@[A-Z_]+@',text):raise c.Refused('Unrendered collector: final approved packet is required.')
        return self.e.ssh.script(text,completion=True,arguments=args).decode('utf8','replace')
    def setup(self):
        c=self.c;assets=inventory_assets(c,self.e.m);stage='/opt/usr/cc2-offline-inventory-'+uuid.uuid4().hex;packet=stage+'/packet.cc2update';p=self.e.m['packet'];data=self.e.m['_packet_path'].read_bytes()
        self.e.report.json('legacy-inventory-stage.json',{'stage':stage,'packet_sha256':p['sha256'],'assets':ASSETS,'automatic_cleanup':False,'installer_executed':False})
        cmd='set -eu;umask 077;[ "$(id -u)" = 0 ];[ ! -L /opt ];[ ! -L /opt/usr ];[ ! -e '+stage+' ];[ ! -L '+stage+' ];mkdir -m 700 '+stage+';(set -C;cat > '+packet+');printf "%s  %s\\n" '+p['sha256']+' '+packet+' | sha256sum -c -;printf "%s  %s\\n" '+c.VERIFIER+' '+c.VERIFIER_PATH+' | sha256sum -c -;'+c.VERIFIER_PATH+' --verify '+packet
        self.e.ssh.command(cmd,data)
        for name,blob in assets.items():
            path=stage+'/'+name;mode='600'if name=='protected.paths'else'700'
            self.e.ssh.command('set -eu;umask 077;[ ! -L '+stage+' ];(set -C;cat > '+path+');printf "%s  %s\\n" '+ASSETS[name]+' '+path+' | sha256sum -c -;chmod '+mode+' '+path,blob)
        self.stage=stage;self.snapshot('before')
    def snapshot(self,kind):
        if kind in self.snapshots:return self.snapshots[kind]
        text=self.script('inventory',self.stage,kind);self.e.report.text('legacy-snapshot-'+kind+'.PRIVATE.txt',text)
        result=parse_snapshot(self.c,text,kind)
        personal=self.script('personal',self.stage);self.e.report.text('personal-snapshot-'+kind+'.PRIVATE.txt',personal)
        result['personal']=personal_evidence.parse(self.c,personal,result['native'],result['boot'])
        self.snapshots[kind]=result;return result
    def prepare_install(self,token):
        text=self.script('ready',token);self.e.report.text('legacy-ready.PRIVATE.txt',text)
        self.ready=parse_ready(self.c,text,self.e.m['packet'],token);self.e.report.json('legacy-ready-receipt.json',self.ready)
        preinstall=self.snapshot('preinstall');before=self.snapshots['before']
        if any(before[k]!=preinstall[k]for k in ('snapshot','journal','native','boot','personal')):raise self.c.FinalProofRefused('Protected native/personal data, journal, kernel or native process changed before Install; no Install was sent. Retain the report.')
    def finish_managed(self,proof):
        if self.final_attempted:raise self.c.FinalProofRefused('Final preservation evidence cannot be reused.')
        self.final_attempted=True
        try:
            after=self.snapshot('after');before=self.snapshots['before'];pre=self.snapshots['preinstall']
            if any(before[k]!=pre[k]or before[k]!=after[k]for k in ('snapshot','journal','native','boot','personal')):raise self.c.Refused('Native/personal preservation evidence changed across installation.')
            return dict(proof,client_native_and_personal_before_preinstall_after_identical=True,kernel_and_native_unchanged_across_install=True)
        except self.c.Refused as error:raise self.c.FinalProofRefused('Final preservation evidence refused; retain reports: '+str(error))from None
    def collect(self,token):
        if self.final_attempted:raise self.c.FinalProofRefused('Final preservation evidence was already collected or attempted; cached final evidence cannot be reused.')
        if not self.ready or token!=self.ready['job']:raise self.c.Refused('Saved Ready receipt is required for legacy completion.')
        text=self.script('collector',token);self.e.report.text('legacy-completion-latest.txt',text)
        if self.c.one_field(text,'L129_REMOTE_STATE')=='IN_PROGRESS':return {'state':'IN_PROGRESS','reboot_authorized':False}
        if self.c.one_field(text,'L129_REMOTE_STATE')!='READY_FOR_REVIEW':raise self.c.Refused('Legacy completion requires review.')
        # Validate transient health/roles/receipts before taking final evidence.
        # This provisional check is never returned as completion.
        evaluate(self.c,text,self.ready,self.snapshots['before'],self.snapshots['preinstall'],self.snapshots['before'],self.e.m['packet'])
        self.final_attempted=True
        try:
            after=self.snapshot('after')
            proof=evaluate(self.c,text,self.ready,self.snapshots['before'],self.snapshots['preinstall'],after,self.e.m['packet'])
            if self.snapshots['before']['personal']!=self.snapshots['preinstall']['personal']or self.snapshots['before']['personal']!=after['personal']:raise self.c.Refused('Personal credentials/settings bytes, metadata, inodes or absence changed.')
            return dict(proof,client_personal_before_preinstall_after_identical=True)
        except self.c.Refused as error:
            # The installer must never poll again with a cached final snapshot.
            raise self.c.FinalProofRefused('Final preservation evidence was refused; stop and retain all reports: '+str(error))from None
