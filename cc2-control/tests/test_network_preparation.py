"""Read the actual network status response with synthetic boot and service data."""
from pathlib import Path
import json
import subprocess
import tempfile

HARNESS = r'''
#include "connections/state.h"
#include "connections/usb_policy.h"
#include <assert.h>

static int scenario;
static ng_journal request;
static const char old[] = "11111111-1111-4111-8111-111111111111";
static const char now[] = "22222222-2222-4222-8222-222222222222";
static int config_mock(ng_config *c, int *known) {
  ng_defaults(c);
  c->ethernet_support = scenario == 8;
  if (known) *known = 1;
  return scenario != 10;
}
static int boot(char *out) {
  strcpy(out, scenario == 0 ? old : now);
  return scenario != 4;
}
static int read_mock(const char *path, void *out, size_t cap, size_t *n, int secret) {
  const char *s = NULL;
  if (!strcmp(path, NG_STATE "/exhaust-network-boot")) {
    assert(secret);
    if (scenario == 2) return 0;
    s = scenario == 3 ? now : scenario == 11 ? "short" : old;
  } else if (!strcmp(path, "/tmp/cc2-network-compat-r1.camera.status")) {
    s = scenario == 5 ? "trial=NETWORK_COMPAT_R1 pid=301 role=camera patched=10 hooks=1 mode=1\n" :
        "trial=NETWORK_COMPAT_R1 pid=301 role=camera patched=1 hooks=1 mode=1\n";
  } else if (!strcmp(path, "/tmp/cc2-network-compat-r1.printer.status")) {
    if (scenario == 6) return 0;
    s = scenario == 7 ? "trial=NETWORK_COMPAT_R1 pid=402 role=camera patched=1 hooks=3 mode=1\n" :
        "trial=NETWORK_COMPAT_R1 pid=402 role=printer patched=1 hooks=3 mode=1\n";
  } else return 0;
  assert(strlen(s)<cap);
  *n=strlen(s);
  memcpy(out,s,*n+1);
  return 1;
}
#define ng_boot_id boot
#define ng_read_file read_mock
#define ng_journal_load(ptr) ((*(ptr) = request), 1)
#define ng_config_load config_mock
#define ng_effective_config(ptr) config_mock(ptr,NULL)
#define ng_lease_load(iface,lease) (0)
#define ng_usb_public_json(out) fputs("{}",out)
#define open(...) (-1)
#include "connections/public.h"
int main(void) {
  request.op=NG_SUPPORT;
  request.phase=NG_IDLE;
  ng_defaults(&request.previous);
  request.desired=request.previous;
  request.desired.ethernet_support=1;
  strcpy(request.boot,old);
  for (scenario=0; scenario<12; ++scenario) {
    strcpy(request.error, scenario==9 ? "recovery_incomplete" : "ethernet_exhaust_reboot_prepared");
    ng_public_json(stdout,1,1,0,scenario ? -1 : 1);
  }
  return 0;
}
'''

def check(run, compiler, emulator, root, tmp):
    unit, exe = tmp / 'net.c', tmp / 'net'
    unit.write_text(HARNESS, encoding='ascii')
    run([compiler, '-I',root/'src','-std=gnu11','-O2','-static','-Werror',unit,'-o',exe],root)
    records = [json.loads(row) for row in run([*emulator,exe],root).splitlines()]
    assert len(records) == 12
    for i, record in enumerate(records):
        assert record['ethernet_preparation'] == (
            'power_cycle' if i == 0 else '' if i in (8,9) else
            'restarted' if i in (1,5,6,7) else 'unknown'), (i,record)
        assert record['last_error'] == (
            'ethernet_exhaust_reboot_prepared' if i == 0 else 'recovery_incomplete' if i == 9 else '')
        assert record['prepared_camera'] == (301 if i in (1,6,7) else 0)
        assert record['prepared_printer'] == (402 if i in (1,5) else 0)
        assert record['config']['ethernet_support'] == (i == 8)
        assert '11111111-' not in str(record) and '22222222-' not in str(record)
    return records

if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as work:
        check(lambda args,cwd: subprocess.check_output(args,cwd=cwd,text=True),
              'cc',[],Path(__file__).resolve().parents[1],Path(work))
    print('PASS network preparation state across boots')
