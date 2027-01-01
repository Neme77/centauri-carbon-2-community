/* Delayed MQTT status with a live local observer. Local socket pairs only. */
#define _GNU_SOURCE
#include <assert.h>
#include <time.h>
#include <unistd.h>
static long long fake_ms = 1000000;
static int timer_clock(clockid_t id, struct timespec *ts) {
    if (id != CLOCK_MONOTONIC) return clock_gettime(id,ts);
    ts->tv_sec = fake_ms/1000;
    ts->tv_nsec = (fake_ms%1000)*1000000;
    return 0;
}
#define CC2_MAINTENANCE_LOCK "fixture-update"
#define clock_gettime timer_clock
#define main unused_control_main
#include "../src/main.c"
#undef main
#undef clock_gettime

static mqtt_client fixture;
static console_state panel;
static int bus[2], pin[2];
enum sample_age { FRESH, OLD_JOB, OLD_MESSAGE, OLD_NATIVE };
static void tick(enum sample_age age, int milliseconds) {
    fake_ms += milliseconds;
    time_t wall = time(NULL);
    fixture.last_message = wall - (age==OLD_MESSAGE ? 17 : 0);
    fixture.job_telemetry_at = wall - (age==OLD_MESSAGE || age==OLD_JOB ? 17 : 0);
    assert(!clock_gettime(CLOCK_MONOTONIC,&telemetry.last_rx));
    if (age==OLD_NATIVE) telemetry.last_rx.tv_sec -= 7;
    auto_light_tick(&fixture,&panel);
}
static void silent_bus(void) {
    char buf[64];
    assert(recv(bus[1],buf,sizeof buf,MSG_DONTWAIT)<0 && (errno==EAGAIN || errno==EWOULDBLOCK));
}
static void status_contains(const char *text) {
    int pair[2];
    assert(!socketpair(AF_UNIX,SOCK_STREAM,0,pair));
    light_response(pair[0],"GET /api/auto-light HTTP/1.1\r\n\r\n",NULL,0,&fixture);
    close(pair[0]);
    char reply[2048];
    ssize_t n=read(pair[1],reply,sizeof reply-1);
    assert(n>0);
    reply[n]=0;
    assert(strstr(reply,"\"idle\":5,\"start\":true,\"finish\":\"blink\",\"timer\":{") && strstr(reply,text));
    close(pair[1]);
}
static void preserved_time(void) {
    tick(FRESH,1000);
    for(int t=0;t<84;++t) tick(FRESH,1000);
    status_contains("\"remaining_s\":216");
    long long earned = light_state.observed-light_state.idle_since;
    assert(earned==84000);
    for(int i=1;i<=5;++i){
        /* Including one pause longer than the entire original timeout. */
        int seconds = i==5 ? 320 : 19;
        for(int s=0;s<seconds;++s)tick(i==2?OLD_MESSAGE:OLD_JOB,1000);
        assert(light_state.holding && light_state.observed-light_state.idle_since==earned);
        assert(light_state.holds==(unsigned)i && !light_state.resets);
        status_contains("\"state\":\"waiting\",\"remaining_s\":216");
        status_contains(i==2?"\"reason\":\"mqtt_message_stale\"":"\"reason\":\"mqtt_job_stale\"");
        if(i==5)status_contains("\"hold_s\":320,\"elapsed_s\":84");
        tick(FRESH,1000);
        status_contains("\"state\":\"counting\",\"remaining_s\":216");
        status_contains("\"reason\":\"none\"");
        assert(!light_state.holding && light_state.observed-light_state.idle_since==earned);
        silent_bus();
    }
    puts("DELAY_84_EARNED_216_LEFT_5_PAUSES_0_RESETS");
    for(int t=0;t<215;++t)tick(FRESH,1000);
    status_contains("\"remaining_s\":1,");
    for(int t=0;t<60;++t)tick(OLD_JOB,1000);
    tick(FRESH,1000);
    tick(FRESH,999);
    silent_bus();
    assert(!fixture.light_request_id);
    tick(FRESH,201);
    char packet[768];
    ssize_t n=recv(bus[1],packet,sizeof packet,MSG_DONTWAIT);
    assert(n>0 && memmem(packet,(size_t)n,"\"power\":0",9));
    assert(fixture.light_request_id==1 && light_state.spent);
    tick(OLD_JOB,1000);
    tick(FRESH,1000);
    tick(FRESH,1000);
    silent_bus();
    assert(fixture.light_request_id==1);
    telemetry.light=0; ++telemetry.light_changes; tick(FRESH,1000);
    assert(!light_state.resets && !light_state.last_reset);
    telemetry.light=1; ++telemetry.light_changes; tick(FRESH,1000);
    status_contains("\"remaining_s\":300");
    silent_bus();
    puts("DELAY_OFF_EXACTLY_ONCE_AFTER_300_VERIFIED_SECONDS");
}

