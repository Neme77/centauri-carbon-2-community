/* Private HA state stays outside both the signed application and library backups. */
#ifndef CC2_HA_SETTINGS_H
#define CC2_HA_SETTINGS_H
#include "ha_wire.h"
#include "connections/json.h"
#include <arpa/inet.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef CC2_HA_DIR
#define CC2_HA_DIR "/opt/usr/cc2-home-assistant"
#endif
struct ha_options { char id[HA_ID_LEN+1],ip[16]; int enabled,tls; };
struct ha_secret { char ip[16],name[254],user[65],password[129]; unsigned short port; };
static void ha_erase(void *p,size_t n) {
    volatile unsigned char *v=p;
    while(n--)*v++=0;
}
static int ha_private_ip(const char *text) {
    struct in_addr a;
    if(!text || strlen(text)>15 || inet_pton(AF_INET,text,&a)!=1)return 0;
    unsigned ip=ntohl(a.s_addr);
    return (ip>>24)==10 || (ip>>20)==0xac1 || (ip>>16)==0xc0a8;
}
static int ha_directory(int create) {
    if(create && mkdir(CC2_HA_DIR,0700) && errno!=EEXIST)return -1;
    int fd=open(CC2_HA_DIR,O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW);
    struct stat s;
    if(fd>=0 && !fstat(fd,&s) && s.st_uid==geteuid() && (s.st_mode&07777)==0700)return fd;
    if(fd>=0)close(fd);
    return -1;
}
/* Returns 0 only for an absent file and -1 for an invalid or unreadable file. */
static int ha_read(int dir,const char *name,char *buf,size_t cap) {
    int fd=openat(dir,name,O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
    if(fd<0)return errno==ENOENT?0:-1;
    struct stat s;
    int ok=!fstat(fd,&s) && S_ISREG(s.st_mode) && s.st_uid==geteuid() && s.st_nlink==1 &&
        (s.st_mode&07777)==0600 && s.st_size>0 && s.st_size<(off_t)cap;
    ssize_t n=ok?read(fd,buf,cap):-1;
    close(fd);
    if(!ok || n!=s.st_size || memchr(buf,0,(size_t)n))return -1;
    buf[n]=0;
    return (int)n;
}
static int ha_parse_options(struct ha_options *out,const char *buf,size_t len,int persisted) {
    ng_json j;
    struct ha_options next={0};
    if(len>192 || !ng_json_parse(&j,buf,len) || !ng_bool(&j,0,"enabled",&next.enabled))return 0;
    if(persisted){
        const char *id=ng_string(&j,0,"id");
        struct ha_topics t;
        if(!id || !ha_topics_init(&t,id))return 0;
        strcpy(next.id,id);
    }
    if(next.enabled || persisted){
        if(!ng_bool(&j,0,"tls",&next.tls))return 0;
        const char *ip=ng_string(&j,0,"ip");
        if(!ip || (next.tls?*ip!=0:!ha_private_ip(ip)))return 0;
        strcpy(next.ip,ip);
    }
    if(j.v[0].count!=(persisted?4:next.enabled?3:1))return 0;
    *out=next;
    return 1;
}
static int ha_load_options(struct ha_options *o) {
    int dir=ha_directory(0);
    if(dir<0){
        struct stat st;
        return lstat(CC2_HA_DIR,&st)<0 && errno==ENOENT;
    }
    char buf[192];
    int n=ha_read(dir,"settings.json",buf,sizeof(buf));
    close(dir);
    return n==0 || (n>0 && ha_parse_options(o,buf,(size_t)n,1));
}
static int ha_save_options(struct ha_options *o) {
    if(!o->id[0]){
        unsigned char r[10];
        int fd=open("/dev/urandom",O_RDONLY|O_CLOEXEC);
        if(fd<0)return 0;
        ssize_t n=read(fd,r,sizeof(r));
        close(fd);
        if(n!=(ssize_t)sizeof(r))return 0;
        memcpy(o->id,"cc2",3);
        for(unsigned i=0;i<sizeof(r);i++)snprintf(o->id+3+2*i,3,"%02x",(unsigned)r[i]);
    }
    char text[192];
    int n=snprintf(text,sizeof(text),"{\"enabled\":%s,\"tls\":%s,\"ip\":\"%s\",\"id\":\"%s\"}\n",
                   o->enabled?"true":"false",o->tls?"true":"false",o->ip,o->id);
    if(n<=0 || (size_t)n>=sizeof(text))return 0;
    int dir=ha_directory(1);
    if(dir<0)return 0;
    char tmp[]="settings.XXXXXXXX";
    snprintf(tmp,sizeof(tmp),"settings.%08x",(unsigned)getpid());
    int fd=openat(dir,tmp,O_CREAT|O_EXCL|O_WRONLY|O_NOFOLLOW|O_CLOEXEC,0600);
    if(fd<0){close(dir);return 0;}
    int ok=write(fd,text,(size_t)n)==n && !fsync(fd);
    if(close(fd))ok=0;
    if(ok)ok=!renameat(dir,tmp,dir,"settings.json");
    if(!ok)unlinkat(dir,tmp,0);
    else (void)fsync(dir);
    close(dir);
    return ok;
}
static int ha_printable(const char *s,size_t cap) {
    if(!s || !*s || strlen(s)>=cap)return 0;
    for(;*s;s++)if((unsigned char)*s<32 || (unsigned char)*s>126)return 0;
    return 1;
}
/* Credentials, CA and expected server name are provisioned together, never via
 * HTTP. A LAN command cannot repoint credentials to an arbitrary host. */
static int ha_load_secret(struct ha_secret *out,char *ca,size_t cap) {
    int dir=ha_directory(0);
    if(dir<0)return 0;
    char buf[1024];
    int n=ha_read(dir,"broker.json",buf,sizeof(buf));
    int ca_size=ha_read(dir,"ca.pem",ca,cap);
    close(dir);
    ng_json *j=malloc(sizeof(*j));
    int ok=0;
    if(n>0 && ca_size>0 && j && ng_json_parse(j,buf,(size_t)n) && j->v[0].count==5){
        const char *ip=ng_string(j,0,"ip"),*name=ng_string(j,0,"server");
        const char *user=ng_string(j,0,"username"),*pass=ng_string(j,0,"password");
        double port;
        if(ha_private_ip(ip) && ha_printable(name,sizeof(out->name)) &&
           strspn(name,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-")==strlen(name) &&
           ha_printable(user,sizeof(out->user)) && ha_printable(pass,sizeof(out->password)) &&
           ng_number(j,0,"port",&port) && port>=1024 && port<=65535 && port==(int)port){
            strcpy(out->ip,ip);strcpy(out->name,name);strcpy(out->user,user);strcpy(out->password,pass);
            out->port=(unsigned short)port;
            ok=1;
        }
    }
    ha_erase(buf,sizeof(buf));
    if(j){ha_erase(j,sizeof(*j));free(j);}
    return ok;
}
#endif
