#define main cc2_app_main
#include "../src/main.c"
#undef main
#include <assert.h>

/* #566. The MQTT wire and both HTTP handlers use local socket pairs only. */
#define OWN "elegoo/TEST/panel/api_response"
#define STATUS "elegoo/TEST/api_status"
#define TRAY(brand,colour,id) "{\"brand\":\"" brand "\",\"filament_code\":\"Generic\",\"filament_color\":\"" colour \
    "\",\"filament_name\":\"PLA\",\"filament_type\":\"PLA\",\"max_nozzle_temp\":230,\"min_nozzle_temp\":190,\"status\":1,\"tray_id\":" id "}"
#define TRAYS "[{\"canvas_id\":0,\"connected\":1,\"tray_list\":[" \
    TRAY("ELEGOO","#000000","0") "," TRAY("Elegoo","#F28507","1") "," \
    TRAY("ELEGOO","#48A7FA","2") "," TRAY("Generic","#F5F5F5","3") "]}]"
#define REPLY(id,method,field,list,code) "{\"id\":" id ",\"method\":" method ",\"result\":{\"canvas_info\":{" \
    "\"active_canvas_id\":0,\"active_tray_id\":-1," field "\"canvas_list\":" list "},\"error_code\":" code "}}"
#define ON "\"auto_refill\":true,"
#define OFF "\"auto_refill\":false,"
#define READ(field) REPLY("2005","2005",field,TRAYS,"0")

