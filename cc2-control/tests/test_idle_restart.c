/* Offline integration only. No real device, daemon, network peer or system reboot.
 * The launch hook is always a counter. The test linker also rejects exec/fork. */
#undef NDEBUG
#define main unused_panel_main
#define CC2_MAINTENANCE_LOCK "fixture-maintenance"
#define CC2_RFID_NATIVE_ROOT "fixture-no-rfid"
#include "../src/main.c"
#undef main
#include <assert.h>

int __wrap_execl(const char *p,const char *a,...){(void)p;(void)a;abort();}
pid_t __wrap_fork(void){abort();}
static int launches;
static pid_t simulated_launch(void){launches++;return 8765;}
static mqtt_client fixture_m;
static console_state fixture_c;
static char answer[2048], command[64];
static int peer=-1;
static void fresh(void){
    fixture_m.connected=fixture_m.registered=fixture_m.have_machine_status=1;
    fixture_m.machine_status=1;fixture_m.last_message=time(NULL);
    telemetry.fd=123;telemetry.ready=1;telemetry.have_print_state=1;
    strcpy(telemetry.print_state,"standby");
    telemetry.present=(1u<<U_ET)|(1u<<U_EG)|(1u<<U_BT)|(1u<<U_BG)|(1u<<U_LIVE_SPEED);
    telemetry.values[U_ET]=21;telemetry.values[U_BT]=20;
    telemetry.values[U_EG]=telemetry.values[U_BG]=telemetry.values[U_LIVE_SPEED]=0;
    clock_gettime(CLOCK_MONOTONIC,&telemetry.last_rx);
}
static void native_reply(int machine,int target,int velocity){
    int f[2];assert(socketpair(AF_UNIX,SOCK_STREAM,0,f)==0);
    assert(object_query_fd<0);object_query_fd=f[0];peer=f[1];
    char s[600];
    int n=snprintf(s,sizeof(s),"{\"id\":%lu,\"result\":{\"status\":{\"print_stats\":{\"state\":\"standby\",\"machine_status\":%d},"
       "\"extruder\":{\"temperature\":21,\"target\":%d},\"heater_bed\":{\"temperature\":22,\"target\":0},\"motion_report\":{\"live_velocity\":%d}}}}\003",
       object_query_id+1,machine,target,velocity);
    assert(n>0&&n<(int)sizeof(s)&&write(peer,s,(size_t)n)==n);
}
static void finish_query(void){object_query_close();if(peer>=0)close(peer);peer=-1;}
static int send_local(const char *body){
    int f[2];assert(socketpair(AF_UNIX,SOCK_STREAM,0,f)==0);
    idle_restart_response(f[0],&fixture_m,&fixture_c,body,strlen(body));
    close(f[0]);size_t used=0;ssize_t n;
    while((n=read(f[1],answer+used,sizeof(answer)-1-used))>0)used+=(size_t)n;
    answer[used]=0;close(f[1]);finish_query();
    int status=0;assert(sscanf(answer,"HTTP/1.1 %d",&status)==1);
    return status;
}
static void arm(void){
    fresh();native_reply(1,0,0);
    int status=send_local("ARM_IDLE_REBOOT");
    if(status!=200)fprintf(stderr,"arm: %s\n",answer);
    assert(status==200&&!reboot_pending&&!launches);
    char *t=strstr(answer,"\"token\":\"");assert(t&&strstr(answer,"\"expires_in\":30"));
    snprintf(command,sizeof(command),"REBOOT_IDLE:%.32s",t+9);
    assert(strlen(command)==44);
}
static void schedule(void){
    arm();native_reply(1,0,0);
    assert(send_local(command)==202&&reboot_pending&&!launches);
}
static void fire(void){
    reboot_due=0;
    recovery_tick();finish_query();
}
#define PASS(name) do {puts(#name);fflush(stdout);} while(0)
int main(void){
    reboot_launcher=simulated_launch;recovery_console=&fixture_c;object_query_path="./no-native-socket";
    assert(pthread_mutex_init(&fixture_c.lock,NULL)==0);atomic_init(&fixture_c.emergency_sent,0);
    fresh();
    assert(send_local("REBOOT_AFTER_EMERGENCY")==409&&!reboot_pending);PASS(no_emergency_shortcut);
    arm();command[12]='x';assert(send_local(command)==409&&!reboot_pending);PASS(bad_token);
    arm();idle_restart.expires=monotonic_ms()-1;assert(send_local(command)==409&&!reboot_pending);PASS(expired);
    arm();fixture_m.machine_status=2;assert(send_local(command)==409);
    fresh();assert(send_local(command)==409&&!reboot_pending);PASS(print_consumes_token);
    arm();strcpy(telemetry.print_state,"paused");assert(send_local(command)==409);PASS(paused);
    arm();fixture_m.last_message-=40;assert(send_local(command)==409);PASS(stale_mqtt);
    arm();telemetry.last_rx.tv_sec-=20;assert(send_local(command)==409);PASS(stale_uds);
    arm();telemetry.values[U_LIVE_SPEED]=2;assert(send_local(command)==409);PASS(motion);
    arm();telemetry.values[U_ET]=50;assert(send_local(command)==409);PASS(nozzle_hot);
    arm();telemetry.values[U_BT]=40;assert(send_local(command)==409);PASS(bed_hot);
    arm();telemetry.values[U_BG]=55;assert(send_local(command)==409);PASS(heating);
    arm();telemetry.values[U_ET]=0;assert(send_local(command)==409);PASS(invalid_temperature);
    arm();native_reply(1,205,0);assert(send_local(command)==409);PASS(native_target);
    arm();native_reply(1,0,3);assert(send_local(command)==409);PASS(native_velocity);
    arm();rfid.child=321;assert(send_local(command)==409);rfid.child=0;PASS(scan_busy);
    arm();rfid_native_job.child=321;assert(send_local(command)==409);rfid_native_job.child=0;PASS(rfid_job);
    arm();atomic_store(&app_update_busy,1);assert(send_local(command)==409);atomic_store(&app_update_busy,0);PASS(app_update);
    arm();queue.active_id=1;assert(send_local(command)==409);queue.active_id=0;PASS(queue_start);
    arm();analysis_start_until=monotonic_ms()+4000;assert(send_local(command)==409);analysis_start_until=0;PASS(print_dispatched);
    arm();atomic_store(&upload_busy,1);assert(send_local(command)==409);atomic_store(&upload_busy,0);PASS(upload);
    arm();assert(!mkdir(CC2_MAINTENANCE_LOCK,0700));assert(send_local(command)==409);assert(!rmdir(CC2_MAINTENANCE_LOCK));PASS(maintenance);
    arm();atomic_store(&fixture_c.emergency_sent,1);assert(send_local(command)==409);atomic_store(&fixture_c.emergency_sent,0);PASS(emergency_priority);
    schedule();native_reply(2,0,0);fire();assert(!reboot_pending&&!launches);PASS(late_native_print);
    schedule();assert(!mkdir(CC2_MAINTENANCE_LOCK,0700));fire();
    assert(!reboot_pending&&!launches&&!rmdir(CC2_MAINTENANCE_LOCK));PASS(late_maintenance);
    schedule();idle_restart.launch_limit=monotonic_ms()-1;fire();assert(!reboot_pending&&!launches);PASS(delayed_loop);
    schedule();int form;
    assert(printer_change_refusal("POST","/api/control","test",4,&form));
    assert(!printer_change_refusal("POST","/api/control","system:emergency_stop",strlen("system:emergency_stop"),&form));
    assert(!printer_change_refusal("POST","/api/console/command","M112",4,&form));PASS(pending_stop_priority);
    assert(send_local(command)==409&&!launches);PASS(replay_blocked);
    native_reply(1,0,0);fire();assert(launches==1&&reboot_launched&&reboot_pending);
    assert(!atomic_load(&fixture_c.emergency_sent));PASS(single_simulated_restart);
    return 0;
}
