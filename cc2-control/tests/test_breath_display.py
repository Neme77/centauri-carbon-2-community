"""Exercise the actual display codecs and transitions with memory-only accessory fixtures."""
import subprocess
import tempfile
from pathlib import Path
src=Path(__file__).resolve().parents[1]/'src'

def block(name, start, end):
    text=(src/name).read_text(encoding="utf-8")
    return text[text.index(start):text.index(end,text.index(start))]

def harness():
    return r'''
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <strings.h>
#include <errno.h>
#include <ctype.h>
#include <math.h>
#include <assert.h>
#include "canvas_json.h"
#define json_skip_space ccv_json_skip_space
#define BK_MAX (512U*1024U)
''' + block('backup_format.h','static const char *bk_string','\n}\n',) + '\n}\n' + block('backup_format.h','static const char *bk_value','static int bk_json') + block('backup_format.h','static int bk_json','\n}\n') + '\n}\n' + block('panda.c','static uint32_t rol32','static int send_all') + r'''
#define BREATH_FAKE_IO
typedef struct { int step; size_t len; unsigned char input[4096]; } breath_io;
static int writes,badack;
static const char *panda_off="{\"settings\":{\"warehouse_temper\":35,\"set_temp\":45,\"work_mode\":1,\"work_on\":0,\"hotbedtemp\":80}}";
static const char *panda_on="{\"settings\":{\"warehouse_temper\":35,\"set_temp\":50,\"work_mode\":1,\"work_on\":true,\"hotbedtemp\":80}}";
#define STATE(mode,rev,target,limit) "{\"api_version\":2,\"state_revision\":" rev ",\"device_id\":\"dragon-1\",\"boot_id\":\"abc\",\"mode\":\"" mode "\",\"sensors\":{\"chamber\":{\"temperature_c\":34.6,\"status\":\"ok\"},\"ptc\":{\"status\":\"ok\"}},\"control\":{\"lease\":{\"active\":false}},\"drying\":{\"active\":false},\"safety\":{\"fault_latched\":" limit ",\"inhibited\":false},\"params\":{\"auto_target_c\":" target ",\"auto_bed_threshold_c\":90},\"target\":{\"maximum_c\":55}}"
static const char *dragon=STATE("off","21","45","false");
static int breath_random(unsigned char *p,size_t n){memset(p,1,n);return 1;}
static int breath_connect(breath_io *b,const char *ip){
    assert(!strcmp(ip,"192.168.3.8"));b->len=0;b->step++;return 1;
}
static void breath_disconnect(breath_io *b){(void)b;}
static int breath_bytes(breath_io *b,void *dst,size_t n){
    if(n>b->len)return 0;
    memcpy(dst,b->input,n);b->len-=n;memmove(b->input,b->input+n,b->len);
    return 1;
}
static int breath_send(breath_io *b,const void *src,size_t len){
    const char *s=src;
    if((unsigned char)s[0]==0x81){
        assert((unsigned char)s[1]==128+len-6 && len<126);
        char msg[128];
        for(size_t i=6;i<len;i++)msg[i-6]=s[i]^s[2+(i-6)%4];
        msg[len-6]=0;
        assert(!strcmp(msg,"{\"settings\":{\"work_on\":true,\"set_temp\":50}}"));
        writes++;return 1;
    }
    if(!strncmp(s,"GET /ws ",8)){
        unsigned char r[16];char key[25],accept[29];
        breath_random(r,16);panda_ws_keys(r,key,accept);assert(strstr(s,key));
        size_t n=(size_t)snprintf((char*)b->input,500,"HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: %s\r\n\r\n",accept);
        const char *data=writes&&!badack?panda_on:panda_off;
        b->input[n++]=0x81;b->input[n++]=(unsigned char)strlen(data);
        memcpy(b->input+n,data,strlen(data));b->len=n+strlen(data);return 1;
    }
    int post=!strncmp(s,"POST /api/v2/command ",21);
    if(post){
        assert(strstr(s,"\"expected_revision\":21")&&strstr(s,"\"name\":\"auto\",\"target_c\":50,\"bed_threshold_c\":90"));
        assert(strstr(s,"X-DragonBreath-Auth: demo\r\n"));
        writes++;
    }else assert(!strncmp(s,"GET /api/v2/state ",18) && !strstr(s,"X-DragonBreath-Auth"));
    const char *data=post?"{\"ok\":true,\"request_id\":\"0101010101010101\",\"state\":" STATE("auto","22","50","false") "}":dragon;
    b->len=(size_t)snprintf((char*)b->input,sizeof(b->input),"HTTP/1.1 200 OK\r\nContent-Length: %u\r\n\r\n%s",(unsigned)strlen(data),data);
    return 1;
}
#include "breath_transport.h"
static breath_io io;
/* Feed the real loopback handler with a deterministic worker and peer.
 * The transport itself is exercised below on the two wire fixtures. */
static int code,loopback,pair,enabled,start_count;
static long long now;
static char response[80];
typedef struct {unsigned s_addr;} fake_address;
#define sockaddr_in mock_sockaddr
#define sockaddr mock_sockaddr
#define socklen_t unsigned
#define AF_INET 2
#define INADDR_LOOPBACK 127
#define htonl(x) (x)
struct mock_sockaddr {unsigned sin_family;fake_address sin_addr;};
static int getpeername(int fd,struct mock_sockaddr *p,unsigned *len){
    (void)fd;(void)len;p->sin_family=2;p->sin_addr.s_addr=loopback?127:42;return 0;
}
static void respond(int fd,int status,const char *reason,const char *type,const char *body,size_t n){
    (void)fd;(void)reason;(void)type;assert(n<sizeof(response));memcpy(response,body,n);response[n]=0;code=status;
}
static void app_update_fail(int fd,int status,const char *why){
    (void)fd;(void)why;code=status;
}
static int popup_pair_index(void){return pair;}
static int popup_read(void){return enabled;}
static long long monotonic_ms(void){return now;}
#define atomic_load(p) (*(p))
#define atomic_int int
''' + block('breath_display.h','static atomic_int breath_busy','static int breath_load') + r'''
static int breath_load(breath_config *cfg){
    return breath_decode("P:192.168.3.8:",strlen("P:192.168.3.8:"),cfg);
}
static int breath_start(const breath_config *cfg,int change,char ticket[17]){
    start_count++;
    strcpy(ticket,change<0?"1234567890abcdef":"fedcba0987654321");
    strcpy(breath_job.ticket,ticket);
    breath_job.config=*cfg;breath_job.ok=1;breath_job.expires=now+25000;
    breath_json j;
    assert(breath_document(change<0?panda_off:panda_on,&j));
    return breath_state_read(j,cfg->type,&breath_job.result);
}
''' + block('breath_display.h','static void breath_display_response','\n}\n') + '\n}\n' + r'''
static int query(const char *s){
    code=0;breath_display_response(0,s,strlen(s));return code;
}
static void loopback_cases(void){
    assert(query("read")==403);
    loopback=1;enabled=1;
    pair=0;assert(query("read")==404&&!start_count);
    pair=7;assert(query("read")==404&&!start_count);
    /* Both LAN pairs, both completion pairs and both earlier chamber pairs are supported. */
    for(pair=1;pair<=6;pair++){
        enabled=0;assert(query("read")==404&&!start_count);
        enabled=1;assert(breath_supported());
    }
    pair=3;
    assert(query("set:1234567890abcdef:50")==409);
    assert(query("read")==202&&!strcmp(response,"1234567890abcdef"));
    breath_busy=1;
    assert(query("poll:1234567890abcdef")==202&&!strcmp(response,"wait"));
    assert(query("read")==409);
    breath_busy=0;
    assert(query("poll:1234567890abcdef")==200&&!strcmp(response,"P:035:045:60:0:1"));
    assert(query("set:1234567890abcdef:61")==409&&start_count==1);
    assert(query("set:1234567890abcdef:50")==202&&start_count==2);
    assert(query("set:1234567890abcdef:50")==409);
    assert(query("poll:fedcba0987654321")==200&&!strcmp(response,"P:035:050:60:1:1"));
    now=25000;
    assert(query("set:fedcba0987654321:00")==409&&start_count==2);
    puts("PASS loopback filter, gated pairs, payload layout, busy, range, single use and expiry");
}
int main(void){
    loopback_cases();
    breath_config cfg;
    breath_state before,after;
    breath_json j;
    assert(!breath_ip("127.0.0.1")&&!breath_ip("10.0.0.1:8081")&&!breath_ip("192.168.2.03")&&!breath_ip("1.1.1.1"));
    assert(!breath_decode("D:10.0.0.1:a\nb",strlen("D:10.0.0.1:a\nb"),&cfg));
    assert(!breath_decode("P:10.0.0.1:key",strlen("P:10.0.0.1:key"),&cfg));
    assert(!breath_document("{\"x\":0,\"x\":1}",&j)&&!breath_document("{}extra",&j));
    assert(breath_decode("P:192.168.3.8:",strlen("P:192.168.3.8:"),&cfg));
    assert(breath_exchange(&io,&cfg,-1,NULL,&before)&&!writes&&before.editable&&!before.on);
    assert(breath_exchange(&io,&cfg,50,&before,&after)&&writes==1&&after.on&&after.target==50);
    writes=0;badack=1;
    assert(!breath_exchange(&io,&cfg,50,&before,&after)&&writes==1);
    writes=0;badack=0;
    assert(breath_decode("D:192.168.3.8:demo",strlen("D:192.168.3.8:demo"),&cfg));
    assert(breath_exchange(&io,&cfg,-1,NULL,&before)&&!writes&&before.max==55&&before.current==35);
    assert(!breath_exchange(&io,&cfg,56,&before,&after)&&!writes);
    assert(breath_exchange(&io,&cfg,50,&before,&after)&&writes==1&&after.revision==22);
    assert(breath_change_ok(&after,&after,0));
    dragon=STATE("off","22","45","false");
    assert(!breath_exchange(&io,&cfg,50,&before,&after));
    dragon=STATE("drying","21","45","false");
    assert(!breath_exchange(&io,&cfg,50,&before,&after));
    dragon=STATE("off","21","45","true");
    assert(!breath_exchange(&io,&cfg,50,&before,&after)&&writes==1);
    puts("PASS private binding, strict JSON, WS readback, Dragon revision/max/Auto/fault, no retries");
    return 0;
}
'''

def test_breath_display():
    with tempfile.TemporaryDirectory() as work:
        source=Path(work)/'test.c'
        source.write_text(harness(),encoding="utf-8")
        exe=source.with_suffix('')
        subprocess.run(['cc','-std=c11','-Wall','-Wextra','-Werror','-I',str(src),str(source),'-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True,timeout=10)

if __name__=='__main__':
    test_breath_display()
