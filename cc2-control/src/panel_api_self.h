/* App-side counterpart of the coordinator adapter. Read-only; no activation,
 * repair, migration or implicit fallback on malformed records. */
#ifndef CC2_PANEL_API_SELF_H
#define CC2_PANEL_API_SELF_H
#include "sha256.h"
#ifndef PANEL_SELF_EXE
#define PANEL_SELF_EXE "/proc/self/exe"
#endif
/* One check hashes the running program seven times, about half a second on the
 * CC2. Its digest is kept while the file is provably the same: it is the program
 * this process runs, which the kernel does not let anyone write to, and device,
 * inode, size, mtime and ctime are unchanged. Any other file is hashed each time.
 * The owner, mode, link, contract and slot checks around it always run. */
static struct {int valid;struct stat file;char digest[65];} panel_self_known;
static void panel_self_forget(void){panel_self_known.valid=0;}
static int panel_self_same(const struct stat *a,const struct stat *b){
    return a->st_dev==b->st_dev&&a->st_ino==b->st_ino&&a->st_size==b->st_size&&
        a->st_mtim.tv_sec==b->st_mtim.tv_sec&&a->st_mtim.tv_nsec==b->st_mtim.tv_nsec&&
        a->st_ctim.tv_sec==b->st_ctim.tv_sec&&a->st_ctim.tv_nsec==b->st_ctim.tv_nsec;
}
static int panel_self_sha256(int fd,char out[65]){
    struct stat file,running,after;
    int own=!fstat(fd,&file)&&!stat(PANEL_SELF_EXE,&running)&&panel_self_same(&file,&running);
    if(own&&panel_self_known.valid&&panel_self_same(&file,&panel_self_known.file)){
        memcpy(out,panel_self_known.digest,65);return 1;
    }
    if(!sha256_fd(fd,out))return 0;
    if(own&&!fstat(fd,&after)&&panel_self_same(&file,&after)){
        panel_self_known.file=file;memcpy(panel_self_known.digest,out,65);panel_self_known.valid=1;
    }
    return 1;
}
/* The shared contract headers stay identical to the coordinator's copies. */
#define sha256_fd panel_self_sha256
#include "panel-api/panel_process.h"
#include "panel-api/panel_slots.h"
#undef sha256_fd
#ifndef PC_ROOT
#define PC_ROOT "/opt/usr/cc2-panel-releases"
#endif
static int panel_api_self(const char *digest){
    int root=open(PC_ROOT,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
    if(root<0)return 0;
    char active[65];int okay=ps_service_ready(root,active)&&!strcmp(active,digest);
    int slot=-1,proc=-1;
    if(okay){
        slot=openat(root,active,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
        proc=open("/proc",O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
        struct pc_process identity;
        okay=slot>=0&&proc>=0&&pc_process_read(slot,proc,getpid(),&identity)&&
            !strcmp(identity.contract.app_sha,digest);
    }
    if(slot>=0)close(slot);
    if(proc>=0)close(proc);
    char last[65];
    okay=okay&&ps_service_ready(root,last)&&!strcmp(active,last);
    close(root);return okay;
}
#endif
