#define _GNU_SOURCE
/* No broker, subprocess or live endpoint. Decode real frames in memory. */
#include <assert.h>
#include <time.h>
#include <sys/socket.h>
#include <string.h>
static time_t clock_now=1000;
static time_t offline_time(time_t *p){ if(p)*p=clock_now; return clock_now; }
static int offline_clock(clockid_t id,struct timespec *t){
    assert(id==CLOCK_MONOTONIC); *t=(struct timespec){.tv_sec=clock_now}; return 0;
}
static ssize_t offline_send(int fd,const void *p,size_t n,int flags);
#define time offline_time
#define clock_gettime offline_clock
#define send offline_send
#include "../src/mqtt.c"
static mqtt_client c;
static unsigned snapshots,heartbeats;
static int fail_send;
static ssize_t offline_send(int fd,const void *p,size_t n,int flags){
    (void)flags;
    const unsigned char *b=p;
    assert(fd==77 && n>=2);
    if(b[0]==0xc0){assert(n==2 && !b[1]);return 2;}
    const char prefix[]="elegoo/TEST/unit/api_request";
    const char req[]="{\"method\":1002,\"id\":1002}";
    const char ping[]="{\"type\":\"PING\"}";
    assert(b[0]==0x32 && b[1]==n-2 && b[2]==0 && b[3]==sizeof(prefix)-1);
    assert(n>=sizeof(prefix)+5 && !memcmp(b+4,prefix,sizeof(prefix)-1));
    size_t off=sizeof(prefix)+5;
    if(n-off==sizeof(req)-1 && !memcmp(b+off,req,n-off)){
        snapshots++;
        if(fail_send){errno=EAGAIN;return -1;}
    } else {
        assert(n-off==sizeof(ping)-1 && !memcmp(b+off,ping,n-off));heartbeats++;
    }
    return (ssize_t)n;
}
static void inbound(const char *topic,const char *s,int retained){
    assert(!c.input_len);
    unsigned char body[512],rem[4];
    size_t n=put_string(body,sizeof(body),topic);
    assert(n && n+strlen(s)<sizeof(body));
    memcpy(body+n,s,strlen(s));n+=strlen(s);
    size_t rn=put_remaining(rem,n);
    c.input[0]=0x30|retained;
    memcpy(c.input+1,rem,rn);memcpy(c.input+1+rn,body,n);
    c.input_len=1+rn+n;c.input[c.input_len]=0;
    consume_packets(&c);
    assert(!c.input_len);
}
#define OUR "elegoo/TEST/unit/api_response"
#define PONG "{\"type\":\"PONG\"}"
#define IDLE "{\"id\":1002,\"method\":1002,\"result\":{\"error_code\":0,\"machine_status\":{\"status\":1,\"sub_status\":0},\"print_status\":{\"state\":\"\",\"enable\":false}}}"
static void setup(void){
    clock_now=1000;snapshots=heartbeats=0;fail_send=0;
    mqtt_init(&c);strcpy(c.serial,"TEST");strcpy(c.client_id,"unit");
    c.connected=c.registered=1;c.fd=77;c.discovery_ready_at=1015;
    c.have_auto_refill=c.canvas_discovery_complete=1;
}
static void pass(int sec){
    clock_now+=sec;
    mqtt_tick(&c);
    if(c.app_ping_pending_since)inbound(OUR,PONG,0);
}
static void exhaust(void){
    setup();
    pass(15);
    for(int i=1;i<9;i++)pass(i<6?10:60);
    assert(c.automatic_snapshot_attempts==9 && snapshots==9 && !c.snapshot_len);
}


static int native_ready;
static int permit(const mqtt_client *client){assert(client==&c);return native_ready;}
static void probe(void){mqtt_probe_standby(&c,permit);}
static void step(int sec){pass(sec);probe();}

