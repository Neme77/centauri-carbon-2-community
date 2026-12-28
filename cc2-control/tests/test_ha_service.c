/* Linux only. The only possible transport is the inherited AF_UNIX pair.
 * No printer, DNS, daemon, real IP socket, or firmware files. */
#define _GNU_SOURCE
#include <sys/socket.h>
#include <fcntl.h>
#include <signal.h>
#include <assert.h>
#include <stdatomic.h>
#include <stdint.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include "../src/mqtt.h"
static int pair_fd, clock_ready=1, authorized, result;
static atomic_int sockets;
static const char *model,*app_update_verifier="fixture";
static char response[256];
static int fake_socket(int domain,int type,int protocol) {
    (void)domain;(void)type;(void)protocol;
    atomic_fetch_add(&sockets,1);
    int fd=dup(pair_fd);
    if(fd>=0)assert(fcntl(fd,F_SETFL,O_NONBLOCK)==0);
    return fd;
}
static int fake_connect(int fd,const struct sockaddr *a,socklen_t size) {
    (void)fd;(void)a;(void)size;
    return 0;
}
static const char *app_panel_model_at(const char *file,int fresh){(void)file;(void)fresh;return model;}
static int clock_sync_clock_valid(void){return clock_ready;}
static int app_update_authorized(const char *request,const mqtt_client *m){(void)request;(void)m;return authorized;}
static void app_update_fail(int fd,int status,const char *reason){(void)fd;(void)reason;result=status;}
static void respond(int fd,int status,const char *a,const char *b,const char *s,size_t n){
    (void)fd;(void)a;(void)b;result=status;assert(n<sizeof(response));memcpy(response,s,n);response[n]=0;
}
static void json_number(char *s,size_t n,int have,double x){
    if(have)snprintf(s,n,"%.1f",x);else strcpy(s,"null");
}
static int telemetry;
static int uds_job_progress(int *t,const char *name,int v){(void)t;(void)name;return v;}
static const char *machine_status_name(int status){return status==2?"Printing":"Idle";}
#define CC2_HA_DIR "./private"
#define socket fake_socket
#define connect fake_connect
#include "../src/ha_discovery.h"
#undef connect
#undef socket
static mqtt_client sample;
static void change(const char *body,int expected) {
    result=0;
    ha_put_response(-1,"",body,strlen(body),&sample);
    if(result!=expected)fprintf(stderr,"Expected %d got %d\n",expected,result);
    assert(result==expected);
}
int main(int argc,char **argv){
    assert(argc==4);
    signal(SIGPIPE,SIG_IGN);
    pair_fd=atoi(argv[1]);model=argv[2];
    int tls=strcmp(argv[3],"plain")!=0;
    clock_ready=strcmp(argv[3],"clock")!=0;
    sample.registered=sample.connected=sample.have_machine_status=1;
    sample.machine_status=2;sample.snapshot_len=1;sample.last_message=time(NULL);
    sample.have_progress=1;sample.progress=42;sample.have_bed_temp=sample.have_extruder_temp=1;
    sample.bed_temp=60;sample.extruder_temp=210;
    strcpy(sample.filename,"never-publish.gcode");strcpy(sample.serial,"PRIVATE_SERIAL");
    ha_boot();ha_tick(&sample,ha_ms());ha_status_response(0);
    assert(!ha_active && !atomic_load(&sockets) && strstr(response,"\"enabled\":false"));
    const char *open="{\"enabled\":true,\"tls\":false,\"ip\":\"192.168.10.11\"}";
    const char *secure="{\"enabled\":true,\"tls\":true,\"ip\":\"\"}";
    change(open,401);authorized=1;
    change("{\"enabled\":true,\"tls\":false,\"ip\":\"127.0.0.1\"}",400);
    change("{\"enabled\":true,\"tls\":false,\"ip\":\"8.8.8.8\"}",400);
    change("{\"enabled\":true,\"tls\":false,\"ip\":\"10.0.0.1\",\"password\":\"no\"}",400);
    change("{\"enabled\":true,\"tls\":true,\"ip\":\"192.168.1.1\"}",400);
    change("{\"enabled\":true,\"enabled\":false}",400);
    assert(!ha_active && !atomic_load(&sockets));
    if(tls){
        assert(chmod("private/broker.json",0644)==0);change(secure,409);
        assert(chmod("private/broker.json",0600)==0);
    }
    change(tls?secure:open,200);
    assert(ha_active && !strstr(response,"secret") && !strstr(response,"username"));
    char id[HA_ID_LEN+1];strcpy(id,ha_choice.id);
    struct ha_options saved={0};
    assert(ha_load_options(&saved) && saved.enabled && !strcmp(saved.id,id));
    change(open,409);
    int desired=!clock_ready?HA_CLOCK:!strcmp(argv[3],"wrongname")?HA_TLS_ERROR:HA_CONNECTED;
    int seen=0;
    for(int i=0;i<800;i++){
        sample.last_message=time(NULL);
        ha_tick(&sample,ha_ms());
        int state=atomic_load(&ha_active->result);
        if(state==desired){seen=1;break;}
        if(state!=HA_CONNECTING && state!=HA_NO_DATA)break;
        poll(NULL,0,20);
    }
    if(!seen)fprintf(stderr,"Wanted HA state %d got %d\n",desired,atomic_load(&ha_active->result));
    assert(seen && atomic_load(&sockets)==clock_ready);
    if(desired==HA_CONNECTED){
        /* Broker controls the point of disconnection. */
        struct pollfd ready={.fd=0,.events=POLLIN};
        assert(poll(&ready,1,16000)>0);
        char ch;
        assert(read(0,&ch,1)==1 && ch=='x');
    }
    change("{\"enabled\":false}",200);
    for(int i=0;i<200 && ha_active;i++){ha_collect();poll(NULL,0,10);}
    assert(!ha_active && ha_load_options(&saved) && !saved.enabled && !strcmp(saved.id,id));
    ha_boot();ha_tick(&sample,ha_ms());ha_stop();
    assert(!ha_active && atomic_load(&sockets)==clock_ready);
    printf("HA_SERVICE_OK %s %s worker_context=%zu stack_limit=131072\n",model,argv[3],sizeof(struct ha_worker));
    return 0;
}
