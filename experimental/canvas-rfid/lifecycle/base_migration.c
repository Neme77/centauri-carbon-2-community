/* Two-sided host migration: stage/validate on the old base, exchange only on
 * the exact new base before native startup. No UART, signals, block-device
 * writes, journal commit, credential/calibration access or reboot command. */
#define _GNU_SOURCE
#include "profile.h"
#include "scan_profile.h"
#include "component_exchange.h"
#include "../transfer/app_transfer.h"
#include "base45_target.h"
#ifndef BM_CATALOG
#define BM_CATALOG CL_MIGRATION_TARGET
#endif
#include <sys/file.h>
#ifndef BM_DATA
#define BM_DATA "/opt/usr"
#endif
#ifndef BM_PROC
#define BM_PROC "/proc"
#endif
#ifndef BM_BARRIER
#define BM_BARRIER "/tmp/cc2-control-install.lock"
#endif
#ifndef BM_NEW_NATIVE
#define BM_NEW_NATIVE "/rom/opt/bin/elegoo_printer"
#endif
#ifndef BM_FAULT
#define BM_FAULT(point) ((void)0)
#endif
#ifndef BM_SOURCE_NATIVE
#define BM_SOURCE_NATIVE "768a9e8c307d2398dc486be3a3ca8dfa6e9265677627d133f03b6914a1a34e59"
#endif
#ifndef BM_SOURCE_GUARD
#define BM_SOURCE_GUARD "6c10f97ecdc5c0fedecba458674996e32c1548ad5cf754f07f3d1779bef78d37"
#endif
#define BM_STAGE ".cc2-rfid-stage45"
#define BM_ARCHIVE ".cc2-rfid-before45"
#define BM_META ".cc2-rfid-handoff45"
#define BM_MAX 256u
struct bm_tree {struct cx_entry rows[BM_MAX];char names[BM_MAX][512],hashes[BM_MAX][65];size_t count;uint64_t total;};
/* Resolve every directory segment; rejecting the leaf link alone would
 * still permit /opt or a fixture ancestor to redirect the write boundary. */