static void start_pause(void) {
    light_state=(struct light_policy){0};
    tick(FRESH,1000);
    tick(FRESH,3000);
    for(int i=0;i<10;++i) tick(OLD_JOB,1000);
    assert(light_state.holding && light_state.holds==1);
}
static void reset_reason(const char *reason) {
    assert(!light_state.holding && !light_state.idle_since && light_state.resets==1);
    assert(light_state.last_reset && !strcmp(light_state.last_reset,reason));
    tick(FRESH,1000);
    status_contains("\"remaining_s\":300");
    assert(light_state.resets==1);
    silent_bus();
}
static void invalidators(void) {
    start_pause(); tick(OLD_NATIVE,1000);
    status_contains("\"reason\":\"uds_stale\"");
    reset_reason("uds_stale");
    start_pause(); fixture.connected=0; tick(OLD_JOB,1000);
    fixture.connected=1; reset_reason("mqtt_disconnected");
    start_pause(); ++fixture.registration_recoveries; tick(OLD_JOB,1000);
    reset_reason("mqtt_registration");
    start_pause(); ++fixture.mqtt_connections; tick(OLD_JOB,1000);
    reset_reason("mqtt_session");
    start_pause(); ++telemetry.connections; tick(OLD_JOB,1000);
    reset_reason("uds_session");
    start_pause(); tick(OLD_JOB,5001); reset_reason("sample_gap");
    start_pause(); tick(FRESH,5001);
    assert(!light_state.holding && light_state.resets==1);
    status_contains("\"last_reset\":\"sample_gap\"");
    status_contains("\"remaining_s\":300");
    start_pause(); telemetry.light_changes+=2; tick(OLD_JOB,1000);
    reset_reason("pin_changed");
    start_pause(); light_override(&light_state);
    reset_reason("manual");
    start_pause(); telemetry.values[U_BG]=55; tick(OLD_JOB,1000);
    telemetry.values[U_BG]=0; reset_reason("activity");
    start_pause(); telemetry.values[U_LIVE_SPEED]=12; tick(OLD_JOB,1000);
    telemetry.values[U_LIVE_SPEED]=0; reset_reason("activity");
    start_pause(); strcpy(telemetry.print_state,"printing"); tick(OLD_JOB,1000);
    strcpy(telemetry.print_state,"standby"); reset_reason("activity");
    start_pause(); panel.busy=1; tick(OLD_JOB,1000);
    panel.busy=0; reset_reason("guard");
    start_pause(); assert(!mkdir("fixture-update",0700)); tick(OLD_JOB,1000);
    assert(!rmdir("fixture-update")); reset_reason("maintenance");
    start_pause(); telemetry.have_light=0; tick(OLD_JOB,1000);
    telemetry.have_light=1; reset_reason("uds_light");
    start_pause(); fixture.job_state_active=1;tick(OLD_JOB,1000);
    fixture.job_state_active=0;reset_reason("guard");
    puts("DELAY_GUARDS_SESSION_ACTIVITY_MANUAL_AND_DIAGNOSTICS_OK");
}
int main(void) {
    alarm(45);
    int cwd=open(".",O_RDONLY|O_DIRECTORY);
    char path[]="/tmp/cc2-light-delay-XXXXXX";
    assert(cwd>=0 && mkdtemp(path) && !chdir(path));
    assert(!socketpair(AF_UNIX,SOCK_STREAM,0,bus) && !socketpair(AF_UNIX,SOCK_STREAM,0,pin));
    assert(!pthread_mutex_init(&panel.lock,NULL));
    mqtt_init(&fixture);
    fixture.fd=bus[0]; fixture.connected=fixture.registered=fixture.snapshot_len=1;
    fixture.motion_status_at=time(NULL);
    fixture.have_machine_status=fixture.machine_status=fixture.have_extruder_target=fixture.have_bed_target=1;
    strcpy(fixture.serial,"SN"); strcpy(fixture.client_id,"test");
    uds_init(&telemetry);
    telemetry.fd=pin[0]; telemetry.ready=telemetry.have_light=telemetry.light_binary=telemetry.light=1;
    telemetry.have_print_state=1; strcpy(telemetry.print_state,"standby");
    telemetry.present=(1u<<U_EG)|(1u<<U_BG)|(1u<<U_LIVE_SPEED)|(1u<<U_MACHINE_SUB_STATUS);
    light_config=(struct light_options){5,1,LIGHT_BLINK};
    status_contains("\"reason\":\"startup\"");
    tick(OLD_JOB,1000);
    assert(!light_state.idle_since && !light_state.holds);
    status_contains("\"state\":\"unavailable\"");
    preserved_time();
    invalidators();
    close(bus[0]); close(bus[1]); close(pin[0]); close(pin[1]);
    pthread_mutex_destroy(&panel.lock);
    assert(!fchdir(cwd) && !rmdir(path));
    close(cwd);
    puts("LIGHT_MQTT_DELAY_OK");
    return 0;
}
