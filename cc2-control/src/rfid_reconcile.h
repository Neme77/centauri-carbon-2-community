/* Deliberately separate from the coordinator. No UART, subprocess, flash,
 * lifecycle transition or live switch of the native library is possible here. */
#ifndef CC2_RFID_RECONCILE_H
#define CC2_RFID_RECONCILE_H
#include <sys/syscall.h>
#include <dirent.h>
#ifndef RCN_PARENT
#define RCN_PARENT "/opt/usr"
#define RCN_ROM "/rom/opt/inst/cc2-rfid-base-migration"
#define RCN_HELD "/tmp/cc2-r413-isolated"
#endif
#define RCN_TARGET "dcbfa9261d69bd25ec0367bdf15ab6adf57670709ea0b5f7d7d8d9b34b930534"
#define RCN_STOCK "f1267ee3219dcad73efffa8dc38e30ff0f17c02c0a1674cbead48a99bdff3228"
#define RCN_LIB "f8f731bd44550739c8773089df3b15b7e155c298df2737b4b2a12132fa6f6f96"
#define RCN_MARK "994bd35c57c8ed9f10ca1e2f847c47315846e9b644562e1ad36d2336076556c8"
/* Only the immutable launcher whose stock route rejects a retained marker
 * before the coordinator can observe CL_HOST_REMOVE_INTENT on a new boot. */
#define RCN_LAUNCHER "815a6525d1afd3ce000b0b8ca61959fb9414507b254e378958fab5ac4ffcdd0e"
#define RCN_DIR (O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW)
#define RCN_FILE (O_RDONLY|O_NONBLOCK|O_CLOEXEC|O_NOFOLLOW)
struct rcn_plan {
    char journal[65], archive[96];
    dev_t device;
    ino_t directory,marker;
    unsigned phase;
    uint64_t generation;
};
static int rcn_absent(int d,const char *name){
    struct stat s;
    return fstatat(d,name,&s,AT_SYMLINK_NOFOLLOW)<0 && errno==ENOENT;
}
static int rcn_file(int d,const char *name,off_t size,mode_t mode,const char *expected,struct stat *out){
    char sum[65];struct stat st;
    int fd=openat(d,name,RCN_FILE);
    int ok=cl_private(fd,0,size)&&!fstat(fd,&st)&&(st.st_mode&07777)==mode&&sha256_fd(fd,sum)&&!strcmp(expected,sum);
    if(fd>=0)close(fd);
    if(ok&&out)*out=st;
    return ok;
}
static int rcn_digest(int d,const char *name,off_t size,const char *expected,struct stat *out){
    return rcn_file(d,name,size,0600,expected,out);
}
/* A panel restart alone is not a new kernel boot. Reject malformed IDs. */
static int rcn_later_boot(const struct cl_record *record){
    unsigned char id[37];
    int fd=open("/proc/sys/kernel/random/boot_id",O_RDONLY|O_CLOEXEC|O_NOFOLLOW);
    if(fd<0)return 0;
    int ok=cl_io(fd,id,sizeof(id),0)&&id[36]=='\n';
    close(fd);
    id[36]=0;
    return ok&&cl_boot_id_valid((const char *)id)&&memcmp(id,record->boot,36);
}
/* Uncommitted journal files and in-flight migrations need separate review.
 * The existing completed-restore policy remains independent. */
