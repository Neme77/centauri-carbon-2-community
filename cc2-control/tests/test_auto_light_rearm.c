/* Synthetic idle clocks and local socket pairs only. */
#define _GNU_SOURCE
#include <assert.h>
#include <poll.h>
#include <unistd.h>
static int race_writer = -1, reads_before_frame;
static int race_poll(struct pollfd *fds, nfds_t n, int timeout) {
    if (n == 2 && timeout == 0 && reads_before_frame > 0 && !--reads_before_frame)
        assert(write(race_writer, "x", 1) == 1);
    return poll(fds, n, timeout);
}
#define CC2_MAINTENANCE_LOCK "fixture-update"
#define poll race_poll
#define main unused_control_main
#include "../src/main.c"
#undef main
#undef poll

static void intervals(void) {
    const int minutes[] = {0, 5, 10, 30};
    for (unsigned i = 0; i < 4; ++i) {
        struct light_options opt = {minutes[i], 1, LIGHT_BLINK};
        struct light_policy p = {0};
        struct light_sample s = {.native=PE_IDLE, .reported=PE_IDLE, .status=1, .idle=1};
        long long now = 1000;
        assert(light_decide(&p,opt,s,now) == -1 && !p.idle_since);
        for (int cycle = 0; cycle < 3; ++cycle) {
            if (cycle == 1) light_override(&p); /* Control */
            s.on = 1;
            ++s.changes; /* Display or delayed pin after Control */
            now += 1000;
            assert(light_decide(&p,opt,s,now) == -1 && !p.spent);
            assert(p.idle_since == (i ? now : 0));
            int seconds = i ? minutes[i]*60 : 305;
            for (int t = 1; t <= seconds+2; ++t) {
                now += 1000;
                assert(light_decide(&p,opt,s,now) == (i && t == seconds ? 0 : -1));
            }
            s.on = 0;
            ++s.changes;
            now += 1000;
            assert(light_decide(&p,opt,s,now) == -1 && !p.idle_since);
        }
    }
    struct light_options opt = {5, 1, LIGHT_BLINK};
    struct light_policy p = {0};
    struct light_sample s = {.native=PE_IDLE, .reported=PE_IDLE, .status=1, .idle=1, .on=1};
    for (int t=1; t<=300; ++t) assert(light_decide(&p,opt,s,t*1000LL)==-1);
    s.changes += 2; /* Off and back on in one batch at the old deadline. */
    assert(light_decide(&p,opt,s,301000)==-1 && p.idle_since==301000);
    light_override(&p); /* Acknowledged ON, pin already high. */
    assert(light_decide(&p,opt,s,302000)==-1 && p.idle_since==302000);
    s.waiting=1; s.idle=0;
    assert(light_hold(&p,s,303000) && light_hold(&p,s,306000) && p.holds==1);
    assert(light_hold(&p,s,307001) && p.holds==1);
    ++s.registration;
    assert(!light_hold(&p,s,307002));
    s.waiting=0; s.idle=1;
    assert(light_decide(&p,opt,s,307003)==-1 && p.idle_since==307003 && !p.holding);
    s.native=PE_PRINTING; s.reported=PE_PRINTING; s.idle=0; s.active=1; s.status=2;
    assert(light_decide(&p,opt,s,308000)==-1 && !p.idle_since);
    s.native=PE_DONE; s.reported=PE_DONE; s.idle=1; s.active=0; s.status=1;
    assert(light_decide(&p,opt,s,309000)==0 && p.edges==4);
    p.sent_at=309000; p.pending=7; p.target=0;
    s.on=0; ++s.changes; s.reply=7;
    assert(light_decide(&p,opt,s,311000)==1 && p.edges==3 && p.spent);
    p.pending=8; p.sent_at=311000; p.target=1;
    s.on=1; ++s.changes; s.reply=8;
    assert(light_decide(&p,opt,s,313000)==0 && p.edges==2 && p.spent);
    s.changes+=2;
    assert(light_decide(&p,opt,s,314000)==-1 && !p.edges && p.idle_since==314000);
}

