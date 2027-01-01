/* This harness never dispatches an emergency or runs a printer command. */
#define main cc2_original_main
#define CC2_MAINTENANCE_LOCK "./standby-test-maintenance.lock"
#include "../src/main.c"
#undef main
#include <assert.h>

static console_state simulated;
static mqtt_client client;

int main(void){
    int pair[2],native[2];
    assert(!socketpair(AF_UNIX,SOCK_STREAM,0,pair));
    assert(!socketpair(AF_UNIX,SOCK_STREAM,0,native));
    mqtt_init(&client);client.fd=pair[0];client.connected=client.registered=1;
    atomic_init(&simulated.emergency_sent,0);
    recovery_console=&simulated;
    uds_init(&telemetry);
    telemetry.fd=native[0];telemetry.ready=1;
    assert(!clock_gettime(CLOCK_MONOTONIC,&telemetry.last_rx));
    telemetry.have_print_state=1;strcpy(telemetry.print_state,"standby");
    telemetry.present=(1U<<U_LIVE_SPEED)|(1U<<U_MACHINE_SUB_STATUS)|(1U<<U_EG)|(1U<<U_BG);
    assert(standby_snapshot_allowed(&client));
    assert(!gcode_ready_for_upload(&client));
    atomic_store(&simulated.emergency_sent,1);
    assert(recovery_available() && !standby_snapshot_allowed(&client));
    assert(atomic_load(&simulated.emergency_sent) && !reboot_pending);
    /* A separate service instance after a restart has no latched emergency. */
    static console_state next;
    atomic_init(&next.emergency_sent,0);
    recovery_console=&next;
    assert(!recovery_available() && standby_snapshot_allowed(&client));
    assert(atomic_load(&simulated.emergency_sent));
    puts("PASS emergency remains latched, no reboot and no synthetic Idle in standby");

#define BLOCK(field,value) do { (field)=(value); assert(!standby_snapshot_allowed(&client)); (field)=0; } while(0)
    BLOCK(reboot_pending,1);BLOCK(dump_recovery_required,1);BLOCK(first_run_restart_requested,1);
    BLOCK(app_update_child,1);BLOCK(rfid.child,1);BLOCK(rfid_native_job.child,1);
    BLOCK(upload_busy,1);BLOCK(queue.active_id,1);BLOCK(queue.check_id,1);BLOCK(queue.complete_ms,1);
    BLOCK(print_watch.state,PRINT_WATCH_WATCHING);
    BLOCK(telemetry.used,1);BLOCK(telemetry.stop_report.status,CC2_STATUS_STOPPING);
    assert(standby_snapshot_allowed(&client));
    puts("PASS restart, dump, updater, RFID, upload, pending job and native stop inhibit fallback");

    BLOCK(telemetry.values[U_LIVE_SPEED],1);BLOCK(telemetry.values[U_MACHINE_SUB_STATUS],2503);
    BLOCK(telemetry.values[U_BG],55);BLOCK(telemetry.values[U_EG],200);
    const char *busy[]={"printing","paused","error","complete","cancelled"};
    for(unsigned i=0;i<sizeof(busy)/sizeof(busy[0]);i++){
        strcpy(telemetry.print_state,busy[i]);assert(!standby_snapshot_allowed(&client));
    }
    strcpy(telemetry.print_state,"standby");
    telemetry.last_rx.tv_sec-=6;assert(!standby_snapshot_allowed(&client));
    assert(!clock_gettime(CLOCK_MONOTONIC,&telemetry.last_rx));
    telemetry.ready=0;assert(!standby_snapshot_allowed(&client));telemetry.ready=1;
    telemetry.present&=~(1U<<U_BG);assert(!standby_snapshot_allowed(&client));
    telemetry.present|=(1U<<U_BG);
    assert(standby_snapshot_allowed(&client));
    assert(!gcode_ready_for_upload(&client));
    puts("PASS heat, motion, non-standby and missing or stale native data inhibit fallback");
    assert(send(pair[1],"x",1,0)==1 && !standby_snapshot_allowed(&client));
    char b;assert(recv(pair[0],&b,1,0)==1 && b=='x');
    assert(standby_snapshot_allowed(&client));
    assert(send(native[1],"x",1,0)==1 && !standby_snapshot_allowed(&client));
    puts("PASS unread MQTT or UDS bytes inhibit fallback");
    close(pair[0]);close(pair[1]);close(native[0]);close(native[1]);
    return 0;
}
