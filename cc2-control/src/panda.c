#include "panda.h"
#include "cc2_json.h"

#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

#define PANDA_REQUEST_MAX 8192
#define PANDA_BODY_MAX 8192
/* The slicer writes filament_type and "filament used [mm]" in the last few
 * hundred lines; 256 KiB covers them with room to spare. */
#define PANDA_METADATA_TAIL 262144
#define PANDA_FILENAME_MAX 256
#define PANDA_FILAMENTS_MAX 16

typedef struct { panda_server *server; int fd; } panda_client;

static uint32_t rol32(uint32_t value, unsigned int count) {
    return (value << count) | (value >> (32U - count));
}

static void sha1(const unsigned char *data, size_t len, unsigned char out[20]) {
    uint64_t bits = (uint64_t)len * 8U;
    size_t padded = ((len + 9U + 63U) / 64U) * 64U;
    unsigned char *message = calloc(1, padded);
    uint32_t h0=0x67452301U,h1=0xefcdab89U,h2=0x98badcfeU,h3=0x10325476U,h4=0xc3d2e1f0U;
    if (!message) { memset(out,0,20); return; }
    memcpy(message,data,len); message[len]=0x80;
    for (int i=0;i<8;i++) message[padded-1U-(size_t)i]=(unsigned char)(bits>>(i*8));
    for (size_t off=0;off<padded;off+=64) {
        uint32_t w[80];
        for(int i=0;i<16;i++) w[i]=((uint32_t)message[off+i*4]<<24)|((uint32_t)message[off+i*4+1]<<16)|((uint32_t)message[off+i*4+2]<<8)|message[off+i*4+3];
        for(int i=16;i<80;i++) w[i]=rol32(w[i-3]^w[i-8]^w[i-14]^w[i-16],1);
        uint32_t a=h0,b=h1,c=h2,d=h3,e=h4;
        for(int i=0;i<80;i++) {
            uint32_t f,k;
            if(i<20){f=(b&c)|((~b)&d);k=0x5a827999U;}
            else if(i<40){f=b^c^d;k=0x6ed9eba1U;}
            else if(i<60){f=(b&c)|(b&d)|(c&d);k=0x8f1bbcdcU;}
            else {f=b^c^d;k=0xca62c1d6U;}
            uint32_t t=rol32(a,5)+f+e+k+w[i]; e=d;d=c;c=rol32(b,30);b=a;a=t;
        }
        h0+=a;h1+=b;h2+=c;h3+=d;h4+=e;
    }
    free(message);
    uint32_t h[5]={h0,h1,h2,h3,h4};
    for(int i=0;i<5;i++){out[i*4]=(unsigned char)(h[i]>>24);out[i*4+1]=(unsigned char)(h[i]>>16);out[i*4+2]=(unsigned char)(h[i]>>8);out[i*4+3]=(unsigned char)h[i];}
}

static void base64(const unsigned char *src, size_t len, char *dst, size_t cap) {
    static const char table[]="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t o=0;
    for(size_t i=0;i<len;i+=3){uint32_t v=(uint32_t)src[i]<<16;if(i+1<len)v|=(uint32_t)src[i+1]<<8;if(i+2<len)v|=src[i+2];if(o+4>=cap)break;dst[o++]=table[(v>>18)&63];dst[o++]=table[(v>>12)&63];dst[o++]=i+1<len?table[(v>>6)&63]:'=';dst[o++]=i+2<len?table[v&63]:'=';}
    dst[o]='\0';
}

void panda_ws_keys(const unsigned char nonce[16],char key[25],char accept[29]){
    unsigned char digest[20];
    char joined[61];
    base64(nonce,16,key,25);
    snprintf(joined,sizeof(joined),"%s258EAFA5-E914-47DA-95CA-C5AB0DC85B11",key);
    sha1((const unsigned char *)joined,60,digest);
    base64(digest,sizeof(digest),accept,29);
}

static int send_all(int fd,const void *data,size_t len){const unsigned char *p=data;while(len){ssize_t n=send(fd,p,len,0);if(n<=0)return -1;p+=n;len-=(size_t)n;}return 0;}

