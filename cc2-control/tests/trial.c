/* QEMU only. No production binary links this file. Simulated running panel identity.
 * The production read path parses the frozen protocol 2 metadata of each model.
 * Never call the mutation path. The earlier guard suite is independent. */
#undef NDEBUG
#define main unused_panel_main
#define CC2_MAINTENANCE_LOCK "local-maintenance"
#define CC2_BASE_API_ROOT "api"
#define CC2_RFID_NATIVE_ROOT "rfid"
static const char *trial_contract;
#define CC2_RFID_PANEL_ABI_SELF(value) (!strcmp((value),trial_contract))
#include "../src/main.c"
#undef main
#include <assert.h>

int main(int argc,char **argv){
    assert(argc==4);
    assert(!strcmp(CC2_CONTROL_VERSION,"1.2.40"));
    assert(strlen(argv[1])==64 && strlen(argv[2])==64 && strcmp(argv[1],argv[2]));
    trial_contract=argv[1];
    rfid_runtime_self_checked=1;
    memcpy(rfid_runtime_self_sha,argv[1],65);
    struct rcn_plan plan={.phase=CL_HOST_REMOVE_INTENT,.generation=17};
    rfid_runtime v=rr_inspect();
    assert(v.mode==1 && v.metadata_protocol==2 && !strcmp(v.app,argv[1]));
    assert(!strcmp(v.activation,argv[2]) && !strcmp(v.profile,RCN_TARGET));
    assert(!strcmp(v.coordinator,argv[3]) && v.phase==9 && v.new_boot && !v.active);
    assert(v.generation==17 && rcn_visible(&plan));
    assert(ncal_firmware_supported(CC2_COMMUNITY_FIRMWARE_VERSION));
    assert(!ncal_firmware_supported("4.5-539"));
    int form;
    /* An active RFID worker must prevent both new reset routes. */
    rfid_native_job.child=1;
    const char *why=printer_change_refusal("POST","/api/plates/native","check",5,&form);
    assert(why && strstr(why,"RFID"));
    why=printer_change_refusal("POST","/api/plates/reset/backup","",0,&form);
    assert(why && strstr(why,"RFID"));
    assert(!printer_change_refusal("GET","/api/rfid/lifecycle","",0,&form));
    rfid_native_job.child=0;
    ncal_wait=1;
    assert(printer_change_blocked() && rcn_visible(&plan));
    assert(printer_change_refusal("POST","/api/queue/start","",0,&form));
    assert(!printer_change_refusal("POST","/api/console/command","M112",4,&form));
    ncal_wait=0;
    assert(rcn_visible(&plan));
    puts("PASS FULL phase 9 and native calibration interlocks on updated panel");
    return 0;
}