static mqtt_client fixture;
static console_state panel;
static void step(void) {
    assert(!clock_gettime(CLOCK_MONOTONIC,&telemetry.last_rx));
    if (light_state.holding) light_state.hold_seen -= 250;
    else if (light_state.observed) light_state.observed -= 250;
    auto_light_tick(&fixture,&panel);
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
static void admission(void) {
    int bus[2], pin[2];
    assert(!socketpair(AF_UNIX,SOCK_STREAM,0,bus) && !socketpair(AF_UNIX,SOCK_STREAM,0,pin));
    assert(!pthread_mutex_init(&panel.lock,NULL));
    mqtt_init(&fixture);
    fixture.fd=bus[0]; fixture.connected=fixture.registered=fixture.snapshot_len=1;
    fixture.last_message=fixture.job_telemetry_at=fixture.motion_status_at=time(NULL);
    fixture.have_machine_status=fixture.machine_status=fixture.have_extruder_target=fixture.have_bed_target=1;
    strcpy(fixture.serial,"SN"); strcpy(fixture.client_id,"test");
    uds_init(&telemetry);
    telemetry.fd=pin[0]; telemetry.ready=telemetry.have_light=telemetry.light_binary=telemetry.light=1;
    telemetry.have_print_state=1; strcpy(telemetry.print_state,"standby");
    telemetry.present=(1u<<U_EG)|(1u<<U_BG)|(1u<<U_LIVE_SPEED)|(1u<<U_MACHINE_SUB_STATUS);
    light_config=(struct light_options){5,1,LIGHT_BLINK};
    step();
    assert(light_state.idle_since);
    status_contains("\"remaining_s\":300");
    light_state.idle_since-=299000;
    fixture.job_telemetry_at=time(NULL)-16;
    step();
    assert(light_state.holding && !fixture.light_request_id);
    status_contains("\"state\":\"waiting\"");
    fixture.job_telemetry_at=time(NULL);
    step();
    assert(!light_state.holding && !fixture.light_request_id && light_state.holds==1);
    assert(light_state.observed-light_state.idle_since>298000);
    fixture.job_telemetry_at=time(NULL)-16;
    telemetry.values[U_BG]=55;
    step();
    assert(!light_state.idle_since && !light_state.holding);
    fixture.job_telemetry_at=time(NULL);
    telemetry.values[U_BG]=0;
    step();
    assert(light_state.idle_since);
    light_state.idle_since-=300001;
    race_writer=pin[1]; reads_before_frame=2;
    step(); /* Incoming frame after the first poll but before sending. */
    assert(!reads_before_frame && !fixture.light_request_id && !light_state.spent);
    char byte;
    assert(read(pin[0],&byte,1)==1 && byte=='x');
    telemetry.values[U_LIVE_SPEED]=12;
    step();
    assert(!fixture.light_request_id && !light_state.idle_since);
    status_contains("\"state\":\"blocked\"");
    telemetry.values[U_LIVE_SPEED]=0;
    step();
    assert(light_state.idle_since);
    light_state.idle_since-=300001;
    reads_before_frame=2; step();
    assert(!reads_before_frame && !fixture.light_request_id && !light_state.spent);
    assert(read(pin[0],&byte,1)==1 && byte=='x');
    step();
    assert(fixture.light_request_id==1 && light_state.spent);
    unsigned char frame[512];
    ssize_t n=recv(bus[1],frame,sizeof frame,MSG_DONTWAIT);
    assert(n>0 && memmem(frame,(size_t)n,"\"power\":0",9));
    step();
    assert(fixture.light_request_id==1);
    telemetry.light=0; ++telemetry.light_changes; step();
    status_contains("\"state\":\"off\"");
    telemetry.light=1; ++telemetry.light_changes; step();
    status_contains("\"remaining_s\":300");
    assert(fixture.light_request_id==1);
    close(bus[0]); close(bus[1]); close(pin[0]); close(pin[1]);
    pthread_mutex_destroy(&panel.lock);
}

int main(void) {
    alarm(30);
    int cwd=open(".",O_RDONLY|O_DIRECTORY);
    char path[]="/tmp/cc2-light-rearm-XXXXXX";
    assert(cwd>=0 && mkdtemp(path) && !chdir(path));
    intervals();
    admission();
    assert(!fchdir(cwd) && !rmdir(path));
    close(cwd);
    puts("LIGHT_REARM_TIMING_AND_ADMISSION_OK");
    return 0;
}
