/* Synthetic clock, two anonymous local socket pairs and a private temp directory. */
#define CC2_MAINTENANCE_LOCK "fixture-update"
#define main unused_control_main
#include "../src/main.c"
#undef main
#include <assert.h>

static struct light_sample standby_sample(void) {
    return (struct light_sample){.native=PE_IDLE, .reported=PE_IDLE, .status=1, .idle=1, .on=1};
}
static struct light_sample job_sample(enum pe_state state) {
    int active = pe_active(state);
    return (struct light_sample){.native=state, .reported=state, .status=active ? 2 : 1,
        .idle=state==PE_DONE, .on=1, .active=active};
}
static const struct light_options all = {5, 1, LIGHT_BLINK};

static void check_timers(void) {
    int times[] = {0, 5, 10, 30};
    for (unsigned i=0; i<4; ++i) {
        struct light_policy p = {0};
        struct light_options opt = {.idle_minutes=times[i]};
        struct light_sample s = standby_sample();
        for (int sec=0; sec<=1860; ++sec)
            assert(light_decide(&p,opt,s,1000LL*(sec+1))==(i && sec==60*times[i] ? 0 : -1));
        assert(p.spent == (i!=0));
    }
    struct light_policy p = {0};
    struct light_sample s = standby_sample();
    for (int t=1;t<=300;t++) assert(light_decide(&p,all,s,1000LL*t)==-1);
    s.idle=0; s.active=1;
    assert(light_decide(&p,all,s,301000)==-1 && !p.idle_since);
    s=standby_sample();
    assert(light_decide(&p,all,s,302000)==-1);
    s.on=0; ++s.changes;
    assert(light_decide(&p,all,s,303000)==-1);
    s.on=1; ++s.changes;
    for (int t=304;t<=620;t++) assert(light_decide(&p,all,s,1000LL*t)==(t==604 ? 0 : -1));
    assert(p.spent);
    ++s.native_session;
    assert(light_decide(&p,all,s,621000)==-1 && !p.idle_since && p.spent);
    s.active=1; s.idle=0;
    assert(light_decide(&p,all,s,622000)==-1 && !p.spent);
    s.active=0; s.idle=1;
    assert(light_decide(&p,all,s,623000)==-1);
    assert(light_decide(&p,all,s,630000)==-1 && p.idle_since==630000);
    ++s.registration;
    assert(light_decide(&p,all,s,631000)==-1 && p.idle_since==631000);
}

static struct light_policy blinking(void) {
    struct light_policy p={0};
    assert(light_decide(&p,all,job_sample(PE_PRINTING),1000)==-1);
    assert(light_decide(&p,all,job_sample(PE_DONE),2000)==0 && p.edges==4);
    p.sent_at=2000; p.pending=7; p.target=0;
    return p;
}

