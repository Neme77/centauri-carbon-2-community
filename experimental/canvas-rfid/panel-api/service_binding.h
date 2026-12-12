/* Experimental opt-in adapter for the actual coordinator. This does not
 * publish a release, mutate lifecycle state, or bypass native readiness. */
#ifndef CC2_SERVICE_PANEL_BINDING_H
#define CC2_SERVICE_PANEL_BINDING_H
#include "panel_process.h"
#include "panel_slots.h"
#ifndef PC_ROOT
#define PC_ROOT "/opt/usr/cc2-panel-releases"
#endif
static int pb_root=-1,pb_slot=-1,pb_attempted,pb_seen;
static char pb_id[65],pb_app[512];
static struct pc_contract pb_contract;
static struct pc_process pb_first;
static int pb_current(void){
    if(!pb_attempted){
        pb_attempted=1;
        pb_root=open(PC_ROOT,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
        if(pb_root<0||!ps_service_ready(pb_root,pb_id))return 0;
        pb_slot=openat(pb_root,pb_id,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
        if(pb_slot<0||!pc_read(pb_slot,&pb_contract))return 0;
        int n=snprintf(pb_app,sizeof(pb_app),"%s/%s/cc2-control",PC_ROOT,pb_id);
        if(n<1||(size_t)n>=sizeof(pb_app)){pb_app[0]=0;return 0;}
    }
    char active[65];
    return pb_app[0]&&ps_service_ready(pb_root,active)&&!strcmp(active,pb_id)&&
        pc_unchanged(pb_slot,&pb_contract);
}
static const char *pb_path(void){return pb_current()?pb_app:"";}
static const char *pb_sha(void){return pb_current()?pb_contract.app_sha:"";}
static int pb_process(pid_t pid){
    if(!pb_current())return 0;
    int proc=open("/proc",O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
    if(proc<0)return 0;
    struct pc_process now;int okay=pc_process_read(pb_slot,proc,pid,&now);
    if(okay&&pb_seen)okay=pid==pb_first.pid&&pc_process_same(pb_slot,proc,&pb_first);
    if(okay&&!pb_seen){pb_first=now;pb_seen=1;}
    close(proc);return okay&&pb_current();
}
#endif
