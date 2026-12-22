/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "breath_transport.h"

static const char breath_path[]="/opt/usr/cc2-display-breath.v1";
static atomic_int breath_busy;
static struct {
    breath_config config;
    breath_state before, result;
    long long expires;
    char ticket[17];
    int change, ok;
} breath_job;

static int breath_supported(void){
    int i=popup_pair_index();
    return i>=1 && i<=4; /* Both completion pairs and both earlier chamber pairs. */
}
static int breath_load(breath_config *conf){
    memset(conf,0,sizeof(*conf));
    int fd=open(breath_path,O_RDONLY|O_NONBLOCK|O_NOFOLLOW|O_CLOEXEC);
    if(fd<0)return errno==ENOENT;
    char buf[84];
    struct stat st;
    int valid=!fstat(fd,&st) && S_ISREG(st.st_mode) && !(st.st_mode&077) &&
        st.st_uid==geteuid() && st.st_nlink==1 && st.st_size>0 && st.st_size<(off_t)sizeof(buf);
    ssize_t n=valid?read(fd,buf,sizeof(buf)):-1;
    close(fd);
    return n>0 && n==st.st_size && breath_decode(buf,(size_t)n,conf);
}
static int breath_save(const char *data,size_t n){
    char path[128];
    snprintf(path,sizeof(path),"%s.XXXXXX",breath_path);
    int fd=mkstemp(path);
    if(fd<0)return 0;
    int ok=!fchmod(fd,0600) && write(fd,data,n)==(ssize_t)n && !fsync(fd);
    if(close(fd))ok=0;
    if(!ok||rename(path,breath_path)){unlink(path);return 0;}
    memset(&breath_job,0,sizeof(breath_job));
    return 1;
}
static void breath_label(const breath_config *conf,char out[20]){
    if(conf->type)snprintf(out,20,"%c@%s",conf->type,conf->ip);
    else strcpy(out,"off");
}
/* Only the binding label is public. */
static int breath_configure(const char *s,size_t n){
    breath_config current,next;
    char expected[20];
    if(atomic_load(&breath_busy)||!breath_load(&current))return 0;
    breath_label(&current,expected);
    size_t k=strlen(expected);
    if(n<=k+1||memcmp(s,expected,k)||s[k]!=':'||!breath_decode(s+k+1,n-k-1,&next))return 0;
    if(next.type && (current.type||!breath_supported()||popup_read()!=1))return 0;
    return breath_save(s+k+1,n-k-1);
}
static void breath_binding_response(int fd){
    breath_config cfg;
    char name[20]="invalid",buf[128];
    if(breath_load(&cfg))breath_label(&cfg,name);
    int n=snprintf(buf,sizeof(buf),"{\"breath_supported\":%s,\"breath_display\":\"%s\"}\n",
        breath_supported()?"true":"false",name);
    respond(fd,200,"OK","application/json",buf,(size_t)n);
}
static void breath_binding_put(int fd,const char *request,const char *s,size_t n,
                               mqtt_client *mqtt,console_state *console){
    if(!app_update_authorized(request,mqtt)){
        app_update_fail(fd,401,"LAN code confirmation required or temporarily locked");return;
    }
    if(app_update_active()||!app_update_ready(mqtt,console)||!breath_configure(s,n)){
        app_update_fail(fd,409,"Cannot change touchscreen binding");return;
    }
    breath_binding_response(fd);
}
static void *breath_run(void *unused){
    (void)unused;
    breath_io io={.fd=-1,.until=monotonic_ms()+4000};
    breath_job.ok=breath_exchange(&io,&breath_job.config,breath_job.change,&breath_job.before,&breath_job.result);
    breath_disconnect(&io);
    breath_job.expires=monotonic_ms()+25000;
    atomic_store(&breath_busy,0);
    return NULL;
}
static int breath_start(const breath_config *cfg,int change,char ticket[17]){
    unsigned char r[8];
    if(!breath_random(r,sizeof(r)))return 0;
    for(int i=0;i<8;i++)snprintf(ticket+2*i,3,"%02x",(unsigned)r[i]);
    breath_job.before=breath_job.result;
    breath_job.config=*cfg;
    breath_job.change=change;
    breath_job.ok=0;
    memcpy(breath_job.ticket,ticket,17);
    pthread_t thread;
    pthread_attr_t attr;
    if(pthread_attr_init(&attr))return 0;
    atomic_store(&breath_busy,1);
    int ok=!pthread_attr_setstacksize(&attr,128*1024) &&
        !pthread_attr_setdetachstate(&attr,PTHREAD_CREATE_DETACHED) &&
        !pthread_create(&thread,&attr,breath_run,NULL);
    pthread_attr_destroy(&attr);
    if(!ok)atomic_store(&breath_busy,0);
    return ok;
}
static void breath_display_response(int fd,const char *body,size_t n){
    struct sockaddr_in peer;
    socklen_t len=sizeof(peer);
    if(getpeername(fd,(struct sockaddr*)&peer,&len) || len!=sizeof(peer) ||
       peer.sin_family!=AF_INET || peer.sin_addr.s_addr!=htonl(INADDR_LOOPBACK)){
        app_update_fail(fd,403,"Local display only");return;
    }
    breath_config cfg;
    if(!breath_supported()||popup_read()!=1||!breath_load(&cfg)||!cfg.type){
        respond(fd,404,"Not Found","text/plain","off",3);return;
    }
    int poll_job=n==21&&!memcmp(body,"poll:",5);
    int start=n==4&&!memcmp(body,"read",4);
    if(atomic_load(&breath_busy)){
        if(poll_job)respond(fd,202,"Accepted","text/plain","wait",4);
        else app_update_fail(fd,409,"Device busy");
        return;
    }
    int change=-1;
    if(!start){
        if(!breath_job.ok || monotonic_ms()>=breath_job.expires ||
           memcmp(&cfg,&breath_job.config,sizeof(cfg)) ||
           (!poll_job && (n!=23 || memcmp(body,"set:",4) || body[20]!=':' ||
             !isdigit((unsigned char)body[21]) || !isdigit((unsigned char)body[22]))) ||
           memcmp(body+(poll_job?5:4),breath_job.ticket,16)){
            app_update_fail(fd,409,"No fresh device reading");return;
        }
        const breath_state *s=&breath_job.result;
        if(poll_job){
            char reply[64];
            int bytes=snprintf(reply,sizeof(reply),"%c:%03d:%03d:%02d:%d:%d",cfg.type,s->current,
                s->target,s->max,s->on,s->editable);
            respond(fd,200,"OK","text/plain",reply,(size_t)bytes);return;
        }
        change=10*(body[21]-'0')+body[22]-'0';
        if(!breath_change_ok(s,s,change)){
            app_update_fail(fd,409,"Auto mode unavailable");return;
        }
    }
    char ticket[17];
    if(!breath_start(&cfg,change,ticket)){app_update_fail(fd,503,"Device offline");return;}
    respond(fd,202,"Accepted","text/plain",ticket,16);
}
