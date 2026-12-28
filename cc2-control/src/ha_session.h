/* This code has no access to the printer. The transport and latest sample
 * are injected by ha_discovery.h or by the in-memory protocol test. */
#ifndef CC2_HA_SESSION_H
#define CC2_HA_SESSION_H
#include "ha_wire.h"
enum ha_result {
    HA_OFF, HA_CONNECTING, HA_CONNECTED, HA_NO_DATA, HA_RETRY, HA_CREDENTIALS,
    HA_TLS_ERROR, HA_PROFILE, HA_CLOCK, HA_STOPPING, HA_STORAGE, HA_MODEL, HA_RESOURCE
};
struct ha_sample { int online; char json[192]; };
struct ha_session {
    struct ha_topics topics;
    char config[1536];
    struct ha_packet tx;
};
static int ha_publish(struct ha_session *s,struct ha_io *io,const char *topic,
                      const char *payload,int retain,long long deadline) {
    return ha_publish_packet(&s->tx,topic,payload,retain) && ha_send(io,s->tx.data,s->tx.used,deadline);
}
static enum ha_result ha_login(struct ha_session *s,struct ha_io *io,const char *id,
                               const char *user,const char *password) {
    long long end=ha_ms()+6000;
    int sent=ha_connect_packet(&s->tx,id,&s->topics,user,password) &&
             ha_send(io,s->tx.data,s->tx.used,end);
    ha_erase(&s->tx,sizeof(s->tx));
    if(!sent)return HA_RETRY;
    enum ha_input e=ha_receive(io,end);
    if(e!=HA_ACCEPT)return e==HA_DENY?HA_CREDENTIALS:HA_RETRY;
    if(!ha_subscribe_packet(&s->tx) || !ha_send(io,s->tx.data,s->tx.used,end))return HA_RETRY;
    /* A server is allowed to deliver its retained birth before SUBACK. */
    for(unsigned i=0;i<8;i++){
        e=ha_receive(io,end);
        if(e==HA_SUBACK)return HA_CONNECTED;
        if(e!=HA_ONLINE && e!=HA_IGNORE)return e==HA_DENY?HA_CREDENTIALS:HA_RETRY;
    }
    return HA_RETRY;
}
static int ha_publish_state(struct ha_session *s,struct ha_io *io,const struct ha_sample *sample,
                            int discovery,int availability) {
    long long end=ha_ms()+2500;
    /* Don't leave a retained device behind on a broker that is unavailable
     * during disable. Home Assistant birth and reconnect trigger discovery. */
    if(discovery && !ha_publish(s,io,s->topics.config,s->config,0,end))return 0;
    if(sample->online && !ha_publish(s,io,s->topics.state,sample->json,0,end))return 0;
    if((availability || discovery) &&
       !ha_publish(s,io,s->topics.availability,sample->online?"online":"offline",1,end))return 0;
    return 1;
}
static void ha_goodbye(struct ha_session *s,struct ha_io *io,int remove) {
    long long end=ha_ms()+400;
    /* A failed send closes the connection without DISCONNECT so LWT applies. */
    if(!ha_publish(s,io,s->topics.availability,"offline",1,end))return;
    if(remove && !ha_publish(s,io,s->topics.config,"",1,end))return;
    static const unsigned char bye[]={0xe0,0};
    (void)ha_send(io,bye,sizeof(bye),end);
}
#endif