static int local_printer_json(int port,char *body,size_t cap){
    int fd=socket(AF_INET,SOCK_STREAM,0); if(fd<0)return -1;
    struct sockaddr_in a;memset(&a,0,sizeof(a));a.sin_family=AF_INET;a.sin_port=htons((unsigned short)port);a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    struct timeval tv={2,0};setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&tv,sizeof(tv));setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&tv,sizeof(tv));
    if(connect(fd,(struct sockaddr*)&a,sizeof(a))<0){close(fd);return -1;}
    const char req[]="GET /api/printer HTTP/1.0\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n";
    if(send_all(fd,req,sizeof(req)-1)<0){close(fd);return -1;}
    size_t used=0;while(used+1<cap){ssize_t n=recv(fd,body+used,cap-used-1,0);if(n<=0)break;used+=(size_t)n;}close(fd);body[used]='\0';
    char *start=strstr(body,"\r\n\r\n");if(!start)return -1;start+=4;memmove(body,start,strlen(start)+1);return 0;
}

static void json_num_str(yyjson_val *v,const char *fallback,char *out,size_t cap){
    if(yyjson_is_sint(v))snprintf(out,cap,"%lld",(long long)yyjson_get_sint(v));
    else if(yyjson_is_uint(v))snprintf(out,cap,"%llu",(unsigned long long)yyjson_get_uint(v));
    else if(yyjson_is_real(v)&&isfinite(yyjson_get_real(v)))snprintf(out,cap,"%.15g",yyjson_get_real(v));
    else snprintf(out,cap,"%s",fallback);
}

static void json_escape_into(const char *in,char *out,size_t cap){
    size_t o=0;for(;*in&&o+2<cap;in++){unsigned char c=(unsigned char)*in;if(c<0x20)continue;if(c=='"'||c=='\\')out[o++]='\\';out[o++]=(char)c;}out[o]='\0';
}

static int moonraker_status(int control_port,char *out,size_t cap,int notification,int id){
    char source[PANDA_BODY_MAX],et[32]="0",eg[32]="0",bt[32]="0",bg[32]="0",progress[32]="0",state[64]="standby",filename[PANDA_FILENAME_MAX*2]="",objects[PANDA_FILENAME_MAX*2+512];
    if(local_printer_json(control_port,source,sizeof(source))==0){
        char pool[16384];
        yyjson_doc *doc=cc2_json_parse_pool(source,strlen(source),pool,sizeof(pool));
        if(!doc)doc=cc2_json_parse(source,strlen(source));
        if(doc){
            yyjson_val *root=yyjson_doc_get_root(doc);
            yyjson_val *ext=cc2_json_obj(root,"extruder");
            yyjson_val *bed=cc2_json_obj(root,"heater_bed");
            yyjson_val *mach=cc2_json_obj(root,"machine");
            yyjson_val *pr=cc2_json_obj(root,"print");
            if(ext){json_num_str(yyjson_obj_get(ext,"temperature"),"0",et,sizeof(et));json_num_str(yyjson_obj_get(ext,"target"),"0",eg,sizeof(eg));}
            if(bed){json_num_str(yyjson_obj_get(bed,"temperature"),"0",bt,sizeof(bt));json_num_str(yyjson_obj_get(bed,"target"),"0",bg,sizeof(bg));}
            if(mach)json_num_str(yyjson_obj_get(mach,"progress"),"0",progress,sizeof(progress));
            if(pr){
                const char *st=cc2_json_str(pr,"state");
                if(st&&st[0])snprintf(state,sizeof(state),"%s",st);
                const char *fn=cc2_json_str(pr,"filename");
                if(fn&&fn[0])json_escape_into(fn,filename,sizeof(filename));
            }
            yyjson_doc_free(doc);
        }
    }
    double fraction=strtod(progress,NULL)/100.0;
    /* A single-nozzle printer: toolhead.extruder is always the first extruder. */
    snprintf(objects,sizeof(objects),"\"webhooks\":{\"state\":\"ready\"},\"virtual_sdcard\":{\"progress\":%.5f},\"print_stats\":{\"state\":\"%s\",\"filename\":\"%s\"},\"toolhead\":{\"extruder\":\"extruder\"},\"extruder\":{\"temperature\":%s,\"target\":%s},\"heater_bed\":{\"temperature\":%s,\"target\":%s},\"gcode_macro _KNOMI_STATUS\":{}",fraction,state,filename,et,eg,bt,bg);
    if(notification)return snprintf(out,cap,"{\"jsonrpc\":\"2.0\",\"method\":\"notify_status_update\",\"params\":[{%s},0.0]}",objects);
    return snprintf(out,cap,"{\"jsonrpc\":\"2.0\",\"id\":%d,\"result\":{\"status\":{%s},\"eventtime\":0.0}}",id,objects);
}

