/* Optional CC2 Control access gate. No credential files in the release tree.
 * Only the main dispatcher and the single password job use the account.
 * There is no network-controlled option to provision keys or reset a password. */
#ifndef CC2_PANEL_ACCESS_H
#define CC2_PANEL_ACCESS_H
#include <mbedtls/pkcs5.h>
#include <mbedtls/platform_util.h>
#include <mbedtls/constant_time.h>
#include "panel_pages.h"
#ifndef CC2_ACCESS_DIR
#define CC2_ACCESS_DIR "/opt/usr/cc2-panel-access"
#endif
#ifndef CC2_TLS_PORT
#define CC2_TLS_PORT 8443
#endif
#define PA_COOKIE "__Host-cc2access="
#define PA_OFF "CC2-OFF\n"
#if defined(CC2_ACCESS_TEST) && defined(CC2_SHORT_KDF)
#define PA_ROUNDS 2500
#else
#define PA_ROUNDS 600000
#endif
enum {PA_ABSENT,PA_READY,PA_ON,PA_BROKEN};
struct pa_user { unsigned char magic[8],salt[16],hash[32]; };
struct pa_session {char id[65]; int64_t born,last;};
static struct {
    pthread_mutex_t lock;
    int mode,busy;
    unsigned failures;
    int64_t retry;
    struct pa_user user;
    struct pa_session sessions[8];
} pa={.lock=PTHREAD_MUTEX_INITIALIZER};
static int64_t pa_time(void){
    struct timespec t;
    return clock_gettime(CLOCK_MONOTONIC,&t)==0 ? t.tv_sec : -1;
}
static int pa_open_dir(void){
    int d=open(CC2_ACCESS_DIR,O_DIRECTORY|O_RDONLY|O_CLOEXEC|O_NOFOLLOW);
    if(d<0)return errno==ENOENT?-2:-1;
    struct stat s;
    if(fstat(d,&s)||s.st_uid!=geteuid()||(s.st_mode&0777)!=0700){close(d);return -1;}
    return d;
}
static int pa_read(int d,const char *name,void *data,size_t cap){
    int fd=openat(d,name,O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
    if(fd<0)return -1;
    struct stat s;
    int n=-1;
    if(!fstat(fd,&s)&&S_ISREG(s.st_mode)&&s.st_uid==geteuid()&&
       s.st_nlink==1&&(s.st_mode&0777)==0600&&s.st_size>0&&s.st_size<=(off_t)cap&&
       read(fd,data,cap)==s.st_size)n=(int)s.st_size;
    close(fd);
    return n;
}
static int pa_load(int d,struct pa_user *u){
    if(d==-2)return PA_ABSENT;
    if(d<0)return PA_BROKEN;
    int n=pa_read(d,"state",u,sizeof(*u));
    if(n==8&&!memcmp(u,PA_OFF,8))return PA_READY;
    if(n==(int)sizeof(*u)&&!memcmp(u,"CC2PASS1",8))return PA_ON;
    return PA_BROKEN;
}
/* Commit only over the state we last loaded. A lost power event cannot
 * truncate the active file. On uncertain durability lock the public listener. */
static int pa_commit(const struct pa_user *prior,int mode,const struct pa_user *next){
    int d=pa_open_dir();
    if(d<0)return 0;
    struct pa_user check={0};
    int ok=pa_load(d,&check)==mode&&
           (mode==PA_READY||!mbedtls_ct_memcmp(&check,prior,sizeof(check)));
    if(ok){
        int fd=openat(d,"state.new",O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC|O_NOFOLLOW,0600);
        ok=fd>=0;
        if(ok){
            const void *buf=next?(const void *)next:(const void *)PA_OFF;
            size_t n=next?sizeof(*next):8;
            ok=write(fd,buf,n)==(ssize_t)n&&!fsync(fd);
            if(close(fd))ok=0;
            if(ok)ok=!renameat(d,"state.new",d,"state");
            if(!ok)unlinkat(d,"state.new",0);
            else ok=!fsync(d)&&pa_load(d,&check)==(next?PA_ON:PA_READY)&&
                    (!next||!mbedtls_ct_memcmp(next,&check,sizeof(check)));
        }
    }
    mbedtls_platform_zeroize(&check,sizeof(check));
    close(d);
    return ok;
}
static int pa_random(void *dst,size_t n){
    int fd=open("/dev/urandom",O_RDONLY|O_CLOEXEC);
    if(fd<0)return 0;
    int ok=read(fd,dst,n)==(ssize_t)n;
    close(fd);
    return ok;
}
static int pa_issue(int64_t now,char token[65]){
    unsigned char rnd[32];
    if(now<0||!pa_random(rnd,sizeof(rnd)))return 0;
    int ix=0;
    for(int i=0;i<8;i++){
        if(!pa.sessions[i].id[0]){ix=i;break;}
        if(pa.sessions[i].last<pa.sessions[ix].last)ix=i;
    }
    for(int i=0;i<32;i++)snprintf(token+2*i,3,"%02x",(unsigned)rnd[i]);
    mbedtls_platform_zeroize(rnd,sizeof(rnd));
    struct pa_session *s=&pa.sessions[ix];
    memcpy(s->id,token,65);s->born=s->last=now;
    return 1;
}
static int pa_token(const char *req,char id[65]){
    char cookies[4096];
    if(http_header(req,"Cookie",cookies,sizeof(cookies))!=1)return 0;
    char *p=cookies;
    int found=0;
    while(p){
        while(*p==' '||*p=='\t')p++;
        char *end=strchr(p,';');
        if(end)*end++=0;
        if(!strncmp(p,PA_COOKIE,sizeof(PA_COOKIE)-1)){
            p+=sizeof(PA_COOKIE)-1;
            if(found||strlen(p)!=64||strspn(p,"0123456789abcdef")!=64)return 0;
            memcpy(id,p,65);found=1;
        }
        p=end;
    }
    mbedtls_platform_zeroize(cookies,sizeof(cookies));
    return found;
}
static int pa_session_id(const char *id,int64_t now){
    if(!id[0]||now<0)return -1;
    int match=-1;
    for(int i=0;i<8;i++){
        struct pa_session *s=&pa.sessions[i];
        if(!s->id[0])continue;
        if(now<s->last||now-s->last>=1800||now-s->born>=43200){
            mbedtls_platform_zeroize(s,sizeof(*s));continue;
        }
        if(!mbedtls_ct_memcmp(s->id,id,64))match=i;
    }
    return match;
}
static void pa_reply(int fd,int status,const char *msg,const char *token){
    char buf[950];
    int n=snprintf(buf,sizeof(buf),"HTTP/1.1 %d %s\r\nConnection: close\r\n"
       "Cache-Control: no-store\r\nReferrer-Policy: no-referrer\r\n"
       "X-Content-Type-Options: nosniff\r\nContent-Type: application/json\r\n"
       "%s%s%s%sContent-Length: %zu\r\n\r\n%s",status,status==200?"OK":"Denied",
       token?"Set-Cookie: " PA_COOKIE:"",token?token:"",
       token?"; Path=/; HttpOnly; Secure; SameSite=Strict":"",
       token?(*token?"\r\n":"; Max-Age=0\r\n"):"",strlen(msg),msg);
    if(n>0&&n<(int)sizeof(buf))(void)send(fd,buf,(size_t)n,MSG_NOSIGNAL);
    mbedtls_platform_zeroize(buf,sizeof(buf));
}
static int pa_kdf(const char *pw,const unsigned char *salt,unsigned char hash[32]){
    return !mbedtls_pkcs5_pbkdf2_hmac_ext(MBEDTLS_MD_SHA256,(const unsigned char *)pw,
            strlen(pw),salt,16,PA_ROUNDS,32,hash);
}
enum {PA_LOGIN,PA_SETUP,PA_CHANGE,PA_DISABLE};
struct pa_job {int fd,op;char old[257],next[257],id[65];struct pa_user user;};
static int pa_thread(void *(*fn)(void*),void *arg){
    pthread_attr_t a;
    if(pthread_attr_init(&a))return 0;
    pthread_t t;
    int ok=!pthread_attr_setdetachstate(&a,PTHREAD_CREATE_DETACHED)&&
           !pthread_attr_setstacksize(&a,192*1024)&&!pthread_create(&t,&a,fn,arg);
    pthread_attr_destroy(&a);
    return ok;
}
static void *pa_hash_job(void *arg){
    struct pa_job *j=arg;
    char token[65]={0};
    struct pa_user u={.magic={'C','C','2','P','A','S','S','1'}};
    unsigned char check[32];
    int ok=j->op==PA_SETUP||(pa_kdf(j->old,j->user.salt,check)&&
             !mbedtls_ct_memcmp(check,j->user.hash,sizeof(check)));
    int create=j->op==PA_SETUP||j->op==PA_CHANGE;
    int status=ok?200:401;
    if(ok&&create&&(!pa_random(u.salt,16)||!pa_kdf(j->next,u.salt,u.hash)))status=503;
    pthread_mutex_lock(&pa.lock);
    int64_t now=pa_time();
    if(now<0)status=503;
    if(status==200&&(j->op==PA_CHANGE||j->op==PA_DISABLE)&&pa_session_id(j->id,now)<0)status=401;
    if(status==200&&j->op!=PA_LOGIN){
        if(!pa_commit(&j->user,pa.mode,create?&u:NULL)){
            status=503;pa.mode=PA_BROKEN;
        }else{
            pa.mode=create?PA_ON:PA_READY;
            pa.user=u;
        }
        mbedtls_platform_zeroize(pa.sessions,sizeof(pa.sessions));
    }
    if(status==200){
        pa.failures=0;pa.retry=0;
        if(pa.mode==PA_ON&&!pa_issue(now,token))status=503;
    }else if(status==401&&++pa.failures>=5){
        pa.retry=now+60;pa.failures=0;
    }
    pa.busy=0;
    pthread_mutex_unlock(&pa.lock);
    pa_reply(j->fd,status,status==200?"{\"ok\":true}":"{\"ok\":false}",status==200?token:NULL);
    close(j->fd);
    mbedtls_platform_zeroize(check,sizeof(check));
    mbedtls_platform_zeroize(token,sizeof(token));
    mbedtls_platform_zeroize(&u,sizeof(u));
    mbedtls_platform_zeroize(j,sizeof(*j));free(j);
    return NULL;
}
static int pa_local(int fd,const char *method,const char *path,const char *req){
    struct sockaddr_in p,l;
    socklen_t n=sizeof(p);
    if(getpeername(fd,(struct sockaddr *)&p,&n)||n!=sizeof(p)||p.sin_family!=AF_INET||
       p.sin_addr.s_addr!=htonl(INADDR_LOOPBACK)||getsockname(fd,(struct sockaddr *)&l,&n)||
       n!=sizeof(l)||l.sin_family!=AF_INET||l.sin_addr.s_addr!=htonl(INADDR_LOOPBACK))return 0;
    char scratch[256];
    const char *names[]={"Origin","Sec-Fetch-Site","X-Forwarded-For","X-Forwarded-Host","Forwarded","X-Forwarded-Proto",NULL};
    for(int i=0;names[i];i++)if(http_header(req,names[i],scratch,sizeof(scratch)))return 0;
    /* Native pop-ups use loopback without an Origin. Keep their exact
     * actions and the SSH Assist endpoint behind all existing LAN, idle,
     * motion and restart checks. No generic loopback POST or proxy trust. */
    if(!strcmp(method,"POST")){
        if(http_header(req,"X-CC2-Request",scratch,sizeof(scratch))!=1||strcmp(scratch,"1"))return 0;
        if(!strcmp(path,"/api/plates/native"))
            return http_header(req,"X-CC2-LAN",scratch,sizeof(scratch))==1;
        return !strcmp(path,"/api/breath-display")||!strcmp(path,"/api/plates/mount")||
               !strcmp(path,"/api/plates/nozzle/select")||!strcmp(path,"/api/recovery/idle-reboot");
    }
    if(strcmp(method,"GET"))return 0;
    const char *allow[]={"/api/health","/api/printer","/api/uds","/api/plates","/api/canvas",
        "/api/rfid/lifecycle","/api/app-update/status","/api/network/manager",
        "/api/nozzle-expansion","/api/calibration-tools/status","/api/console",
        "/api/rfid/lifecycle/canvas-observation",
        "/api/rfid/lifecycle/scan-readiness","/api/rfid/lifecycle/restore-readiness",
        "/api/rfid/lifecycle/host-restore-readiness",NULL};
    for(int i=0;allow[i];i++)if(!strcmp(path,allow[i]))return 1;
    return 0;
}
static int pa_password(const char *text){
    size_t n=strlen(text);
    if(n>256)return 0;
    int count=0;
    for(size_t i=0;i<n;i++){
        unsigned char c=(unsigned char)text[i];
        if(c<32||c==127)return 0;
        if((c&0xc0)!=0x80)count++;
    }
    return count>=15;
}
/* -1 delegates to the unchanged handler. 0 closes, 1 transfers fd ownership. */
static int pa_gate(int fd,int tls,const char *req,const char *method,const char *path,
                   const char *body,size_t n,const mqtt_client *mqtt){
    int get=!strcmp(method,"GET"),post=!strcmp(method,"POST");
    int page=get&&!strcmp(path,"/access");
    /* LAN code confirmation predates panel passwords. Keep it behind the
     * normal session gate and the dispatcher's LAN and browser checks. */
    int api=!strncmp(path,"/api/access/",12)&&strcmp(path,"/api/access/verify")!=0;
    char id[65]={0};
    if(tls&&!pa_token(req,id))id[0]=0;
    pthread_mutex_lock(&pa.lock);
    int mode=pa.mode,slot=mode==PA_ON?pa_session_id(id,pa_time()):-1;
    if(slot>=0)pa.sessions[slot].last=pa_time();
    int logout=tls&&slot>=0&&post&&!strcmp(path,"/api/access/logout");
    if(logout)mbedtls_platform_zeroize(&pa.sessions[slot],sizeof(pa.sessions[slot]));
    pthread_mutex_unlock(&pa.lock);
    if(logout){pa_reply(fd,200,"{\"ok\":true}","");return 0;}
    if(!tls&&(mode==PA_ON||mode==PA_BROKEN)&&pa_local(fd,method,path,req))return -1;
    if(mode==PA_BROKEN){pa_reply(fd,503,"{\"error\":\"access_locked\"}",NULL);return 0;}
    if(!tls){
        if(page||((mode==PA_ON)&&get&&(!strcmp(path,"/")||!strcmp(path,"/index.html")))){
            pa_page(fd,0);return 0;
        }
        if(api||mode==PA_ON){pa_reply(fd,403,"{\"error\":\"https_required\"}",NULL);return 0;}
        return -1;
    }
    if(page||(mode==PA_ON&&slot<0&&get&&(!strcmp(path,"/")||!strcmp(path,"/index.html")))){
        pa_page(fd,mode==PA_READY?1:slot<0?2:3);return 0;
    }
    if(!api){
        if(mode==PA_READY||slot>=0)return -1;
        pa_reply(fd,401,"{\"error\":\"login_required\"}",NULL);return 0;
    }
    int op=-1;
    if(mode==PA_READY&&!strcmp(path,"/api/access/enable"))op=PA_SETUP;
    if(mode==PA_ON&&!strcmp(path,"/api/access/login"))op=PA_LOGIN;
    if(slot>=0&&!strcmp(path,"/api/access/change"))op=PA_CHANGE;
    if(slot>=0&&!strcmp(path,"/api/access/disable"))op=PA_DISABLE;
    char len[24],expected[24],origin[300];
    snprintf(expected,sizeof(expected),"%zu",n);
    if(!post||op<0||n>513||!n||memchr(body,0,n)||
       http_header(req,"Content-Length",len,sizeof(len))!=1||strcmp(len,expected)||
       http_header(req,"Origin",origin,sizeof(origin))!=1){
        pa_reply(fd,400,"{\"error\":\"request\"}",NULL);return 0;
    }
    if(op!=PA_LOGIN&&!app_update_authorized(req,mqtt)){
        pa_reply(fd,403,"{\"error\":\"lan_confirmation\"}",NULL);return 0;
    }
    const char *sep=memchr(body,'\n',n);
    size_t old=sep?(size_t)(sep-body):n;
    if(old>256||(sep&&n-old-1>256)||((op==PA_SETUP||op==PA_CHANGE)!=!!sep)||
       ((op==PA_SETUP)!=(old==0))){
        pa_reply(fd,400,"{\"error\":\"format\"}",NULL);return 0;
    }
    struct pa_job *j=calloc(1,sizeof(*j));
    if(!j){pa_reply(fd,503,"{}",NULL);return 0;}
    j->fd=fd;j->op=op;
    memcpy(j->id,id,65);memcpy(j->old,body,old);
    if(sep)memcpy(j->next,sep+1,n-old-1);
    int status=0;
    if(sep&&(!pa_password(j->next)||!strcmp(j->next,j->old)))status=400;
    pthread_mutex_lock(&pa.lock);
    if(mode!=pa.mode||pa.busy||pa_time()<pa.retry)status=429;
    if(!status){
        pa.busy=1;j->user=pa.user;
        if(!pa_thread(pa_hash_job,j)){pa.busy=0;status=503;}
    }
    pthread_mutex_unlock(&pa.lock);
    if(!status)return 1;
    mbedtls_platform_zeroize(j,sizeof(*j));free(j);
    pa_reply(fd,status,"{\"ok\":false}",NULL);return 0;
}
#endif
