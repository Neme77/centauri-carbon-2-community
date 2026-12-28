/* ONLY for simulator. A real IPv4 socket pair proves both addresses.
 * Dispatch stops at the gate. No restart, motion, firmware or MQTT command. */
#ifndef CC2_ACCESS_TEST
#error Test build only
#endif
#define main unused_control_main
#include "../src/main.c"
#undef main
#include <assert.h>

static int connect_lab(int port,int local){
    struct sockaddr_in a;
    memset(&a,0,sizeof(a));a.sin_family=AF_INET;
    int fd=socket(AF_INET,SOCK_STREAM,0);assert(fd>=0);
    pa_timeout(fd,10);
    a.sin_addr.s_addr=htonl(local?INADDR_LOOPBACK:INADDR_LOOPBACK+1);
    assert(!bind(fd,(struct sockaddr *)&a,sizeof(a)));
    a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    a.sin_port=htons(port);
    assert(!connect(fd,(struct sockaddr *)&a,sizeof(a)));
    return fd;
}
static void check_route(int fd,int local,const char *path,int post){
    const char *method=post?"POST":"GET";
    char req[1024];
    snprintf(req,sizeof(req),"%s %s HTTP/1.0\r\nHost: 127.0.0.1:38441\r\n"
       "X-CC2-Request: 1\r\n%sContent-Length: 0\r\n\r\n",method,path,
       !strcmp(path,"/api/plates/native")?"X-CC2-LAN: simulated\r\n":"");
    assert(http_browser_allowed(fd,req,method,path,38441,NULL));
    assert(pa_local(fd,method,path,req)==local);
    int admitted=pa_gate(fd,0,req,method,path,"",0,NULL);
    assert(admitted==(local?-1:0));
    assert(!pa_local(fd,post?"GET":"POST",path,req));
    assert(!pa_local(fd,method,path,"GET / HTTP/1.1\r\nX-Forwarded-Proto: https\r\nX-CC2-Request: 1\r\n\r\n"));
    assert(!pa_local(fd,method,path,"GET / HTTP/1.1\r\nOrigin: http://127.0.0.1:38441\r\nX-CC2-Request: 1\r\n\r\n"));
}
int main(void){
    alarm(80);signal(SIGPIPE,SIG_IGN);
    int web=pa_start();assert(web>=0&&pa.mode==PA_ON&&pa_shared_crypto);
    int srv=socket(AF_INET,SOCK_STREAM,0),one=1;
    struct sockaddr_in a;
    memset(&a,0,sizeof(a));a.sin_family=AF_INET;
    a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);a.sin_port=htons(38441);
    assert(srv>=0&&!setsockopt(srv,SOL_SOCKET,SO_REUSEADDR,&one,sizeof(one)));
    assert(!bind(srv,(struct sockaddr *)&a,sizeof(a))&&!listen(srv,4));
    for(int local=0;local<=1;local++){
        int client=connect_lab(38441,local);
        int fd=accept(srv,NULL,NULL);assert(fd>=0);
        const char *reads[]={"/api/plates","/api/canvas","/api/rfid/lifecycle",
          "/api/app-update/status","/api/network/manager","/api/nozzle-expansion",
          "/api/calibration-tools/status","/api/console",NULL};
        const char *writes[]={"/api/plates/mount","/api/plates/nozzle/select",
          "/api/recovery/idle-reboot","/api/plates/native",NULL};
        for(int i=0;reads[i];i++)check_route(fd,local,reads[i],0);
        for(int i=0;writes[i];i++)check_route(fd,local,writes[i],1);
        const char *no_lan="POST / HTTP/1.0\r\nX-CC2-Request: 1\r\n\r\n";
        assert(!pa_local(fd,"POST","/api/plates/native",no_lan));
        assert(!pa_local(fd,"POST","/api/plates/reset",no_lan));
        assert(!pa_local(fd,"POST","/api/plates/mount-extra",no_lan));
        assert(!pa_local(fd,"POST","/api/recovery/idle-reboot","POST / HTTP/1.0\r\nHost: 127.0.0.1\r\n\r\n"));
        close(fd);close(client);
    }
    close(srv);
    puts("PANEL_LOCAL_12_ROUTES_OK");fflush(stdout);
    /* New shared PSA lifetime case. The real TLS transport of the HA client
     * connects to the panel's simulated TLS endpoint instead of a broker. */
    char ca[4096]={0};
    FILE *f=fopen("ca.pem","rb");assert(f&&fread(ca,1,sizeof(ca)-1,f)>0);fclose(f);
    for(int i=0;i<2;++i){
        atomic_int stop=0;
        struct ha_io io;
        memset(&io,0,sizeof(io));io.stop=&stop;
        io.net.fd=connect_lab(CC2_TLS_PORT,1);
        struct pa_link link={0};
        int inner=pa_accept(web,&link);assert(inner>=0&&link.secure);
        assert(ha_handshake(&io,"localhost",ca));
        ha_io_close(&io);close(inner);
    }
    close(web);
    puts("PANEL_HA_TLS_LIFETIME_OK");
    return 0;
}
