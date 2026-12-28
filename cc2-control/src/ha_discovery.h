/* Dedicated HA telemetry. The dispatch thread alone owns settings and samples
 * the native state. The broker thread never sees an mqtt_client or a LAN code. */
#ifndef CC2_HA_DISCOVERY_H
#define CC2_HA_DISCOVERY_H
#include "ha_transport.h"
#include "ha_session.h"
#include <pthread.h>

struct ha_worker {
    pthread_t thread;
    pthread_mutex_t lock;
    struct ha_options cfg;
    int large;
    atomic_int stop,done,result;
    long long next;
    struct ha_sample sample;
};
static struct ha_worker *ha_active;
static struct ha_options ha_choice={.tls=1};
static enum ha_result ha_issue;

static int ha_process(struct ha_worker *w,struct ha_session *s,struct ha_io *io) {
    long long next=0,ping=ha_ms()+20000,pending=0,refresh=0,birth_after=0;
    int announce=1,available=-1;
    char previous[sizeof(w->sample.json)]="";
    unsigned burst=0;
    long long interval=ha_ms();
    while(!atomic_load(&w->stop)){
        long long now=ha_ms();
        if(pending && now>=pending)return 0;
        if(now>=ping){
            static const unsigned char check[]={0xc0,0};
            if(!ha_send(io,check,sizeof(check),now+2000))return 0;
            ping=now+20000;pending=now+10000;
        }
        if(now>=next || (announce && now>=birth_after)){
            struct ha_sample snapshot;
            pthread_mutex_lock(&w->lock);
            snapshot=w->sample;
            pthread_mutex_unlock(&w->lock);
            int discover=announce && now>=birth_after;
            int change=available!=snapshot.online;
            if(discover || change || now>=refresh || strcmp(previous,snapshot.json)){
                if(!ha_publish_state(s,io,&snapshot,discover,change))return 0;
                if(discover){announce=0;birth_after=now+5000;}
                memcpy(previous,snapshot.json,sizeof(previous));
                available=snapshot.online;
                refresh=now+30000;
                atomic_store(&w->result,available?HA_CONNECTED:HA_NO_DATA);
            }
            next=now+5000;
        }
        enum ha_input e=ha_receive(io,now+500);
        if(atomic_load(&w->stop))break;
        if(e==HA_MORE)continue;
        if(now-interval>=1000){interval=now;burst=0;}
        if(++burst>16)return 0;
        if(e==HA_ONLINE)announce=1;
        else if(e==HA_PONG && pending)pending=0;
        else if(e!=HA_IGNORE)return 0;
    }
    io->stop=NULL;
    ha_goodbye(s,io,atomic_load(&w->stop)==1);
    return 1;
}
static enum ha_result ha_dial(struct ha_worker *w,struct ha_io *io,struct ha_session *s) {
    struct ha_secret secret={0};
    enum ha_result result=HA_RETRY;
    if(w->cfg.tls){
        if(!clock_sync_clock_valid())return HA_CLOCK;
        char *ca=malloc(8193);
        if(!ca)return HA_RESOURCE;
        if(!ha_load_secret(&secret,ca,8193))result=HA_PROFILE;
        else if(ha_open(io,secret.ip,secret.port)){
            if(!ha_handshake(io,secret.name,ca))result=HA_TLS_ERROR;
            else result=ha_login(s,io,w->cfg.id,secret.user,secret.password);
        }
        free(ca);
        ha_erase(&secret,sizeof(secret));
    }else if(ha_open(io,w->cfg.ip,1883)){
        result=ha_login(s,io,w->cfg.id,"","");
    }
    return result;
}
static void *ha_run(void *data) {
    struct ha_worker *w=data;
    struct ha_session s={0};
    if(!ha_topics_init(&s.topics,w->cfg.id) ||
       !ha_config_json(s.config,sizeof(s.config),&s.topics,w->cfg.id,w->large)){
        atomic_store(&w->result,HA_STORAGE);
        atomic_store(&w->done,1);
        return NULL;
    }
    unsigned delay=5;
    while(!atomic_load(&w->stop)){
        struct ha_io io={.net={.fd=-1},.stop=&w->stop};
        atomic_store(&w->result,HA_CONNECTING);
        enum ha_result result=ha_dial(w,&io,&s);
        if(result==HA_CONNECTED){
            long long start=ha_ms();
            (void)ha_process(w,&s,&io);
            if(ha_ms()-start>=60000)delay=5;
            result=HA_RETRY;
        }
        ha_io_close(&io);
        if(atomic_load(&w->stop))break;
        atomic_store(&w->result,result);
        unsigned wait=result==HA_CLOCK?5:delay;
        for(unsigned i=0;i<wait*5 && !atomic_load(&w->stop);i++)poll(NULL,0,200);
        if(result!=HA_CLOCK)delay=delay>=60?120:delay*2;
    }
    ha_erase(&s,sizeof(s));
    atomic_store(&w->done,1);
    return NULL;
}
static void ha_collect(void) {
    struct ha_worker *w=ha_active;
    if(!w || !atomic_load(&w->done))return;
    pthread_join(w->thread,NULL);
    if(ha_choice.enabled)ha_issue=atomic_load(&w->result);
    pthread_mutex_destroy(&w->lock);
    ha_erase(w,sizeof(*w));
    free(w);
    ha_active=NULL;
}
static void ha_start(const char *model) {
    if(!ha_choice.enabled || ha_active)return;
    if(strcmp(model,"cc2") && strcmp(model,"cc2l")){ha_issue=HA_MODEL;return;}
    ha_issue=HA_RESOURCE;
    struct ha_worker *w=calloc(1,sizeof(*w));
    if(!w)return;
    pthread_attr_t attr;
    if(pthread_attr_init(&attr)){free(w);return;}
    w->cfg=ha_choice;
    w->large=!strcmp(model,"cc2l");
    atomic_init(&w->stop,0);atomic_init(&w->done,0);atomic_init(&w->result,HA_CONNECTING);
    if(!pthread_mutex_init(&w->lock,NULL)){
        if(!pthread_attr_setstacksize(&attr,128*1024) && !pthread_create(&w->thread,&attr,ha_run,w)){
            ha_active=w;
            ha_issue=HA_OFF;
        }else pthread_mutex_destroy(&w->lock);
    }
    pthread_attr_destroy(&attr);
    if(!ha_active)free(w);
}
static void ha_boot(void) {
    if(!ha_load_options(&ha_choice)){ha_issue=HA_STORAGE;return;}
    if(ha_choice.enabled)ha_start(app_panel_model_at(app_update_verifier,0));
}
static void ha_stop(void) {
    if(!ha_active)return;
    int expected=0;
    atomic_compare_exchange_strong(&ha_active->stop,&expected,2);
    /* Worker is interrupted at the next bounded wait. Normal process exit
     * also closes its descriptor, letting the broker publish the Will. */
    for(int i=0;i<40 && ha_active;i++){
        ha_collect();
        if(ha_active)poll(NULL,0,20);
    }
}
static void ha_tick(const mqtt_client *m,long long now) {
    if(!ha_active)return;
    ha_collect();
    struct ha_worker *w=ha_active;
    if(!w || now<w->next || atomic_load(&w->stop))return;
    w->next=now+1000;
    struct ha_sample sample={0};
    time_t ts=time(NULL);
    if(m->connected && m->registered && m->snapshot_len && m->have_machine_status &&
       mqtt_recent(m->last_message,ts)){
        int status=mqtt_effective_status(m);
        const char *label=machine_status_name(status);
        if(status==2 && !strcmp(m->print_state,"paused"))label="Paused";
        char progress[16]="null",nozzle[24],bed[24];
        int value=uds_job_progress(&telemetry,m->filename,m->progress);
        if(m->have_progress && value>=0 && value<=100)snprintf(progress,sizeof(progress),"%d",value);
        json_number(nozzle,sizeof(nozzle),m->have_extruder_temp && isfinite(m->extruder_temp) &&
                    m->extruder_temp>=-100 && m->extruder_temp<=1000,m->extruder_temp);
        json_number(bed,sizeof(bed),m->have_bed_temp && isfinite(m->bed_temp) &&
                    m->bed_temp>=-100 && m->bed_temp<=1000,m->bed_temp);
        int n=snprintf(sample.json,sizeof(sample.json),
            "{\"status\":\"%s\",\"progress\":%s,\"nozzle\":%s,\"bed\":%s}",label,progress,nozzle,bed);
        sample.online=n>0 && (size_t)n<sizeof(sample.json);
    }
    if(!pthread_mutex_trylock(&w->lock)){
        w->sample=sample;
        pthread_mutex_unlock(&w->lock);
    }
}
static void ha_status_response(int fd) {
    static const char *const names[]={"off","connecting","online","waiting","retry","credentials","tls",
                                      "profile","clock","stopping","storage","model","resource"};
    ha_collect();
    int status=ha_active?(atomic_load(&ha_active->stop)?HA_STOPPING:atomic_load(&ha_active->result)):(int)ha_issue;
    char reply[192];
    int n=snprintf(reply,sizeof(reply),
        "{\"enabled\":%s,\"tls\":%s,\"ip\":\"%s\",\"status\":\"%s\"}\n",
        ha_choice.enabled?"true":"false",ha_choice.tls?"true":"false",ha_choice.ip,names[status]);
    respond(fd,200,"OK","application/json",reply,(size_t)n);
}
static void ha_put_response(int fd,const char *request,const char *body,size_t len,const mqtt_client *m) {
    if(!app_update_authorized(request,m)){
        app_update_fail(fd,401,"LAN code confirmation required or temporarily locked");return;
    }
    ha_collect();
    struct ha_options next;
    if(!ha_parse_options(&next,body,len,0)){
        app_update_fail(fd,400,"Check the MQTT mode and private IPv4 address");return;
    }
    if(ha_issue==HA_STORAGE || (next.enabled && (ha_choice.enabled || ha_active))){
        app_update_fail(fd,409,"Check the saved MQTT profile or disable the previous connection first");return;
    }
    const char *model="";
    if(next.enabled){
        model=app_panel_model_at(app_update_verifier,0);
        if(strcmp(model,"cc2") && strcmp(model,"cc2l")){
            app_update_fail(fd,409,"Unrecognized CC2 Control model");return;
        }
        strcpy(next.id,ha_choice.id);
        if(next.tls){
            struct ha_secret secret={0};
            char ca[8193];
            int ready=ha_load_secret(&secret,ca,sizeof(ca));
            ha_erase(&secret,sizeof(secret));
            if(!ready){app_update_fail(fd,409,"Missing or invalid private MQTT TLS profile (broker.json and ca.pem)");return;}
        }
    }else{
        if(!ha_choice.enabled){ha_status_response(fd);return;}
        next=ha_choice;
        next.enabled=0;
    }
    if(!ha_save_options(&next)){app_update_fail(fd,503,"Unable to save MQTT settings");return;}
    ha_choice=next;ha_issue=HA_OFF;
    if(next.enabled)ha_start(model);
    else if(ha_active)atomic_store(&ha_active->stop,1);
    ha_status_response(fd);
}
#endif
