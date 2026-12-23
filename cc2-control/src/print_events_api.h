/* Bounded local HTTP replay. Called on the same thread as the observers. */
#ifndef CC2_PRINT_EVENTS_API_H
#define CC2_PRINT_EVENTS_API_H
#include "print_events.h"
#include <inttypes.h>
static struct print_events event_feed;

static int pe_init(struct print_events *e) {
    unsigned char b[16];
    int fd=open("/dev/urandom",O_RDONLY|O_CLOEXEC);
    if(fd<0)return 0;
    ssize_t n=read(fd,b,sizeof(b));
    close(fd);
    if(n!=(ssize_t)sizeof(b))return 0;
    memset(e,0,sizeof(*e));
    for(size_t i=0;i<sizeof(b);i++)snprintf(e->session+2*i,3,"%02x",(unsigned)b[i]);
    e->lane=-1;
    return 1;
}
static int pe_cursor(const char *query,char session[33],uint64_t *after) {
    if(!query||!*query||strlen(query)>80)return 0;
    int seen=0;
    while(*query){
        const char *end=strchr(query,'&');
        if(!end)end=query+strlen(query);
        if(!strncmp(query,"session_id=",11)&&!(seen&1)&&end-query==43){
            if(strspn(query+11,"0123456789abcdef")!=32)return 0;
            memcpy(session,query+11,32);session[32]=0;seen|=1;
        }else if(!strncmp(query,"after=",6)&&!(seen&2)&&end-query>6){
            uint64_t v=0;
            for(const char *p=query+6;p<end;p++){
                if(*p<'0'||*p>'9'||v>(UINT64_MAX-(unsigned)(*p-'0'))/10)return 0;
                v=10*v+(unsigned)(*p-'0');
            }
            *after=v;seen|=2;
        }else return 0;
        if(!*end)break;
        query=end+1;
        if(!*query)return 0;
    }
    return seen==3;
}
static int pe_json(const struct print_events *e,const char *query,char *out,size_t cap) {
    char sid[33];
    uint64_t after=e->head;
    const char *gap=NULL;
    if(query){
        if(!pe_cursor(query,sid,&after))return -1;
        if(strcmp(sid,e->session))gap="session_changed";
        else if(after>e->head)gap="future_cursor";
        else if(after<e->barrier)gap="telemetry_lost";
        else if(e->head-after>PE_CAPACITY)gap="expired";
    }
    if(gap)after=e->head;
    uint64_t next=e->head-after>PE_PAGE?after+PE_PAGE:e->head;
    size_t used=0;
#define PE_APPEND(...) do {int n=snprintf(out+used,cap-used,__VA_ARGS__); \
    if(n<0||(size_t)n>=cap-used)return -2; \
    used+=(size_t)n;}while(0)
    PE_APPEND("{\"session_id\":\"%s\",\"seq\":%" PRIu64 ",\"more\":%s,\"initial\":%s,\"gap\":%s",
              e->session,next,next<e->head?"true":"false",query?"false":"true",gap?"true":"false");
    if(gap)PE_APPEND(",\"reason\":\"%s\"",gap);
    PE_APPEND(",\"events\":[");
    for(uint64_t i=after;i<next;i++){
        const struct pe_entry *v=&e->entries[i%PE_CAPACITY];
        PE_APPEND("%s{\"seq\":%" PRIu64 ",\"type\":\"%s\"",i==after?"":",",i+1,v->type);
        if(v->uuid[0])PE_APPEND(",\"job_uuid\":\"%s\"",v->uuid);
        PE_APPEND(",\"data\":{");
        if(v->lane>=0)PE_APPEND("\"active_tray_id\":%d",v->lane);
        if(v->level)PE_APPEND("\"error_code\":%d,\"error_level\":%d",v->code,v->level);
        PE_APPEND("}}");
    }
    PE_APPEND("]}\n");
#undef PE_APPEND
    return (int)used;
}
static void pe_respond(int fd,struct print_events *e,const char *query) {
    char body[3072],header[256];
    pe_expire(e,pe_now());
    int n=e->session[0]?pe_json(e,query,body,sizeof(body)):-2;
    const char *status=n==-1?"400 Bad Request":n<0?"503 Service Unavailable":"200 OK";
    if(n<0)n=snprintf(body,sizeof(body),"{\"error\":\"%s\"}\n",n==-1?"invalid_cursor":"events_unavailable");
    int h=snprintf(header,sizeof(header),"HTTP/1.1 %s\r\nContent-Type: application/json\r\n"
                   "Cache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\n"
                   "X-Frame-Options: DENY\r\nContent-Length: %d\r\nConnection: close\r\n\r\n",status,n);
    if(h<=0||(size_t)h>=sizeof(header))return;
    /* No client queues or retry loop. On a short write Content-Length detects
     * truncation and the consumer can fetch the same immutable page again. */
    struct iovec vec[]={{header,(size_t)h},{body,(size_t)n}};
    struct msghdr msg={.msg_iov=vec,.msg_iovlen=2};
    (void)sendmsg(fd,&msg,MSG_NOSIGNAL|MSG_DONTWAIT);
}
#endif
