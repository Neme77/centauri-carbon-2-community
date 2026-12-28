/* Check the address passed by the ARM code without creating any socket. */
#define _GNU_SOURCE
#include <sys/socket.h>
#include <arpa/inet.h>
#include <assert.h>
#include <string.h>
#include <stdio.h>
static int calls;
static int fake_socket(int family,int flags,int protocol){
    assert(family==AF_INET && flags==(SOCK_STREAM|SOCK_CLOEXEC|SOCK_NONBLOCK) && !protocol);
    calls++;
    return 17;
}
static int fake_connect(int fd,const struct sockaddr *p,socklen_t size){
    assert(fd==17 && size==sizeof(struct sockaddr_in));
    struct sockaddr_in expect;
    memset(&expect,0,sizeof(expect));
    expect.sin_family=AF_INET;
    expect.sin_port=htons(8883);
    assert(inet_pton(AF_INET,"172.20.30.40",&expect.sin_addr)==1);
    assert(!memcmp(p,&expect,size));
    calls++;
    return 0;
}
#define socket fake_socket
#define connect fake_connect
#include "../src/ha_transport.h"
#undef socket
#undef connect
int main(void){
    struct ha_io io={0};
    assert(!ha_open(&io,"127.0.0.1",1883) && !ha_open(&io,"224.0.0.1",1883) && !calls);
    assert(ha_open(&io,"172.20.30.40",8883) && calls==2 && io.net.fd==17);
    puts("HA_TARGET_OK");
    return 0;
}
