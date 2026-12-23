"""Network/manager must distinguish the worker from a manual decision."""
import json
from pathlib import Path
import subprocess
import tempfile

HARNESS = r'''
#include "connections/state.h"
#include "connections/usb_policy.h"
static ng_journal request;
static int lock_state;
static int config_mock(ng_config *c,int *known){
    ng_defaults(c);
    if(known)*known=1;
    return 1;
}
static int take_lock(void){
    if(!lock_state)return 0;
    errno=EAGAIN;
    return -1;
}
#define ng_now() 1000LL
#define ng_boot_id(...) 0
#define ng_read_file(...) 0
#define ng_journal_load(ptr) ((*(ptr)=request),1)
#define ng_config_load config_mock
#define ng_effective_config(ptr) config_mock(ptr,NULL)
#define ng_lease_load(...) 0
#define ng_usb_public_json(out) fputs("{}",out)
#define open(...) (lock_state<0?-1:7)
#define flock(...) take_lock()
#define close(...) ((void)0)
#include "connections/public.h"
int main(void){
    request.op=NG_SELECT;
    request.port=8081;
    request.proof_interface=NG_ETHERNET;
    request.deadline=121000;
    strcpy(request.expected_ip,"192.0.2.11");
    strcpy(request.token,"0123456789abcdef0123456789abcdef");
    for(int phase=NG_APPLYING;phase<=NG_RESTORING;phase++){
        request.phase=phase;
        lock_state=0;
        ng_public_json(stdout,1,1,1,-1);
        ng_public_json(stdout,1,1,0,0);
    }
    request.phase=NG_PENDING;
    lock_state=1;
    ng_public_json(stdout,1,1,0,0);
    lock_state=-1;
    ng_public_json(stdout,1,1,0,0);
    lock_state=0;
    request.proof_interface=NG_WIFI;
    ng_public_json(stdout,1,0,0,0);
    request.deadline=1000;
    ng_public_json(stdout,1,1,0,0);
    request.phase=NG_IDLE;
    ng_public_json(stdout,1,1,0,0);
    return 0;
}
'''

def check(text):
    rows = [json.loads(line) for line in text.splitlines()]
    assert len(rows) == 13
    assert [r['phase'] for r in rows[:8]] == [p for p in ('applying','pending','saving','restoring') for _ in range(2)]
    assert all(r['busy'] for r in rows[:-1])
    assert [i for i,r in enumerate(rows[:-1]) if r['pending']['actionable']] == [3,10]
    assert rows[3]['pending']['interface'] == 'ethernet'
    assert rows[3]['pending']['seconds'] == 120
    assert rows[10]['pending']['interface'] == 'wifi' and not rows[10]['ready']
    assert rows[11]['pending']['seconds'] == 0
    assert rows[12]['pending'] is None and not rows[12]['busy']

if __name__ == '__main__':
    root = Path(__file__).resolve().parents[1]
    with tempfile.TemporaryDirectory() as work:
        unit, exe = Path(work)/'handoff.c', Path(work)/'handoff'
        unit.write_text(HARNESS, encoding='ascii')
        subprocess.run(['cc','-std=gnu11','-O2','-I',root/'src',unit,'-o',exe],check=True)
        check(subprocess.check_output([exe],text=True))
    print('PASS network handoff state')
