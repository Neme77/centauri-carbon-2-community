/* R4.13. Only the managed host guard is replaceable. No device I/O.
 * One private archive per old digest; never replace the user's evidence. */
#define _GNU_SOURCE
#include <sys/stat.h>
#include <unistd.h>
#include <sys/file.h>
#include <fcntl.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "sha256.h"
#define NAME "libcc2-rfid.so"
#define HASH "f8f731bd44550739c8773089df3b15b7e155c298df2737b4b2a12132fa6f6f96"
#ifndef ROOT
#define ROOT ""
#endif
static int file_at(int d,const char *name,int src) {
    int fd=openat(d,name,O_RDONLY|O_CLOEXEC|O_NONBLOCK|O_NOFOLLOW);
    if(fd<0) return -1;
    struct stat s;
    if(fstat(fd,&s)||!S_ISREG(s.st_mode)||s.st_nlink!=1||s.st_uid!=0||s.st_gid!=0||
       (s.st_mode&022)||s.st_size>8*1024*1024||(src&&s.st_size!=20124)){
        close(fd); errno=EPERM; return -1;
    }
    return fd;
}
static int same(int fd,const char *hash){
    char sum[65];
    return fd>=0&&lseek(fd,0,SEEK_SET)==0&&sha256_fd(fd,sum)&&!strcmp(sum,hash);
}
static int copy_to(int d,int from,const char *name,const char *hash) {
    int fd=openat(d,name,O_RDWR|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);
    if(fd<0)return 0;
    unsigned char b[8192];ssize_t n;
    int ok=lseek(from,0,SEEK_SET)==0;
    while(ok) {
        do n=read(from,b,sizeof b);while(n<0&&errno==EINTR);
        if(n<=0){ok=n==0;break;}
        ssize_t pos=0;
        while(pos<n){
            ssize_t w=write(fd,b+pos,(size_t)(n-pos));
            if(w<0&&errno==EINTR)continue;
            if(w<=0){ok=0;break;}pos+=w;
        }
    }
    ok=ok&&!fsync(fd)&&same(fd,hash);
    if(close(fd))ok=0;
    if(!ok)unlinkat(d,name,0);
    return ok;
}
int main(void){
    umask(077);
    if(geteuid()!=0)return 125;
    struct stat st,orig,now;
    int d=open(ROOT "/opt/usr/cc2-rfid",O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
    if(d<0||flock(d,LOCK_EX|LOCK_NB)||fstat(d,&st)||st.st_uid||st.st_gid||(st.st_mode&077))return 125;
    int old=file_at(d,NAME,0);
    if(old<0&&errno!=ENOENT)return 125;
    if(old>=0&&fstat(old,&orig))return 125;
    if(old>=0&&same(old,HASH)&&(orig.st_mode&07777)==0600)return 0;
    int src=file_at(AT_FDCWD,ROOT "/rom/opt/inst/cc2-printer-extensions13/" NAME,1);
    if(!same(src,HASH))return 125;
    char tmp[80],bak[136],sum[65];
    snprintf(tmp,sizeof tmp,".guard-%ld.partial",(long)getpid());
    if(old>=0){
        if(lseek(old,0,SEEK_SET)!=0||!sha256_fd(old,sum))return 125;
        snprintf(bak,sizeof bak,".previous-%04o-%s.so",(unsigned)(orig.st_mode&07777),sum);
        int prior=file_at(d,bak,0);
        if(prior>=0){if(!same(prior,sum))return 125;close(prior);}
        else if(errno!=ENOENT||!copy_to(d,old,tmp,sum)||linkat(d,tmp,d,bak,0)||unlinkat(d,tmp,0))return 125;
        if(fsync(d))return 125;
    }
    if(!copy_to(d,src,tmp,HASH))return 125;
    if(old>=0){
        if(fstatat(d,NAME,&now,AT_SYMLINK_NOFOLLOW)||orig.st_ino!=now.st_ino||orig.st_dev!=now.st_dev||
           now.st_nlink!=1||!same(old,sum)||renameat(d,tmp,d,NAME))return 125;
    }else if(linkat(d,tmp,d,NAME,0)||unlinkat(d,tmp,0))return 125;
    if(fsync(d)||!same(file_at(d,NAME,1),HASH))return 125;
    puts("R413_HOST_GUARD_PUBLISHED");
    return 0;
}