/* Moonraker's server.files.metadata, limited to what chamber heaters use: the slicer's
 * per-filament filament_type list and filament_used_mm. Only plain file names in the
 * internal G-code folder are read. Returns 0 with `out` set to the result object. */
static int filament_lengths(const char *text,char *out,size_t cap){
    size_t used=0;int count=0;const char *p=text;
    out[0]='\0';
    for(;;){
        if(count>=PANDA_FILAMENTS_MAX)return -1;
        char *end;errno=0;double mm=strtod(p,&end);
        if(end==p||errno==ERANGE||!isfinite(mm)||mm<0||mm>1e9)return -1;
        while(isspace((unsigned char)*end))end++;
        if(*end&&*end!=',')return -1;
        int n=snprintf(out+used,cap-used,"%s%.2f",count?",":"",mm);
        if(n<0||(size_t)n>=cap-used)return -1;
        used+=(size_t)n;count++;
        if(!*end)return 0;
        p=end+1;
    }
}

static int gcode_file_metadata(const char *root,const char *name,char *out,size_t cap){
    if(!root||!name[0]||strlen(name)>=PANDA_FILENAME_MAX||name[0]=='.'||strchr(name,'/')||strchr(name,'\\'))return -1;
    /* Anchor the lookup to the configured folder. Do not follow a final symlink
     * or block opening a FIFO before the regular-file check can reject it. */
    int directory=open(root,O_RDONLY|O_DIRECTORY|O_CLOEXEC);if(directory<0)return -1;
    int fd=openat(directory,name,O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
    close(directory);if(fd<0)return -1;
    struct stat st;if(fstat(fd,&st)<0||!S_ISREG(st.st_mode)){close(fd);return -1;}
    off_t start=st.st_size>PANDA_METADATA_TAIL?st.st_size-PANDA_METADATA_TAIL:0;
    char *tail=malloc(PANDA_METADATA_TAIL+1);if(!tail){close(fd);return -1;}
    size_t used=0;while(used<PANDA_METADATA_TAIL){
        ssize_t got=pread(fd,tail+used,PANDA_METADATA_TAIL-used,start+(off_t)used);
        if(got<0){if(errno==EINTR)continue;free(tail);close(fd);return -1;}
        if(!got)break;
        used+=(size_t)got;
    }
    close(fd);tail[used]='\0';
    char types[256]="",lengths[PANDA_FILAMENTS_MAX*24]="";
    for(char *line=tail;line&&*line;){
        char *next=strchr(line,'\n');if(next)*next++='\0';
        static const char type_key[]="; filament_type = ",used_key[]="; filament used [mm] = ";
        if(!strncmp(line,type_key,sizeof(type_key)-1)){
            /* Keep material-name characters only, so the value needs no escaping. */
            size_t o=0;for(const char *p=line+sizeof(type_key)-1;*p&&*p!='\r'&&o+1<sizeof(types);p++)
                if((*p>='A'&&*p<='Z')||(*p>='a'&&*p<='z')||(*p>='0'&&*p<='9')||strchr(" ;,-_+/.",*p))types[o++]=*p;
            types[o]='\0';
        }else if(!strncmp(line,used_key,sizeof(used_key)-1)){
            if(filament_lengths(line+sizeof(used_key)-1,lengths,sizeof(lengths))<0)lengths[0]='\0';
        }
        line=next;
    }
    free(tail);
    char escaped[PANDA_FILENAME_MAX*2];json_escape_into(name,escaped,sizeof(escaped));
    int n=snprintf(out,cap,"{\"filename\":\"%s\",\"size\":%lld,\"modified\":%lld",escaped,(long long)st.st_size,(long long)st.st_mtime);
    if(types[0]&&n>0&&(size_t)n<cap)n+=snprintf(out+n,cap-(size_t)n,",\"filament_type\":\"%s\"",types);
    if(lengths[0]&&n>0&&(size_t)n<cap)n+=snprintf(out+n,cap-(size_t)n,",\"filament_used_mm\":[%s]",lengths);
    if(n>0&&(size_t)n<cap)n+=snprintf(out+n,cap-(size_t)n,"}");
    return n>0&&(size_t)n<cap?0:-1;
}

/* Metadata for `name`, or for the file being printed when `name` is a cut-off copy of
 * its name: DragonBreath keeps 63 bytes of print_stats.filename, and ElegooSlicer's
 * names ("ECC2_0.6_<model>_<filament>_<layer>_<time>.gcode") are often longer. */
static int current_print_filename(const char *source,char *name,size_t cap){
    char pool[16384];
    yyjson_doc *doc=cc2_json_parse_pool(source,strlen(source),pool,sizeof(pool));
    if(!doc)doc=cc2_json_parse(source,strlen(source));
    if(!doc)return -1;
    int ok=-1,connected=0,status=0;double seconds=-1;
    yyjson_val *root=yyjson_doc_get_root(doc);
    yyjson_val *mach=cc2_json_obj(root,"machine");
    yyjson_val *pr=cc2_json_obj(root,"print");
    const char *state=pr?cc2_json_str(pr,"state"):NULL;
    const char *fn=pr?cc2_json_str(pr,"filename"):NULL;
    if(cc2_json_bool(root,"connected",&connected)&&connected&&
       cc2_json_num(root,"last_message_age",&seconds)&&seconds>=0&&seconds<=15&&
       mach&&cc2_json_int(mach,"status",&status)&&status==2&&
       state&&(!strcmp(state,"printing")||!strcmp(state,"paused"))&&
       fn&&fn[0]&&strlen(fn)<cap){
        strcpy(name,fn);ok=0;
    }
    yyjson_doc_free(doc);
    return ok;
}

static int print_file_metadata(int control_port,const char *root,const char *name,char *out,size_t cap){
    if(gcode_file_metadata(root,name,out,cap)==0)return 0;
    size_t n=strlen(name);if(n<32)return -1;
    char source[PANDA_BODY_MAX],current[PANDA_FILENAME_MAX];
    if(local_printer_json(control_port,source,sizeof(source))<0)return -1;
    if(current_print_filename(source,current,sizeof(current))<0||strlen(current)<=n||strncmp(current,name,n))return -1;
    return gcode_file_metadata(root,current,out,cap);
}

static int url_decode(const char *in,char *out,size_t cap){
    size_t o=0;for(;*in&&*in!='&'&&*in!='#';in++){char c=*in;if(c=='+')c=' ';else if(c=='%'){unsigned v;if(!isxdigit((unsigned char)in[1])||!isxdigit((unsigned char)in[2])||sscanf(in+1,"%2x",&v)!=1)return -1;c=(char)v;in+=2;}if(!c||o+1>=cap)return -1;out[o++]=c;}out[o]='\0';return 0;
}

static int ws_send(int fd,unsigned char opcode,const char *data,size_t len){unsigned char h[10];size_t hn=0;h[hn++]=0x80|opcode;if(len<126)h[hn++]=(unsigned char)len;else if(len<=65535){h[hn++]=126;h[hn++]=(unsigned char)(len>>8);h[hn++]=(unsigned char)len;}else return -1;return send_all(fd,h,hn)||send_all(fd,data,len)?-1:0;}

static int ws_read(int fd,char *out,size_t cap,int *opcode){unsigned char h[2];if(recv(fd,h,2,MSG_WAITALL)!=2)return -1;*opcode=h[0]&15;uint64_t len=h[1]&127;if(len==126){unsigned char e[2];if(recv(fd,e,2,MSG_WAITALL)!=2)return -1;len=((uint64_t)e[0]<<8)|e[1];}else if(len==127)return -1;unsigned char mask[4]={0};if(h[1]&128)if(recv(fd,mask,4,MSG_WAITALL)!=4)return -1;if(len+1>cap)return -1;if(recv(fd,out,(size_t)len,MSG_WAITALL)!=(ssize_t)len)return -1;for(size_t i=0;i<len;i++)out[i]^=mask[i&3];out[len]='\0';return (int)len;}

static const char *header_value(char *request,const char *name){char *p=strstr(request,name);if(!p)return NULL;p+=strlen(name);while(*p==' '||*p=='\t')p++;char *e=strstr(p,"\r\n");if(e)*e='\0';return p;}

static void http_reply(int fd,int code,const char *status,const char *body){char h[512];size_t len=strlen(body);int n=snprintf(h,sizeof(h),"HTTP/1.1 %d %s\r\nContent-Type: application/json\r\nContent-Length: %zu\r\nAccess-Control-Allow-Origin: *\r\nConnection: close\r\n\r\n",code,status,len);if(n>0)send_all(fd,h,(size_t)n);send_all(fd,body,len);}

static void *handle_client(void *arg){
    panda_client *client=arg;int fd=client->fd;int control_port=client->server->control_port;const char *gcode_root=client->server->gcode_root;free(client);
    struct timeval tv={3,0};setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&tv,sizeof(tv));setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&tv,sizeof(tv));
    char req[PANDA_REQUEST_MAX];ssize_t n=recv(fd,req,sizeof(req)-1,0);if(n<=0){close(fd);return NULL;}req[n]='\0';
    char path[512]="/";sscanf(req,"%*15s %511s",path);
    if(strcmp(path,"/websocket")!=0){
        if(strncmp(path,"/server/info",12)==0)http_reply(fd,200,"OK","{\"result\":{\"klippy_connected\":true,\"klippy_state\":\"ready\",\"components\":[\"websocket\"]}}\n");
        else if(strncmp(path,"/printer/info",13)==0)http_reply(fd,200,"OK","{\"result\":{\"state\":\"ready\",\"state_message\":\"Printer is ready\",\"hostname\":\"CC2\"}}\n");
        else if(strncmp(path,"/printer/objects/list",21)==0)http_reply(fd,200,"OK","{\"result\":{\"objects\":[\"webhooks\",\"virtual_sdcard\",\"print_stats\",\"toolhead\",\"extruder\",\"heater_bed\",\"gcode_macro _KNOMI_STATUS\"]}}\n");
        else if(strncmp(path,"/printer/objects/query",22)==0){char body[4096];moonraker_status(control_port,body,sizeof(body),0,0);http_reply(fd,200,"OK",body);}
        else if(strncmp(path,"/server/files/metadata?",23)==0){
            const char *q=strstr(path,"?filename=");if(!q)q=strstr(path,"&filename=");
            char name[PANDA_FILENAME_MAX],meta[2048],body[2100];
            if(q&&url_decode(q+10,name,sizeof(name))==0&&print_file_metadata(control_port,gcode_root,name,meta,sizeof(meta))==0){snprintf(body,sizeof(body),"{\"result\":%s}\n",meta);http_reply(fd,200,"OK",body);}
            else http_reply(fd,404,"Not Found","{\"error\":{\"code\":404,\"message\":\"Metadata not available\"}}\n");
        }
        else http_reply(fd,404,"Not Found","{\"error\":{\"code\":404,\"message\":\"Read-only Panda compatibility endpoint\"}}\n");
        close(fd);return NULL;
    }
    const char *key=header_value(req,"Sec-WebSocket-Key:");if(!key){close(fd);return NULL;}char joined[256],accept[64],response[512];unsigned char digest[20];snprintf(joined,sizeof(joined),"%s258EAFA5-E914-47DA-95CA-C5AB0DC85B11",key);sha1((unsigned char*)joined,strlen(joined),digest);base64(digest,sizeof(digest),accept,sizeof(accept));int rn=snprintf(response,sizeof(response),"HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: %s\r\n\r\n",accept);if(send_all(fd,response,(size_t)rn)<0){close(fd);return NULL;}
    tv.tv_sec=1;setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&tv,sizeof(tv));int subscribed=0;
    while(1){char message[4096];int opcode=0;int got=ws_read(fd,message,sizeof(message),&opcode);if(got>0&&opcode==1){int id=1001;
            char pool[16384];
            yyjson_doc *doc=cc2_json_parse_pool(message,(size_t)got,pool,sizeof(pool));
            if(!doc)doc=cc2_json_parse(message,(size_t)got);
            yyjson_val *root=doc?yyjson_doc_get_root(doc):NULL;
            if(root)cc2_json_int(root,"id",&id);
            const char *method=root?cc2_json_str(root,"method"):NULL;
            if(method&&!strcmp(method,"server.files.metadata")){char name[PANDA_FILENAME_MAX],meta[2048],body[2200];int len;
                yyjson_val *params=cc2_json_obj(root,"params");
                const char *fn=params?cc2_json_str(params,"filename"):NULL;
                if(fn&&fn[0]&&strlen(fn)<sizeof(name)&&strcpy(name,fn)&&print_file_metadata(control_port,gcode_root,name,meta,sizeof(meta))==0)len=snprintf(body,sizeof(body),"{\"jsonrpc\":\"2.0\",\"id\":%d,\"result\":%s}",id,meta);
                else len=snprintf(body,sizeof(body),"{\"jsonrpc\":\"2.0\",\"id\":%d,\"error\":{\"code\":404,\"message\":\"Metadata not available\"}}",id);
                yyjson_doc_free(doc);
                if(ws_send(fd,1,body,(size_t)len)<0)break;}
            else if(method&&(!strcmp(method,"printer.objects.query")||!strcmp(method,"printer.objects.subscribe"))){char body[4096];yyjson_doc_free(doc);moonraker_status(control_port,body,sizeof(body),0,id);if(ws_send(fd,1,body,strlen(body))<0)break;subscribed=1;}else{char body[256];yyjson_doc_free(doc);int len=snprintf(body,sizeof(body),"{\"jsonrpc\":\"2.0\",\"id\":%d,\"error\":{\"code\":-32601,\"message\":\"Read-only Panda compatibility endpoint\"}}",id);if(ws_send(fd,1,body,(size_t)len)<0)break;}}else if(got>=0&&opcode==8)break;else if(got>=0&&opcode==9){/* Pings are often empty (ESP-IDF clients); answer those too. */if(ws_send(fd,10,message,(size_t)got)<0)break;}else if(got<0&&errno!=EAGAIN&&errno!=EWOULDBLOCK)break;
        if(subscribed){char body[4096];moonraker_status(control_port,body,sizeof(body),1,0);if(ws_send(fd,1,body,strlen(body))<0)break;}
    }
    close(fd);return NULL;
}

