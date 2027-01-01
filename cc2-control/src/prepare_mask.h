/* SPDX-License-Identifier: GPL-3.0-or-later
 * Native Prepare on the classic Community display. Only the working copy
 * on UDISK can change. /opt/inst remains the verified rollback source. */
#ifndef CC2_PREPARE_MASK_H
#define CC2_PREPARE_MASK_H
#include "sha256.h"
#include "prepare_mask_png.h"
#include <sys/stat.h>

#define PREPARE_NAME "ctrl_prepare_ctl_disable.png"
#define PREPARE_LOCK ".cc2-display-install.lock"

static int prepare_dir(int parent, const char *name) {
    int fd=openat(parent,name,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
    struct stat st;
    if(fd<0) return -1;
    if(!fstat(fd,&st) && st.st_uid==geteuid() && st.st_gid==getegid() && !(st.st_mode&0002)) return fd;
    close(fd);
    return -1;
}

static int prepare_theme(int parent, int active) {
    int images=prepare_dir(parent,"images");
    if(images<0) return -1;
    static const char expected[]="/opt/usr/images/theme_default";
    char link[sizeof(expected)];
    ssize_t n=active ? readlinkat(images,"current_theme",link,sizeof(link)) : -1;
    int valid=!active || (n==(ssize_t)sizeof(expected)-1 && !memcmp(link,expected,sizeof(expected)-1)) ||
        (n==(ssize_t)sizeof("theme_default")-1 && !memcmp(link,"theme_default",sizeof("theme_default")-1));
    int dir=valid ? prepare_dir(images,"theme_default") : -1;
    close(images);
    return dir;
}

/* Return 0 for the original, 1 for this panel's mask, -1 for any other
 * content. Bound the read, including for unexpected devices and links. */
static int prepare_read(int dir, const char *name, unsigned char buf[2048], size_t *size) {
    int fd=openat(dir,name,O_RDONLY|O_NONBLOCK|O_NOFOLLOW|O_CLOEXEC);
    if(fd<0) return -1;
    struct stat st;
    int valid=!fstat(fd,&st) && S_ISREG(st.st_mode) && st.st_nlink==1 &&
        st.st_uid==geteuid() && st.st_gid==getegid() && (st.st_mode&07777)==0644 &&
        st.st_size>0 && st.st_size<2048;
    ssize_t n=valid ? read(fd,buf,2048) : -1;
    close(fd);
    if(!valid || n<=0 || n!=st.st_size) return -1;
    *size=(size_t)n;
    sha256_state h;
    char digest[65];
    sha256_init(&h);
    sha256_update(&h,buf,*size);
    sha256_hex(&h,digest);
    if(!strcmp(digest,PREPARE_ORIGINAL)) return 0;
    return !strcmp(digest,PREPARE_DIMMED) ? 1 : -1;
}

/* The caller owns the same directory lock as the stock-style kit. Stage,
 * verify and sync before a single atomic rename on the same filesystem. */
static int prepare_publish(int dir, int want, const unsigned char *data, size_t size) {
    const char *tmp=".cc2-prepare-mask.next";
    int fd=openat(dir,tmp,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);
    if(fd<0) return -1;
    int ok=write(fd,data,size)==(ssize_t)size && !fchmod(fd,0644) && !fsync(fd);
    if(close(fd)) ok=0;
    unsigned char check[2048];
    size_t bytes;
    if(!ok || prepare_read(dir,tmp,check,&bytes)!=want ||
       prepare_read(dir,PREPARE_NAME,check,&bytes)!=1-want ||
       renameat(dir,tmp,dir,PREPARE_NAME)) {
        unlinkat(dir,tmp,0);
        return -1;
    }
    /* Distinguish a post-rename failure. Only our own freshly installed,
     * verified image can be replaced during compensation. */
    return !fsync(dir) && prepare_read(dir,PREPARE_NAME,check,&bytes)==want ? want : -2;
}

/* -1 is inspection only. Never follow current_theme as a path. */
static int prepare_access(int opt, int want) {
    if(want < -1 || want > 1) return -1;
    int usr=prepare_dir(opt,"usr");
    if(usr<0) return -1;
    int result=-1,locked=0,live=-1,base=-1;
    struct stat guard;
    if(want>=0) {
        if(mkdirat(usr,PREPARE_LOCK,0700)) {
            if(errno==EEXIST) result=-3;
            goto done;
        }
        locked=1;
#ifdef PREPARE_WRITE_ALLOWED
        if(!PREPARE_WRITE_ALLOWED()) goto done;
#endif
    } else if(!fstatat(usr,PREPARE_LOCK,&guard,AT_SYMLINK_NOFOLLOW)) {
        result=-3;
        goto done;
    } else if(errno!=ENOENT) goto done;
    int inst=prepare_dir(opt,"inst");
    if(inst<0) goto done;
    base=prepare_theme(inst,0);
    close(inst);
    live=prepare_theme(usr,1);
    unsigned char original[2048], current[2048];
    size_t bytes, unused;
    if(base<0 || live<0 || prepare_read(base,PREPARE_NAME,original,&bytes)!=0) goto done;
    int state=prepare_read(live,PREPARE_NAME,current,&unused);
    if(want==-1) result=state;
    else if(state==1-want) {
        result=prepare_publish(live,want,want ? prepare_png : original,want ? sizeof(prepare_png) : bytes);
        if(result==-2) {
            /* The old bytes were verified before staging. Never overwrite an
             * unknown live image, including a concurrent theme replacement. */
            unsigned char after[2048];
            size_t n;
            if(prepare_read(live,PREPARE_NAME,after,&n)==want)
                (void)prepare_publish(live,state,current,unused);
            result=-1;
        }
    }
done:
    if(live>=0) close(live);
    if(base>=0) close(base);
    if(locked && unlinkat(usr,PREPARE_LOCK,AT_REMOVEDIR)) result=-1;
    close(usr);
    return result;
}
#endif
