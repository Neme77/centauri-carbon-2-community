/* Observations from the existing event loop only. No polling, disk or workers. */
#ifndef CC2_PRINT_EVENTS_H
#define CC2_PRINT_EVENTS_H
#include <stdint.h>
#include <string.h>
#include <time.h>

enum { PE_CAPACITY=128, PE_PAGE=8, PE_MQTT=1, PE_NATIVE=2 };
enum pe_state { PE_UNKNOWN, PE_IDLE, PE_PRINTING, PE_PAUSED, PE_DONE, PE_CANCELLED, PE_ERROR };
struct pe_entry {
    const char *type;
    char uuid[65];
    int lane, code, level;
};
struct print_events {
    char session[33];
    uint64_t head, barrier;
    struct pe_entry entries[PE_CAPACITY];
    /* Each field follows one source until a gap. A delayed second transport
     * cannot reverse a transition that the selected one already observed. */
    int jobs, lanes, lane, warnings;
    time_t last[3];
    enum pe_state state;
    char uuid[65], previous[65];
};

static inline time_t pe_now(void) {
    struct timespec ts;
    return clock_gettime(CLOCK_MONOTONIC,&ts)==0 ? ts.tv_sec : 0;
}
static inline void pe_disconnect(struct print_events *e,int source) {
    if(!e)return;
    e->last[source]=0;
    int jobs=e->jobs==source, lanes=e->lanes==source;
    if(!jobs&&!lanes&&!(source==PE_NATIVE&&e->warnings))return;
    /* A barrier consumes a sequence even if no state changed while offline. */
    e->barrier=++e->head;
    if(jobs){
        e->jobs=0;
        e->state=PE_UNKNOWN;
        if(e->uuid[0])strcpy(e->previous,e->uuid);
        e->uuid[0]=0;
    }
    if(lanes||jobs){e->lanes=0;e->lane=-1;}
    if(source==PE_NATIVE)e->warnings=0;
}
static inline void pe_expire(struct print_events *e,time_t now) {
    for(int i=PE_MQTT;i<=PE_NATIVE;i++)
        if(e->last[i]&&now-e->last[i]>30)pe_disconnect(e,i);
}
static inline void pe_push(struct print_events *e,const char *type,int lane,int code,int level) {
    struct pe_entry *v=&e->entries[e->head++%PE_CAPACITY];
    v->type=type;v->lane=lane;v->code=code;v->level=level;
    strcpy(v->uuid,e->uuid);
}
static inline enum pe_state pe_parse(const char *s) {
    if(!s)return PE_UNKNOWN;
    if(!strcmp(s,"standby")||!strcmp(s,"idle"))return PE_IDLE;
    if(!strcmp(s,"printing"))return PE_PRINTING;
    if(!strcmp(s,"paused"))return PE_PAUSED;
    if(!strcmp(s,"complete")||!strcmp(s,"completed"))return PE_DONE;
    if(!strcmp(s,"cancelled")||!strcmp(s,"canceled"))return PE_CANCELLED;
    if(!strcmp(s,"error"))return PE_ERROR;
    return PE_UNKNOWN;
}
static inline int pe_id(const char *s) {
    if(!s||!*s||strlen(s)>64)return 0;
    return !s[strspn(s,"0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ-_")];
}
static inline int pe_active(enum pe_state s) {return s==PE_PRINTING||s==PE_PAUSED;}
static inline void pe_job(struct print_events *e,int source,enum pe_state state,const char *id) {
    if(state==PE_UNKNOWN||(e->jobs&&e->jobs!=source))return;
    e->jobs=source;
    enum pe_state before=e->state;
    int live=pe_active(state),was=pe_active(before);
    int known=pe_id(id)&&strcmp(id,e->previous);
    int replacement=live&&was&&known&&e->uuid[0]&&strcmp(e->uuid,id);
    if(live&&(!was||replacement)){
        if(e->uuid[0])strcpy(e->previous,e->uuid);
        e->uuid[0]=0;
        e->lane=-1;
    }
    if(live&&known)strcpy(e->uuid,id);
    if(!live&&was&&pe_id(id)&&e->uuid[0]&&strcmp(e->uuid,id))e->uuid[0]=0;
    const char *type=NULL;
    if(before!=PE_UNKNOWN){
        if(state==PE_PRINTING){
            if(!was||replacement)type="print_started";
            else if(before==PE_PAUSED)type="print_resumed";
        }else if(state==PE_PAUSED&&before==PE_PRINTING&&!replacement)type="print_paused";
        else if(was&&state==PE_DONE)type="print_completed";
        else if(was&&state==PE_CANCELLED)type="print_cancelled";
        else if(was&&state==PE_ERROR)type="print_error";
    }
    if(type)pe_push(e,type,-1,0,0);
    if(!live){
        if(e->uuid[0])strcpy(e->previous,e->uuid);
        else if(pe_id(id))strcpy(e->previous,id);
        e->uuid[0]=0;
    }
    e->state=state;
}
/* lane=-2 is an omitted delta. -1 is an explicit disconnect/external feed,
 * never an observed lane change. The first valid lane establishes a baseline. */
static inline void pe_observe(struct print_events *e,int source,const char *state,const char *id,int lane) {
    if(!e||!e->session[0])return;
    time_t now=pe_now();
    pe_expire(e,now);
    e->last[source]=now;
    pe_job(e,source,pe_parse(state),id);
    if(lane < -1||lane>3||(e->lanes&&e->lanes!=source))return;
    if(lane>=0&&!e->lanes){e->lanes=source;e->lane=-1;}
    if(lane>=0&&e->lane>=0&&e->lane!=lane)pe_push(e,"canvas_lane_changed",lane,0,0);
    e->lane=lane;
}
static inline void pe_warning(struct print_events *e,int code,int level) {
    if(!e||!e->session[0]||(level!=1&&level!=2))return;
    pe_observe(e,PE_NATIVE,NULL,NULL,-2);
    e->warnings=1;
    pe_push(e,"native_warning",-1,code,level);
}
#endif
