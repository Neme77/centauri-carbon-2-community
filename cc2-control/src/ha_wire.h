/* MQTT 3.1.1 subset. An outgoing client for telemetry only. No command handler. */
#ifndef CC2_HA_WIRE_H
#define CC2_HA_WIRE_H
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#define HA_BIRTH "homeassistant/status"
#define HA_MAX_PACKET 2048
#define HA_RX_MAX 192
#define HA_ID_LEN 23
struct ha_topics {
    char config[64], state[64], availability[64];
};
struct ha_packet { unsigned char data[HA_MAX_PACKET]; size_t used; };
static int ha_topics_init(struct ha_topics *t, const char *id) {
    if (strlen(id)!=HA_ID_LEN || strncmp(id,"cc2",3) ||
        strspn(id+3,"0123456789abcdef")!=HA_ID_LEN-3) return 0;
    snprintf(t->config,sizeof(t->config),"homeassistant/device/%s/config",id);
    snprintf(t->state,sizeof(t->state),"cc2control/%s/state",id);
    snprintf(t->availability,sizeof(t->availability),"cc2control/%s/availability",id);
    return 1;
}
/* All dynamic strings in this document come from the validated identifier,
 * version constant and the two built-in model labels, never from a print. */
static int ha_config_json(char *buf,size_t cap,const struct ha_topics *t,const char *id,int large) {
    int n=snprintf(buf,cap,
        "{\"device\":{\"identifiers\":[\"%s\"],\"name\":\"CC2 Control %s\","
        "\"manufacturer\":\"ELEGOO\",\"model\":\"%s\",\"sw_version\":\"" CC2_CONTROL_VERSION "\"},"
        "\"origin\":{\"name\":\"CC2 Control\",\"sw_version\":\"" CC2_CONTROL_VERSION "\"},"
        "\"state_topic\":\"%s\",\"availability_topic\":\"%s\",\"components\":{"
        "\"status\":{\"platform\":\"sensor\",\"name\":\"Status\",\"unique_id\":\"%s_status\","
        "\"value_template\":\"{{ value_json.status }}\"},"
        "\"progress\":{\"platform\":\"sensor\",\"name\":\"Progress\",\"unique_id\":\"%s_progress\","
        "\"unit_of_measurement\":\"%%\",\"value_template\":\"{{ value_json.progress }}\"},"
        "\"nozzle\":{\"platform\":\"sensor\",\"name\":\"Nozzle\",\"unique_id\":\"%s_nozzle\","
        "\"device_class\":\"temperature\",\"unit_of_measurement\":\"\\u00b0C\","
        "\"value_template\":\"{{ value_json.nozzle }}\"},"
        "\"bed\":{\"platform\":\"sensor\",\"name\":\"Bed\",\"unique_id\":\"%s_bed\","
        "\"device_class\":\"temperature\",\"unit_of_measurement\":\"\\u00b0C\","
        "\"value_template\":\"{{ value_json.bed }}\"}}}",
        id,id+HA_ID_LEN-6,large?"Centauri Carbon 2L":"Centauri Carbon 2",t->state,t->availability,id,id,id,id);
    return n>0 && (size_t)n<cap;
}
static int ha_append(struct ha_packet *p,const void *bytes,size_t n) {
    if(n>sizeof(p->data)-p->used)return 0;
    memcpy(p->data+p->used,bytes,n);
    p->used+=n;
    return 1;
}
static int ha_string(struct ha_packet *p,const char *s) {
    size_t n=strlen(s);
    unsigned char len[2]={(unsigned char)(n>>8),(unsigned char)n};
    return n<=65535 && ha_append(p,len,2) && ha_append(p,s,n);
}
static int ha_frame(struct ha_packet *p,unsigned char type) {
    size_t n=p->used-3;
    if(n<128) {
        memmove(p->data+2,p->data+3,n);
        p->used--;
        p->data[1]=(unsigned char)n;
    } else {
        p->data[1]=(unsigned char)(128|(n&127));
        p->data[2]=(unsigned char)(n>>7);
    }
    p->data[0]=type;
    return 1;
}
static int ha_connect_packet(struct ha_packet *p,const char *id,const struct ha_topics *t,
                             const char *user,const char *password) {
    /* Clean session, retained offline Will with QoS 1, keepalive 45 s. */
    unsigned char v[]={0,4,'M','Q','T','T',4,0x2e,0,45};
    p->used=3;
    if (!!*user!=!!*password)return 0;
    if (*user)v[7]|=0xc0;
    return ha_append(p,v,sizeof(v)) && ha_string(p,id) &&
           ha_string(p,t->availability) && ha_string(p,"offline") &&
           (!*user || (ha_string(p,user) && ha_string(p,password))) && ha_frame(p,0x10);
}
static int ha_subscribe_packet(struct ha_packet *p) {
    p->used=3;
    return ha_append(p,"\0\1",2) && ha_string(p,HA_BIRTH) && ha_append(p,"\0",1) && ha_frame(p,0x82);
}
static int ha_publish_packet(struct ha_packet *p,const char *topic,const char *body,int retained) {
    p->used=3;
    return ha_string(p,topic) && ha_append(p,body,strlen(body)) && ha_frame(p,retained?0x31:0x30);
}
enum ha_input { HA_INVALID=-1, HA_MORE, HA_ACCEPT, HA_DENY, HA_SUBACK, HA_ONLINE, HA_IGNORE, HA_PONG };
/* No broker-sized allocations. Return one decoded message or wait for more bytes. */
static enum ha_input ha_parse(const unsigned char *b,size_t n,size_t *consumed) {
    *consumed=0;
    if(n<2)return HA_MORE;
    size_t h=2,len=b[1];
    if(len>=128){
        if(n<3)return HA_MORE;
        if(!b[2] || b[2]>1)return HA_INVALID;
        h=3;len=(len&127)+128;
    }
    if(len>HA_RX_MAX-h)return HA_INVALID;
    if(n<h+len)return HA_MORE;
    *consumed=h+len;
    const unsigned char *v=b+h;
    if(b[0]==0x20 && len==2 && !v[0])return v[1]?HA_DENY:HA_ACCEPT;
    if(b[0]==0x90 && len==3 && !v[0] && v[1]==1)return v[2]?HA_DENY:HA_SUBACK;
    if(b[0]==0xd0 && !len)return HA_PONG;
    size_t k=sizeof(HA_BIRTH)-1;
    if((b[0]==0x30||b[0]==0x31) && len>=k+2 && !v[0] && v[1]==k && !memcmp(v+2,HA_BIRTH,k))
        return len==k+8 && !memcmp(v+2+k,"online",6)?HA_ONLINE:HA_IGNORE;
    return HA_INVALID;
}
#endif
