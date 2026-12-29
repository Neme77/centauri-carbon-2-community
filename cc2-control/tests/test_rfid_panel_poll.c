/* What a page poll of the RFID lifecycle state costs, and that a cheap poll is still a fresh one.
 * The real slot, contract and process checks run on a private copy of the installed layout. The fixture
 * only replaces the owner (tests do not run as root) and /proc, and counts the program bytes read. */
#define _GNU_SOURCE
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/vfs.h>
#include <time.h>
#include <unistd.h>
static char root[200],native_root[256],api_root[256],panel_root[256],proc_root[256],self_exe[600],program[600];
static size_t program_read;
static int fixture_fstat(int fd,struct stat *st){int result=fstat(fd,st);if(!result)st->st_uid=0;return result;}
static int fixture_open(const char *path,int flags,...){
    if(!strcmp(path,"/proc"))path=proc_root;
    if(!strcmp(path,"/proc/self/exe"))path=self_exe;
    return open(path,flags);
}
static ssize_t fixture_read(int fd,void *data,size_t size){
    struct stat file,app;ssize_t got=read(fd,data,size);
    if(got>0&&!fstat(fd,&file)&&!stat(program,&app)&&file.st_dev==app.st_dev&&file.st_ino==app.st_ino)program_read+=(size_t)got;
    return got;
}
#define fstat fixture_fstat
#define open fixture_open
#define read fixture_read
#define PC_PROCESS_FIXTURE
#define PC_ROOT panel_root
#define PANEL_SELF_EXE self_exe
#define CC2_PANEL_ABI2 1
#define CC2_RFID_NATIVE_ROOT native_root
#define CC2_BASE_API_ROOT api_root
#define CC2_RFID_OWNER_UID 0
#define CC2_RFID_HELPER "unused"
#define CC2_RFID_HELPER_SHA "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
#define CC2_RF_DOWN ""
#define CC2_RF_UDS ""
#define CC2_RFID_READY ""
#include "../src/sha256.h"
#include "../src/rfid_runtime.h"
#undef fstat
#undef open
#undef read

#define PROGRAM_SIZE (1024*1024+17)
static unsigned char image[PROGRAM_SIZE];
static char digest[65],slot[512];

static void put(const char *directory,const char *name,const void *data,size_t size,mode_t mode){
    char path[1024];assert(snprintf(path,sizeof(path),"%s/%s",directory,name)<(int)sizeof(path));
    int fd=open(path,O_WRONLY|O_CREAT|O_TRUNC,mode);assert(fd>=0);
    assert(!fchmod(fd,mode)&&write(fd,data,size)==(ssize_t)size&&!close(fd));
}
static void drop(const char *directory,const char *name){
    char path[1024];assert(snprintf(path,sizeof(path),"%s/%s",directory,name)<(int)sizeof(path)&&!unlink(path));
}
static void journal(unsigned phase,uint64_t generation){
    unsigned char bytes[192]={0};memcpy(bytes,"CC2-CANVAS-LC1",14);bytes[16]=(unsigned char)phase;bytes[24]=(unsigned char)generation;bytes[32]=1;
    memcpy(bytes+48,"00000000-0000-0000-0000-000000000001",36);memset(bytes+84,0xbb,32);
    sha256_state h;char sum[65];sha256_init(&h);sha256_update(&h,bytes,128);sha256_hex(&h,sum);memcpy(bytes+128,sum,64);
    put(native_root,"lifecycle",bytes,sizeof(bytes),0600);
}
static void metadata(void){
    char text[1024];int n=snprintf(text,sizeof(text),
        "{\"protocol\":2,\"panel_api\":1,\"activation_sha256\":\"%064x\",\"coordinator_sha256\":\"%064x\",\"capture_sha256\":\"%064x\",\"profile_sha256\":\"%s\"}",
        3,1,2,"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb");
    put(api_root,"app-integration.json",text,(size_t)n,0600);
}
static void contract(void){
    char text[128];int n=snprintf(text,sizeof(text),"CC2-PANEL-ABI1\napi=1\nsha256=%s\n",digest);
    put(slot,"panel.contract",text,(size_t)n,0600);
}
static void selected(const char *id){char text[66];snprintf(text,sizeof(text),"%s\n",id);put(panel_root,"active",text,65,0600);}
/* File times have the resolution of the kernel tick. */
static void tick(void){struct timespec wait={0,30000000};nanosleep(&wait,NULL);}
/* A page asks every 3 s and the timer every 5 s, so each of them finds the 1 s cache expired. */
static rfid_runtime poll_state(void){rfid_runtime_checked=-2;return rfid_runtime_get(0);}
static size_t cost(int force){program_read=0;rfid_runtime_checked=-2;rfid_runtime mode=rfid_runtime_get(force);assert(mode.mode==1);return program_read;}

