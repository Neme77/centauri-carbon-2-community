/* HTTPS dashboard requests /camera/. No arbitrary proxy target, redirects,
 * client headers or camera cookies. Only the local JPEG feed is forwarded. */
#ifndef CC2_PANEL_CAMERA_H
#define CC2_PANEL_CAMERA_H
#ifndef CC2_CAMERA_PORT
#define CC2_CAMERA_PORT 8080
#endif
static atomic_int pa_cameras;
struct pa_view {int fd,snapshot,protected;char id[65];};
static int pa_camera_allowed(struct pa_view *v){
    pthread_mutex_lock(&pa.lock);
    int ok=v->protected?(pa.mode==PA_ON&&pa_session_id(v->id,pa_time())>=0):pa.mode==PA_READY;
    pthread_mutex_unlock(&pa.lock);
    return ok;
}
static void *pa_camera_stream(void *arg){
    struct pa_view *v=arg;
    int fd=socket(AF_INET,SOCK_STREAM|SOCK_CLOEXEC,0);
    int started=0;
    struct sockaddr_in local={.sin_family=AF_INET,.sin_port=htons(CC2_CAMERA_PORT),
                               .sin_addr.s_addr=htonl(INADDR_LOOPBACK)};
    if(fd<0)goto out;
    pa_timeout(fd,5);
    if(connect(fd,(struct sockaddr *)&local,sizeof(local)))goto out;
    const char *request=v->snapshot?"GET /?snapshot=1 HTTP/1.0\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n":
                                     "GET / HTTP/1.0\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n";
    if(!pa_send(fd,request,strlen(request)))goto out;
    char data[8193],mime[180],te[32];
    size_t used=0;
    char *end=NULL;
    while(used<sizeof(data)-1){
        ssize_t n=recv(fd,data+used,sizeof(data)-1-used,0);
        if(n<=0)goto out;
        used+=(size_t)n;data[used]=0;
        end=strstr(data,"\r\n\r\n");
        if(end)break;
    }
    if(!end||(strncmp(data,"HTTP/1.0 200 ",13)&&strncmp(data,"HTTP/1.1 200 ",13))||
       http_header(data,"Content-Type",mime,sizeof(mime))!=1||http_header(data,"Transfer-Encoding",te,sizeof(te)))goto out;
    const char *multipart="multipart/x-mixed-replace;";
    if(strcasecmp(mime,"image/jpeg")&&strncasecmp(mime,multipart,strlen(multipart)))goto out;
    for(const char *s=mime;*s;s++)if((unsigned char)*s<32||(unsigned char)*s>=127)goto out;
    char head[440];
    int len=snprintf(head,sizeof(head),"HTTP/1.1 200 OK\r\nConnection: close\r\nCache-Control: no-store\r\n"
       "Content-Security-Policy: default-src 'none'; sandbox\r\nX-Content-Type-Options: nosniff\r\nContent-Type: %s\r\n\r\n",mime);
    if(!pa_camera_allowed(v)||len<=0||len>=(int)sizeof(head))goto out;
    started=1;
    if(!pa_send(v->fd,head,(size_t)len)||!pa_send(v->fd,end+4,used-(size_t)(end+4-data)))goto out;
    while(pa_camera_allowed(v)){
        ssize_t n=recv(fd,data,sizeof(data),0);
        if(n<=0||!pa_camera_allowed(v)||!pa_send(v->fd,data,(size_t)n))break;
    }
out:
    if(!started)pa_reply(v->fd,502,"{}",NULL);
    if(fd>=0)close(fd);
    close(v->fd);
    mbedtls_platform_zeroize(v,sizeof(*v));free(v);
    atomic_fetch_sub(&pa_cameras,1);
    return NULL;
}
static int pa_camera(int fd,const char *query,const char *req){
    if(atomic_load(&pa_cameras)<2){
        struct pa_view *v=calloc(1,sizeof(*v));
        if(v){
            v->fd=fd;v->snapshot=query&&!strncmp(query,"snapshot=",9);
            v->protected=pa_token(req,v->id);
            atomic_fetch_add(&pa_cameras,1);
            if(pa_thread(pa_camera_stream,v))return 1;
            atomic_fetch_sub(&pa_cameras,1);free(v);
        }
    }
    pa_reply(fd,503,"{}",NULL);
    return 0;
}
#endif
