/* Recognise only the installed, pinned panel supervisor. No hardware actions.
 * An additional process is not ignored by name: its exact executable path,
 * private root-owned ancestry, inode, permissions and digest must all match.
 */
#ifndef CC2_SUPERVISOR_PROCESS_H
#define CC2_SUPERVISOR_PROCESS_H
#include "qualified_directory.h"
#ifndef SC_MANAGER_ROOT
#define SC_MANAGER_ROOT "/opt/usr/cc2-managed-bell-v1"
#endif
#ifndef SC_MANAGER_SHA_444
#define SC_MANAGER_SHA_444 "64b6114bb9f4c7cbcfa79081b7a56ec1f383b1c63356dedcd9f45c5c40f5c66f"
#endif
#ifndef SC_MANAGER_SHA_07
#define SC_MANAGER_SHA_07 "9e3d90541071eaefec7d44e4f0f8faa9053ce2f470cd30abe691f4a0341d9202"
#endif
#ifndef SC_MANAGER_SHA_HU
#define SC_MANAGER_SHA_HU "918b5cb987a17bcf12bee8042e88cf3f0f4f46b63b52dbb256c234eb7a8beb91"
#endif
static int sc_manager_directory(void){
    char path[512];size_t size=strlen(SC_MANAGER_ROOT);
    if(!size||size>=sizeof(path)||SC_MANAGER_ROOT[0]!='/')return -1;
    memcpy(path,SC_MANAGER_ROOT,size+1);
    int current=open("/",O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
    if(current<0)return -1;
    char *save=NULL;size_t current_length=0;
    for(char *part=strtok_r(path+1,"/",&save);part;part=strtok_r(NULL,"/",&save)){
        if(!strcmp(part,".")||!strcmp(part,"..")){close(current);return -1;}
        struct stat parent;
        if(fstat(current,&parent)||!qg_directory(&parent,SC_MANAGER_ROOT,current_length)){
            close(current);return -1;
        }
        int next=openat(current,part,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
        close(current);if(next<0)return -1;current=next;
        current_length=(size_t)(part-path)+strlen(part);
    }
    struct stat st;
    if(fstat(current,&st)||!qg_directory(&st,SC_MANAGER_ROOT,current_length)){
        close(current);return -1;
    }
    return current;
}
static int sc_manager_file(int fd,struct stat *st){
    return fd>=0&&!fstat(fd,st)&&S_ISREG(st->st_mode)&&st->st_uid==0&&st->st_nlink==1&&
        ((st->st_mode&07777)==0700||(st->st_mode&07777)==0755);
}
static int sc_supervisor_process(const char *proc_exe){
    int directory=sc_manager_directory();if(directory<0)return 0;
    int installed=openat(directory,"cc2-control",O_RDONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK);
    close(directory);
    /* Follow only the constructed kernel /proc/PID/exe link, as in the
     * existing panel identity guard; never an untrusted filesystem symlink. */
    int live=open(proc_exe,O_RDONLY|O_CLOEXEC|O_NONBLOCK);
    struct stat a,b;char expected[65],actual[65];
    int okay=sc_manager_file(installed,&a)&&sc_manager_file(live,&b)&&
        a.st_dev==b.st_dev&&a.st_ino==b.st_ino&&a.st_size==b.st_size&&
        sha256_fd(installed,expected)&&sha256_fd(live,actual)&&!strcmp(expected,actual)&&
        (!strcmp(expected,SC_MANAGER_SHA_444)||!strcmp(expected,SC_MANAGER_SHA_07)||!strcmp(expected,SC_MANAGER_SHA_HU));
    if(installed>=0)close(installed);
    if(live>=0)close(live);
    return okay;
}
#endif
