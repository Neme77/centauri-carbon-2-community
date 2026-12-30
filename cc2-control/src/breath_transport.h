/* SPDX-License-Identifier: GPL-3.0-or-later
 * One bounded worker per explicit gesture. No redirects, proxy, DNS, shell,
 * background polling, token logging, lease refresh or automatic retries. */
#include "breath_state.h"
#ifndef BREATH_FAKE_IO
#include <ifaddrs.h>
#include "panda.h"

typedef struct {
    int fd;
    long long until;
    size_t i,n;
    unsigned char buf[1024];
} breath_io;

static int breath_random(unsigned char *dst,size_t n){
    int fd=open("/dev/urandom",O_RDONLY|O_CLOEXEC);
    if(fd<0)return 0;
    int ok=read(fd,dst,n)==(ssize_t)n;
    close(fd);
    return ok;
}
static int breath_wait(breath_io *b,short events){
    struct pollfd p={.fd=b->fd,.events=events};
    long long left=b->until-monotonic_ms();
    return left>0 && left<=5000 && poll(&p,1,(int)left)>0 && (p.revents&events);
}
static int breath_connect(breath_io *b,const char *ip){
    struct sockaddr_in a={0};
    a.sin_family=AF_INET;
    a.sin_port=htons(80);
    struct ifaddrs *list=NULL;
    if(!breath_ip(ip)||inet_pton(AF_INET,ip,&a.sin_addr)!=1||getifaddrs(&list))return 0;
    int local=0;
    for(struct ifaddrs *it=list;it;it=it->ifa_next)
        if(it->ifa_addr && it->ifa_addr->sa_family==AF_INET &&
           ((struct sockaddr_in*)it->ifa_addr)->sin_addr.s_addr==a.sin_addr.s_addr)local=1;
    freeifaddrs(list);
    if(local)return 0;
    b->i=b->n=0;
    b->fd=socket(AF_INET,SOCK_NONBLOCK|SOCK_STREAM|SOCK_CLOEXEC,0);
    if(b->fd<0)return 0;
    if(!connect(b->fd,(struct sockaddr*)&a,sizeof(a)))return 1;
    int err;
    socklen_t len=sizeof(err);
    return errno==EINPROGRESS && breath_wait(b,POLLOUT) &&
        !getsockopt(b->fd,SOL_SOCKET,SO_ERROR,&err,&len) && !err;
}
static int breath_send(breath_io *b,const void *src,size_t len){
    const unsigned char *p=src;
    while(len){
        if(!breath_wait(b,POLLOUT))return 0;
        ssize_t n=send(b->fd,p,len,MSG_NOSIGNAL);
        if(n<=0)return 0;
        p+=n;len-=(size_t)n;
    }
    return 1;
}
static int breath_bytes(breath_io *b,void *dst,size_t n){
    unsigned char *p=dst;
    while(n){
        if(b->i==b->n){
            if(!breath_wait(b,POLLIN))return 0;
            ssize_t r=recv(b->fd,b->buf,sizeof(b->buf),0);
            if(r<=0)return 0;
            b->i=0;b->n=(size_t)r;
        }
        size_t k=n<b->n-b->i?n:b->n-b->i;
        memcpy(p,b->buf+b->i,k);
        p+=k;b->i+=k;n-=k;
    }
    return 1;
}
static void breath_disconnect(breath_io *io){
    if(io->fd>=0)close(io->fd);
    io->fd=-1;
}
#endif
static int breath_line(breath_io *b,char *s,size_t cap){
    for(size_t n=0;n+1<cap;n++){
        if(!breath_bytes(b,s+n,1)||!s[n])return 0;
        if(s[n]=='\n'){
            if(!n||s[n-1]!='\r')return 0;
            s[n-1]=0;return 1;
        }
    }
    return 0;
}
static int breath_headers(breath_io *b,const char *accept,size_t *size){
    char line[512];
    int key=0,upgrade=0,connection=0;
    if(!breath_line(b,line,sizeof(line)) || strlen(line)<13 ||
       (strncmp(line,"HTTP/1.1 ",9)&&strncmp(line,"HTTP/1.0 ",9)) ||
       strncmp(line+9,accept?"101 ":"200 ",4))return 0;
    for(int i=0;i<32;i++){
        if(!breath_line(b,line,sizeof(line)))return 0;
        if(!*line)return accept?key&&upgrade&&connection:*size>0;
        char *p=strchr(line,':');
        if(!p)return 0;
        *p++=0;
        while(*p==' '||*p=='\t')p++;
        if(!strcasecmp(line,"Transfer-Encoding"))return 0;
        if(!strcasecmp(line,"Content-Length")){
            char *end;
            unsigned long v=strtoul(p,&end,10);
            if(*size||*end||v>16384)return 0;
            *size=(size_t)v;
        }
        if(!strcasecmp(line,"Sec-WebSocket-Accept")&&accept)key=!strcmp(p,accept);
        if(!strcasecmp(line,"Upgrade"))upgrade=!strcasecmp(p,"websocket");
        if(!strcasecmp(line,"Connection"))connection=!strcasecmp(p,"upgrade");
    }
    return 0;
}
static int breath_dragon(breath_io *io,const breath_config *cfg,const char *body,char *json){
    if(!breath_connect(io,cfg->ip))return 0;
    char req[1024];
    int n=snprintf(req,sizeof(req),"%s /api/v2/%s HTTP/1.1\r\nHost: %s\r\nConnection: close\r\n"
        "Content-Type: application/json\r\nContent-Length: %u\r\n%s%s%s\r\n%s",
        body?"POST":"GET",body?"command":"state",cfg->ip,body?(unsigned)strlen(body):0,
        body?"X-DragonBreath-Auth: ":"",body?(*cfg->token?cfg->token:"cc2-display"):"",body?"\r\n":"",body?body:"");
    size_t bytes=0;
    if(n<=0 || (size_t)n>=sizeof(req) || !breath_send(io,req,(size_t)n) ||
       !breath_headers(io,NULL,&bytes) || !breath_bytes(io,json,bytes) || memchr(json,0,bytes))return 0;
    json[bytes]=0;
    return 1;
}
static int breath_panda(breath_io *io,const breath_config *cfg,char *json){
    unsigned char nonce[16],h[2];
    char key[25],accept[29],req[384];
    if(!breath_connect(io,cfg->ip)||!breath_random(nonce,sizeof(nonce)))return 0;
    panda_ws_keys(nonce,key,accept);
    int n=snprintf(req,sizeof(req),"GET /ws HTTP/1.1\r\nHost: %s\r\nUpgrade: websocket\r\n"
        "Connection: Upgrade\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Key: %s\r\n\r\n",cfg->ip,key);
    size_t bytes=0;
    if(n<=0 || (size_t)n>=sizeof(req) || !breath_send(io,req,(size_t)n) ||
       !breath_headers(io,accept,&bytes) || !breath_bytes(io,h,2) || h[0]!=0x81 || h[1]>126)return 0;
    bytes=h[1];
    if(bytes==126){
        if(!breath_bytes(io,h,2))return 0;
        bytes=(size_t)h[0]*256+h[1];
    }
    if(!bytes||bytes>16384||!breath_bytes(io,json,bytes)||memchr(json,0,bytes))return 0;
    json[bytes]=0;
    return 1;
}
static int breath_panda_write(breath_io *io,int target){
    unsigned char frame[132]={0x81};
    int n=target?snprintf((char*)frame+6,126,"{\"settings\":{\"work_on\":true,\"set_temp\":%d}}",target):
        snprintf((char*)frame+6,126,"{\"settings\":{\"work_on\":false}}");
    if(n<=0||n>125||!breath_random(frame+2,4))return 0;
    frame[1]=(unsigned char)(128+n);
    for(int i=0;i<n;i++)frame[6+i]^=frame[2+i%4];
    return breath_send(io,frame,(size_t)n+6);
}
static int breath_exchange(breath_io *io,const breath_config *cfg,int change,const breath_state *before,breath_state *out){
    char buf[16385];
    breath_json root={NULL,NULL};
    int panda=cfg->type=='P';
    if(!(panda?breath_panda(io,cfg,buf):breath_dragon(io,cfg,NULL,buf)) ||
       !breath_document(buf,&root)||!breath_state_read(root,cfg->type,out)){breath_json_free(&root);return 0;}
    breath_json_free(&root);
    if(change<0)return 1;
    if(!breath_change_ok(before,out,change))return 0;
    if(panda){
        if(!breath_panda_write(io,change))return 0;
        breath_disconnect(io);
        /* Some firmwares never echo the new settings. Only a fresh connection counts. */
        if(!breath_panda(io,cfg,buf)||!breath_document(buf,&root)){breath_json_free(&root);return 0;}
    }else{
        unsigned char r[8];
        if(!breath_random(r,sizeof(r)))return 0;
        char id[17],body[384],command[112],ack[32];
        for(int i=0;i<8;i++)snprintf(id+2*i,3,"%02x",(unsigned)r[i]);
        if(change)snprintf(command,sizeof(command),"{\"name\":\"auto\",\"target_c\":%d,\"bed_threshold_c\":%d}",change,out->threshold);
        else strcpy(command,"{\"name\":\"off\"}");
        snprintf(body,sizeof(body),"{\"api_version\":2,\"request_id\":\"%s\",\"expected_revision\":%u,"
            "\"actor\":{\"kind\":\"web\",\"id\":\"cc2-display\"},\"command\":%s}",id,out->revision,command);
        breath_disconnect(io);
        if(!breath_dragon(io,cfg,body,buf)||!breath_document(buf,&root)||!breath_word(root,"ok","true") ||
           !breath_id(root,"request_id",ack,sizeof(ack))||strcmp(id,ack)){breath_json_free(&root);return 0;}
        root.val=breath_sub(root,"state").val;
    }
    int ok=breath_state_read(root,cfg->type,out) && out->editable && out->on==!!change &&
        (!change||out->target==change) && !strcmp(out->device,before->device) &&
        !strcmp(out->boot,before->boot) && out->threshold==before->threshold;
    breath_json_free(&root);
    return ok;
}
