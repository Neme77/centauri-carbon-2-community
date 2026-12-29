/* HTTPS is opt-in. The existing HTTP handlers, including streaming workers,
 * operate on a private socket pair. No plaintext TCP relay or proxy headers. */
#ifndef CC2_PANEL_TLS_H
#define CC2_PANEL_TLS_H
#include <mbedtls/ssl.h>
#include <mbedtls/entropy.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/x509_crt.h>
#include <psa/crypto.h>
static struct {
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context rng;
    mbedtls_x509_crt cert;
    mbedtls_pk_context key;
    mbedtls_ssl_config conf;
    atomic_int count;
} pa_tls;
struct pa_pipe {int outside,inside;};
static int pa_send(int fd,const void *data,size_t n){
    const unsigned char *p=data;
    while(n){
        ssize_t r=send(fd,p,n,MSG_NOSIGNAL);
        if(r<0&&errno==EINTR)continue;
        if(r<=0)return 0;
        p+=r;n-=(size_t)r;
    }
    return 1;
}
static void pa_timeout(int fd,int seconds){
    struct timeval t={seconds,0};
    (void)setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&t,sizeof(t));
    (void)setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&t,sizeof(t));
}
static void *pa_bridge(void *arg){
    struct pa_pipe *p=arg;
    mbedtls_net_context net={.fd=p->outside};
    mbedtls_ssl_context ssl;
    mbedtls_ssl_init(&ssl);
    unsigned char buf[8192];
    if(mbedtls_ssl_setup(&ssl,&pa_tls.conf))goto end;
    mbedtls_ssl_set_bio(&ssl,&net,mbedtls_net_send,mbedtls_net_recv,NULL);
    pa_timeout(net.fd,6);
    if(mbedtls_ssl_handshake(&ssl))goto end;
    pa_timeout(net.fd,10);
    pa_timeout(p->inside,10);
    for(;;){
        struct pollfd fds[]={{p->inside,POLLIN,0},{net.fd,POLLIN,0}};
        int pending=mbedtls_ssl_check_pending(&ssl);
        int ready=poll(fds,2,pending?0:90000);
        if(ready<0&&errno==EINTR)continue;
        if(ready<0||(!pending&&!ready))break;
        if(fds[0].revents){
            ssize_t n=recv(p->inside,buf,sizeof(buf),0);
            if(n<=0)break;
            for(size_t i=0;i<(size_t)n;){
                int r=mbedtls_ssl_write(&ssl,buf+i,(size_t)n-i);
                if(r<=0)goto end;
                i+=(size_t)r;
            }
        }
        if(pending||fds[1].revents){
            int n=mbedtls_ssl_read(&ssl,buf,sizeof(buf));
            if(n==MBEDTLS_ERR_SSL_WANT_READ||n==MBEDTLS_ERR_SSL_WANT_WRITE)continue;
            if(n<=0||!pa_send(p->inside,buf,(size_t)n))break;
        }
    }
    (void)mbedtls_ssl_close_notify(&ssl);
end:
    close(p->inside);close(p->outside);
    mbedtls_platform_zeroize(buf,sizeof(buf));
    mbedtls_ssl_free(&ssl);free(p);
    atomic_fetch_sub(&pa_tls.count,1);
    return NULL;
}
static int pa_accept(int listener,struct pa_link *link){
    socklen_t len=sizeof(link->peer);
    int fd=accept4(listener,(struct sockaddr *)&link->peer,&len,SOCK_CLOEXEC);
    if(fd<0)return -1;
    int pair[2];
    if(atomic_load(&pa_tls.count)>=8||len!=sizeof(link->peer)||
       getsockname(fd,(struct sockaddr *)&link->local,&len)||len!=sizeof(link->local)||
       link->local.sin_family!=AF_INET||link->peer.sin_family!=AF_INET||
       socketpair(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0,pair)){
        close(fd);return -1;
    }
    struct pa_pipe *p=malloc(sizeof(*p));
    if(p){
        p->inside=pair[1];p->outside=fd;
        atomic_fetch_add(&pa_tls.count,1);
        if(pa_thread(pa_bridge,p)){link->secure=1;return pair[0];}
        atomic_fetch_sub(&pa_tls.count,1);free(p);
    }
    close(pair[0]);close(pair[1]);close(fd);return -1;
}
static int pa_keys(int d){
    unsigned char cert[16385]={0},key[8193]={0};
    int nc=pa_read(d,"fullchain.pem",cert,sizeof(cert)-1);
    int nk=pa_read(d,"key.pem",key,sizeof(key)-1);
    int ok=0;
    mbedtls_entropy_init(&pa_tls.entropy);
    mbedtls_ctr_drbg_init(&pa_tls.rng);
    mbedtls_ssl_config_init(&pa_tls.conf);
    mbedtls_pk_init(&pa_tls.key);
    mbedtls_x509_crt_init(&pa_tls.cert);
    if(nc<=0||nk<=0||memchr(cert,0,nc)||memchr(key,0,nk)||psa_crypto_init()!=PSA_SUCCESS)goto out;
    pa_shared_crypto=1;
    if(mbedtls_ctr_drbg_seed(&pa_tls.rng,mbedtls_entropy_func,&pa_tls.entropy,(const unsigned char *)"cc2-panel",9)||
       mbedtls_x509_crt_parse(&pa_tls.cert,cert,(size_t)nc+1)||
       mbedtls_pk_parse_key(&pa_tls.key,key,(size_t)nk+1,NULL,0,mbedtls_ctr_drbg_random,&pa_tls.rng)||
       mbedtls_pk_check_pair(&pa_tls.cert.pk,&pa_tls.key,mbedtls_ctr_drbg_random,&pa_tls.rng)||
       mbedtls_ssl_config_defaults(&pa_tls.conf,MBEDTLS_SSL_IS_SERVER,MBEDTLS_SSL_TRANSPORT_STREAM,
                                  MBEDTLS_SSL_PRESET_DEFAULT))goto out;
    mbedtls_ssl_conf_rng(&pa_tls.conf,mbedtls_ctr_drbg_random,&pa_tls.rng);
    mbedtls_ssl_conf_min_tls_version(&pa_tls.conf,MBEDTLS_SSL_VERSION_TLS1_2);
    static const int suites[]={MBEDTLS_TLS1_3_AES_128_GCM_SHA256,MBEDTLS_TLS1_3_CHACHA20_POLY1305_SHA256,
        MBEDTLS_TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256,MBEDTLS_TLS_ECDHE_RSA_WITH_AES_128_GCM_SHA256,0};
    mbedtls_ssl_conf_ciphersuites(&pa_tls.conf,suites);
    ok=!mbedtls_ssl_conf_own_cert(&pa_tls.conf,&pa_tls.cert,&pa_tls.key);
out:
    mbedtls_platform_zeroize(key,sizeof(key));
    return ok;
}
static int pa_start(void){
    int d=pa_open_dir();
    pa.mode=pa_load(d,&pa.user);
    if(pa.mode==PA_ABSENT)return -1;
    int ok=pa.mode!=PA_BROKEN&&pa_keys(d);
    if(d>=0)close(d);
    int fd=ok?socket(AF_INET,SOCK_STREAM|SOCK_CLOEXEC,0):-1;
    if(fd>=0){
        int one=1;
        setsockopt(fd,SOL_SOCKET,SO_REUSEADDR,&one,sizeof(one));
        struct sockaddr_in a;
        memset(&a,0,sizeof(a));
        a.sin_family=AF_INET;
        a.sin_port=htons(CC2_TLS_PORT);
        a.sin_addr.s_addr=htonl(INADDR_ANY);
#ifdef CC2_ACCESS_TEST
        a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
#endif
        if(fd<FD_SETSIZE&&!bind(fd,(struct sockaddr *)&a,sizeof(a))&&!listen(fd,8))return fd;
        close(fd);
    }
    if(pa.mode!=PA_READY)pa.mode=PA_BROKEN;
    fprintf(stderr,"Panel HTTPS unavailable. Check private access settings locally.\n");
    return -1;
}
#endif
