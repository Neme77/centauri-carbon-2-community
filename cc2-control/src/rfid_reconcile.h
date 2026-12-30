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
#define RCN_TARGET "d20dfc5434fc34c598d6c48b12f408b7272a326af912d0845b9f82f4200590c1"
#define RCN_STOCK "f1267ee3219dcad73efffa8dc38e30ff0f17c02c0a1674cbead48a99bdff3228"
#define RCN_LIB "30ae007f95a6e4d68260ef94594c146cccfeac02e7b3c8a0cecc346cca4c976e"
#define RCN_MARK "994bd35c57c8ed9f10ca1e2f847c47315846e9b644562e1ad36d2336076556c8"
/* Only the immutable launcher whose stock route rejects a retained marker
 * before the coordinator can observe CL_HOST_REMOVE_INTENT on a new boot. */
#define RCN_LAUNCHER "a2acfc18b0bc27ea2626a905fb2ab8016124a0d69d610804021faad4d62dbfe8"
#define RCN_DIR (O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW)
#define RCN_FILE (O_RDONLY|O_NONBLOCK|O_CLOEXEC|O_NOFOLLOW)
struct rcn_plan {
    char journal[65], archive[96], migration[65];
    ino_t proof_dir, handoff_dir;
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
/* These are precisely the ACTIVE sources accepted by the Stable host
 * bridge. A known digest never substitutes for the committed chain. */
#define RCN_FROM_EARLY45 "7ff907e12f03b539aedbba1c1b7da590dd62c6e3dd3021c88f15d60762cee9d5"
#define RCN_FROM_444 "32354677decfa0bf435e1d3c5d4b1d514d793e387a277cb3b3fe0449b1e2bbdf"
#define RCN_FROM_R426 "dcbfa9261d69bd25ec0367bdf15ab6adf57670709ea0b5f7d7d8d9b34b930534"
static int rcn_rootdir(int d,dev_t device,ino_t *inode){
    struct stat s;
    if(d<0||!cl_private(d,1,0)||fstat(d,&s)||s.st_gid||s.st_dev!=device||
       (s.st_mode&07777)!=0700)return 0;
    *inode=s.st_ino;
    return 1;
}
static int rcn_proof_file(int d,const char *name,off_t size,dev_t device,char digest[65]){
    struct stat s;
    int fd=openat(d,name,RCN_FILE);
    int ok=fd>=0&&cl_private(fd,0,size)&&!fstat(fd,&s)&&s.st_dev==device&&!s.st_gid&&
           (s.st_mode&07777)==0600&&sha256_fd(fd,digest);
    if(fd>=0)close(fd);
    return ok;
}
static int rcn_proof_names(int d){
    int fd=openat(d,".",RCN_DIR);
    if(fd<0)return 0;
    DIR *list=fdopendir(fd);
    if(!list){close(fd);return 0;}
    int clean=0;
    for(;;){
        errno=0;
        struct dirent *e=readdir(list);
        if(!e){clean=!errno;break;}
        const char *n=e->d_name;
        if(strcmp(n,".")&&strcmp(n,"..")&&strcmp(n,"origin-profile")&&
           strcmp(n,"origin-lifecycle")&&strcmp(n,"committed"))break;
    }
    closedir(list);
    return clean;
}
/* Inspect a retained handoff. A completed automatic migration may leave
 * the empty bundle and the original backup. Neither is consumed here. */
static int rcn_migration_idle(int parent,dev_t device){
    struct stat s;
    if(!rcn_absent(parent,".cc2-rfid-stage45")||!rcn_absent(parent,".cc2-rfid-handoff45.next"))return 0;
    if(!rcn_absent(parent,".cc2-rfid-before45")&&
       (fstatat(parent,".cc2-rfid-before45",&s,AT_SYMLINK_NOFOLLOW)||!S_ISDIR(s.st_mode)||
        s.st_uid||s.st_gid||s.st_dev!=device||(s.st_mode&077)))return 0;
    if(rcn_absent(parent,".cc2-rfid-auto45"))return 1;
    int a=openat(parent,".cc2-rfid-auto45",RCN_DIR);
    ino_t ino;
    int ok=rcn_rootdir(a,device,&ino)&&rcn_absent(a,".cc2-rfid-stage45")&&
           rcn_absent(a,".cc2-rfid-handoff45");
    if(a>=0)close(a);
    return ok;
}
/* Phase 9 only. Recheck under the existing locks at confirmation. Bind
 * the offer to the received anchor, source and destination via committed.
 * No generation, flash result or boot evidence is reconstructed. */
static int rcn_migrated_removal(int parent,struct cl_store *view,const struct cl_record *record,
                                const char *source,struct rcn_plan *plan){
    int direct=!strcmp(source,RCN_FROM_R426)||!strcmp(source,"3b251f9d6b5b5583718eb756feaa3a2177e96503e78ff014e7014c45b6d215ea");
    struct stat live;
    if((!direct&&strcmp(source,RCN_FROM_EARLY45)&&strcmp(source,RCN_FROM_444))||
       fstat(view->directory,&live)||live.st_gid||!rcn_migration_idle(parent,live.st_dev))return 0;
    /* A direct R4.26 ACTIVE import can lack an earlier handoff. The
     * historical and 4.4.4 paths always require the completed handoff. */
    if(!rcn_absent(parent,".cc2-rfid-handoff45")){
        int hand=openat(parent,".cc2-rfid-handoff45",RCN_DIR);
        struct stat done;
        int valid=rcn_rootdir(hand,live.st_dev,&plan->handoff_dir)&&
            rcn_digest(hand,"done",65,"d3f4277bbd2a0341c712a5179c58ffdf31fef933203aec1f46a0fed0a20324a6",&done)&&
            !done.st_gid&&done.st_dev==live.st_dev&&rcn_absent(hand,"done.next");
        if(hand>=0)close(hand);
        if(!valid)return 0;
    }else if(!direct)return 0;
    int d=openat(view->directory,"base45-migration",RCN_DIR);
    if(d<0)return 0;
    uint64_t anchor=0;
    char origin[65],profile[65],again[65];
    struct stat current;
    int ok=rcn_rootdir(d,live.st_dev,&plan->proof_dir)&&rcn_proof_names(d)&&
        rcn_proof_file(d,"origin-profile",697,live.st_dev,profile)&&!strcmp(profile,source)&&
        rcn_proof_file(d,"origin-lifecycle",CL_RECORD_SIZE,live.st_dev,origin)&&
        rcn_proof_file(d,"committed",224,live.st_dev,plan->migration)&&
        cl_migrated_profile_generation(view,record,RCN_TARGET,&anchor)&&anchor>=CL_ACTIVE&&
        anchor<=record->generation&&record->generation-anchor>=(uint64_t)(CL_HOST_REMOVE_INTENT-CL_ACTIVE)&&
        rcn_proof_file(d,"committed",224,live.st_dev,again)&&!strcmp(again,plan->migration)&&
        rcn_proof_file(d,"origin-lifecycle",CL_RECORD_SIZE,live.st_dev,again)&&!strcmp(again,origin)&&
        !fstatat(view->directory,"base45-migration",&current,AT_SYMLINK_NOFOLLOW)&&
        S_ISDIR(current.st_mode)&&current.st_dev==live.st_dev&&current.st_ino==plan->proof_dir;
    close(d);
    return ok;
}
static int rcn_removal_clear(int d){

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
        if(record.generation<CL_HOST_REMOVE_INTENT||record.generation==UINT64_MAX||
           !rcn_later_boot(&record))return "history";
        if(strcmp(source,RCN_TARGET)){
            if(!rcn_migrated_removal(parent,&view,&record,source,plan))return "history";
        }else if(!rcn_absent(parent,".cc2-rfid-handoff45"))return "pending";
        if(!rcn_removal_clear(d))return "pending";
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
       strcmp(plan->migration,now.migration)||plan->proof_dir!=now.proof_dir||
       plan->handoff_dir!=now.handoff_dir||strcmp(plan->journal,now.journal)||now.device!=plan->device||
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