static mqtt_client client;
static int peer;
static void attach(void) {
    int pair[2]; assert(!socketpair(AF_UNIX,SOCK_STREAM,0,pair));
    client.fd=pair[0]; peer=pair[1]; client.connected=client.registered=1;
    strcpy(client.serial,"TEST"); strcpy(client.client_id,"panel");
    client.canvas_direct_known=1; client.canvas_direct_active=-1;
    client.machine_status=client.have_machine_status=1;
    client.last_message=time(NULL)-1;
}
static void inbound(const char *topic,const char *json,int retained) {
    unsigned char frame[4096]; size_t t=strlen(topic),n=strlen(json),rem=2+t+n,k=1;
    assert(rem+5<sizeof(frame));
    frame[0]=(unsigned char)(0x30|retained);
    do { unsigned char byte=(unsigned char)(rem%128);rem/=128;frame[k++]=(unsigned char)(byte|(rem?128:0)); } while(rem);
    frame[k++]=(unsigned char)(t>>8);frame[k++]=(unsigned char)t;
    memcpy(frame+k,topic,t);k+=t; memcpy(frame+k,json,n);k+=n;
    unsigned long before=client.received_publishes;
    assert(send(peer,frame,k,0)==(ssize_t)k);
    assert(mqtt_process(&client)==0 && client.received_publishes==before+1);
}
static void outgoing(const char *expected) {
    char packet[4096];
    ssize_t n=recv(peer,packet,sizeof(packet),MSG_DONTWAIT);
    if(!expected){assert(n<0&&(errno==EAGAIN||errno==EWOULDBLOCK));return;}
    size_t size=strlen(expected);
    assert(n>(ssize_t)size&&!memcmp(packet+n-size,expected,size));
}
static void expect(int value) {
    int pair[2];assert(!socketpair(AF_UNIX,SOCK_STREAM,0,pair));
    canvas_response(pair[0],&client);close(pair[0]);
    char buf[16384];ssize_t n=recv(pair[1],buf,sizeof(buf)-1,MSG_WAITALL);close(pair[1]);
    assert(n>0);buf[n]=0;
    char *body=strstr(buf,"\r\n\r\n");assert(body);body+=4;
    char *tele=strstr(body,"\"telemetry\":");assert(tele);*tele=0;
    assert(strstr(body,value<0?"\"auto_refill\":null,":value?"\"auto_refill\":true,":"\"auto_refill\":false,"));
    assert(client.have_auto_refill==(value>=0));
    if(value>=0)assert(client.auto_refill==value);
    assert(runout_auto_enabled(&client)==(value==1));
}
static void set_on(int status) {
    int pair[2];assert(!socketpair(AF_UNIX,SOCK_STREAM,0,pair));
    canvas_auto_refill_response(pair[0],&client,"on",2);close(pair[0]);
    char text[1024];ssize_t n=recv(pair[1],text,sizeof(text)-1,MSG_WAITALL);close(pair[1]);
    assert(n>0);text[n]=0;int got=0;assert(sscanf(text,"HTTP/1.1 %d",&got)==1&&got==status);
}
int main(int argc,char **argv) {
    mqtt_init(&client);attach();runout_match_material=1;
    time_t before=client.last_message;
    assert(mqtt_request_canvas(&client)==0);
    outgoing("{\"method\":2005,\"id\":2005}");
    inbound(OWN,READ(OFF),0);
    assert(client.canvas_discovery_complete&&!strcmp(client.canvas_snapshot,READ(OFF)));
    assert(client.last_message==before&&!client.messages&&!client.snapshot_len&&!client.motion_status_at&&!client.job_status_at);
    if(argc==2&&!strcmp(argv[1],"--baseline")) {
        expect(-1);set_on(409);outgoing(NULL);
        puts("CANVAS2005_BASELINE_REPRODUCED nested=false api=null switch=409");return 0;
    }
    assert(argc==1);
    expect(0);outgoing(NULL);set_on(202);
    outgoing("{\"method\":2004,\"id\":2004,\"params\":{\"auto_refill\":true}}");
    inbound(OWN,"{\"id\":2004,\"method\":2004,\"result\":{\"error_code\":0}}",0);
    assert(client.canvas_refresh_due);expect(0);outgoing(NULL);
    assert(!mqtt_request_canvas(&client));outgoing("{\"method\":2005,\"id\":2005}");
    inbound(OWN,READ(ON),0);expect(1);outgoing(NULL);
    assert(client.last_message==before&&!client.messages&&!client.snapshot_len&&!client.motion_status_at&&!client.job_status_at);
    runout_match_material=0;assert(!runout_auto_enabled(&client));runout_match_material=1;
    inbound(STATUS,"{\"method\":6000,\"result\":{\"canvas_info\":{\"active_tray_id\":1}}}",0);expect(1);
    inbound(OWN,READ(OFF),0);expect(0);outgoing(NULL);
    puts("CANVAS2005_READBACK_OK false -> explicit change -> ack still false -> true -> delta -> false");
    mqtt_close(&client);close(peer);assert(!client.have_auto_refill);attach();
    inbound("elegoo/TEST/other/api_response",READ(ON),0);expect(-1);
    inbound(OWN,READ(ON),1);expect(-1);
    inbound(OWN,REPLY("2005","2005",ON,TRAYS,"42"),0);expect(-1);
    inbound(OWN,REPLY("1","2005",ON,TRAYS,"0"),0);expect(-1);
    inbound(OWN,REPLY("2004","2004",ON,TRAYS,"0"),0);expect(-1);
    inbound(OWN,READ("\"auto_refill\":\"true\","),0);expect(-1);
    inbound(OWN,READ("\"auto_refill\":null,"),0);expect(-1);
    inbound(OWN,READ("\"auto_refill\":1,"),0);expect(-1);
    inbound(OWN,READ(""),0);expect(-1);
    inbound(OWN,REPLY("2005","2005",ON,"{}","0"),0);expect(-1);
    inbound(OWN,READ(ON OFF),0);expect(-1);
    inbound(OWN,READ("\"other\":{\"auto_refill\":true},"),0);expect(-1);
    inbound(STATUS,"{\"method\":6000,\"result\":{\"canvas_info\":{\"other\":{\"auto_refill\":true}}}}",0);expect(-1);
    client.registered=0;inbound(OWN,READ(ON),0);expect(-1);client.registered=1;
    set_on(409);outgoing(NULL);
    inbound(STATUS,"{\"method\":6000,\"result\":{\"canvas_info\":{\"auto_refill\":false}}}",0);expect(0);
    inbound(OWN,READ(ON),1);expect(0);
    inbound(OWN,READ(ON),0);expect(1);outgoing(NULL);
    mqtt_close(&client);close(peer);assert(!client.have_auto_refill);
    puts("CANVAS2005_GUARDS_OK session, request, explicit booleans, no unsolicited writes");
    return 0;
}