static void check_prints(void) {
    struct light_policy p={0};
    struct light_sample idle=standby_sample(), job=job_sample(PE_PRINTING), paused=job_sample(PE_PAUSED);
    idle.on=job.on=paused.on=0;
    assert(light_decide(&p,all,idle,1000)==-1);
    job.reported=PE_IDLE;
    assert(light_decide(&p,all,job,2000)==-1);
    job.reported=PE_PRINTING;
    assert(light_decide(&p,all,job,3000)==1);
    assert(light_decide(&p,all,job,4000)==-1);
    assert(light_decide(&p,all,paused,5000)==-1);
    assert(light_decide(&p,all,job,6000)==-1);
    light_gap(&p);
    assert(light_decide(&p,all,job,7000)==-1);
    assert(light_decide(&p,all,job_sample(PE_CANCELLED),8000)==-1 && !p.edges);
    for (int end=LIGHT_KEEP;end<=LIGHT_BLINK;end++) {
        struct light_options opt={.finish=(enum light_finish)end};
        p=(struct light_policy){0};
        assert(light_decide(&p,opt,idle,1000)==-1);
        assert(light_decide(&p,opt,job,2000)==-1);
        job.on=1;
        assert(light_decide(&p,opt,job,3000)==-1);
        struct light_sample done=job_sample(PE_DONE);
        done.reported=PE_PRINTING; done.idle=0;
        assert(light_decide(&p,opt,done,4000)==-1);
        assert(light_decide(&p,opt,job_sample(PE_DONE),5000)==(end==LIGHT_KEEP ? -1 : 0));
        assert((p.edges!=0)==(end==LIGHT_BLINK));
    }
    struct light_sample done=job_sample(PE_DONE);
    p=(struct light_policy){0};
    assert(light_decide(&p,all,done,1000)==-1);
    assert(light_decide(&p,all,job,2000)==-1);
    assert(light_decide(&p,all,job_sample(PE_ERROR),3000)==-1);
    assert(light_decide(&p,all,done,4000)==-1);
    assert(light_decide(&p,all,job,5000)==-1);
    ++done.mqtt_session;
    assert(light_decide(&p,all,done,6000)==-1 && !p.edges);

    p=blinking(); done=job_sample(PE_DONE);
    for (int step=0;step<4;step++) {
        assert(light_decide(&p,all,done,p.sent_at+300)==-1);
        done.on=p.target; ++done.changes;
        assert(light_decide(&p,all,done,p.sent_at+1500)==-1); /* Previous ack. */
        done.reply=p.pending;
        int next=light_decide(&p,all,done,p.sent_at+1600);
        assert(next==(step%2==0) && p.edges==3-step);
        p.sent_at+=1600; p.pending=done.reply+1; p.target=next;
    }
    done.on=0; ++done.changes;
    assert(light_decide(&p,all,done,p.sent_at+1600)==-1);
    p=blinking(); done=job_sample(PE_DONE);
    assert(light_decide(&p,all,done,6100)==-1 && !p.edges);
    p=blinking(); done.reply=7; done.error=1;
    assert(light_decide(&p,all,done,2300)==-1 && !p.edges);
    p=blinking(); done.error=0;
    assert(light_decide(&p,all,done,3600)==-1 && p.edges); /* No change at the pin. */
    done.changes=2;
    assert(light_decide(&p,all,done,3800)==-1 && !p.edges && !p.spent && p.idle_since==3800);
    p=blinking(); light_override(&p);
    assert(!p.edges && !p.pending && !p.spent && !p.idle_since);
    p=blinking(); job.on=0; job.changes=1;
    assert(light_decide(&p,all,job,2450)==1 && !p.edges);
    p=blinking(); done=job_sample(PE_DONE); done.idle=0;
    assert(light_decide(&p,all,done,2500)==-1 && !p.edges);
}

