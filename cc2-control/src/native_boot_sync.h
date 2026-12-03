/* Read-only boot dependency, not firmware/idle authorization. The immutable
 * launcher and the existing coordinator retain their complete hash gates.
 * No process is executed, signalled or changed by this header. */
#ifndef CC2_NATIVE_BOOT_SYNC_H
#define CC2_NATIVE_BOOT_SYNC_H
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/vfs.h>
#include <unistd.h>

#ifndef NB_PROC_ROOT
#define NB_PROC_ROOT "/proc"
#endif
#ifndef NB_NATIVE_PRIMARY
#define NB_NATIVE_PRIMARY "/opt/usr/cc2-reactor-runtime-v2/elegoo_printer"
#endif
#ifndef NB_NATIVE_STOCK
#define NB_NATIVE_STOCK "/opt/bin/elegoo_printer"
#endif

struct nb_identity {pid_t pid;unsigned long long start;dev_t dev;ino_t ino;};

static inline int nb_trusted(const struct stat *s,int directory){
    return (directory?S_ISDIR(s->st_mode):S_ISREG(s->st_mode))&&s->st_uid==0&&
        !(s->st_mode&(S_IWOTH|S_ISUID|S_ISGID))&&
        (!(s->st_mode&S_IWGRP)||s->st_gid==0)&&
        (directory||(s->st_nlink==1&&(s->st_mode&S_IXUSR)));
}
static inline int nb_image(const char *path){
    char copy[PATH_MAX];size_t length=strlen(path);
    if(length<2||length>=sizeof(copy)||path[0]!='/')return -1;
    memcpy(copy,path,length+1);
    int parent=open("/",O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
    if(parent<0)return -1;
    struct stat s;
    if(fstat(parent,&s)||!nb_trusted(&s,1)){close(parent);return -1;}
    char *part=copy+1;
    for(;;){
        char *slash=strchr(part,'/');if(slash)*slash=0;
        if(!*part||!strcmp(part,".")||!strcmp(part,"..")){close(parent);return -1;}
        int next=openat(parent,part,O_RDONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK|
                        (slash?O_DIRECTORY:0));
        close(parent);
        if(next<0)return -1;
        if(fstat(next,&s)||!nb_trusted(&s,slash!=NULL)){close(next);return -1;}
        if(!slash)return next;
        parent=next;part=slash+1;
    }
}
static inline int nb_start(int directory,unsigned long long *start){
    char text[4096];int fd=openat(directory,"stat",O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
    if(fd<0)return 0;
    ssize_t n=read(fd,text,sizeof(text)-1);close(fd);
    if(n<=0||n==(ssize_t)sizeof(text)-1)return 0;
    text[n]=0;char *end=strrchr(text,')');
    if(!end||end[1]!=' '||!end[2])return 0;
    char *field=end+2;
    for(int number=3;number<=22;number++){
        char *space=strchr(field,' ');
        if(number==3&&(field[0]=='Z'||field[0]=='X'))return 0;
        if(number==22){
            if(*field<'0'||*field>'9')return 0;
            errno=0;char *tail=NULL;unsigned long long value=strtoull(field,&tail,10);
            if(errno||tail==field||(*tail!=' '&&*tail!='\n'&&*tail!=0)||!value)return 0;
            *start=value;return 1;
        }
        if(!space)return 0;
        field=space+1;
    }
    return 0;
}
/* 0: unrelated/disappeared process; 1: admitted native identity; -1: a native
 * image is present with an unknown path or unsafe/inconsistent identity. */
static inline int nb_process(int proc,const char *name,struct nb_identity *id){
    int directory=openat(proc,name,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
    if(directory<0)return 0;
    char path[PATH_MAX];ssize_t n=readlinkat(directory,"exe",path,sizeof(path)-1);
    if(n<=0||n==(ssize_t)sizeof(path)-1){close(directory);return 0;}
    path[n]=0;const char *base=strrchr(path,'/');base=base?base+1:path;
    if(strcmp(base,"elegoo_printer")&&strcmp(base,"elegoo_printer (deleted)")){
        close(directory);return 0;
    }
    int result=-1,image=-1,running=-1;struct stat ds,a,b,final;
    unsigned long long first=0,last=0;
    if(strcmp(path,NB_NATIVE_PRIMARY)&&strcmp(path,NB_NATIVE_STOCK))goto done;
    const char *selected=!strcmp(path,NB_NATIVE_PRIMARY)?NB_NATIVE_PRIMARY:NB_NATIVE_STOCK;
    if(fstat(directory,&ds)||ds.st_uid!=0||!nb_start(directory,&first))goto done;
    image=nb_image(path);if(image<0)goto done;
    /* Deliberately follow only this kernel-provided /proc exe link. */
    running=openat(directory,"exe",O_RDONLY|O_CLOEXEC);
    if(running<0||fstat(image,&a)||fstat(running,&b)||!nb_trusted(&b,0)||
       a.st_dev!=b.st_dev||a.st_ino!=b.st_ino||!nb_start(directory,&last)||first!=last)goto done;
    n=readlinkat(directory,"exe",path,sizeof(path)-1);
    if(n<=0||n==(ssize_t)sizeof(path)-1)goto done;
    path[n]=0;
    if(strcmp(path,selected)||fstatat(directory,"exe",&final,0)||
       final.st_dev!=b.st_dev||final.st_ino!=b.st_ino)goto done;
    id->pid=(pid_t)strtol(name,NULL,10);id->start=first;id->dev=b.st_dev;id->ino=b.st_ino;
    result=1;
done:
    if(image>=0)close(image);
    if(running>=0)close(running);
    close(directory);return result;
}
/* 0: wait without locks; 1: unique exec'd native; -1: refuse ambiguity. */
static inline int nb_native_probe(struct nb_identity *identity){
    int fd=open(NB_PROC_ROOT,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
    if(fd<0)return -1;
#ifndef NB_OFFLINE_FIXTURE
    struct statfs fs;
    if(fstatfs(fd,&fs)||(unsigned long)fs.f_type!=0x9fa0UL){close(fd);return -1;}
#endif
    DIR *directory=fdopendir(fd);if(!directory){close(fd);return -1;}
    unsigned count=0,entries=0;int result=0;struct dirent *entry;
    for(;;){
        errno=0;entry=readdir(directory);
        if(!entry){if(errno)result=-1;break;}
        if(++entries>4096){result=-1;break;}
        const char *p=entry->d_name;
        if(*p<'1'||*p>'9')continue;
        while(*p>='0'&&*p<='9')p++;
        if(*p)continue;
        errno=0;long pid=strtol(entry->d_name,NULL,10);
        if(errno||pid<1||pid>INT_MAX){result=-1;break;}
        struct nb_identity found;int state=nb_process(fd,entry->d_name,&found);
        if(state<0){result=-1;break;}
        if(state==1){if(++count!=1){result=-1;break;}*identity=found;result=1;}
    }
    closedir(directory);return result;
}
static inline int nb_native_same(const struct nb_identity *identity){
    struct nb_identity current;
    return nb_native_probe(&current)==1&&current.pid==identity->pid&&
        current.start==identity->start&&current.dev==identity->dev&&current.ino==identity->ino;
}
#endif