int main(int argc,char **argv){
    strcpy(root,"/tmp/cc2-rfid-poll-XXXXXX");assert(mkdtemp(root));
    snprintf(native_root,sizeof(native_root),"%s/native",root);snprintf(api_root,sizeof(api_root),"%s/api",root);
    snprintf(panel_root,sizeof(panel_root),"%s/panel",root);snprintf(proc_root,sizeof(proc_root),"%s/proc",root);
    for(size_t i=0;i<sizeof(image);i++)image[i]=(unsigned char)(i*2654435761u>>13);
    sha256_state h;sha256_init(&h);sha256_update(&h,image,sizeof(image));sha256_hex(&h,digest);
    snprintf(slot,sizeof(slot),"%s/%s",panel_root,digest);snprintf(program,sizeof(program),"%s/cc2-control",slot);
    char process[300],line[256];snprintf(process,sizeof(process),"%s/%ld",proc_root,(long)getpid());
    assert(!mkdir(native_root,0700)&&!mkdir(api_root,0700)&&!mkdir(panel_root,0700)&&!mkdir(slot,0700)&&
           !mkdir(proc_root,0700)&&!mkdir(process,0700));
    put(slot,"cc2-control",image,sizeof(image),0755);contract();selected(digest);metadata();journal(5,7);
    int n=snprintf(line,sizeof(line),"%ld (cc2-control) S 1 1 1 0 -1 0 0 0 0 0 0 0 0 0 20 0 1 0 4242 0\n",(long)getpid());
    put(process,"stat",line,(size_t)n,0600);
    snprintf(self_exe,sizeof(self_exe),"%s/exe",process);assert(!symlink(program,self_exe));

    rfid_runtime mode=poll_state();
    assert(mode.mode==1&&mode.active&&mode.phase==5&&mode.generation==7&&!strcmp(mode.app,digest));

    if(argc==3&&!strcmp(argv[1],"--time")){ /* measurement only, not part of the suite */
        int polls=atoi(argv[2]);struct timespec a,b;size_t bytes=0;
        clock_gettime(CLOCK_PROCESS_CPUTIME_ID,&a);
        for(int i=0;i<polls;i++)bytes+=cost(0);
        clock_gettime(CLOCK_PROCESS_CPUTIME_ID,&b);
        printf("%d polls, %.3f ms CPU per poll, %.1f program copies read per poll\n",polls,
               ((b.tv_sec-a.tv_sec)*1e3+(b.tv_nsec-a.tv_nsec)/1e6)/polls,(double)bytes/polls/PROGRAM_SIZE);
        return 0;
    }

    /* 1. A minute of one page (3 s) and of the timer (5 s) reads no program byte. It was seven whole reads each. */
    size_t minute=0;for(int i=0;i<20+12;i++)minute+=cost(0);
    printf("program bytes read in one simulated minute: %zu (program is %d)\n",minute,PROGRAM_SIZE);
    assert(minute==0);

    /* 2. An action reads the program again, whatever a poll remembered. A status answer that needs the
     *    journal of this moment does not. */
    assert(cost(2)==PROGRAM_SIZE&&cost(2)==PROGRAM_SIZE&&cost(1)==0);
    program_read=0;char helper[512],sum[65];
    assert(rfid_runtime_helper(helper,sizeof(helper),sum,1)&&program_read==PROGRAM_SIZE);
    program_read=0;assert(rfid_runtime_helper(helper,sizeof(helper),sum,0)&&program_read==0);
    assert(rfid_runtime_allowed(2)&&program_read==PROGRAM_SIZE);

    /* 3. A poll still sees every state change on its next look. */
    journal(3,8);mode=poll_state();assert(mode.phase==3&&mode.generation==8&&!mode.active);
    journal(5,9);mode=poll_state();assert(mode.active&&mode.generation==9);
    journal(7,10);assert(rfid_runtime_get(1).phase==7); /* forced: no wait for the 1 s cache */
    assert(rfid_runtime_get(0).phase==7);               /* and the forced answer is the cached one */
    journal(5,11);assert(rfid_runtime_get(2).active);
    drop(api_root,"app-integration.json");assert(poll_state().mode==-1);metadata();assert(poll_state().mode==1);

    /* 4. And every change of the installed panel. */
    put(panel_root,"pending","x",1,0600);assert(poll_state().mode==-1);drop(panel_root,"pending");assert(poll_state().mode==1);
    put(panel_root,"publication.next","x",1,0600);assert(poll_state().mode==-1);drop(panel_root,"publication.next");
    char other[65];memset(other,'c',64);other[64]=0;selected(other);assert(poll_state().mode==-1);
    selected(digest);assert(poll_state().mode==1);
    put(slot,"panel.contract","broken",6,0600);assert(poll_state().mode==-1);contract();assert(poll_state().mode==1);
    assert(!chmod(program,0775)&&poll_state().mode==-1&&!chmod(program,0755)&&poll_state().mode==1);
    char second[512];snprintf(second,sizeof(second),"%s/second",root);
    assert(!link(program,second)&&poll_state().mode==-1&&!unlink(second)&&poll_state().mode==1);

    /* 5. Changed bytes are noticed with the old size and modification time put back, and on another inode. */
    struct stat before;assert(!stat(program,&before));struct timespec times[2]={before.st_atim,before.st_mtim};
    tick();int fd=open(program,O_WRONLY);assert(fd>=0&&pwrite(fd,"!",1,4096)==1&&!futimens(fd,times)&&!close(fd));
    assert(poll_state().mode==-1&&rfid_runtime_get(2).mode==-1);
    tick();fd=open(program,O_WRONLY);assert(fd>=0&&pwrite(fd,image+4096,1,4096)==1&&!futimens(fd,times)&&!close(fd));
    assert(poll_state().mode==1);
    image[9]^=1;put(root,"second",image,sizeof(image),0755);image[9]^=1;
    assert(!rename(second,program)&&poll_state().mode==-1);
    put(root,"second",image,sizeof(image),0755);assert(!rename(second,program)&&poll_state().mode==1);

    /* 6. A slot file that is not the running program is never answered from memory, and refused. */
    assert(cost(0)==0);
    put(root,"second",image,sizeof(image),0755);assert(!unlink(self_exe)&&!symlink(second,self_exe));
    program_read=0;assert(poll_state().mode==-1&&program_read==(size_t)PROGRAM_SIZE*3);
    assert(!unlink(self_exe)&&!symlink(program,self_exe)&&!unlink(second)&&poll_state().mode==1);

    char command[256];snprintf(command,sizeof(command),"rm -rf '%s'",root);assert(!system(command));
    puts("PASS: polls read no program bytes, actions read it once, and every journal, metadata, slot, contract and program change is seen");
    return 0;
}
