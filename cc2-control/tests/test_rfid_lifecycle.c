#define _GNU_SOURCE
#include <assert.h>
#include <fcntl.h>
#include <signal.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include "../src/sha256.h"
static char native_root[256];
static char api_root[256];
#define CC2_RFID_NATIVE_ROOT native_root
#define CC2_BASE_API_ROOT api_root
#define CC2_RFID_OWNER_UID geteuid()
typedef struct {int mode,active,phase,new_boot,requested;uint64_t generation;char app[65],coordinator[65],capture[65],profile[65];} rfid_runtime;
typedef struct {pthread_mutex_t lock;int busy;} console_state;
static console_state console={.lock=PTHREAD_MUTEX_INITIALIZER};
typedef struct {uint32_t pid;} rfid_identity;
static rfid_runtime fixture;
static int reboot_pending;
static struct {int busy;} tools;
static struct {pid_t child;} rfid;
static struct {struct {int fd;} x;} runout={.x={.fd=-1}};
static rfid_runtime rfid_runtime_get(int force){(void)force;return fixture;}
static int rfid_identity_read(rfid_identity *id){id->pid=(uint32_t)getpid();return 0;}
static int app_update_active(void){return 0;}
static int connections_busy(void){return 0;}
static int plates_background_active(void){return 0;}
static int cell_active(void){return 0;}
static int drying_active(void){return 0;}
static int nx_active(void){return 0;}
static int pending_autosave_guard(void){return 0;}
static int recovery_available(void){return 0;}
static int plates_late_active(void){return 0;}
static int held_barrier;
static int maintenance_barrier_active(void){return held_barrier;}
static double rfid_now(void){struct timespec t;assert(!clock_gettime(CLOCK_MONOTONIC,&t));return t.tv_sec+t.tv_nsec/1e9;}
static void rfid_cancel(const char *reason){(void)reason;}
static int reply;
static char reply_body[512];
static void respond(int fd,int code,const char *reason,const char *type,const char *body,size_t size){
    (void)fd;(void)reason;(void)type;assert(size==strlen(body)&&size<sizeof(reply_body));reply=code;
    memcpy(reply_body,body,size+1);
}
static void plates_fail(int fd,int code,const char *message){(void)fd;(void)message;reply=code;}
#include "../src/rfid_lifecycle_http.h"
static void copy_program(const char *source,const char *target){
    int input=open(source,O_RDONLY),output=open(target,O_WRONLY|O_CREAT|O_TRUNC,0700);assert(input>=0&&output>=0);
    char bytes[4096];ssize_t size;while((size=read(input,bytes,sizeof(bytes)))>0)assert(write(output,bytes,(size_t)size)==size);
    assert(!size&&!close(input)&&!close(output));
}
static void copy_abort_fixture(const char *source,const char *target){
    copy_program(source,target);
    /* Give the pinned ELF the exact NUL-terminated marker, regardless of compiler layout. */
    const char marker[]=CC2_RFID_ABORT_OPTION;
    int output=open(target,O_WRONLY|O_APPEND);
    assert(output>=0&&write(output,marker,sizeof(marker))==(ssize_t)sizeof(marker)&&!close(output));
}
int main(int argc,char **argv){
    if(argc==2&&!strcmp(argv[1],CC2_RFID_ABORT_OPTION "3")){
        puts("abort generation 3");
        return 0;
    }
    if(argc==2&&!strcmp(argv[1],"--remove-host"))return 0;
    if(argc==2&&!strcmp(argv[1],CC2_RFID_HOST_RESTORED_OPTION "3"))return 0;
    assert(argc==1||argc==2);const char *program=argc==2?argv[1]:"/bin/true";
    char root[]="/tmp/cc2-rfid-job-XXXXXX";assert(mkdtemp(root));
    assert(snprintf(native_root,sizeof(native_root),"%s/native",root)>0);
    assert(snprintf(api_root,sizeof(api_root),"%s/api",root)>0);
    assert(!mkdir(native_root,0700)&&!mkdir(api_root,0700));
    fixture.mode=1;fixture.phase=1;fixture.generation=3;
    memset(fixture.app,'a',64);fixture.app[64]=0;
    assert(rn_reboot(fixture)&&!rn_automatic(fixture,1)&&rn_blocks()&&!rn_resume_required(fixture));
    fixture.new_boot=1;assert(!strcmp(rn_automatic(fixture,0),"--stage-host"));
    assert(!strcmp(rn_automatic(fixture,1),"--advance"));
    for(int phase=0;phase<11;phase++){
        fixture.phase=phase;
        assert((rn_automatic(fixture,1)!=NULL)==(phase==1||phase==2||phase==4||phase==7||phase==9));
        assert(rn_resume_required(fixture)==(phase==1||phase==2));
    }
    fixture.phase=3;assert(rn_blocks());fixture.phase=5;assert(!rn_blocks());fixture.phase=10;assert(!rn_blocks());
    fixture.mode=-1;assert(rn_blocks());fixture.mode=0;assert(!rn_blocks());fixture.mode=1;
    fixture.phase=-1;assert(!rn_blocks()&&!rn_automatic(fixture,0));fixture.requested=1;
    assert(!rn_blocks()&&!rn_automatic(fixture,0));fixture.requested=0;
    char helper[512],log[512];assert(snprintf(helper,sizeof(helper),"%s/coordinator",api_root)>0);
    assert(snprintf(log,sizeof(log),"%s/application-action.log",native_root)>0);
    copy_program(program,helper);int fd=open(helper,O_RDONLY);assert(fd>=0&&sha256_fd(fd,fixture.coordinator)&&!close(fd));
    fixture.phase=2;
    rfid_native_tick(&console);assert(!rfid_native_job.child);
    console.busy=1;rfid_native_action_response(-1,&console,"resume",6);assert(reply==409&&!rfid_native_job.child);
    console.busy=0;rfid_native_action_response(-1,&console,"resume",6);assert(reply==202&&rfid_native_job.child&&rn_blocks());
    assert(!rn_start("--advance"));
    double deadline=rfid_now()+5;
    while(rfid_native_job.child&&rfid_now()<deadline){rfid_native_tick(&console);struct timespec pause={0,10000000};nanosleep(&pause,NULL);}
    assert(!rfid_native_job.child&&rfid_native_job.result==0);
    rfid_native_status_response(-1);assert(reply==200);
    assert(strstr(reply_body,"\"app_binding_sha256\":\"")&&strstr(reply_body,fixture.app));
    fixture.phase=3;rfid_native_action_response(-1,&console,"resume",6);assert(reply==409);
    fixture.phase=1;fixture.new_boot=0;
    rfid_native_status_response(-1);assert(strstr(reply_body,"\"cancel_generation\":\"\""));
    rfid_native_action_response(-1,&console,"cancel:3",8);assert(reply==409&&!rfid_native_job.child);
    copy_abort_fixture(argv[0],helper);fd=open(helper,O_RDONLY);
    assert(fd>=0&&sha256_fd(fd,fixture.coordinator)&&!close(fd));
    rfid_native_status_response(-1);assert(strstr(reply_body,"\"cancel_generation\":\"3\""));
    for(int phase=-2;phase<11;phase++){
        if(phase==1)continue;
        fixture.phase=phase;
        rfid_native_action_response(-1,&console,"cancel:3",8);assert(reply==409&&!rfid_native_job.child);
    }
    fixture.phase=1;
    rfid_native_action_response(-1,&console,"cancel:2",8);assert(reply==409&&!rfid_native_job.child);
    rfid_native_action_response(-1,&console,"cancel:03",9);assert(reply==409&&!rfid_native_job.child);
    console.busy=1;
    rfid_native_action_response(-1,&console,"cancel:3",8);assert(reply==409&&!rfid_native_job.child);
    console.busy=0;
    rfid_native_action_response(-1,&console,"cancel:3",8);assert(reply==202&&rfid_native_job.child);
    rfid_native_action_response(-1,&console,"cancel:3",8);assert(reply==409&&rfid_native_job.child);
    deadline=rfid_now()+5;
    while(rfid_native_job.child&&rfid_now()<deadline){rfid_native_tick(&console);struct timespec pause={0,10000000};nanosleep(&pause,NULL);}
    assert(!rfid_native_job.child&&rfid_native_job.result==0);
    FILE *output=fopen(log,"r");char log_line[64];
    assert(output&&fgets(log_line,sizeof(log_line),output)&&!fclose(output)&&!strcmp(log_line,"abort generation 3\n"));
    fixture.phase=9;
    rfid_native_action_response(-1,&console,"cancel:3",8);assert(reply==409&&!rfid_native_job.child);
    held_barrier=1;rfid_native_status_response(-1);
    assert(strstr(reply_body,"\"host_restore_blocked\":true"));
    deadline=rfid_now()+5;
    held_barrier=0;rfid_native_status_response(-1);
    assert(strstr(reply_body,"\"host_restore_blocked\":false")&&strstr(reply_body,"\"busy\":true")&&
           strstr(reply_body,"\"reboot_required\":false"));
    while(rfid_host_probe.child&&rfid_now()<deadline){rfid_native_tick(&console);struct timespec pause={0,10000000};nanosleep(&pause,NULL);}
    rfid_native_status_response(-1);assert(strstr(reply_body,"\"reboot_required\":true"));
    /* Change bytes in place without changing either the pin or generation. */
    fd=open(helper,O_RDWR);char last;
    assert(fd>=0&&lseek(fd,-1,SEEK_END)>=0&&read(fd,&last,1)==1);
    char changed=(char)(last^1);
    assert(lseek(fd,-1,SEEK_END)>=0&&write(fd,&changed,1)==1&&!close(fd));
    rfid_native_status_response(-1);
    assert(strstr(reply_body,"\"reboot_required\":false")&&strstr(reply_body,"\"host_restore_incomplete\":true"));
    copy_abort_fixture(argv[0],helper);
    deadline=rfid_now()+10;
    do{
        rfid_native_tick(&console);rfid_native_status_response(-1);
        if(strstr(reply_body,"\"reboot_required\":true"))break;
        struct timespec pause={0,10000000};nanosleep(&pause,NULL);
    }while(rfid_now()<deadline);
    assert(strstr(reply_body,"\"reboot_required\":true"));
    rfid_native_action_response(-1,&console,"remove",6);assert(reply==202&&rfid_native_job.child);
    deadline=rfid_now()+5;
    while(rfid_native_job.child&&rfid_now()<deadline){rfid_native_tick(&console);struct timespec pause={0,10000000};nanosleep(&pause,NULL);}
    assert(!rfid_native_job.child&&rfid_native_job.result==0);
    fd=open(helper,O_WRONLY|O_APPEND);assert(fd>=0&&write(fd,"x",1)==1&&!close(fd));assert(!rn_start("--advance"));
    fixture.phase=1;
    rfid_native_action_response(-1,&console,"cancel:3",8);assert(reply==409&&!rfid_native_job.child);
    copy_program(program,helper);
    assert(!unlink(log)&&!symlink("/definitely-missing-job-fixture",log));assert(!rn_start("--advance"));
    assert(!unlink(log)&&!unlink(helper)&&!rmdir(api_root)&&!rmdir(native_root)&&!rmdir(root));
    puts("PASS: native app job policy, actual asynchronous pinned child, duplicate refusal, staged cancellation, stale generation, busy console, durable-intent refusal and log symlink refusal");
    return 0;
}
