/* No socket calls. Simulate a broker that can refuse, split or combine packets. */
#include <stdio.h>
#include <string.h>
#include "../src/ha_wire.h"
struct ha_io {
    unsigned char sent[8][HA_MAX_PACKET];
    size_t sizes[8];
    int count, index;
    enum ha_input events[4];
};
static long long ha_ms(void){return 1;}
static void ha_erase(void *p,size_t n){memset(p,0,n);}
static int ha_send(struct ha_io *io,const unsigned char *p,size_t n,long long until) {
    if(until<=1 || n>HA_MAX_PACKET || io->count>=8)return 0;
    io->sizes[io->count]=n;
    memcpy(io->sent[io->count++],p,n);
    return 1;
}
static enum ha_input ha_receive(struct ha_io *io,long long until) {
    return until>1 && io->index<4?io->events[io->index++]:HA_INVALID;
}
#include "../src/ha_session.h"
#ifdef _WIN32
#define HA_EXPORT __declspec(dllexport)
#else
#define HA_EXPORT
#endif
static struct ha_io io;
static struct ha_session s;
static const char a[]="cc20123456789abcdef0123",b[]="cc20123456789abcdef0124";
HA_EXPORT const char *ha_fixture(int large) {
    const char *id=large?b:a;
    if(!ha_topics_init(&s.topics,id) || !ha_config_json(s.config,sizeof(s.config),&s.topics,id,large))return NULL;
    return s.config;
}
#define CHECK(cond) do { if(!(cond))return __LINE__; } while(0)
HA_EXPORT int ha_checks(void) {
    size_t used=99;
    CHECK(!ha_topics_init(&s.topics,"bad") && !ha_topics_init(&s.topics,"cc2/123456789abcdef0123"));
    CHECK(ha_fixture(0));
    CHECK(!ha_config_json(s.config,10,&s.topics,a,0));
    CHECK(ha_fixture(1));
    struct ha_sample m={1,"{\"status\":\"Printing\",\"progress\":42,\"nozzle\":215.0,\"bed\":60.0}"};
    memset(&io,0,sizeof(io));
    io.events[0]=HA_ACCEPT;io.events[1]=HA_ONLINE;io.events[2]=HA_SUBACK;
    CHECK(ha_login(&s,&io,b,"","")==HA_CONNECTED && io.count==2);
    CHECK(io.sent[0][0]==0x10 && io.sent[0][9]==0x2e && io.sent[0][11]==45);
    CHECK(io.sizes[1]==sizeof(HA_BIRTH)+6 && io.sent[1][0]==0x82 && io.sent[1][3]==1);
    CHECK(!memcmp(io.sent[1]+6,HA_BIRTH,sizeof(HA_BIRTH)-1));
    CHECK(ha_publish_state(&s,&io,&m,1,1) && io.count==5);
    CHECK(io.sent[2][0]==0x30 && (io.sent[2][1]&128) && io.sent[2][1]%128+128u*io.sent[2][2]+3==io.sizes[2]);
    CHECK(!memcmp(io.sent[2]+5,s.topics.config,strlen(s.topics.config)));
    CHECK(!memcmp(io.sent[3]+4+strlen(s.topics.state),m.json,strlen(m.json)));
    CHECK(io.sent[4][0]==0x31 && !memcmp(io.sent[4]+io.sizes[4]-6,"online",6));
    ha_goodbye(&s,&io,1);
    CHECK(io.count==8 && io.sent[5][0]==0x31 && !memcmp(io.sent[5]+io.sizes[5]-7,"offline",7));
    CHECK(io.sent[6][0]==0x31 && io.sizes[6]==4+strlen(s.topics.config) && io.sent[7][0]==0xe0);
    memset(&io,0,sizeof(io));m.online=0;
    CHECK(ha_publish_state(&s,&io,&m,0,1) && io.count==1 && io.sent[0][0]==0x31);
    memset(&io,0,sizeof(io));io.events[0]=HA_DENY;
    CHECK(ha_login(&s,&io,a,"lab","secret")==HA_CREDENTIALS && io.count==1 && io.sent[0][9]==0xee);
    for(size_t i=0;i<sizeof(s.tx.data);i++)CHECK(!s.tx.data[i]);
    memset(&io,0,sizeof(io));io.events[0]=HA_ACCEPT;io.events[1]=HA_DENY;
    CHECK(ha_login(&s,&io,a,"","")==HA_CREDENTIALS && io.count==2);
    CHECK(!ha_connect_packet(&s.tx,a,&s.topics,"name",""));
    char too_long[HA_MAX_PACKET+1];
    memset(too_long,'a',sizeof(too_long)-1);too_long[HA_MAX_PACKET]=0;
    CHECK(!ha_publish_packet(&s.tx,s.topics.config,too_long,0));
    const unsigned char pair[]={0x20,2,0,0,0x90,3,0,1,0};
    for(size_t i=0;i<4;i++)CHECK(ha_parse(pair,i,&used)==HA_MORE && !used);
    CHECK(ha_parse(pair,sizeof(pair),&used)==HA_ACCEPT && used==4);
    CHECK(ha_parse(pair+4,5,&used)==HA_SUBACK && used==5);
    CHECK(ha_publish_packet(&s.tx,HA_BIRTH,"online",1));
    for(size_t i=0;i<s.tx.used;i++)CHECK(ha_parse(s.tx.data,i,&used)==HA_MORE);
    CHECK(ha_parse(s.tx.data,s.tx.used,&used)==HA_ONLINE && used==s.tx.used);
    CHECK(ha_publish_packet(&s.tx,HA_BIRTH,"offline",0) && ha_parse(s.tx.data,s.tx.used,&used)==HA_IGNORE);
    CHECK(ha_publish_packet(&s.tx,"print/control","start",0) && ha_parse(s.tx.data,s.tx.used,&used)==HA_INVALID);
    const unsigned char over[]={0x30,191,1},invalid[]={0x30,128,0},pong[]={0xd0,0};
    CHECK(ha_parse(over,3,&used)==HA_INVALID && ha_parse(invalid,3,&used)==HA_INVALID);
    CHECK(ha_parse(pong,2,&used)==HA_PONG);
    return 0;
}
#ifndef _WIN32
int main(void){
    int fail=ha_checks();
    if(fail){fprintf(stderr,"wire case failed at %d\n",fail);return 1;}
    puts("HA_WIRE_OK");
    return 0;
}
#endif
