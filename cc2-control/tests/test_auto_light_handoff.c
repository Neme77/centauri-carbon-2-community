/* End-to-start races over local socket pairs. No real listener or device. */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <assert.h>
#include <string.h>
static int fixture_address(int fd, struct sockaddr *out, socklen_t *size) {
    (void)fd;
    assert(*size >= sizeof(struct sockaddr_in));
    struct sockaddr_in local = {.sin_family=AF_INET, .sin_addr.s_addr=htonl(0xc0000201)};
    *size=sizeof(local);
    memcpy(out,&local,*size);
    return 0;
}
#define CC2_MAINTENANCE_LOCK "fixture-update"
#define getsockname fixture_address
#define main unused_control_main
#include "../src/main.c"
#undef main
#undef getsockname

static mqtt_client fixture;
static console_state panel;
static int bus[2], pin[2];

static void configure(int start, const char *headers, int expected) {
    int pair[2];
    assert(!socketpair(AF_UNIX,SOCK_STREAM,0,pair));
    char request[512], body[96], reply[1024];
    int length=snprintf(body,sizeof body,"{\"idle\":0,\"start\":%s,\"finish\":\"blink\"}",start?"true":"false");
    int n=snprintf(request,sizeof request,"POST /api/auto-light HTTP/1.1\r\nHost: 192.0.2.1:8081\r\n"
        "Origin: http://192.0.2.1:8081\r\n%sContent-Length: %d\r\n\r\n%s",headers,length,body);
    assert(n>0 && n<(int)sizeof request);
    assert(!dispatch_client(pair[0],request,(size_t)n,".",&fixture,&panel,NULL));
    close(pair[0]);
    ssize_t got=read(pair[1],reply,sizeof reply-1);
    assert(got>0);
    reply[got]=0;
    int actual;
    assert(sscanf(reply,"HTTP/%*s %d",&actual)==1 && actual==expected);
    close(pair[1]);
    if(expected==200)assert(light_config.on_start==start && light_config.finish==LIGHT_BLINK);
}
static void observe(const char *state, int status, int power) {
    strcpy(telemetry.print_state,state);
    fixture.machine_status=status;
    fixture.last_message=fixture.job_telemetry_at=fixture.motion_status_at=time(NULL);
    assert(!clock_gettime(CLOCK_MONOTONIC,&telemetry.last_rx));
    if(light_state.observed)light_state.observed-=250;
    auto_light_tick(&fixture,&panel);
    unsigned char frame[512];
    ssize_t n=recv(bus[1],frame,sizeof frame,MSG_DONTWAIT);
    if(power<0)assert(n<0 && (errno==EAGAIN || errno==EWOULDBLOCK));
    else assert(n>0 && memmem(frame,(size_t)n,power?"\"power\":1":"\"power\":0",9));
}

int main(void) {
    alarm(30);
    int cwd=open(".",O_RDONLY|O_DIRECTORY);
    char path[]="/tmp/cc2-light-handoff-XXXXXX";
    assert(cwd>=0 && mkdtemp(path) && !chdir(path));
    light_path="settings.json";
    assert(!socketpair(AF_UNIX,SOCK_STREAM,0,bus) && !socketpair(AF_UNIX,SOCK_STREAM,0,pin));
    assert(!pthread_mutex_init(&panel.lock,NULL));
    mqtt_init(&fixture);
    fixture.fd=bus[0]; fixture.connected=fixture.registered=fixture.snapshot_len=1;
    fixture.have_machine_status=fixture.have_extruder_target=fixture.have_bed_target=1;
    strcpy(fixture.serial,"SN"); strcpy(fixture.client_id,"test"); strcpy(fixture.password,"simulated");
    uds_init(&telemetry);
    telemetry.fd=pin[0]; telemetry.ready=telemetry.have_light=telemetry.light_binary=telemetry.light=1;
    telemetry.have_print_state=1;
    telemetry.present=(1u<<U_EG)|(1u<<U_BG)|(1u<<U_LIVE_SPEED)|(1u<<U_MACHINE_SUB_STATUS);
    const char *valid="X-CC2-Request: 1\r\nX-CC2-LAN: simulated\r\n";
    configure(1,"X-CC2-LAN: simulated\r\n",403);
    configure(1,"X-CC2-Request: 1\r\n",401);
    configure(1,valid,200);
    observe("printing",2,-1);
    observe("complete",1,0);
    assert(light_state.edges && light_state.off_until);
    /* MQTT is first. The pin still reads on and the OFF reply is outstanding. */
    observe("complete",2,-1);
    observe("printing",2,1);
    observe("printing",2,-1);
    assert(!light_state.edges && !light_state.off_until);
    observe("complete",1,0);
    light_override(&light_state);
    observe("printing",2,-1);
    observe("complete",1,0);
    ++telemetry.connections;
    observe("printing",2,-1);
    assert(!light_state.edges && !light_state.off_until);
    configure(0,valid,200);
    observe("printing",2,-1);
    observe("complete",1,0);
    telemetry.light=0; ++telemetry.light_changes;
    observe("printing",2,-1);
    assert(!light_state.edges && !light_state.off_until);
    configure(1,valid,200);
    telemetry.light=1; ++telemetry.light_changes;
    observe("printing",2,-1);
    observe("complete",5,-1); /* Automatic leveling takes precedence. */
    observe("complete",1,-1);
    assert(!light_state.edges);
    assert(!unlink(light_path) && !fchdir(cwd) && !rmdir(path));
    close(cwd);
    close(bus[0]); close(bus[1]); close(pin[0]); close(pin[1]);
    pthread_mutex_destroy(&panel.lock);
    puts("LIGHT_HANDOFF_OK");
    return 0;
}