static int rcn_removal_clear(int parent,int d){
    if(!rcn_absent(parent,".cc2-rfid-handoff45")||!rcn_absent(d,"base45-migration"))return 0;
    /* Match the launcher's private_rfid_file ownership requirement. */
    const char *names[]={"lifecycle","recovery-profile","libcc2-rfid.so","original-stock-44.bin"};
    for(size_t i=0;i<sizeof(names)/sizeof(names[0]);i++){
        struct stat st;
        if(fstatat(d,names[i],&st,AT_SYMLINK_NOFOLLOW)||st.st_gid!=0)return 0;
    }
    int fd=openat(d,".",RCN_DIR);
    if(fd<0)return 0;
    DIR *list=fdopendir(fd);
    if(!list){close(fd);return 0;}
    int clear=0;
    for(;;){
        errno=0;
        struct dirent *e=readdir(list);
        if(!e){clear=!errno;break;}
        if(!strncmp(e->d_name,".lifecycle-",sizeof(".lifecycle-")-1))break;
    }
    closedir(list);
    return clear;
}
static int rcn_handoff(int parent){
    int fdlist=openat(parent,".",RCN_DIR);
    if(fdlist<0)return 0;
    DIR *list=fdopendir(fdlist);
    if(!list){close(fdlist);return 0;}
    int clean=0;
    for(;;){
        errno=0;
        struct dirent *e=readdir(list);
        if(!e){clean=!errno;break;}
        if(!strncmp(e->d_name,".cc2-rfid-building45-",sizeof(".cc2-rfid-building45-")-1))break;
    }
    closedir(list);
    if(!clean)return 0;
    if(rcn_absent(parent,".cc2-rfid-handoff45"))
        return rcn_absent(parent,".cc2-rfid-auto45")&&rcn_absent(parent,".cc2-rfid-stage45")&&
               rcn_absent(parent,".cc2-rfid-before45");
    int dir=openat(parent,".cc2-rfid-handoff45",RCN_DIR);
    if(dir<0)return 0;
    int fd=openat(dir,"done",RCN_FILE);
    unsigned char buf[65];
    int ok=cl_private(dir,1,0)&&cl_private(fd,0,65)&&cl_io(fd,buf,65,0)&&
        !memcmp(buf,RCN_TARGET "\n",65);
    if(fd>=0)close(fd);
    close(dir);
    return ok;
}
/* Parent is already pinned. The same predicate runs before confirmation
 * and again under both the maintenance and lifecycle locks. */