static void *server_thread(void *arg){panda_server *s=arg;while(s->started){int fd=accept(s->server_fd,NULL,NULL);if(fd<0){if(errno==EINTR)continue;if(!s->started)break;continue;}panda_client *c=malloc(sizeof(*c));if(!c){close(fd);continue;}c->server=s;c->fd=fd;pthread_t thread;if(pthread_create(&thread,NULL,handle_client,c)!=0){free(c);close(fd);}else pthread_detach(thread);}return NULL;}

int panda_start(panda_server *s,int port,int control_port,const char *gcode_root){memset(s,0,sizeof(*s));s->server_fd=-1;if(port==0)return 0;int fd=socket(AF_INET,SOCK_STREAM,0);if(fd<0)return -1;int reuse=1;setsockopt(fd,SOL_SOCKET,SO_REUSEADDR,&reuse,sizeof(reuse));struct sockaddr_in a;memset(&a,0,sizeof(a));a.sin_family=AF_INET;a.sin_addr.s_addr=htonl(INADDR_ANY);a.sin_port=htons((unsigned short)port);if(bind(fd,(struct sockaddr*)&a,sizeof(a))<0||listen(fd,4)<0){close(fd);return -1;}pthread_t *thread=malloc(sizeof(*thread));if(!thread){close(fd);return -1;}s->port=port;s->control_port=control_port;s->gcode_root=gcode_root;s->server_fd=fd;s->started=1;s->thread=thread;if(pthread_create(thread,NULL,server_thread,s)!=0){s->started=0;close(fd);free(thread);s->thread=NULL;return -1;}return 0;}

void panda_stop(panda_server *s){if(!s||!s->started)return;s->started=0;shutdown(s->server_fd,SHUT_RDWR);close(s->server_fd);pthread_join(*(pthread_t*)s->thread,NULL);free(s->thread);s->thread=NULL;s->server_fd=-1;}
