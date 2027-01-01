/* SPDX-License-Identifier: GPL-3.0-or-later
 * Included by main.c on managed builds only. Never change a display while
 * the supervisor can still roll this candidate back. A prior dimmed image
 * belongs to the previous install and must not be overwritten on rollback. */
#ifndef CC2_PREPARE_AUTO_H
#define CC2_PREPARE_AUTO_H
#ifndef PREPARE_ROOT
#define PREPARE_ROOT "/opt"
#endif

static int prepare_classic(void) {
    /* Match both components by identity, independent of popup list order. */
    int pair=popup_pair_index();
    if(!pair || geteuid()!=0 ||
       strcmp(popup_pairs[pair-1][0],"b91276f82abbf82aaf30c2f30d4606b3a4a2ebdc3255111f17f37f5ca3608a2e") ||
       strcmp(popup_pairs[pair-1][1],"fa023eef3a5bc27954ab25b6df6be69739d5e775f0c145fac4d52534e4bed32c"))
        return 0;
    return !strcmp(app_panel_model_at(app_update_verifier,0),"cc2");
}

static int prepare_committed(void) {
    char id[65];
    int root=open(PC_ROOT,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
    if(root<0) return 0;
    int ok=ps_service_ready(root,id) && ps_absent(root,"request") &&
        ps_absent(root,"request.next") && panel_api_self(id);
    close(root);
    return ok;
}

/* Recheck identity after acquiring the kit lock, before any file write. */
#define PREPARE_WRITE_ALLOWED() (prepare_classic() && prepare_committed())
#include "prepare_mask.h"
#undef PREPARE_WRITE_ALLOWED

/* Return 0 only for a transient hold. Recheck under the manager's own
 * barrier, then use the same exclusive display lock as the stock-style kit. */
static int prepare_once(void) {
    if(maintenance_barrier_active() || !prepare_committed()) return 0;
    if(!prepare_classic()) return 1;
    int opt=prepare_dir(AT_FDCWD,PREPARE_ROOT);
    if(opt<0) return 1;
    int state=prepare_access(opt,-1);
    if(state!=0) {close(opt);return state==-3 ? 0 : 1;}
    struct maintenance_barrier held=MAINTENANCE_BARRIER_INIT;
    if(!maintenance_barrier_acquire(&held)) {close(opt);return 0;}
    int result=prepare_access(opt,1);
    if(result!=1 && result!=-3)
        fprintf(stderr,"Prepare graphic deferred: display verification failed\n");
    close(opt);
    int released=maintenance_barrier_release(&held);
    if(!released) fprintf(stderr,"Prepare maintenance lock requires review\n");
    return result!=-3 || !released;
}

static void prepare_auto_tick(const mqtt_client *m,console_state *console) {
    static int complete;
    static long long next;
    if(complete) return;
    long long now=monotonic_ms();
    if(now<=0 || now<next) return;
    next=now+5000;
    if(!uds_fresh(&telemetry) || mqtt_stopping(m) || atomic_load(&console->emergency_sent) ||
       app_update_active() || printer_change_blocked() || !app_update_ready(m,console) ||
       !standby_snapshot_allowed(m)) return;
    complete=prepare_once();
}
#endif
