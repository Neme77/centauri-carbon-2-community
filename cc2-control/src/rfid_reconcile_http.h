/* Only the HTTP dispatch loop touches these values. No job is scheduled. */
#ifdef CC2_PANEL_ABI2
#include "rfid_reconcile.h"
static struct {
    char token[33];
    long long expires;
    struct rcn_plan plan;
} rcn_offer;
static int rcn_visible(const struct rcn_plan *plan){
    rfid_runtime m=rr_inspect();
    return m.mode==1&&m.metadata_protocol==2&&!strcmp(m.profile,RCN_TARGET)&&
        m.phase==(int)plan->phase&&m.generation==plan->generation&&
        (plan->phase==CL_DISABLED||(plan->phase==CL_HOST_REMOVE_INTENT&&m.new_boot));
}
static const char *rcn_request(const mqtt_client *mqtt,console_state *console,const char *body,size_t length){
    int check=length==15&&!memcmp(body,"reconcile-check",15);
    /* A cached client must never present the phase-10 "completed" prompt
     * for a removal that still needs native verification. */
    const char *prefix=rcn_offer.plan.phase==CL_HOST_REMOVE_INTENT?"reconcile-archive:":"reconcile-apply:";
    size_t size=strlen(prefix);
    int apply=length==size+32&&!memcmp(body,prefix,size);
    long long now=monotonic_ms();
    int accepted=apply&&rcn_offer.token[0]&&now>0&&now<rcn_offer.expires&&
                 !memcmp(body+size,rcn_offer.token,32);
    rcn_offer.token[0]=0;
    if(!check&&!accepted)return "changed";
    rfid_runtime mode=rfid_runtime_get(1);
    if(r418_down(mode.phase)||!rn_review(mode))return "changed";
    if(rcn_waiting)return "reboot";
    if(!rn_restore_available(console)||rn_blocks())return "busy";
    if(check){
        const char *state=rcn_process(&rcn_offer.plan,0);
        if(strcmp(state,"ready"))return state;
        if(!rcn_visible(&rcn_offer.plan))return "profile";
        int removing=rcn_offer.plan.phase==CL_HOST_REMOVE_INTENT;
        if(removing&&!idle_restart_local(mqtt,console))return "busy";
        if(now<=0||!idle_restart_nonce(rcn_offer.token))return "busy";
        rcn_offer.expires=now+30000;
        return removing?"removal_ready":"ready";
    }
    if(!idle_restart_ready(mqtt,console)||!rn_restore_available(console)||rn_blocks())return "busy";
    struct maintenance_barrier held=MAINTENANCE_BARRIER_INIT;
    if(!maintenance_barrier_acquire(&held))return "busy";
    const char *state="changed";
    if(rcn_visible(&rcn_offer.plan)&&rn_isolated()&&monotonic_ms()<rcn_offer.expires)
        state=rcn_process(&rcn_offer.plan,1);
    if(!maintenance_barrier_release(&held))return "uncertain";
    if(!strcmp(state,"reboot"))rcn_waiting=1;
    return state;
}
static void rcn_response(int fd,const mqtt_client *mqtt,console_state *console,const char *body,size_t length){
    const char *status=rcn_request(mqtt,console,body,length);
    char out[128];
    int n=snprintf(out,sizeof(out),"{\"status\":\"%s\",\"token\":\"%s\"}\n",
                   status,(!strcmp(status,"ready")||!strcmp(status,"removal_ready"))?rcn_offer.token:"");
    if(n>0&&(size_t)n<sizeof(out))respond(fd,200,"OK","application/json; charset=utf-8",out,(size_t)n);
}
#endif
