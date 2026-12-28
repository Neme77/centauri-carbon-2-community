#ifndef CC2_PANEL_ENDPOINT_H
#define CC2_PANEL_ENDPOINT_H
/* Snapshot real addresses at accept(). No Forwarded header is authoritative.
 * Only valid for the duration of a dispatch on the main event loop. */
struct pa_link { int secure; struct sockaddr_in local,peer; };
static _Thread_local struct pa_link pa_current;
static int pa_shared_crypto;
static int pa_endpoint(int fd,struct sockaddr *a,socklen_t *n,int peer){
    if(!pa_current.secure)return peer?getpeername(fd,a,n):getsockname(fd,a,n);
    if(*n<sizeof(struct sockaddr_in))return -1;
    *n=sizeof(struct sockaddr_in);
    memcpy(a,peer?&pa_current.peer:&pa_current.local,*n);
    return 0;
}
#endif
