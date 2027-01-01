/* Offline fixture only. Run in a private temporary directory with two simulated
 * authenticated panel slots, a known original theme and no real hardware. */
#define _GNU_SOURCE
#include <assert.h>
#include <stdatomic.h>
#include <sys/stat.h>
#include <unistd.h>
#include <string.h>
#define CC2_MAINTENANCE_LOCK "./lab-only.lock"
#define PC_ROOT "./cc2-panel-releases"
#define PREPARE_ROOT "./display"
#include "maintenance_barrier.h"
#include "panel-api/panel_slots.h"

static const char *running, *model="cc2", *app_update_verifier="fixture";
static int pair=1, ready=1, updating, post_error, stale, stopping, busy, on_hold, switch_pair;
static const char *const popup_pairs[][2]={
    {"b91276f82abbf82aaf30c2f30d4606b3a4a2ebdc3255111f17f37f5ca3608a2e",
     "fa023eef3a5bc27954ab25b6df6be69739d5e775f0c145fac4d52534e4bed32c"},
    {"stock-style","different"}
};
typedef int mqtt_client;
typedef struct {atomic_int emergency_sent;} console_state;
static int telemetry;
static long long now;
static long long monotonic_ms(void){return now+=6000;}
static int panel_api_self(const char *id){return !strcmp(id,running);}
static int popup_pair_index(void){return switch_pair && maintenance_barrier_active()?2:pair;}
static const char *app_panel_model_at(const char *p,int fresh){(void)p;(void)fresh;return model;}
static int uds_fresh(int *u){(void)u;return !stale;}
static int mqtt_stopping(const mqtt_client *m){(void)m;return stopping;}
static int app_update_active(void){return updating;}
static int printer_change_blocked(void){return busy;}
static int app_update_ready(const mqtt_client *m,console_state *c){(void)m;(void)c;return ready;}
static int standby_snapshot_allowed(const mqtt_client *m){(void)m;return !on_hold;}
static int sync_fixture(int fd){
    struct stat s;
    if(post_error && !fstat(fd,&s) && S_ISDIR(s.st_mode)){
        post_error=0;errno=EIO;return -1;
    }
    return fsync(fd);
}
#define fsync sync_fixture
#include "prepare_auto.h"
#undef fsync
static const char *image="./display/usr/images/theme_default/" PREPARE_NAME;
static int current(int opt){return prepare_access(opt,-1);}
static ino_t inode(void){struct stat s;assert(!lstat(image,&s));return s.st_ino;}
int main(int argc,char **argv){
    assert(argc==4 && geteuid()==0 && ps_id(argv[1]) && ps_id(argv[2]));
    assert(!access("./offline-fixture",F_OK));
    int dimmed=!strcmp(argv[3],"dimmed");
    int root=open(PC_ROOT,O_RDONLY|O_DIRECTORY|O_NOFOLLOW);
    int opt=prepare_dir(AT_FDCWD,PREPARE_ROOT);
    assert(root>=0 && opt>=0 && current(opt)==dimmed);
    running=argv[2];
    mqtt_client m=0;
    console_state c={0};
    ino_t start=inode();
    char active[65];
    assert(ps_service_ready(root,active)&&!strcmp(active,argv[1]));
    assert(prepare_once()==0); /* old slot owns the service */
    assert(ps_begin(root,argv[1],argv[2]) && ps_activate(root));
    prepare_auto_tick(&m,&c);
    assert(current(opt)==dimmed && inode()==start && ps_finish(root,0));
    assert(ps_service_ready(root,active)&&!strcmp(active,argv[1]));
    assert(prepare_once()==0 && current(opt)==dimmed && inode()==start);
    assert(ps_begin(root,argv[1],argv[2]) && ps_activate(root) && ps_finish(root,1));
    struct maintenance_barrier b=MAINTENANCE_BARRIER_INIT;
    assert(maintenance_barrier_acquire(&b));
    assert(!prepare_once() && maintenance_barrier_release(&b));
    for(unsigned i=0;i<3;i++){
        const char *p=(const char *[]){"pending","publication.next","request"}[i];
        assert(!mkdirat(root,p,0700));assert(!prepare_once());assert(!unlinkat(root,p,AT_REMOVEDIR));
    }
    stale=1;prepare_auto_tick(&m,&c);stale=0;
    stopping=1;prepare_auto_tick(&m,&c);stopping=0;
    updating=1;prepare_auto_tick(&m,&c);updating=0;
    ready=0;prepare_auto_tick(&m,&c);ready=1;
    busy=1;prepare_auto_tick(&m,&c);busy=0;
    on_hold=1;prepare_auto_tick(&m,&c);on_hold=0;
    atomic_store(&c.emergency_sent,1);prepare_auto_tick(&m,&c);atomic_store(&c.emergency_sent,0);
    model="cc2l";assert(prepare_once());model="cc2";
    pair=2;assert(prepare_once());pair=0;assert(prepare_once());pair=1;
    switch_pair=1;assert(prepare_once());switch_pair=0;
    assert(!mkdirat(opt,"usr/" PREPARE_LOCK,0700));
    prepare_auto_tick(&m,&c);
    assert(!unlinkat(opt,"usr/" PREPARE_LOCK,AT_REMOVEDIR));
    assert(current(opt)==dimmed && inode()==start);
    if(!dimmed){
        post_error=1;
        assert(prepare_once() && !post_error && current(opt)==0);
        puts("PREPARE_RESTORED_ON_POST_RENAME_FAILURE");
    }
    prepare_auto_tick(&m,&c);
    assert(current(opt)==1 && (!dimmed || start==inode()));
    ino_t installed=inode();
    assert(prepare_once() && installed==inode() && !maintenance_barrier_active());
    assert(ps_select(root,argv[1]));
    close(opt);close(root);
    puts(dimmed?"PREPARE_PREEXISTING_UNTOUCHED":"PREPARE_COMMITTED_ONCE");
    return 0;
}
