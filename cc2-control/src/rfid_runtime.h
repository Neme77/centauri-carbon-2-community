/* Native runtime metadata is installed privately with signed application
 * payloads. No paths or hashes come from an HTTP action. It breaks the build
 * dependency cycle: app -> coordinator(app SHA) -> capture(coordinator SHA).
 * Cheap status is cached for 1 s. force 1 observes the journal and the installed
 * files now; force 2, for actions, also hashes the running program again. */
#ifndef CC2_RFID_RUNTIME_H
#define CC2_RFID_RUNTIME_H
#ifndef CC2_BASE_API_ROOT
#define CC2_BASE_API_ROOT "/opt/usr/cc2-base-api1"
#endif
/* Metadata lives with the separately installed API. Lifecycle evidence stays
 * in CC2_RFID_NATIVE_ROOT; there is no fallback to incompatible protocol 1. */
static int rr_api_metadata(void){
    int directory=open(CC2_BASE_API_ROOT,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
    struct stat st;
    if(directory<0)return -1;
    if(fstat(directory,&st)||!S_ISDIR(st.st_mode)||st.st_uid!=CC2_RFID_OWNER_UID||
       (st.st_mode&0777)!=0700){close(directory);errno=EPERM;return -1;}
    int fd=openat(directory,"app-integration.json",O_RDONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK);
    int saved=errno;close(directory);errno=saved;return fd;
}
#include "connections/json.h"
#ifdef CC2_PANEL_ABI2
#include "../../experimental/canvas-rfid/lifecycle/migration_profile.h"
#ifndef CC2_RFID_PANEL_ABI_SELF
#include "panel_api_self.h"
#define CC2_RFID_PANEL_ABI_SELF panel_api_self
#define CC2_RFID_PANEL_ABI_FORGET panel_self_forget
#endif
#endif
#ifndef CC2_RFID_NATIVE_ROOT
#define CC2_RFID_NATIVE_ROOT "/opt/usr/cc2-rfid"
#endif
typedef struct {
    int mode,active,phase,new_boot,requested;uint64_t generation;
    char app[65],coordinator[65],capture[65],profile[65],activation[65];
    unsigned metadata_protocol;
} rfid_runtime;
static rfid_runtime rfid_runtime_cache;
static double rfid_runtime_checked=-2;
static char rfid_runtime_self_sha[65];
static int rfid_runtime_self_checked;
static int rr_hex(const char *text){
    if(!text||strlen(text)!=64)return 0;
    unsigned nonzero=0;
    for(unsigned i=0;i<64;i++){
        if(!((text[i]>='0'&&text[i]<='9')||(text[i]>='a'&&text[i]<='f')))return 0;
        nonzero|=text[i]!='0';
    }
    return nonzero!=0;
}
static int rr_private(int fd,off_t size){
    struct stat st;
    return fd>=0&&!fstat(fd,&st)&&S_ISREG(st.st_mode)&&st.st_uid==CC2_RFID_OWNER_UID&&st.st_nlink==1&&
        (st.st_mode&0777)==0600&&st.st_size==size;
}
static int rr_read(int fd,unsigned char *bytes,size_t size){
    size_t done=0;
    while(done<size){ssize_t got=read(fd,bytes+done,size-done);if(got<0&&errno==EINTR)continue;if(got<=0)return 0;done+=(size_t)got;}
    return 1;
}
static uint64_t rr_u64(const unsigned char *bytes){uint64_t n=0;for(unsigned i=0;i<8;i++)n|=(uint64_t)bytes[i]<<(i*8);return n;}
static int rr_activation(int root,const rfid_runtime *mode){
    char expected[192],actual[192];int size=snprintf(expected,sizeof(expected),"CC2-RFID-ACTIVATE-1\n%s\n%s\n",mode->activation,mode->profile);
    if(size<1||(size_t)size>=sizeof(expected))return 0;
    int fd=openat(root,"activate-on-ready",O_RDONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK);
    if(fd<0)return 0;
    int okay=rr_private(fd,size)&&rr_read(fd,(unsigned char*)actual,(size_t)size)&&!memcmp(expected,actual,(size_t)size);
    close(fd);return okay;
}
#ifdef CC2_PANEL_ABI2
/* A restored ACTIVE migration can be staged again. Each committed transition
 * advances the generation and preserves the original transaction and plan.
 * This only recognises a journal. The coordinator still owns all actions. */
static int rr_migration_progress(const struct cl_record *record,uint64_t anchor){
    if(!anchor||!cl_valid(record->phase)||record->generation<anchor)return 0;
    if(record->phase>=CL_ACTIVE)return 1;
    if(record->phase<CL_HOST_STAGED||record->phase>CL_FILTER_ACKED)return 0;
    /* ACTIVE -> DISABLED takes five commits. HOST_STAGED is the next one.
     * A restage can add extra generations, so require a lower bound. */
    uint64_t minimum=(uint64_t)(CL_DISABLED-CL_ACTIVE)+record->phase;
    return record->generation-anchor>=minimum;
}
#endif
static int rr_journal(int root,rfid_runtime *out){
    unsigned char bytes[192];int fd=openat(root,"lifecycle",O_RDONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK);
    if(fd<0)return 0;
    int okay=rr_private(fd,192)&&rr_read(fd,bytes,sizeof(bytes));close(fd);if(!okay)return 0;
    sha256_state hash;char digest[65];sha256_init(&hash);sha256_update(&hash,bytes,128);sha256_hex(&hash,digest);
    if(memcmp(digest,bytes+128,64)||memcmp(bytes,"CC2-CANVAS-LC1",14)||bytes[16]>=11||!rr_u64(bytes+24))return 0;
    for(unsigned i=14;i<24;i++)if(i!=16&&bytes[i])return 0;
    for(unsigned i=116;i<128;i++)if(bytes[i])return 0;
    unsigned transaction=0;for(unsigned i=32;i<48;i++)transaction|=bytes[i];if(!transaction)return 0;
    for(unsigned i=0;i<36;i++){
        unsigned char c=bytes[48+i];int dash=i==8||i==13||i==18||i==23;
        if(dash?c!='-':!((c>='0'&&c<='9')||(c>='a'&&c<='f')))return 0;
    }
    static const char hex[]="0123456789abcdef";
    char origin[65];
    for(unsigned i=0;i<32;i++){
        origin[2*i]=hex[bytes[84+i]>>4];
        origin[2*i+1]=hex[bytes[84+i]&15];
    }
    origin[64]=0;
    if(strcmp(origin,out->profile)){
#ifdef CC2_PANEL_ABI2
        /* The host migration keeps the original transaction and plan. Borrow
         * the directory descriptor without opening or creating a lock. Only
         * the same committed proof accepted by the coordinator qualifies. */
        struct cl_store view={.directory=root,.lock=-1};
        struct cl_record record;
        uint64_t anchor=0;
        struct stat pending;
        if(!fstatat(root,"lifecycle.next",&pending,AT_SYMLINK_NOFOLLOW)||errno!=ENOENT||
           out->metadata_protocol!=2||!cl_decode(bytes,&record)||
           !cl_migrated_profile_generation(&view,&record,out->profile,&anchor)||
           !rr_migration_progress(&record,anchor))return 0;
#else
        return 0;
#endif
    }
    out->phase=bytes[16];out->generation=rr_u64(bytes+24);out->active=out->phase==5;
    int boot=open("/proc/sys/kernel/random/boot_id",O_RDONLY|O_CLOEXEC);
    char current[38]={0};
    int valid=boot>=0&&rr_read(boot,(unsigned char*)current,37)&&current[36]=='\n';
    if(boot>=0)close(boot);
    /* Unknown kernel identity must never satisfy the required full reboot. */
    out->new_boot=valid&&memcmp(current,bytes+48,36)!=0;
    return 1;
}
static int rr_self(void){
    if(!rfid_runtime_self_checked){
        rfid_runtime_self_checked=1;
        int fd=open("/proc/self/exe",O_RDONLY|O_CLOEXEC);struct stat st;
        int good=fd>=0&&!fstat(fd,&st)&&S_ISREG(st.st_mode)&&st.st_uid==CC2_RFID_OWNER_UID&&st.st_nlink==1&&!(st.st_mode&022)&&sha256_fd(fd,rfid_runtime_self_sha);
        if(fd>=0)close(fd);
        if(!good)rfid_runtime_self_sha[0]=0;
    }
    return rfid_runtime_self_sha[0]!=0;
}
static rfid_runtime rr_inspect(void){
    rfid_runtime out;memset(&out,0,sizeof(out));out.phase=-1;
    int root=open(CC2_RFID_NATIVE_ROOT,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);struct stat st;
    if(root<0){out.mode=errno==ENOENT?0:-1;goto done;}
    out.mode=-1;
    if(fstat(root,&st)||!S_ISDIR(st.st_mode)||st.st_uid!=CC2_RFID_OWNER_UID||(st.st_mode&077))goto close_root;
    int fd=rr_api_metadata();
    if(fd<0)goto close_root; /* Missing base API is not dormant RFID. */
    char bytes[2049];off_t size=0;
    if(!fstat(fd,&st))size=st.st_size;
    int okay=size>0&&size<=2048&&rr_private(fd,size)&&rr_read(fd,(unsigned char*)bytes,(size_t)size);
    close(fd);if(!okay)goto close_root;
    bytes[size]=0;
    ng_json *j=malloc(sizeof(*j));if(!j)goto close_root;
    double protocol=0;
    okay=ng_json_parse(j,bytes,(size_t)size)&&j->v[0].type=='{'&&
        ng_number(j,0,"protocol",&protocol);
    const char *a=ng_string(j,0,"app_sha256"),*c=ng_string(j,0,"coordinator_sha256"),
               *h=ng_string(j,0,"capture_sha256"),*p=ng_string(j,0,"profile_sha256");
    const char *activation=a;
    okay=okay&&rr_hex(c)&&rr_hex(h)&&rr_hex(p);
    if(okay&&protocol==1){
        okay=j->v[0].count==5&&rr_hex(a)&&rr_self()&&!strcmp(a,rfid_runtime_self_sha);
    }else if(okay&&protocol==2){
#ifdef CC2_PANEL_ABI2
        double api=0;
        activation=ng_string(j,0,"activation_sha256");
        okay=j->v[0].count==6&&!a&&ng_number(j,0,"panel_api",&api)&&api==1&&
            rr_hex(activation)&&rr_self()&&CC2_RFID_PANEL_ABI_SELF(rfid_runtime_self_sha);
        a=rfid_runtime_self_sha;
#else
        okay=0;
#endif
    }else okay=0;
    if(okay){
        memcpy(out.app,a,65);memcpy(out.activation,activation,65);out.metadata_protocol=(unsigned)protocol;
        memcpy(out.coordinator,c,65);memcpy(out.capture,h,65);memcpy(out.profile,p,65);out.mode=1;
    }
    free(j);
    if(okay&&!rr_journal(root,&out)){
        struct stat journal;
        /* Missing is dormant. Corrupt/unsafe existing evidence is unresolved,
         * and must never be treated as permission to create a new lifecycle. */
        if(!fstatat(root,"lifecycle",&journal,AT_SYMLINK_NOFOLLOW)||errno!=ENOENT)out.phase=-2;
    }
    if(okay&&out.phase==-1)out.requested=rr_activation(root,&out);
close_root:
    close(root);
done:
    return out;
}
static rfid_runtime rfid_runtime_get(int force){
    struct timespec stamp;double now=0;
    if(!clock_gettime(CLOCK_MONOTONIC,&stamp))now=stamp.tv_sec+stamp.tv_nsec/1e9;
    if(!force&&now>=rfid_runtime_checked&&now-rfid_runtime_checked<1)return rfid_runtime_cache;
#ifdef CC2_RFID_PANEL_ABI_FORGET
    if(force>1)CC2_RFID_PANEL_ABI_FORGET();
#endif
    rfid_runtime out;memset(&out,0,sizeof(out));out.phase=-1;rfid_runtime_checked=now;
    struct stat quarantined;
    if(lstat("/tmp/cc2-r413-isolated",&quarantined)==0||errno!=ENOENT){
        out.mode=-1;out.phase=-2;rfid_runtime_cache=out;return out;
    }
    rfid_runtime_cache=rr_inspect();return rfid_runtime_cache;
}
#include "rfid_channel.h"
static int rfid_runtime_allowed(int force){rfid_runtime mode=rfid_runtime_get(force);return !r418_down(mode.phase)&&(mode.mode==0||(mode.mode==1&&mode.active));}
static int rfid_runtime_helper(char *path,size_t size,char digest[65],int require_active){
    rfid_runtime mode=rfid_runtime_get(require_active?2:1);
    if(r418_down(mode.phase)||mode.mode<0||(mode.mode==1&&require_active&&!mode.active))return 0;
    int n=snprintf(path,size,mode.mode==1?"%s/capture":"%s",mode.mode==1?CC2_BASE_API_ROOT:CC2_RFID_HELPER);
    if(n<1||(size_t)n>=size)return 0;
    const char *expected=mode.mode==1?mode.capture:CC2_RFID_HELPER_SHA;
    if(!rr_hex(expected))return 0;
    memcpy(digest,expected,65);return 1;
}
#endif
