/* This file is linked only in the PC lab. No firmware startup, MQTT, UDS,
 * native tools or private credentials. Only the two loopback test ports. */
#ifndef CC2_ACCESS_TEST
#error Test build only
#endif
#define main unused_control_main
#include "../src/main.c"
#undef main
#include <assert.h>

static void internal_tests(void){
    struct pa_user test={0};
    assert(pa_load(-2,&test)==PA_ABSENT&&pa_load(-1,&test)==PA_BROKEN);
    assert(pa_password("correct horse and printer")&&!pa_password("too short"));
    assert(!pa_password("a very long\ncredential"));
    char id[65]={0};
    assert(pa_issue(42,id));
    assert(pa_session_id(id,42)>=0&&pa_session_id(id,1842)<0);
    assert(pa_issue(42,id));
    pa.sessions[0].last=43200;
    assert(pa_session_id(id,43242)<0);
    assert(!pa_token("GET / HTTP/1.1\r\nCookie: __Host-cc2access=short\r\n\r\n",id));
    int s[2];assert(!socketpair(AF_UNIX,SOCK_STREAM,0,s));
    assert(!pa_local(s[0],"GET","/api/health","GET / HTTP/1.1\r\nHost: localhost\r\n\r\n"));
    close(s[0]);close(s[1]);
}

int main(void){
    alarm(380);signal(SIGPIPE,SIG_IGN);internal_tests();
    service_http_port=38441;
    static mqtt_client m;
    strcpy(m.password,"987654");
    int srv=socket(AF_INET,SOCK_STREAM|SOCK_CLOEXEC,0),one=1;
    struct sockaddr_in a;
    memset(&a,0,sizeof(a));a.sin_family=AF_INET;
    a.sin_port=htons(service_http_port);a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    assert(srv>=0&&!setsockopt(srv,SOL_SOCKET,SO_REUSEADDR,&one,sizeof(one)));
    assert(!bind(srv,(struct sockaddr *)&a,sizeof(a))&&!listen(srv,8));
    int secure=pa_start();
    printf("TEST_READY %d %d\n",pa.mode,secure>=0);fflush(stdout);
    while(1){
        struct pollfd fds[]={{srv,POLLIN,0},{secure,POLLIN,0}};
        int events=poll(fds,2,90000);
        if(events<0&&errno==EINTR)continue;
        if(events<=0)break;
        pa_current=(struct pa_link){0};
        int fd=fds[0].revents?accept(srv,NULL,NULL):pa_accept(secure,&pa_current);
        if(fd<0)continue;
        pa_timeout(fd,12);
        char req[REQUEST_MAX+1]={0};size_t used=0;
        while(used<REQUEST_MAX){
            ssize_t r=recv(fd,req+used,REQUEST_MAX-used,0);
            if(r<=0)break;
            used+=(size_t)r;
            if(http_request_complete(req,used))break;
        }
        if(!used){close(fd);continue;}
        char method[16],path[2048];
        if(sscanf(req,"%15s %2047s",method,path)!=2){close(fd);continue;}
        /* Never call the printer router in this test for an operation.
         * /api/health and /access exercise the real integrated dispatcher. */
        int owned=0;
        if((!strcmp(method,"GET")&&(!strcmp(path,"/api/health")||!strcmp(path,"/access")||
            !strncmp(path,"/camera/",8)))||!strncmp(path,"/api/access/",12)){
            owned=dispatch_client(fd,req,used,".",&m,NULL,NULL);
        }else if(!http_browser_allowed(fd,req,method,path,pa_current.secure?CC2_TLS_PORT:service_http_port,NULL)){
            pa_reply(fd,403,"{}",NULL);
        }else{
            char *body=strstr(req,"\r\n\r\n");assert(body);body+=4;
            owned=pa_gate(fd,pa_current.secure,req,method,path,body,used-(body-req),&m);
            if(owned<0){
                /* Simulate a streaming request through the production bridge. */
                if(!strcmp(path,"/api/gcode-files/upload?fixture")){
                    size_t got=used-(body-req);
                    size_t need=content_length_from_headers(req);
                    unsigned char buf[8192];
                    while(got<need){
                        ssize_t n=recv(fd,buf,sizeof(buf),0);
                        if(n<=0)break;
                        for(ssize_t i=0;i<n;++i)assert(buf[i]==0x61);
                        got+=(size_t)n;
                    }
                    assert(got==need);
                }
                pa_reply(fd,200,"{\"mock\":true}",NULL);owned=0;
            }
        }
        if(!owned)close(fd);
    }
    return 0;
}