static int bm_open_data(void){
    const char *path=BM_DATA;
    if(*path!='/'||strlen(path)>=512)return -1;
    char copy[512];strcpy(copy,path+1);
    int fd=open("/",O_RDONLY|O_DIRECTORY|O_CLOEXEC);
    char *part=copy;
    for(;;){
        char *slash=strchr(part,'/');
        if(slash)*slash=0;
        if(!cx_name(part)){if(fd>=0)close(fd);return -1;}
        int next=openat(fd,part,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
        if(fd>=0)close(fd);
        if(next<0)return -1;
        fd=next;
        if(!slash)return fd;
        part=slash+1;
    }
}
static int bm_fail(const char *why){fprintf(stderr,"STOP_RFID_BASE45: %s; keep current journal, stage and archive; no automatic retry\n",why);return 125;}
static int bm_mode(mode_t m){return m==0600||m==0700;}
static int bm_append(struct bm_tree *tree,const char *name,const char *hash,mode_t mode){
    if(tree->count>=BM_MAX||strlen(name)>=512||!bm_mode(mode))return 0;
    size_t i=tree->count++;
    strcpy(tree->names[i],name);tree->rows[i].name=tree->names[i];tree->rows[i].mode=mode;
    tree->rows[i].sha=NULL;
    if(hash){strcpy(tree->hashes[i],hash);tree->rows[i].sha=tree->hashes[i];}
    return 1;
}
static int bm_walk(int root,int fd,const char *prefix,struct bm_tree *tree,unsigned depth){
    if(depth>8)return 0;
    int copy=openat(fd,".",O_RDONLY|O_DIRECTORY|O_CLOEXEC);
    DIR *dir=copy>=0?fdopendir(copy):NULL;
    if(!dir){if(copy>=0)close(copy);return 0;}
    struct dirent *entry;int okay=1;errno=0;
    while((entry=readdir(dir))){
        if(!strcmp(entry->d_name,".")||!strcmp(entry->d_name,".."))continue;
        if(!cx_name(entry->d_name)){okay=0;break;}
        for(const unsigned char *c=(const unsigned char*)entry->d_name;*c;c++)if(*c<=32||*c>=127)okay=0;
        char path[512],hash[65];struct stat st,base;
        int n=snprintf(path,sizeof(path),"%s%s%s",prefix,*prefix?"/":"",entry->d_name);
        if(!okay||n<1||(size_t)n>=sizeof(path)||fstatat(fd,entry->d_name,&st,AT_SYMLINK_NOFOLLOW)||
           fstat(root,&base)||st.st_dev!=base.st_dev||(!S_ISREG(st.st_mode)&&!S_ISDIR(st.st_mode))){okay=0;break;}
        int directory=S_ISDIR(st.st_mode);int item=cx_open(root,path,directory);
        okay=item>=0&&bm_mode(st.st_mode&07777);
        if(okay&&!directory){
            okay=st.st_size>=0&&(uint64_t)st.st_size<=8u*1024u*1024u&&
                (tree->total+=(uint64_t)st.st_size)<=32u*1024u*1024u&&sha256_fd(item,hash);
        }
        if(okay)okay=bm_append(tree,path,directory?NULL:hash,st.st_mode&07777);
        if(okay&&directory)okay=bm_walk(root,item,path,tree,depth+1);
        if(item>=0)close(item);
        if(!okay)break;
        errno=0;
    }
    if(!entry&&errno)okay=0;
    if(closedir(dir))okay=0;
    return okay;
}
static int bm_snapshot(int parent,const char *name,struct bm_tree *tree){
    memset(tree,0,sizeof(*tree));int fd=cx_open(parent,name,1);
    int okay=fd>=0&&bm_walk(fd,fd,"",tree,0);
    if(fd>=0)close(fd);
    struct cx_tree view={tree->rows,tree->count};
    return okay&&cx_matches(parent,name,&view,0);
}
static int bm_write(int dir,const char *name,const unsigned char *data,size_t length,mode_t mode){
    int fd=openat(dir,name,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,mode);
    if(fd<0)return 0;
    int okay=cl_io(fd,(unsigned char*)data,length,1)&&!fsync(fd);
    if(close(fd))okay=0;
    return okay&&!fsync(dir);
}
static int bm_save(int meta,const char *name,const struct bm_tree *tree){
    int fd=openat(meta,name,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);
    if(fd<0)return 0;
    int okay=1;char line[640];
    for(size_t i=0;okay&&i<tree->count;i++){
        const struct cx_entry *e=tree->rows+i;
        int n=snprintf(line,sizeof(line),"%04o %s %s\n",(unsigned)e->mode,e->sha?e->sha:"-",e->name);
        okay=n>0&&(size_t)n<sizeof(line)&&cl_io(fd,(unsigned char*)line,(size_t)n,1);
    }
    okay=okay&&!fsync(fd);
    if(close(fd))okay=0;
    return okay&&!fsync(meta);
}
static int bm_load(int meta,const char *name,struct bm_tree *tree){
    unsigned char *bytes=malloc(BM_MAX*640u+1);size_t length=0;
    int okay=bytes&&cl_migration_read(meta,name,bytes,BM_MAX*640u,&length)&&!memchr(bytes,0,length)&&bytes[length-1]=='\n';
    if(!okay){free(bytes);return 0;}
    bytes[length]=0;char *line=(char*)bytes;memset(tree,0,sizeof(*tree));
    while(okay&&*line){
        char *end=strchr(line,'\n');
    if(!end){okay=0;break;}*end=0;
        unsigned mode;char hash[65],path[512],extra,canonical[640];
        okay=sscanf(line,"%o %64s %511s%c",&mode,hash,path,&extra)==3&&
            (strcmp(hash,"-")==0||(strlen(hash)==64&&cl_hex(hash,64)))&&
            !strchr(path,'\\')&&!strchr(path,':')&&path[0]!='/'&&strlen(path)<512;
        if(okay){
            int n=snprintf(canonical,sizeof(canonical),"%04o %s %s",mode,hash,path);
            okay=n>0&&(size_t)n<sizeof(canonical)&&!strcmp(line,canonical)&&
                bm_append(tree,path,!strcmp(hash,"-")?NULL:hash,(mode_t)mode);
        }
        line=end+1;
    }
    free(bytes);return okay;
}
static int bm_copy_file(int from,int to,const char *name,mode_t mode){
    int input=openat(from,name,O_RDONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK);struct stat st;
    int output=-1;unsigned char buffer[8192];uint64_t total=0;
    int okay=input>=0&&!fstat(input,&st)&&cl_private(input,0,st.st_size)&&st.st_size>=0&&(uint64_t)st.st_size<=8u*1024u*1024u;
    if(okay){output=openat(to,name,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,mode);okay=output>=0;}
    while(okay){
        ssize_t n=read(input,buffer,sizeof(buffer));
        if(n<0&&errno==EINTR)continue;
        if(n<0){okay=0;break;}
        if(!n)break;
        total+=(uint64_t)n;okay=total<=(uint64_t)st.st_size&&cl_io(output,buffer,(size_t)n,1);
    }
    okay=okay&&total==(uint64_t)st.st_size&&!fsync(output);
    if(input>=0&&close(input))okay=0;
    if(output>=0&&close(output))okay=0;
    return okay&&!fsync(to);
}
static int bm_clone(int from,int to,unsigned depth){
    if(depth>8)return 0;
    int copy=openat(from,".",O_RDONLY|O_DIRECTORY|O_CLOEXEC);DIR *dir=copy>=0?fdopendir(copy):NULL;
    if(!dir){if(copy>=0)close(copy);return 0;}
    struct dirent *e;int okay=1;errno=0;
    while((e=readdir(dir))){
        if(!strcmp(e->d_name,".")||!strcmp(e->d_name,".."))continue;
        struct stat st;
    if(!cx_name(e->d_name)||fstatat(from,e->d_name,&st,AT_SYMLINK_NOFOLLOW)){okay=0;break;}
        if(S_ISDIR(st.st_mode)){
            okay=!mkdirat(to,e->d_name,0700);int a=cx_open(from,e->d_name,1),b=okay?cx_open(to,e->d_name,1):-1;
            okay=okay&&a>=0&&b>=0&&bm_clone(a,b,depth+1);
            if(a>=0)close(a);
    if(b>=0)close(b);
        }else okay=S_ISREG(st.st_mode)&&bm_copy_file(from,to,e->d_name,st.st_mode&07777);
        if(!okay)break;
        errno=0;
    }
    if(!e&&errno)okay=0;
    if(closedir(dir))okay=0;
    return okay&&!fsync(to);
}
static int bm_hash_file(int dir,const char *name,const char *expected){
    int fd=cx_open(dir,name,0);char hash[65];int okay=fd>=0&&sha256_fd(fd,hash)&&!strcmp(hash,expected);
    if(fd>=0)close(fd);
    return okay;
}
static int bm_no_native(void){
    DIR *dir=opendir(BM_PROC);
    if(!dir)return 0;
    struct dirent *e;int okay=1;
    while((e=readdir(dir))){
        char *end;long pid=strtol(e->d_name,&end,10);
    if(!*e->d_name||*end||pid<=0)continue;
        char path[512],comm[64];int n=snprintf(path,sizeof(path),"%s/%ld/comm",BM_PROC,pid);
        if(n<1||(size_t)n>=sizeof(path)){okay=0;break;}
        FILE *f=fopen(path,"r");
    if(!f){if(errno==ENOENT)continue;okay=0;break;}
        int read=fgets(comm,sizeof(comm),f)!=NULL;fclose(f);
    if(!read){okay=0;break;}
        comm[strcspn(comm,"\n")]=0;
        if(!strcmp(comm,"elegoo_printer")||!strcmp(comm,"cc2-control")||!strcmp(comm,"capture")||
           !strcmp(comm,"coordinator")||!strcmp(comm,"transfer-worker")){okay=0;break;}
    }
    closedir(dir);return okay;
}
static int bm_mount_boundary(void){
    char name[1024],point[1024],line[4096];FILE *f=fopen(BM_PROC "/mounts","r");
    if(!f)return 0;
    int okay=1;
    while(fgets(line,sizeof(line),f)){
        if(!strchr(line,'\n')||sscanf(line,"%1023s %1023s",name,point)!=2){okay=0;break;}
        const char *names[]={"cc2-rfid",BM_STAGE,BM_ARCHIVE,BM_META};
        for(unsigned i=0;i<4;i++){
            char base[1024];int n=snprintf(base,sizeof(base),"%s/%s",BM_DATA,names[i]);
            if(n<1||(size_t)n>=sizeof(base)||(!strncmp(base,point,(size_t)n)&&(point[n]==0||point[n]=='/')))okay=0;
        }
        if(!okay)break;
    }
    if(ferror(f))okay=0;
    fclose(f);
    return okay;
}
static int bm_origin(int active,int stage,const struct cl_record *record){
    unsigned char raw[CL_RECORD_SIZE],profile[8192];size_t nr=0,np=0;
    int proof;
    if(cx_absent(active,"base45-migration")){
        if(!cl_migration_read(active,"lifecycle",raw,sizeof(raw),&nr)||nr!=sizeof(raw)||
           !cl_migration_read(active,"recovery-profile",profile,sizeof(profile),&np)||
           mkdirat(stage,"base45-migration",0700))return 0;
        proof=cx_open(stage,"base45-migration",1);
        int okay=proof>=0&&bm_write(proof,"origin-lifecycle",raw,sizeof(raw),0600)&&
            bm_write(proof,"origin-profile",profile,np,0600);
        if(proof>=0)close(proof);
    if(!okay)return 0;
    }
    proof=cx_open(stage,"base45-migration",1);
    if(proof<0)return 0;
    int okay=cl_migration_read(proof,"origin-lifecycle",raw,sizeof(raw),&nr)&&nr==sizeof(raw)&&
        cl_migration_read(proof,"origin-profile",profile,sizeof(profile),&np);
    char source[65],origin[65],receipt[256];sha256_state hash;
    cl_plan_hex(record,source);sha256_init(&hash);sha256_update(&hash,raw,sizeof(raw));sha256_hex(&hash,origin);
    int n=snprintf(receipt,sizeof(receipt),"CC2_BASE45_PROFILE_BRIDGE_V1\n%s\n%s\n%s\n",origin,source,BM_TARGET_PROFILE);
    /* A prior bridge remains in the retained complete source tree. Only this
     * private unpublished copy can replace its commit marker. */
    if(okay&&!cx_absent(proof,"committed"))okay=!renameat(proof,"committed",proof,"prior-committed")&&!fsync(proof);
    okay=okay&&n>0&&(size_t)n<sizeof(receipt)&&bm_write(proof,"committed",(unsigned char*)receipt,(size_t)n,0600);
    close(proof);return okay;
}
static int bm_locks(int active,int *lifecycle,int *worker){
    *lifecycle=cx_open(active,"lifecycle.lock",0);*worker=-1;
    if(*lifecycle<0||flock(*lifecycle,LOCK_EX|LOCK_NB))return 0;
    if(!cx_absent(active,"worker.lock")){
        *worker=cx_open(active,"worker.lock",0);
        if(*worker<0||flock(*worker,LOCK_EX|LOCK_NB))return 0;
    }
    return 1;
}
static int bm_supported_source(int active){
    unsigned char bytes[8193];size_t length=0;
    if(!cl_migration_read(active,"recovery-profile",bytes,8192,&length)||memchr(bytes,0,length))return 0;
    bytes[length]=0;char native[65]={0},guard[65]={0};char *line=(char*)bytes;
    while(*line){
        char *end=strchr(line,'\n');
    if(!end)return 0;
        *end=0;
        if(!strncmp(line,"native ",7)&&strlen(line)>=72){memcpy(native,line+7,64);}
        if(!strncmp(line,"guard ",6)&&strlen(line)>=71){memcpy(guard,line+6,64);}
        line=end+1;
    }
    /* Existing original-.44 and patched-.44 protocol engines. Labels such as
     * 1.2.29/1.2.30 are not used to authorize an unknown native/guard ABI. */
    return (!strcmp(native,BM_SOURCE_NATIVE)&&
            !strcmp(guard,BM_SOURCE_GUARD))||
           (!strcmp(native,BM_TARGET_NATIVE)&&!strcmp(guard,BM_TARGET_GUARD));
}
static int bm_stable(int active,struct cl_record *record){
    struct cl_store store={active,-1};
    if(!cx_absent(active,"lifecycle.next")||!cx_absent(active,"activation-request")||!cl_store_read(&store,record))return 0;
    if(record->phase!=CL_ACTIVE||!cl_profile(&store,record)||!bm_supported_source(active))return 0;
    unsigned char *stock=malloc(AP_SIZE),marker[64];size_t length=0;
    int fd=cx_open(active,"original-stock-44.bin",0);
    int okay=stock&&cl_private(fd,0,AP_SIZE)&&cl_io(fd,stock,AP_SIZE,0)&&ap_image(stock,AP_SIZE,0)&&
        cl_migration_read(active,"enabled",marker,sizeof(marker),&length)&&length==19&&!memcmp(marker,"CC2-RFID-NATIVE-R2\n",19);
    if(fd>=0)close(fd);
    free(stock);
    return okay;
}
static int bm_check_plan(int parent,int meta,struct bm_tree *before,struct bm_tree *after){
    return bm_hash_file(meta,"target-profile.sha256",BM_TARGET_PIN_SHA)&&
        bm_load(meta,"before.manifest",before)&&bm_load(meta,"after.manifest",after)&&
        bm_hash_file(parent,BM_STAGE "/recovery-profile",BM_TARGET_PROFILE)&&
        bm_hash_file(parent,BM_STAGE "/transfer-worker",BM_TARGET_TRANSFER)&&
        bm_hash_file(parent,BM_STAGE "/libcc2-rfid.so",BM_TARGET_GUARD);
}
static int bm_prepare(int parent,int active,const char *payload,struct bm_tree *before,struct bm_tree *after){
    struct cl_record record;
    if(!bm_stable(active,&record)||!cx_absent(parent,BM_META)||!cx_absent(parent,BM_STAGE)||!cx_absent(parent,BM_ARCHIVE))return 0;
    int source=open(payload,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
    int okay=cx_private(source,1)&&bm_hash_file(source,"recovery-profile",BM_TARGET_PROFILE)&&
        bm_hash_file(source,"transfer-worker",BM_TARGET_TRANSFER)&&bm_hash_file(source,"libcc2-rfid.so",BM_TARGET_GUARD)&&
        bm_snapshot(parent,"cc2-rfid",before)&&!mkdirat(parent,BM_META,0700)&&!mkdirat(parent,BM_STAGE,0700)&&!fsync(parent);
    int meta=okay?cx_open(parent,BM_META,1):-1,stage=okay?cx_open(parent,BM_STAGE,1):-1;
    okay=okay&&meta>=0&&stage>=0&&bm_clone(active,stage,0)&&bm_origin(active,stage,&record);
    const char *names[]={"recovery-profile","transfer-worker","libcc2-rfid.so"};
    for(unsigned i=0;okay&&i<3;i++){
        char old[96];snprintf(old,sizeof(old),".before45-%s",names[i]);
        okay=cx_absent(stage,old)&&!renameat(stage,names[i],stage,old)&&!fsync(stage)&&
            bm_copy_file(source,stage,names[i],i==1?0700:0600);
    }
    if(okay)BM_FAULT("after_private_stage");
    struct cx_tree oldview={before->rows,before->count};
    okay=okay&&cx_matches(parent,"cc2-rfid",&oldview,0)&&
        bm_snapshot(parent,BM_STAGE,after)&&bm_save(meta,"before.manifest",before)&&bm_save(meta,"after.manifest",after)&&
        bm_write(meta,"target-profile.sha256",(unsigned char*)BM_TARGET_PROFILE "\n",65,0600);
    if(stage>=0)close(stage);
    if(meta>=0)close(meta);
    if(source>=0)close(source);
    return okay;
}
static int bm_target_component(int parent,const char *name,const struct cx_tree *before,const struct cx_tree *after){
    const char *keep[]={"lifecycle","original-stock-44.bin","enabled"};
    for(unsigned i=0;i<3;i++){
        const struct cx_entry *a=cx_find(before,keep[i]),*b=cx_find(after,keep[i]);
        if(!a||!b||!a->sha||!b->sha||a->mode!=b->mode||strcmp(a->sha,b->sha))return 0;
    }
    int fd=cx_open(parent,name,1);struct cl_store view={fd,-1};struct cl_record record;
    int okay=fd>=0&&bm_hash_file(fd,"recovery-profile",BM_TARGET_PROFILE)&&
        bm_hash_file(fd,"transfer-worker",BM_TARGET_TRANSFER)&&bm_hash_file(fd,"libcc2-rfid.so",BM_TARGET_GUARD)&&
        cl_store_read(&view,&record)&&cl_migrated_profile(&view,&record,BM_TARGET_PROFILE);
    if(fd>=0)close(fd);
    return okay;
}
int main(int argc,char **argv){
    int prepare=argc==3&&!strcmp(argv[1],"--prepare");
    int gate=argc==2&&!strcmp(argv[1],"--gate");
    int commit=argc==2&&!strcmp(argv[1],"--commit");
    if((!prepare&&!gate&&!commit)||geteuid()!=0||getenv("LD_PRELOAD")||getenv("LD_LIBRARY_PATH")||getenv("LD_AUDIT"))return bm_fail("environment_or_action");
    umask(077);
    int own_barrier=0;
    if(prepare){if(mkdir(BM_BARRIER,0700))return bm_fail("maintenance_busy");own_barrier=1;}
    int parent=bm_open_data(),active=-1,meta=-1,lifecycle=-1,worker=-1;
    struct stat st;struct statfs fs;
    int okay=parent>=0&&!fstat(parent,&st)&&S_ISDIR(st.st_mode)&&st.st_uid==0&&!(st.st_mode&022)&&
        !fstatfs(parent,&fs)&&bm_mount_boundary();
#ifndef BM_FIXTURE_FILESYSTEM
    okay=okay&&(unsigned long)fs.f_type==0xef53ul;
#endif
    struct bm_tree *before=calloc(1,sizeof(*before)),*after=calloc(1,sizeof(*after));
    okay=okay&&before&&after;
    if(okay&&cx_absent(parent,BM_META)&&commit){
        puts("RFID_BASE45_NO_PREPARED_MIGRATION_NO_WRITES");free(before);free(after);close(parent);return 0;
    }
    if(okay&&!commit){
        active=cx_open(parent,"cc2-rfid",1);
        okay=active>=0&&bm_locks(active,&lifecycle,&worker);
    }
    if(okay&&prepare)okay=bm_prepare(parent,active,argv[2],before,after);
    if(okay){meta=cx_open(parent,BM_META,1);okay=meta>=0&&bm_hash_file(meta,"target-profile.sha256",BM_TARGET_PIN_SHA)&&
        bm_load(meta,"before.manifest",before)&&bm_load(meta,"after.manifest",after);}
    struct cx_tree oldview={before?before->rows:NULL,before?before->count:0},newview={after?after->rows:NULL,after?after->count:0};
    if(okay&&!commit){
        struct cl_record current;
        okay=bm_stable(active,&current)&&bm_check_plan(parent,meta,before,after)&&
            cx_matches(parent,"cc2-rfid",&oldview,0)&&cx_matches(parent,BM_STAGE,&newview,1)&&cx_absent(parent,BM_ARCHIVE);
    }
    if(okay&&commit&&!cx_absent(meta,"done")){
        struct cl_record current;struct cl_store store;
        active=cx_open(parent,"cc2-rfid",1);store.directory=active;store.lock=-1;
        okay=active>=0&&bm_hash_file(meta,"done",BM_TARGET_PIN_SHA)&&
            bm_hash_file(active,"recovery-profile",BM_TARGET_PROFILE)&&
            bm_hash_file(active,"transfer-worker",BM_TARGET_TRANSFER)&&bm_hash_file(active,"libcc2-rfid.so",BM_TARGET_GUARD)&&
            cl_store_read(&store,&current)&&cl_record_profile_matches(&store,&current,BM_TARGET_PROFILE)&&
            cx_matches(parent,BM_ARCHIVE,&oldview,0);
        if(active>=0)close(active);
        active=-1;
        if(meta>=0)close(meta);
        if(parent>=0)close(parent);
        free(before);free(after);
        if(!okay)return bm_fail("completed_migration_changed");
        puts("RFID_BASE45_ALREADY_COMMITTED_CURRENT_JOURNAL_NOT_FROZEN");return 0;
    }
    if(okay&&commit){
        okay=bm_no_native()&&cl_digest_path(BM_NEW_NATIVE,BM_TARGET_NATIVE)&&bm_mount_boundary();
        if(okay){
            /* The old inode can be active, staged after the atomic exchange,
             * or archived after it. Acquire its retained locks in all cases. */
            const char *old=cx_matches(parent,"cc2-rfid",&oldview,0)?"cc2-rfid":
                cx_matches(parent,BM_STAGE,&oldview,0)?BM_STAGE:BM_ARCHIVE;
            active=cx_open(parent,old,1);okay=active>=0&&cx_matches(parent,old,&oldview,0)&&bm_locks(active,&lifecycle,&worker);
        }
        if(okay){
            const char *next=cx_matches(parent,"cc2-rfid",&newview,0)?"cc2-rfid":BM_STAGE;
            okay=bm_target_component(parent,next,&oldview,&newview);
        }
        if(okay)okay=cx_exchange(parent,"cc2-rfid",BM_STAGE,BM_ARCHIVE,&oldview,&newview);
        if(okay)BM_FAULT("before_done");
        if(okay)okay=bm_write(meta,"done",(unsigned char*)BM_TARGET_PROFILE "\n",65,0600);
    }
    if(worker>=0)close(worker);
    if(lifecycle>=0)close(lifecycle);
    if(active>=0)close(active);
    if(meta>=0)close(meta);
    if(parent>=0)close(parent);
    free(before);free(after);
    if(own_barrier&&rmdir(BM_BARRIER))okay=0;
    if(!okay)return bm_fail("source_or_prepared_profile_or_commit_refused");
    puts(commit?"RFID_BASE45_HOST_MIGRATED_JOURNAL_BYTE_IDENTICAL_NO_CANVAS_ACTION":
         "RFID_BASE45_PRE_FLASH_ADMISSION_PASSED_CURRENT_COMPONENT_UNCHANGED");
    return 0;
}