static mqtt_client fixture;
static console_state panel;
static void check_http(int code, const char *body, const char *header) {
    int pair[2];
    assert(!socketpair(AF_UNIX,SOCK_STREAM,0,pair));
    char request[512], reply[1024];
    snprintf(request,sizeof request,"%s /api/auto-light HTTP/1.1\r\n%s\r\n",body?"POST":"GET",header);
    light_response(pair[0],request,body,body?strlen(body):0,&fixture);
    close(pair[0]);
    ssize_t n=read(pair[1],reply,sizeof reply-1);
    assert(n>0);
    reply[n]=0;
    int actual;
    assert(sscanf(reply,"HTTP/%*s %d",&actual)==1 && actual==code);
    if(code==200)assert(strstr(reply,"\"finish\":") && !strstr(reply,"simulated"));
    close(pair[1]);
}
static void check_storage(void) {
    const char *header="X-CC2-LAN: simulated\r\n";
    const char *good="{\"idle\":10,\"start\":true,\"finish\":\"blink\"}";
    strcpy(fixture.password,"simulated");
    light_path="settings.json";
    assert(light_read(&light_config)&&!light_config.on_start&&!light_config.finish&&!light_config.idle_minutes);
    check_http(200,NULL,"");
    check_http(401,good,"");
    check_http(400,"{\"idle\":6,\"start\":true,\"finish\":\"off\"}",header);
    check_http(400,"{\"idle\":5,\"start\":false,\"finish\":\"flash\"}",header);
    check_http(400,"{\"idle\":5,\"start\":0,\"finish\":\"keep\"}",header);
    check_http(400,"{\"idle\":5,\"start\":true,\"finish\":\"keep\",\"start\":false}",header);
    assert(access(light_path,F_OK)<0);
    check_http(200,good,header);
    struct light_options saved;
    assert(light_read(&saved)&&saved.idle_minutes==10&&saved.on_start&&saved.finish==LIGHT_BLINK);
    assert(!chmod(light_path,0666) && !light_read(&saved) && !saved.idle_minutes);
    check_http(507,good,header);
    assert(!unlink(light_path) && !symlink("missing",light_path) && !light_read(&saved));
    assert(!unlink(light_path));
}
static int safe_idle(void) {
    struct light_sample s={0};
    return light_observe(&fixture,&panel,monotonic_ms(),&s) && s.idle;
}
static void check_native(void) {
    int bus[2], pin[2];
    assert(!socketpair(AF_UNIX,SOCK_STREAM,0,bus)&&!socketpair(AF_UNIX,SOCK_STREAM,0,pin));
    assert(!pthread_mutex_init(&panel.lock,NULL));
    mqtt_init(&fixture);
    fixture.fd=bus[0]; fixture.connected=fixture.registered=fixture.snapshot_len=1;
    fixture.last_message=fixture.job_telemetry_at=fixture.motion_status_at=time(NULL);
    fixture.have_machine_status=fixture.machine_status=fixture.have_extruder_target=fixture.have_bed_target=1;
    strcpy(fixture.serial,"SN"); strcpy(fixture.client_id,"test");
    uds_init(&telemetry);
    telemetry.fd=pin[0];
    const char *initial="{\"id\":11,\"result\":{\"eventtime\":1,\"status\":{"
        "\"print_stats\":{\"state\":\"standby\",\"machine_sub_status\":0},\"extruder\":{\"target\":0},"
        "\"heater_bed\":{\"target\":0},\"motion_report\":{\"live_velocity\":0},\"output_pin led_pin\":{\"value\":1}}}}";
    assert(uds_message(&telemetry,initial,strlen(initial)) && safe_idle());
#define BLOCK(field,value,original) do { field=value; assert(!safe_idle()); field=original; } while(0)
    BLOCK(fixture.machine_status,2,1);
    BLOCK(fixture.connected,0,1);
    BLOCK(fixture.bed_target,50,0);
    BLOCK(fixture.have_extruder_target,0,1);
    BLOCK(fixture.job_telemetry_at,time(NULL)-30,time(NULL));
    time_t received=telemetry.last_rx.tv_sec;
    BLOCK(telemetry.last_rx.tv_sec,received-6,received);
    BLOCK(telemetry.values[U_EG],210,0);
    BLOCK(telemetry.values[U_BG],45,0);
    BLOCK(telemetry.values[U_LIVE_SPEED],8,0);
    BLOCK(telemetry.values[U_MACHINE_SUB_STATUS],2503,0);
    BLOCK(telemetry.light_binary,0,1);
    BLOCK(telemetry.have_light,0,1);
    BLOCK(telemetry.have_print_state,0,1);
    BLOCK(plates_cal.stage,1,0);
    BLOCK(queue.active_id,7,0);
    BLOCK(panel.busy,1,0);
    BLOCK(app_update_busy,1,0);
    BLOCK(ncal_wait,1,0);
    BLOCK(reboot_pending,1,0);
#undef BLOCK
    assert(!mkdir(CC2_MAINTENANCE_LOCK,0700)&&!safe_idle()&&!rmdir(CC2_MAINTENANCE_LOCK));
    strcpy(telemetry.print_state,"paused"); assert(!safe_idle());
    strcpy(telemetry.print_state,"standby"); assert(safe_idle());
    light_config=(struct light_options){0};
    auto_light_tick(&fixture,&panel);
    assert(!light_state.observed);
    light_config=all;
    auto_light_tick(&fixture,&panel);
    assert(light_state.observed);
    light_state.idle_since-=300001;
    light_state.observed-=500;
    fixture.input_len=1; auto_light_tick(&fixture,&panel);
    assert(!fixture.light_request_id);
    fixture.input_len=0; auto_light_tick(&fixture,&panel);
    unsigned char frame[512];
    ssize_t n=recv(bus[1],frame,sizeof frame,MSG_DONTWAIT);
    assert(n>0 && frame[0]==0x32 && memmem(frame,(size_t)n,"\"method\":1029",13) &&
           memmem(frame,(size_t)n,"\"power\":0",9));
    light_state.observed-=500;
    auto_light_tick(&fixture,&panel);
    assert(fixture.light_request_id==1);
    close(bus[0]); close(bus[1]); close(pin[0]); close(pin[1]);
    pthread_mutex_destroy(&panel.lock);
}

int main(void) {
    alarm(30);
    char path[]="/tmp/cc2-light-XXXXXX";
    int cwd=open(".",O_RDONLY|O_DIRECTORY);
    assert(cwd>=0 && mkdtemp(path) && !chdir(path));
    check_timers();
    check_prints();
    check_storage();
    check_native();
    assert(!fchdir(cwd) && !rmdir(path));
    close(cwd);
    puts("LIGHT_POLICY_HTTP_NATIVE_OK");
    return 0;
}
