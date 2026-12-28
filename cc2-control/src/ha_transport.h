/* The broker has its own outbound connection. Only the HA thread may use it.
 * No DNS or fallback to a plaintext transport. All waits are interruptible. */
#ifndef CC2_HA_TRANSPORT_H
#define CC2_HA_TRANSPORT_H
#include "ha_settings.h"
#include <poll.h>
#include <time.h>
#include <stdatomic.h>
#include <sys/socket.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>
#include <psa/crypto.h>

struct ha_tls {
    mbedtls_ssl_context ssl;
    mbedtls_ssl_config config;
    mbedtls_x509_crt roots;
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context random;
};
struct ha_io {
    mbedtls_net_context net;
    struct ha_tls *tls;
    atomic_int *stop;
    unsigned char rx[HA_RX_MAX];
    size_t used;
};
static long long ha_ms(void) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC,&now);
    return 1000LL*now.tv_sec+now.tv_nsec/1000000;
}
static void ha_io_close(struct ha_io *io) {
    struct ha_tls *t=io->tls;
    if(t){
        mbedtls_ssl_free(&t->ssl);
        mbedtls_ssl_config_free(&t->config);
        mbedtls_x509_crt_free(&t->roots);
        mbedtls_ctr_drbg_free(&t->random);
        mbedtls_entropy_free(&t->entropy);
        /* Optional panel TLS shares the PSA pools throughout the process. */
#if CC2_PANEL_ACCESS
        if(!pa_shared_crypto)
#endif
            mbedtls_psa_crypto_free();
        free(t);
        io->tls=NULL;
    }
    if(io->net.fd>=0)close(io->net.fd);
    io->net.fd=-1;
}
static int ha_wait(struct ha_io *io,short events,long long until) {
    while(!io->stop || !atomic_load(io->stop)){
        long long left=until-ha_ms();
        if(left<=0)return 0;
        struct pollfd p={.fd=io->net.fd,.events=events};
        int r=poll(&p,1,left>200?200:(int)left);
        if(r>0)return (p.revents&events)?1:-1;
        if(r<0 && errno!=EINTR)return -1;
    }
    return -1;
}
static int ha_open(struct ha_io *io,const char *ip,unsigned short port) {
    struct sockaddr_in addr;
    memset(&addr,0,sizeof(addr));
    addr.sin_family=AF_INET;
    addr.sin_port=htons(port);
    if(!ha_private_ip(ip) || inet_pton(AF_INET,ip,&addr.sin_addr)!=1)return 0;
    io->net.fd=socket(AF_INET,SOCK_STREAM|SOCK_CLOEXEC|SOCK_NONBLOCK,0);
    if(io->net.fd<0)return 0;
    if(!connect(io->net.fd,(struct sockaddr *)&addr,sizeof(addr)))return 1;
    int err;
    socklen_t len=sizeof(err);
    return errno==EINPROGRESS && ha_wait(io,POLLOUT,ha_ms()+4000)==1 &&
        !getsockopt(io->net.fd,SOL_SOCKET,SO_ERROR,&err,&len) && !err;
}
static int ha_wait_ssl(struct ha_io *io,int r,long long until) {
    if(r==MBEDTLS_ERR_SSL_WANT_READ)return ha_wait(io,POLLIN,until);
    if(r==MBEDTLS_ERR_SSL_WANT_WRITE)return ha_wait(io,POLLOUT,until);
    return -1;
}
static int ha_handshake(struct ha_io *io,const char *name,const char *ca) {
    struct ha_tls *t=io->tls=calloc(1,sizeof(*t));
    if(!t)return 0;
    mbedtls_ssl_init(&t->ssl);
    mbedtls_ssl_config_init(&t->config);
    mbedtls_x509_crt_init(&t->roots);
    mbedtls_ctr_drbg_init(&t->random);
    mbedtls_entropy_init(&t->entropy);
    if(
#if CC2_PANEL_ACCESS
       (!pa_shared_crypto && psa_crypto_init()!=PSA_SUCCESS) ||
#else
       psa_crypto_init()!=PSA_SUCCESS ||
#endif
       mbedtls_ctr_drbg_seed(&t->random,mbedtls_entropy_func,&t->entropy,(const unsigned char *)"cc2-ha",6) ||
       mbedtls_x509_crt_parse(&t->roots,(const unsigned char *)ca,strlen(ca)+1) ||
       mbedtls_ssl_config_defaults(&t->config,MBEDTLS_SSL_IS_CLIENT,MBEDTLS_SSL_TRANSPORT_STREAM,
                                  MBEDTLS_SSL_PRESET_DEFAULT))return 0;
    mbedtls_ssl_conf_authmode(&t->config,MBEDTLS_SSL_VERIFY_REQUIRED);
    mbedtls_ssl_conf_ca_chain(&t->config,&t->roots,NULL);
    mbedtls_ssl_conf_rng(&t->config,mbedtls_ctr_drbg_random,&t->random);
    if(mbedtls_ssl_setup(&t->ssl,&t->config) || mbedtls_ssl_set_hostname(&t->ssl,name))return 0;
    mbedtls_ssl_set_bio(&t->ssl,&io->net,mbedtls_net_send,mbedtls_net_recv,NULL);
    long long end=ha_ms()+8000;
    int r;
    while((r=mbedtls_ssl_handshake(&t->ssl))!=0)
        if(ha_wait_ssl(io,r,end)!=1)return 0;
    return mbedtls_ssl_get_verify_result(&t->ssl)==0;
}
static int ha_send(struct ha_io *io,const unsigned char *p,size_t n,long long until) {
    while(n){
        if((io->stop && atomic_load(io->stop)) || ha_ms()>=until)return 0;
        int r=io->tls?mbedtls_ssl_write(&io->tls->ssl,p,n):mbedtls_net_send(&io->net,p,n);
        if(r>0){p+=r;n-=(size_t)r;}
        else if(ha_wait_ssl(io,r,until)!=1)return 0;
    }
    return 1;
}
static enum ha_input ha_receive(struct ha_io *io,long long until) {
    for(;;){
        size_t used;
        enum ha_input event=ha_parse(io->rx,io->used,&used);
        if(event!=HA_MORE){
            io->used-=used;
            memmove(io->rx,io->rx+used,io->used);
            return event;
        }
        if(io->used==sizeof(io->rx))return HA_INVALID;
        unsigned char *buf=io->rx+io->used;
        size_t cap=sizeof(io->rx)-io->used;
        int r=io->tls?mbedtls_ssl_read(&io->tls->ssl,buf,cap):mbedtls_net_recv(&io->net,buf,cap);
        if(r>0){io->used+=(size_t)r;continue;}
        int wait=ha_wait_ssl(io,r,until);
        if(wait!=1)return wait==0?HA_MORE:HA_INVALID;
    }
}
#endif
