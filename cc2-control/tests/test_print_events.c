/* Synthetic transports and socket pairs only. */
#define main control_application_main
#include "../src/main.c"
#undef main
#include <assert.h>

static struct print_events events;
static char answer[4096];
static void page(uint64_t seq) {
    char query[96];
    snprintf(query,sizeof(query),"after=%" PRIu64 "&session_id=%s",seq,events.session);
    assert(pe_json(&events,query,answer,sizeof(answer))>0);
}
static size_t packet(unsigned char *dst,const char *body) {
    const char topic[]="elegoo/test/api_status";
    size_t n=sizeof(topic)-1,len=2+n+strlen(body);
    assert(len<128);
    dst[0]=0x30;dst[1]=(unsigned char)len;dst[2]=0;dst[3]=(unsigned char)n;
    memcpy(dst+4,topic,n);
    memcpy(dst+4+n,body,strlen(body));
    return len+2;
}
static void mqtt_batch(void) {
    static mqtt_client m;
    int pair[2];
    mqtt_init(&m);m.events=&events;strcpy(m.serial,"test");
    assert(socketpair(AF_UNIX,SOCK_STREAM,0,pair)==0);
    m.fd=pair[0];m.connected=1;
    unsigned char frames[1024];
    size_t n=packet(frames,"{\"print_status\":{\"state\":\"printing\",\"uuid\":\"J1\"},\"canvas_info\":{\"active_tray_id\":0}}");
    n+=packet(frames+n,"{\"print_status\":{\"state\":\"paused\"}}");
    n+=packet(frames+n,"{\"canvas_info\":{\"active_tray_id\":2}}");
    n+=packet(frames+n,"{\"print_status\":{\"state\":\"printing\"}}");
    assert(send(pair[1],frames,n,0)==(ssize_t)n);
    assert(mqtt_process(&m)==0&&m.messages==4&&events.head==3);
    page(0);
    char *pause=strstr(answer,"print_paused"),*lane=strstr(answer,"canvas_lane_changed");
    char *resume=strstr(answer,"print_resumed");
    assert(pause&&lane&&resume&&pause<lane&&lane<resume&&strstr(answer,"\"active_tray_id\":2"));
    assert(strstr(answer,"\"job_uuid\":\"J1\"")&&!strstr(answer,"print_started"));
    assert(recv(pair[1],answer,sizeof(answer),MSG_DONTWAIT)<0&&errno==EAGAIN);
    page(1);assert(!strstr(answer,"print_paused")&&strstr(answer,"print_resumed"));
    pe_observe(&events,PE_NATIVE,"paused",NULL,1);
    pe_observe(&events,PE_MQTT,"printing","J1",2);
    assert(events.head==3);
    pe_observe(&events,PE_MQTT,"complete",NULL,-2);
    pe_observe(&events,PE_MQTT,"printing",NULL,-2);
    pe_observe(&events,PE_MQTT,"paused","J1",-2);
    page(4);assert(strstr(answer,"print_started")&&!strstr(answer,"job_uuid"));
    pe_observe(&events,PE_MQTT,"printing","J2",-2);
    pe_observe(&events,PE_MQTT,"cancelled","J2",-2);
    pe_observe(&events,PE_MQTT,"printing","bad\"id",-2);
    pe_observe(&events,PE_MQTT,"error",NULL,-2);
    page(3);
    assert(strstr(answer,"print_completed")&&strstr(answer,"print_cancelled")&&strstr(answer,"print_error"));
    assert(strstr(answer,"\"job_uuid\":\"J2\"")&&!strstr(answer,"bad"));
    uint64_t cursor=events.head;
    mqtt_close(&m);close(pair[1]);
    page(cursor);assert(strstr(answer,"telemetry_lost")&&strstr(answer,"\"events\":[]"));
}
static void native_batch(void) {
    uds_client u;uds_init(&u);u.events=&events;
    uint64_t cursor=events.head;
#define NATIVE(x) assert(uds_message(&u,x,strlen(x)))
#define STATE(t,s) NATIVE("{\"method\":\"cc2_status\",\"params\":{\"eventtime\":" #t ",\"status\":" s "}}")
    STATE(1,"{\"print_stats\":{\"state\":\"standby\"}}");
    STATE(2,"{\"print_stats\":{\"state\":\"printing\"},\"canvas_dev\":{\"active_cid\":1}}");
    STATE(3,"{\"canvas_dev\":{\"canvas_lite\":{\"connected\":0},\"active_cid\":2}}");
    STATE(4,"{\"canvas_dev\":{\"canvas_lite\":{\"connected\":1},\"active_cid\":2}}");
    assert(events.head==cursor+1);
    STATE(5,"{\"canvas_dev\":{\"active_cid\":3}}");
    for(int i=0;i<2;i++){
        NATIVE("{\"report\":{\"error_code\":42,\"error_level\":1,\"message\":\"PRIVATE\"}}");
    }
    page(cursor);
    assert(events.head==cursor+3&&strstr(answer,"native_warning")&&strstr(answer,"\"error_code\":42"));
    assert(!strstr(answer,"PRIVATE")&&strstr(answer,"print_started")&&strstr(answer,"active_tray_id"));
    cursor=events.head;
    pe_expire(&events,pe_now()+31);
    page(cursor);assert(strstr(answer,"telemetry_lost"));
    uds_close(&u);
#undef STATE
#undef NATIVE
}
static void cursors(void) {
    assert(pe_init(&events));
    assert(pe_json(&events,NULL,answer,sizeof(answer))>0&&strstr(answer,"\"initial\":true"));
    for(int i=0;i<129;i++)pe_warning(&events,i+1,2);
    page(0);assert(strstr(answer,"expired"));
    page(1);assert(strstr(answer,"\"gap\":false")&&strstr(answer,"\"seq\":9,")&&strstr(answer,"\"more\":true"));
    pe_warning(&events,130,2);
    page(9);assert(strstr(answer,"\"seq\":10,")&&!strstr(answer,"\"seq\":9,"));
    page(130);assert(strstr(answer,"\"events\":[]")&&strstr(answer,"\"more\":false"));
    page(131);assert(strstr(answer,"future_cursor"));
    char query[120];
    snprintf(query,sizeof(query),"session_id=%s&after=130",events.session);
    assert(pe_init(&events));
    assert(pe_json(&events,query,answer,sizeof(answer))>0&&strstr(answer,"session_changed"));
    const char *bad[]={"","after=1","session_id=x&after=1","after=0&after=3","after=-1&session_id=aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",
                      "after=18446744073709551616&session_id=aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa","after=1&session_id=aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa&"};
    for(size_t i=0;i<sizeof(bad)/sizeof(*bad);i++)assert(pe_json(&events,bad[i],answer,sizeof(answer))==-1);
    assert(pe_json(&events,NULL,answer,6)==-2);
}
static void http_read(void) {
    int pair[2];assert(socketpair(AF_UNIX,SOCK_STREAM,0,pair)==0);
    pe_respond(pair[0],&events,NULL);
    ssize_t n=recv(pair[1],answer,sizeof(answer)-1,0);assert(n>0);answer[n]=0;
    assert(strstr(answer,"200 OK")&&strstr(answer,"no-store")&&strstr(answer,"\"initial\":true"));
    pe_respond(pair[0],&events,"after=invalid");
    n=recv(pair[1],answer,sizeof(answer)-1,0);assert(n>0);answer[n]=0;
    assert(strstr(answer,"400 Bad Request"));
    system_info_response(pair[0],NULL);
    n=recv(pair[1],answer,sizeof(answer)-1,0);assert(n>0);answer[n]=0;
    assert(strstr(answer,"/api/v1/events")&&strstr(answer,"\"print_events\":true"));
    while(send(pair[0],answer,sizeof(answer),MSG_DONTWAIT)>0){}
    assert(errno==EAGAIN||errno==EWOULDBLOCK);
    alarm(3);
    pe_respond(pair[0],&events,NULL);
    pe_observe(&events,PE_MQTT,"printing","A",1);
    pe_observe(&events,PE_MQTT,"paused","A",1);
    assert(events.head==1);
    alarm(0);close(pair[0]);close(pair[1]);
}
int main(void) {
    assert(sizeof(events)<=16384);
    assert(pe_init(&events)&&pe_init(&event_feed));
    mqtt_batch();native_batch();cursors();http_read();
    puts("EVENTS_OK mqtt native replay nonblocking");
    return 0;
}
