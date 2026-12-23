/* Durable publication primitive for a separately qualified migration.
 * The caller owns the maintenance/lifecycle locks and has qualified the
 * source state and destination restoration profile. This primitive neither
 * interprets nor rewrites lifecycle history and never accesses a device.
 * Not a standalone installer. All names are relative to one private parent.
 */
#ifndef CC2_COMPONENT_EXCHANGE_H
#define CC2_COMPONENT_EXCHANGE_H
#include <dirent.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/vfs.h>
#include "sha256.h"

struct cx_entry { const char *name; const char *sha; mode_t mode; };
struct cx_tree { const struct cx_entry *entries; size_t count; };
#ifndef CX_FAULT
#define CX_FAULT(point) ((void)0)
#endif
static int cx_name(const char *name) {
    return name && *name && strlen(name)<128 && !strchr(name,'/') &&
        strcmp(name,".") && strcmp(name,"..");
}
static int cx_private(int fd, int directory) {
    struct stat st;
    return fd>=0 && !fstat(fd,&st) && st.st_uid==0 && !(st.st_mode&077) &&
        (directory ? S_ISDIR(st.st_mode) : S_ISREG(st.st_mode) && st.st_nlink==1);
}
/* Open each path segment separately: O_NOFOLLOW on the final file alone does
 * not prevent an intermediate directory from being a symbolic link. */
static int cx_open(int root, const char *path, int directory) {
    char copy[512];
    if (!path || !*path || strlen(path)>=sizeof(copy)) return -1;
    memcpy(copy,path,strlen(path)+1);
    int at=dup(root); if(at<0)return -1;
    char *part=copy;
    for (;;) {
        char *slash=strchr(part,'/');
        if(slash)*slash=0;
        if(!cx_name(part)){close(at);return -1;}
        int want_dir=slash!=NULL || directory;
        int next=openat(at,part,O_RDONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK|
                        (want_dir?O_DIRECTORY:0));
        close(at);
        if(!cx_private(next,want_dir)){if(next>=0)close(next);return -1;}
        if(!slash)return next;
        at=next;part=slash+1;
    }
}
static const struct cx_entry *cx_find(const struct cx_tree *tree,const char *name) {
    const struct cx_entry *found=NULL;
    for(size_t i=0;i<tree->count;i++)if(!strcmp(tree->entries[i].name,name)) {
        if(found)return NULL;
        found=&tree->entries[i];
    }
    return found;
}
static int cx_inventory(int root,int fd,const char *prefix,const struct cx_tree *tree,
                        size_t *seen,int durable,unsigned depth) {
    if(depth>8)return 0;
    int copy=openat(fd,".",O_RDONLY|O_DIRECTORY|O_CLOEXEC);
    if(copy<0)return 0;
    DIR *dir=fdopendir(copy);if(!dir){close(copy);return 0;}
    int okay=1;struct dirent *entry;
    errno=0;
    while((entry=readdir(dir))) {
        if(!strcmp(entry->d_name,".")||!strcmp(entry->d_name,".."))continue;
        char name[512];int n=snprintf(name,sizeof(name),"%s%s%s",prefix,*prefix?"/":"",entry->d_name);
        if(n<=0||(size_t)n>=sizeof(name)){okay=0;break;}
        const struct cx_entry *expected=cx_find(tree,name);
        if(!expected){okay=0;break;}
        int is_dir=expected->sha==NULL;
        int item=cx_open(root,name,is_dir);struct stat st;char hash[65];
        okay=item>=0 && !fstat(item,&st) && (st.st_mode&07777)==expected->mode;
        if(okay) {
            (*seen)++;
            if(is_dir)okay=cx_inventory(root,item,name,tree,seen,durable,depth+1);
            else okay=st.st_size>=0 && (uint64_t)st.st_size<=67108864u &&
                sha256_fd(item,hash) && !strcmp(hash,expected->sha);
        }
        if(okay&&durable)okay=!fsync(item);
        if(item>=0)close(item);
        if(!okay)break;
        errno=0;
    }
    if(!entry&&errno)okay=0;
    if(closedir(dir))okay=0;
    return okay;
}
static int cx_matches(int parent,const char *name,const struct cx_tree *tree,int durable) {
    int fd=cx_open(parent,name,1);size_t seen=0;struct stat st;
    int okay=fd>=0 && !fstat(fd,&st) && (st.st_mode&07777)==0700 &&
        cx_inventory(fd,fd,"",tree,&seen,durable,0) && seen==tree->count;
    if(okay&&durable)okay=!fsync(fd);
    if(fd>=0)close(fd);
    return okay;
}
static int cx_absent(int parent,const char *name) {
    struct stat st;return fstatat(parent,name,&st,AT_SYMLINK_NOFOLLOW)<0 && errno==ENOENT;
}
/* Returns success only after both active and archived bytes are verified and
 * the directory entry changes are durable. No file or directory is deleted.
 * Recovery classifies bytes, not an uncommitted progress marker. */
static int cx_exchange(int parent,const char *active,const char *stage,const char *archive,
                       const struct cx_tree *before,const struct cx_tree *after) {
    struct statfs fs;struct stat st;
    if(parent<0||fstat(parent,&st)||!S_ISDIR(st.st_mode)||st.st_uid!=0||(st.st_mode&022)||
       !cx_name(active)||!cx_name(stage)||!cx_name(archive)||
       !strcmp(active,stage)||!strcmp(active,archive)||!strcmp(stage,archive)||
       fstatfs(parent,&fs)||(unsigned long)fs.f_type==0x01021994ul||
       (unsigned long)fs.f_type==0x858458f6ul)return 0;
    if(cx_matches(parent,active,after,0)) {
        if(cx_absent(parent,stage)&&cx_matches(parent,archive,before,0))return !fsync(parent);
        if(!cx_absent(parent,archive)||!cx_matches(parent,stage,before,0))return 0;
    } else {
        if(!cx_absent(parent,archive)||!cx_matches(parent,active,before,1)||
           !cx_matches(parent,stage,after,1)||fsync(parent))return 0;
        CX_FAULT("before_exchange");
        if(syscall(SYS_renameat2,parent,stage,parent,active,2u))return 0;
        CX_FAULT("after_exchange");
        if(fsync(parent))return 0;
        CX_FAULT("after_exchange_sync");
    }
    if(!cx_matches(parent,active,after,0)||!cx_matches(parent,stage,before,0))return 0;
    if(syscall(SYS_renameat2,parent,stage,parent,archive,1u))return 0;
    CX_FAULT("after_archive");
    if(fsync(parent))return 0;
    CX_FAULT("after_archive_sync");
    return cx_matches(parent,active,after,0)&&cx_matches(parent,archive,before,0);
}
#endif