static const char *rcn_inspect(int parent,int d,struct rcn_plan *plan){
    struct stat st,mark,held,current;
    struct cl_store view={.directory=d,.lock=-1};
    struct cl_record record;
    if(!cl_private(d,1,0)||fstat(d,&st)||fstatat(parent,"cc2-rfid",&current,AT_SYMLINK_NOFOLLOW)||
       current.st_dev!=st.st_dev||current.st_ino!=st.st_ino||
       !rcn_absent(d,"lifecycle.next")||!rcn_absent(d,"activation-request")||
       !rcn_absent(d,"activate-on-ready")||!rcn_handoff(parent))return "pending";
    if(!cl_store_read(&view,&record))return "history";
    if(record.phase==CL_FILTER_INTENT||record.phase==CL_STOCK_INTENT)return "interrupted";
    int removing=record.phase==CL_HOST_REMOVE_INTENT;
    if(!removing&&record.phase!=CL_DISABLED)return "unresolved";
    if(lstat(RCN_HELD,&held)||!S_ISDIR(held.st_mode)||held.st_uid!=0||(held.st_mode&077)||
       !rcn_digest(d,"recovery-profile",697,RCN_TARGET,NULL)||
       !rcn_digest(d,"libcc2-rfid.so",20124,RCN_LIB,NULL)||
       !cl_record_profile_matches(&view,&record,RCN_TARGET))return "profile";
    char source[65];cl_plan_hex(&record,source);
    if(!strcmp(source,RCN_TARGET)&&!rcn_absent(d,"base45-migration"))return "profile";
    if(removing){
        /* Require at least the generation count of a normal 1..9 path.
         * Earlier phases, legacy migrations and same-boot requests stay held.
         * The marker may be archived, never advance or recreate the journal. */
        if(strcmp(source,RCN_TARGET)||record.generation<CL_HOST_REMOVE_INTENT||
           record.generation==UINT64_MAX||!rcn_later_boot(&record))return "history";
        if(!rcn_removal_clear(parent,d))return "pending";
    }
    int rom=open(RCN_ROM,RCN_DIR);
    if(rom<0)return "backup";
    int stock=rcn_digest(rom,"stock44.bin",51472,RCN_STOCK,NULL)&&
              rcn_digest(d,"original-stock-44.bin",51472,RCN_STOCK,NULL);
    int launcher=!removing||rcn_file(rom,"extensions413.sh",8438,0700,RCN_LAUNCHER,NULL);
    close(rom);
    if(!stock)return "backup";
    if(!launcher)return "profile";
    unsigned char raw[CL_PAYLOAD_SIZE];sha256_state sha;
    if(!cl_encode(&record,raw))return "history";
    char check[65];
    sha256_init(&sha);sha256_update(&sha,raw,sizeof(raw));sha256_hex(&sha,check);
    sha256_init(&sha);sha256_update(&sha,raw,sizeof(raw));sha256_update(&sha,(unsigned char*)check,64);sha256_hex(&sha,plan->journal);
    if(!rcn_digest(d,"lifecycle",CL_RECORD_SIZE,plan->journal,NULL))return "history";
    int n=snprintf(plan->archive,sizeof(plan->archive),".reconciled-%s.enabled",plan->journal);
    if(n<=0||(size_t)n>=sizeof(plan->archive))return "history";
    if(!rcn_absent(d,plan->archive)){
        if(rcn_absent(d,"enabled")&&rcn_digest(d,plan->archive,19,RCN_MARK,NULL))return "reboot";
        return "collision";
    }
    if(!rcn_digest(d,"enabled",19,RCN_MARK,&mark)||(removing&&mark.st_gid!=0))return "unresolved";
    plan->device=st.st_dev;plan->directory=st.st_ino;plan->marker=mark.st_ino;
    plan->phase=record.phase;plan->generation=record.generation;
    return "ready";
}
static const char *rcn_process(struct rcn_plan *plan,int apply){
    int parent=open(RCN_PARENT,RCN_DIR),worker=-1;
    struct stat s;
    const char *result="unresolved";
    struct cl_store store={.directory=-1,.lock=-1};
    if(parent<0||fstat(parent,&s)||s.st_uid!=0||(s.st_mode&022))goto done;
    store.directory=openat(parent,"cc2-rfid",RCN_DIR);
    if(!cl_private(store.directory,1,0))goto done;
    if(apply){
        /* Follow the transfer worker's lock order. No worker is started. */
        if(plan->phase==CL_HOST_REMOVE_INTENT){
            worker=openat(store.directory,"worker.lock",RCN_FILE);
            if((worker<0&&errno!=ENOENT)||(worker>=0&&
               (!cl_private(worker,0,0)||flock(worker,LOCK_EX|LOCK_NB)))){result="busy";goto done;}
        }
        /* An existing coordinator lock is required. Never create files during
         * inspection or try to free a lock held by another operation. */
        store.lock=openat(store.directory,"lifecycle.lock",O_RDWR|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
        if(!cl_private(store.lock,0,0)||flock(store.lock,LOCK_EX|LOCK_NB)){result="busy";goto done;}
    }
    struct rcn_plan now={0};
    result=rcn_inspect(parent,store.directory,&now);
    if(strcmp(result,"ready"))goto done;
    if(!apply){
        int lock=openat(store.directory,"lifecycle.lock",RCN_FILE);
        if(!cl_private(lock,0,0))result="pending";
        else *plan=now;
        if(lock>=0)close(lock);
        goto done;
    }
    result="changed";
    if(plan->phase!=now.phase||plan->generation!=now.generation||
       strcmp(plan->journal,now.journal)||now.device!=plan->device||
       now.directory!=plan->directory||now.marker!=plan->marker)goto done;
    int d=store.directory;
    if(fstatat(d,"enabled",&s,AT_SYMLINK_NOFOLLOW)||s.st_ino!=now.marker||s.st_dev!=now.device)goto done;
#if defined(SYS_renameat2)
    if(syscall(SYS_renameat2,d,"enabled",d,now.archive,1u)){ /* RENAME_NOREPLACE */
        if(errno==ENOSYS||errno==EOPNOTSUPP)result="unsupported";
        else if(errno==EEXIST)result="collision";
        goto done;
    }
    result="uncertain";
    if(!fsync(d)&&rcn_absent(d,"enabled")&&rcn_digest(d,now.archive,19,RCN_MARK,&s)&&s.st_ino==now.marker&&
       rcn_digest(d,"lifecycle",CL_RECORD_SIZE,plan->journal,NULL))result="reboot";
#else
    result="unsupported";
#endif
done:
    cl_store_close(&store);
    if(worker>=0)close(worker);
    if(parent>=0)close(parent);
    return result;
}
#endif