int main(void){
    native_ready=1;
    exhaust();step(59);assert(snapshots==9);
    step(10);assert(snapshots==10 && c.standby_attempts==1 && !c.have_machine_status);
    assert(!c.snapshot_len && !mqtt_motion_fresh(&c));
    inbound(OUR,IDLE,0);
    assert(mqtt_motion_fresh(&c) && c.have_machine_status && c.machine_status==1);
    step(1800);assert(snapshots==10 && c.automatic_snapshot_attempts==9);
    puts("PASS missing machine status, no browser, validated reply, no extra polling");

    exhaust();native_ready=0;step(60);assert(snapshots==9);
    native_ready=1;probe();assert(snapshots==9); /* A PONG is not reusable. */
    step(10);assert(snapshots==10);
    inbound(OUR,"{\"method\":1002,\"id\":1,\"result\":{\"machine_status\":{\"status\":1}}}",0);
    inbound(OUR,"{\"method\":1002,\"result\":{\"error_code\":5,\"machine_status\":{\"status\":1}}}",0);
    inbound("elegoo/TEST/other/api_response",IDLE,0);inbound(OUR,IDLE,1);
    assert(!c.snapshot_len && !c.have_machine_status);
    step(290);assert(snapshots==10);
    step(10);assert(snapshots==11);
    step(890);assert(snapshots==11);
    step(10);step(3600);assert(snapshots==12 && c.standby_attempts==3);
    recover_registration(&c);
    assert(c.connected && !c.registered && c.standby_attempts==3 && !c.standby_pong_at);
    inbound("elegoo/TEST/unit/register_response","{\"client_id\":\"unit\",\"error\":\"ok\"}",0);
    c.canvas_discovery_complete=c.have_auto_refill=1;
    step(1000);assert(snapshots==12 && c.registered && c.automatic_snapshot_attempts==9);
    inbound(OUR,IDLE,0);assert(c.snapshot_len);
    puts("PASS invalid, refused, foreign and retained replies, cap survives registration, late valid reply");

    exhaust();clock_now+=60;
    inbound(OUR,PONG,0);probe();assert(snapshots==9); /* Unsolicited. */
    mqtt_tick(&c);assert(c.app_ping_pending_since);
    inbound("elegoo/TEST/other/api_response",PONG,0);probe();
    inbound(OUR,PONG,1);probe();
    inbound(OUR,"{\"method\":2005,\"type\":\"PONG\"}",0);probe();
    assert(snapshots==9);
    clock_now+=10;mqtt_tick(&c);
    inbound(OUR,"{\"other\":{\"type\":\"PONG\"}}",0);probe();assert(snapshots==9);
    pass(10);clock_now+=16;probe();assert(snapshots==9);
    pass(10);c.input_len=1;probe();c.input_len=0;assert(snapshots==9);
    pass(10);c.discard_remaining=4;probe();c.discard_remaining=0;assert(snapshots==9);
    pass(10);c.large=c.input;probe();c.large=NULL;assert(snapshots==9);
    pass(10);mqtt_probe_standby(&c,NULL);assert(snapshots==9);
    step(10);assert(snapshots==10);
    puts("PASS current solicited heartbeat required, partial data and missing guard inhibit reads");

    exhaust();pass(60);assert(mqtt_refresh_motion_snapshot(&c));probe();
    assert(snapshots==10 && !c.standby_attempts);
    step(50);assert(snapshots==10);
    fail_send=1;step(10);assert(snapshots==11 && c.standby_attempts==1 && !c.snapshot_len);
    fail_send=0;step(290);assert(snapshots==11);
    step(10);assert(snapshots==12 && c.standby_attempts==2);
    puts("PASS browser read shares spacing and failed send consumes allowance");

    exhaust();c.stop_report.status=CC2_STATUS_STOPPING;step(60);assert(snapshots==9);
    c.stop_report.status=0;c.job_state_active=1;step(10);assert(snapshots==9);
    c.job_state_active=0;c.print_enabled=1;step(10);assert(snapshots==9);
    c.print_enabled=0;
    inbound("elegoo/TEST/api_status","{\"method\":6000,\"machine_status\":{\"status\":2}}",0);
    step(10);assert(snapshots==9 && c.machine_status==2);
    inbound("elegoo/TEST/api_status","{\"method\":6000,\"machine_status\":{\"status\":1}}",0);
    step(10);assert(snapshots==9 && !c.snapshot_len);
    inbound("elegoo/TEST/api_status","{\"method\":6000,\"machine_status\":{\"status\":0}}",0);
    step(10);assert(snapshots==10 && c.machine_status==0 && !c.snapshot_len);
    inbound(OUR,"{\"method\":1002,\"result\":{\"machine_status\":{\"status\":0}}}",0);
    step(1000);assert(c.snapshot_len && c.machine_status==0 && snapshots==10);
    puts("PASS active/settling jobs, status-only Idle and genuine Initializing are never overridden");

    exhaust();pass(60);assert(c.standby_pong_at);
    c.fd=-1;mqtt_close(&c);probe();
    assert(!c.standby_pong_at && !c.connected && !c.standby_attempts);
    c.fd=77;c.connected=c.registered=1;c.canvas_discovery_complete=c.have_auto_refill=1;
    c.discovery_ready_at=clock_now+15;
    step(1);assert(snapshots==9);
    step(15);assert(snapshots==10);
    c.fd=-1;mqtt_close(&c);
    assert(c.standby_attempts==1 && c.automatic_snapshot_attempts==9);
    puts("PASS session proof cleared, settling respected and counters retained on reconnect");
    return 0;
}
